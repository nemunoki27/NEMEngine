#include "AssetDatabase.h"
#include <Engine/Core/Assets/Package/ProductContentPack.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetFileUtility.h>
#include <Engine/Core/Assets/Database/AssetMetaStorage.h>
#include <Engine/Core/Assets/Database/AssetDependencyResolver.h>
#include <Engine/Core/Assets/Database/AssetMaintenance.h>
#include <Engine/Core/Assets/Database/AssetDocumentRecovery.h>
#include <Engine/Core/Assets/Utility/AssetTypeResolver.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Rendering/Textures/TextureImportSettings.h>

// c++
#include <algorithm>
#include <chrono>
#include <iterator>
#include <optional>
#include <system_error>
#include <unordered_set>
#include <stdexcept>

//============================================================================
//	AssetDatabase classMethods
//============================================================================
using Engine::AssetFileUtility::IsExternalActorsDirectory;

Engine::AssetDatabase::CacheLifetime::CacheLifetime(const CacheLifetime&) {

	// コピーした索引には別の派生データを持たせる
}

Engine::AssetDatabase::CacheLifetime& Engine::AssetDatabase::CacheLifetime::operator=(const CacheLifetime&) {

	identity = std::make_shared<const uint8_t>(0);
	return *this;
}

void Engine::AssetDatabase::DetachIndex() {

	// コピー先が書き換える直前にだけ分離する
	if (index_.use_count() != 1) index_ = std::make_shared<Index>(*index_);
}

bool Engine::AssetDatabase::Init() {

	// 再初期化前の派生データを失効させる
	cacheLifetime_.identity = std::make_shared<const uint8_t>(0);
	// ファイルパスの初期化
	projectRoot_ = RuntimePaths::GetProjectRoot();
	assetsRoot_ = RuntimePaths::GetEngineAssetsRoot();

	return true;
}

bool Engine::AssetDatabase::RebuildMeta() {

	return RebuildDefaultRoots(true);
}

bool Engine::AssetDatabase::PrepareWatchedRescan() {

	return RebuildDefaultRoots(false);
}

bool Engine::AssetDatabase::RebuildDefaultRoots(bool recover) {

	const std::filesystem::path gameAssetsRoot = RuntimePaths::GetGameAssetsRoot();
	std::vector<std::filesystem::path> scanRoots{assetsRoot_};
	if (gameAssetsRoot != assetsRoot_) {
		scanRoots.emplace_back(gameAssetsRoot);
	}
	for (const ResolvedPackage& package : RuntimePaths::GetPackages()) {
		scanRoots.emplace_back(package.root);
	}
	return RebuildMeta(scanRoots, recover, true);
}

bool Engine::AssetDatabase::RebuildMeta(const std::vector<std::filesystem::path>& scanRoots) {

	return RebuildMeta(scanRoots, true, false);
}

bool Engine::AssetDatabase::RebuildMeta(const std::vector<std::filesystem::path>& scanRoots, bool recover, bool cacheDependencies) {

	if (ProductContentPack::IsMounted()) {
		AssetDatabase candidate;
		candidate.index_->guidToMeta.reserve(ProductContentPack::Assets().size());
		candidate.index_->pathToGuid.reserve(ProductContentPack::Assets().size());
		for (const AssetMeta& asset : ProductContentPack::Assets()) {
			candidate.index_->guidToMeta.emplace(asset.guid, asset);
			candidate.index_->pathToGuid.emplace(NormalizeLookupKey(asset.assetPath), asset.guid);
			for (const AssetID dependency : asset.dependencies) candidate.index_->referencersByGuid[dependency].push_back(asset.guid);
		}
		index_.swap(candidate.index_);
		issues_.clear();
		lastRebuildError_.clear();
		++structureRevision_;
		return true;
	}
	// 指定範囲の走査でも未完了保存を先に復旧
	std::vector<AssetDatabaseIssue> recoveryIssues;
	const bool recovered = !recover || AssetDocumentRecovery::RecoverPending(recoveryIssues);
	std::erase_if(
		issues_, [](const AssetDatabaseIssue& issue) { return issue.type == AssetDatabaseIssueType::UnfinishedAssetSave; });
	if (!recovered) {

		// 部分保存を索引へ公開せず、復旧診断だけを更新
		lastRebuildError_ = "未完了のAsset保存を解消するまで旧索引を保持します";
		for (const auto& issue : recoveryIssues) {
			Logger::Output(LogType::Engine, spdlog::level::warn, "[AssetDatabase] 未完了の保存を復旧できません path={} 詳細={}",
				issue.relatedPath, issue.detail);
		}
		issues_.insert(
			issues_.end(), std::make_move_iterator(recoveryIssues.begin()), std::make_move_iterator(recoveryIssues.end()));
		return false;
	}
	// 候補の走査と依存解決が完了するまで旧索引を保持する
	AssetDatabase candidate;
	candidate.deferredPaths_ = deferredPaths_;
	candidate.projectRoot_ = projectRoot_;
	candidate.assetsRoot_ = assetsRoot_;
	try {
		candidate.scanRoots_ = scanRoots;
		candidate.buildingIndex_ = true;
		candidate.index_->guidToMeta.reserve((std::max<size_t>)(256, index_->guidToMeta.size()));
		const auto start = std::chrono::steady_clock::now();
		candidate.RebuildIndex(scanRoots);
		// 編集中のペイントとUndoが参照するキャッシュを引き継ぐ
		for (const auto& [id, meta] : index_->guidToMeta) {
			if (meta.assetPath.starts_with("Library/PaintData/") && !candidate.Find(id) &&
				std::filesystem::is_regular_file(ResolveAssetPath(meta.assetPath))) {
				candidate.index_->guidToMeta.emplace(id, meta);
				candidate.index_->pathToGuid.emplace(NormalizeLookupKey(meta.assetPath), id);
			}
		}
		const auto indexed = std::chrono::steady_clock::now();
		candidate.RebuildDependencies(cacheDependencies);
		AssetMaintenance::DetectFontAtlasReferences(candidate, candidate.issues_);
		if (cacheDependencies) {
			using Milliseconds = std::chrono::duration<double, std::milli>;
			Logger::Output(LogType::Engine, "[AssetDatabase] Index={:.1f}ms Dependencies={:.1f}ms",
				Milliseconds(indexed - start).count(), Milliseconds(std::chrono::steady_clock::now() - indexed).count());
		}
	} catch (const std::exception& error) {
		lastRebuildError_ = error.what();
		Logger::Output(LogType::Engine, spdlog::level::err,
			"[AssetDatabase] 索引の更新に失敗しました 旧索引を保持します 詳細={}", lastRebuildError_);
		return false;
	}
	index_.swap(candidate.index_);
	issues_.swap(candidate.issues_);
	scanRoots_.swap(candidate.scanRoots_);
	lastRebuildError_.clear();

	// 診断を集計し、詳細は先頭の問題だけ表示
	size_t duplicateCount = 0;
	size_t orphanCount = 0;
	size_t missingCount = 0;
	for (const AssetDatabaseIssue& issue : issues_) {
		switch (issue.type) {
		case AssetDatabaseIssueType::DuplicateGuid:
		case AssetDatabaseIssueType::DuplicatePath:
			++duplicateCount;
			break;
		case AssetDatabaseIssueType::OrphanMeta:
			++orphanCount;
			break;
		case AssetDatabaseIssueType::MissingReference:
			++missingCount;
			break;
		default:
			break;
		}
	}
	Logger::Output(LogType::Engine,
		"[AssetDatabase] 再構築が完了しました Asset数={} 問題数={} GUID重複={} 孤立Meta={} 参照欠損={}", index_->guidToMeta.size(),
		issues_.size(), duplicateCount, orphanCount, missingCount);

	constexpr size_t kMaxDetailLog = 16;
	const size_t detailCount = (std::min)(kMaxDetailLog, issues_.size());
	for (size_t i = 0; i < detailCount; ++i) {

		const AssetDatabaseIssue& issue = issues_[i];
		Logger::Output(LogType::Engine, spdlog::level::warn,
			"[AssetDatabase] 問題を検出しました 種別={} Asset={} 参照={} path={} 詳細={}", static_cast<int>(issue.type),
			ToString(issue.assetID), ToString(issue.referencedAssetID), issue.assetPath, issue.detail);
	}

	// アセット集合が変わったことを外部へ知らせる、ProjectPanel等がこのリビジョン差分で再構築を判断する
	++structureRevision_;
	return true;
}

void Engine::AssetDatabase::RebuildIndex(const std::vector<std::filesystem::path>& scanRoots) {

	for (const std::filesystem::path& scanRoot : scanRoots) {

		if (!std::filesystem::is_directory(scanRoot)) {
			throw std::runtime_error("Asset directory is unavailable: " + Algorithm::PathToUTF8(scanRoot));
		}

		std::vector<std::filesystem::path> legacyPaint;
		std::unordered_map<std::filesystem::path, std::string> directories;
		auto it = std::filesystem::recursive_directory_iterator(scanRoot);
		const std::filesystem::recursive_directory_iterator end{};

		for (; it != end; ++it) {
			if (it->is_directory()) {

				if (IsExternalActorsDirectory(it->path()) || AssetFileUtility::IsAssetCopyStagingDirectory(it->path())) {
					it.disable_recursion_pending();
				}
				continue;
			}
			if (!it->is_regular_file()) {
				continue;
			}

			const std::filesystem::path fullPath = it->path();
			const std::string filename = Algorithm::PathToUTF8(fullPath.filename());
			// .metaは索引対象外
			if (filename.find(".meta.") != std::string::npos) continue;
			if (Algorithm::EndsWith(filename, ".meta")) {
				AssetMaintenance::DetectOrphanMeta(fullPath, issues_);
				continue;
			}
			if (IsPathDeferred(fullPath)) continue;

			if (Algorithm::ToLower(Algorithm::PathToUTF8(fullPath.extension())) == ".paintmaterial" &&
				RuntimePaths::ToAssetPath(fullPath).starts_with("GameAssets/")) {
				legacyPaint.push_back(fullPath);
				continue;
			}
			// 同じディレクトリの論理パスは一度だけ解決する。リンクは個別に解決する
			std::string assetPath;
			const auto directory = fullPath.parent_path();
			if (it->is_symlink()) {
				assetPath = RuntimePaths::ToAssetPath(fullPath);
			} else if (const auto found = directories.find(directory); found != directories.end()) {
				assetPath = found->second + filename;
			} else {
				assetPath = RuntimePaths::ToAssetPath(fullPath);
				if (assetPath.ends_with(filename)) directories.emplace(directory, assetPath.substr(0, assetPath.size() - filename.size()));
			}
			if (assetPath.empty() || !ImportOrGet(assetPath, AssetTypeResolver::GuessByPath(fullPath))) {
				throw std::runtime_error("Asset registration failed: " + Algorithm::PathToUTF8(fullPath));
			}
		}
		for (const auto& path : legacyPaint) {
			if (!RegisterAssetFile(AssetMaintenance::MigratePaintMaterial(path))) throw std::runtime_error("移行したMaterialを登録できません");
		}
	}
}

Engine::AssetID Engine::AssetDatabase::RegisterAssetFile(const std::filesystem::path& assetFullPath) {

	const std::string assetPath = RuntimePaths::ToAssetPath(assetFullPath);
	if (assetPath.empty()) {
		return {};
	}
	const AssetType guessed = AssetTypeResolver::GuessByPath(assetFullPath);
	return ImportOrGet(assetPath, guessed);
}

Engine::AssetID Engine::AssetDatabase::ImportOrGet(const std::string& assetPath, AssetType guessedType) {

	if (deferredPaths_ && IsPathDeferred(ResolveAssetPath(assetPath))) return {};

	const std::string lookupKey = NormalizeLookupKey(assetPath);

	// 既に索引にあるなら返し、別表記の同一キー衝突はDuplicatePathとして検出する
	if (auto it = index_->pathToGuid.find(lookupKey); it != index_->pathToGuid.end()) {

		const AssetMeta* existing = Find(it->second);
		if (existing && guessedType != AssetType::Unknown && guessedType != AssetType::DefaultAsset &&
			existing->type != guessedType) {
			return {};
		}
		if (existing && existing->assetPath != assetPath) {
			AddIssue({AssetDatabaseIssueType::DuplicatePath, it->second, {}, AssetType::Unknown, AssetType::Unknown,
				existing->assetPath, assetPath, "path lookup key collision"});
		}
		return it->second;
	}

	const std::filesystem::path assetFull = ResolveAssetPath(assetPath);
	const std::filesystem::path metaFull = MetaPathOf(assetFull);
	if (!std::filesystem::is_regular_file(assetFull)) {
		return {};
	}

	AssetMeta meta{};
	meta.assetPath = assetPath;

	const bool exr = guessedType == AssetType::Texture &&
		Algorithm::ToLower(Algorithm::PathToUTF8(assetFull.extension())) == ".exr";
	const auto initializeImporter = [&]() {
		meta.type = guessedType;
		meta.importer = AssetMetaStorage::ResolveImporterName(guessedType);
		if (exr) {
			auto settings = ToJson(MakeEXRImportSettings(Algorithm::PathToUTF8(assetFull.stem())));
			settings.update(meta.importerSettings);
			meta.importerSettings = std::move(settings);
			meta.importerVersion = kTextureImporterVersion;
		}
	};

	if (std::filesystem::exists(metaFull)) {

		const bool read = buildingIndex_ ? AssetMetaStorage::ReadMetaFile(metaFull, meta, assetPath) : ReadMetaFile(metaFull, meta);
		if (!read) {

			// 壊れた.metaは静かに新UIDで上書きせず診断に残してスキップする
			AddIssue({AssetDatabaseIssueType::CorruptMeta, {}, {}, AssetType::Unknown, AssetType::Unknown, assetPath,
				Algorithm::PathToUTF8(metaFull), "failed to parse .meta"});
			Logger::Output(LogType::Engine, spdlog::level::warn, "[AssetDatabase] 壊れた.metaを無視しました: {}", assetPath);
			return {};
		}

		// 論理パスは現在の走査結果で最新化する
		meta.assetPath = assetPath;
		if (meta.type == AssetType::DefaultAsset && guessedType == AssetType::Text) {

			// 既存のテキストAssetも参照GUIDを保持する
			meta.type = AssetType::Text;
			meta.importer = AssetMetaStorage::ResolveImporterName(AssetType::Text);
			if (!WriteMetaFile(metaFull, meta)) return {};
		}
		if (meta.type == AssetType::DefaultAsset && (meta.importer.empty() || meta.importer == "DefaultImporter") &&
			(exr || (guessedType == AssetType::Mesh && Algorithm::ToLower(Algorithm::PathToUTF8(assetFull.extension())) == ".fbx"))) {

			// 未対応時の汎用アセットを同じGUIDで移行する
			initializeImporter();
			if ((!exr || RuntimePaths::CanWritePath(metaFull)) && !WriteMetaFile(metaFull, meta)) {
				return {};
			}
		}
		if (meta.type != AssetType::Unknown && guessedType != AssetType::Unknown && guessedType != AssetType::DefaultAsset &&
			meta.type != guessedType) {

			AddIssue({AssetDatabaseIssueType::CorruptMeta, meta.guid, {}, guessedType, meta.type, assetPath,
				Algorithm::PathToUTF8(metaFull), "asset type mismatch"});
			return {};
		}

		// typeがUnknownでもパスから一意に判定できるなら補正して保存する
		if (meta.type == AssetType::Unknown && guessedType != AssetType::Unknown) {

			if (exr) initializeImporter();
			else meta.type = guessedType;
			if ((!exr || RuntimePaths::CanWritePath(metaFull)) && !WriteMetaFile(metaFull, meta)) {
				return {};
			}
		} else if (meta.type == AssetType::Unknown) {

			AddIssue({AssetDatabaseIssueType::UnknownAssetType, meta.guid, {}, AssetType::Unknown, AssetType::Unknown,
				assetPath, {}, "unresolved asset type"});
		}
	} else {

		// .meta未作成なら新規発行して保存してよい
		meta.guid = AssetGUID::New();
		initializeImporter();
		if (!WriteMetaFile(metaFull, meta)) {
			return {};
		}
	}

	if (!meta.guid) {
		AddIssue({AssetDatabaseIssueType::CorruptMeta, {}, {}, AssetType::Unknown, AssetType::Unknown, assetPath,
			Algorithm::PathToUTF8(metaFull), "invalid guid"});
		return {};
	}

	// 重複UIDは後勝ち上書きせず、両方のパスを診断に残す
	if (auto existing = index_->guidToMeta.find(meta.guid);
		existing != index_->guidToMeta.end() && existing->second.assetPath != meta.assetPath) {

		AddIssue({AssetDatabaseIssueType::DuplicateGuid, meta.guid, {}, AssetType::Unknown, AssetType::Unknown,
			existing->second.assetPath, meta.assetPath, "duplicate guid"});
		Logger::Output(LogType::Engine, spdlog::level::warn, "[AssetDatabase] GUIDが重複しています {} : '{}' と '{}'",
			ToString(meta.guid), existing->second.assetPath, meta.assetPath);
		return {};
	}

	DetachIndex();
	const AssetID guid = meta.guid;
	index_->guidToMeta.emplace(guid, std::move(meta));
	try {
		index_->pathToGuid.emplace(lookupKey, guid);
		if (!buildingIndex_) {
			if (!RefreshDependencies(guid)) {
				index_->pathToGuid.erase(lookupKey);
				index_->guidToMeta.erase(guid);
				return {};
			}
			++structureRevision_;
		}
	} catch (...) {
		index_->pathToGuid.erase(lookupKey);
		index_->guidToMeta.erase(guid);
		throw;
	}
	return guid;
}

void Engine::AssetDatabase::RebuildDependencies(bool cacheDependencies) {

	std::optional<AssetDependencyResolver::ScanCache> cache;
	if (cacheDependencies && !RuntimePaths::IsProductBuild()) {
		cache.emplace(RuntimePaths::GetSavedPath("Cache/AssetDatabase/references.bin"));
	}

	// 先に全アセットの依存先を確定させる(走査順で未登録扱いにしないため)
	for (auto& [id, meta] : index_->guidToMeta) {
		meta.dependencies = AssetDependencyResolver::ExtractDependencies(*this, meta, issues_, cache ? &*cache : nullptr);
	}

	if (cache) {
		if (!cache->Save()) Logger::Output(LogType::Engine, spdlog::level::warn, "[AssetDatabase] 依存関係のキャッシュを保存できません");
		Logger::Output(LogType::Engine, "[AssetDatabase] 依存関係の再利用数={}", cache->GetHitCount());
	}

	// 依存先が出そろってから逆引きを張る
	for (const auto& [id, meta] : index_->guidToMeta) {
		for (const AssetID dependency : meta.dependencies) {
			index_->referencersByGuid[dependency].emplace_back(id);
		}
	}
}

bool Engine::AssetDatabase::RefreshDependencies(AssetID id) {

	const auto* current = Find(id);
	if (!current) {
		return false;
	}

	try {
		// 新しい依存集合を完成させてから逆引きと同時に公開する
		std::vector<AssetDatabaseIssue> nextIssues;
		auto dependencies = AssetDependencyResolver::ExtractDependencies(*this, *current, nextIssues);
		const bool changed = current->dependencies != dependencies;
		decltype(index_->referencersByGuid) referencerMap;
		if (changed) {
			DetachIndex();
			referencerMap = index_->referencersByGuid;
			for (AssetID dependency : index_->guidToMeta.at(id).dependencies) {
				auto referencers = referencerMap.find(dependency);
				if (referencers == referencerMap.end()) {
					continue;
				}
				std::erase(referencers->second, id);
				if (referencers->second.empty()) {
					referencerMap.erase(referencers);
				}
			}

			for (AssetID dependency : dependencies) {
				auto& referencers = referencerMap[dependency];
				if (std::find(referencers.begin(), referencers.end(), id) == referencers.end()) {
					referencers.emplace_back(id);
				}
			}
		}
		issues_.reserve(issues_.size() + nextIssues.size());
		std::erase_if(issues_, [id](const AssetDatabaseIssue& issue) {
			return issue.assetID == id && (issue.type == AssetDatabaseIssueType::MissingReference ||
											  issue.type == AssetDatabaseIssueType::ReferenceTypeMismatch);
		});
		for (auto& issue : nextIssues) {
			issues_.emplace_back(std::move(issue));
		}
		if (changed) {
			index_->guidToMeta.at(id).dependencies.swap(dependencies);
			index_->referencersByGuid.swap(referencerMap);
			// 旧参照を持つ非同期処理の公開を防ぐ
			++contentRevision_;
		}
		return true;
	} catch (const std::exception& error) {

		Logger::Output(LogType::Engine, spdlog::level::err,
			"[AssetDatabase] 依存の更新に失敗しました 旧参照を保持します ID={} 詳細={}", ToString(id), error.what());
		return false;
	}
}

void Engine::AssetDatabase::NotifyContentChanged(AssetID id) {

	if (index_->guidToMeta.contains(id)) {
		if (contentRevisions_.use_count() != 1) contentRevisions_ = std::make_shared<ContentRevisions>(*contentRevisions_);
		++(*contentRevisions_)[id];
		++contentRevision_;
	}
}

uint64_t Engine::AssetDatabase::GetContentRevision(AssetID id) const {

	const auto found = contentRevisions_->find(id);
	return found == contentRevisions_->end() ? 0 : found->second;
}

bool Engine::AssetDatabase::UpdateImporterSettings(AssetID id, const nlohmann::json& settings, uint32_t importerVersion) {

	if (!settings.is_object() || importerVersion == 0) {
		return false;
	}
	const auto* current = Find(id);
	if (!current) {
		return false;
	}

	// 保存する候補を作り、成功するまで公開値を変更しない
	AssetMeta candidate = *current;
	candidate.importerSettings = settings;
	candidate.importerVersion = importerVersion;

	// settingsが索引の値を直接参照していても、複製前の借用を持ち越さない
	DetachIndex();
	const std::filesystem::path fullPath = ResolveAssetPath(candidate.assetPath);
	if (!WriteMetaFile(MetaPathOf(fullPath), candidate)) {
		return false;
	}
	auto& stored = index_->guidToMeta.at(id);
	stored.importerSettings.swap(candidate.importerSettings);
	stored.importerVersion = importerVersion;
	++structureRevision_;
	return true;
}

void Engine::AssetDatabase::AddIssue(AssetDatabaseIssue&& issue) {

	issues_.emplace_back(std::move(issue));
}

std::string Engine::AssetDatabase::NormalizeLookupKey(const std::string& assetPath) {

	// 論理パスはUTF-8なのでWindowsの既定コードページを経由させない
	const std::filesystem::path path = Algorithm::PathFromUTF8(assetPath);
	// Windowsの大文字小文字差で別キーにならないよう、正規化+小文字化する
	return Algorithm::ToLower(Algorithm::ConvertString(path.lexically_normal().generic_wstring()));
}

std::filesystem::path Engine::AssetDatabase::MetaPathOf(const std::filesystem::path& assetFullPath) {

	return AssetMetaStorage::MetaPathOf(assetFullPath);
}

bool Engine::AssetDatabase::ReadMetaFile(const std::filesystem::path& metaFullPath, AssetMeta& out) {

	return AssetMetaStorage::ReadMetaFile(metaFullPath, out);
}

bool Engine::AssetDatabase::WriteMetaFile(const std::filesystem::path& metaFullPath, const AssetMeta& meta) {

	return AssetMetaStorage::WriteMetaFile(metaFullPath, meta);
}

std::vector<Engine::AssetID> Engine::AssetDatabase::ExtractDependencies(const AssetMeta& meta) {

	return AssetDependencyResolver::ExtractDependencies(*this, meta, issues_);
}
