#include "ProjectAssetIndex.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Assets/Database/AssetFileUtility.h>
#include <Engine/Core/Assets/Utility/AssetTypeResolver.h>
#include <Engine/Core/Assets/Watch/PublishedAssetChanges.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Editor/Utility/EditorSourceNavigation.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>

// c++
#include <algorithm>
#include <exception>
#include <string_view>
#include <utility>

//============================================================================
//	ProjectAssetIndex classMethods
//============================================================================
namespace {

	// 同じファイル名で特定の拡張子を持つ兄弟ファイルが存在するか
	bool ExistsSiblingWithSameStem(const std::filesystem::path& fullPath, const char* extension) {
		std::filesystem::path sibling = fullPath.parent_path() / fullPath.stem();
		sibling += Engine::Algorithm::PathFromUTF8(extension);
		return std::filesystem::exists(sibling);
	}

	struct AssetRootDesc {

		std::string name;				// 表示するルート名
		std::string virtualPath;		// Project内のルート名
		std::filesystem::path fullPath; // 走査する実フォルダー
	};

	AssetRootDesc MakeAssetRootDesc(const Engine::AssetDatabase& database, Engine::ProjectAssetSource source) {

		switch (source) {
		case Engine::ProjectAssetSource::Engine:
			return {"Engine", "Engine/Assets", database.GetAssetsRoot()};
		case Engine::ProjectAssetSource::Game:
			return {"Game", "GameAssets", Engine::RuntimePaths::GetGameRoot() / "GameAssets"};
		}
		return {"Engine", "Engine/Assets", database.GetAssetsRoot()};
	}

	Engine::AssetType GuessBrowserAssetType(const std::filesystem::path& fullPath) {

		const std::string fileName = Engine::Algorithm::ToLower(Engine::Algorithm::PathToUTF8(fullPath.filename()));
		const std::string extension = Engine::Algorithm::ToLower(Engine::Algorithm::PathToUTF8(fullPath.extension()));

		if (Engine::Algorithm::EndsWith(fileName, ".animclip.json") || extension == ".animclip") {
			return Engine::AssetType::AnimationClip;
		}
		if (Engine::Algorithm::EndsWith(fileName, ".timeline.json") || extension == ".timeline") {
			return Engine::AssetType::Timeline;
		}
		return Engine::AssetType::Unknown;
	}
}

bool Engine::ProjectAssetIndex::Rebuild(const AssetDatabase& database, ProjectAssetSource source) {

	try {
		// 全ての走査が成功してから一覧を差し替える
		ProjectAssetIndex next;
		next.BuildRoot(database, source);
		root_ = std::move(next.root_);
		source_ = next.source_;
		return true;
	} catch (const std::exception& error) {
		Logger::Output(LogType::Engine, spdlog::level::err, "Projectの一覧を更新できません 詳細={}", error.what());
		return false;
	}
}

void Engine::ProjectAssetIndex::BuildRoot(const AssetDatabase& database, ProjectAssetSource source) {

	const AssetRootDesc rootDesc = MakeAssetRootDesc(database, source);
	source_ = source;

	// Assets配下を再帰走査してインデックスを構築
	root_ = {};
	root_.name = rootDesc.name;
	root_.virtualPath = rootDesc.virtualPath;

	if (!std::filesystem::exists(rootDesc.fullPath) || !std::filesystem::is_directory(rootDesc.fullPath)) {
		return;
	}

	for (auto iterator = std::filesystem::recursive_directory_iterator(rootDesc.fullPath);
		iterator != std::filesystem::recursive_directory_iterator{}; ++iterator) {

		const auto& entry = *iterator;

		if (entry.is_directory()) {

			// コピー準備中のファイルをProjectへ公開しない
			if (AssetFileUtility::IsAssetCopyStagingDirectory(entry.path())) {
				iterator.disable_recursion_pending();
				continue;
			}
			std::filesystem::path directory = std::filesystem::relative(entry.path(), rootDesc.fullPath);
			EnsureDirectory(directory);
			continue;
		}
		if (!entry.is_regular_file()) {
			continue;
		}
		const std::filesystem::path fullPath = entry.path();
		if (ShouldHideInBrowser(fullPath)) {
			continue;
		}

		// 論理アセットパス化
		const std::string assetPath = RuntimePaths::ToAssetPath(fullPath);
		if (assetPath.empty()) {
			continue;
		}
		const AssetMeta* meta = database.FindByPath(assetPath);
		if (!meta) {
			continue;
		}

		AddAsset(*meta, fullPath.lexically_relative(rootDesc.fullPath), false);
	}
	// ディレクトリノードをソート
	SortRecursive(root_);
}

void Engine::ProjectAssetIndex::AddAsset(const AssetMeta& meta, const std::filesystem::path& relative, bool sorted) {

	ProjectAssetEntry entry{};
	entry.assetID = meta.guid;
	entry.type = meta.type == AssetType::Unknown ? GuessBrowserAssetType(relative) : meta.type;
	entry.assetPath = meta.assetPath;
	entry.fileName = Algorithm::PathToUTF8(relative.filename());
	entry.displayName = MakeDisplayName(relative);
	auto& assets = EnsureDirectory(relative.parent_path())->assets;
	if (sorted) {
		auto pos = std::ranges::lower_bound(assets, entry.displayName, {}, &ProjectAssetEntry::displayName);
		assets.insert(pos, std::move(entry));
	} else {
		assets.emplace_back(std::move(entry));
	}
}

bool Engine::ProjectAssetIndex::ApplyAdditions(const AssetDatabase& database, uint64_t previous) {

	std::vector<AssetID> additions;
	if (!PublishedAssetChanges::CollectAdditions(database, previous, additions)) return false;
	const std::string prefix = root_.virtualPath + "/";
	for (const AssetID id : additions) {
		const auto* meta = database.Find(id);
		if (!meta) return false;
		if (meta->assetPath.starts_with(prefix)) {
			const auto relative = Algorithm::PathFromUTF8(meta->assetPath.substr(prefix.size()));
			if (!ShouldHideInBrowser(database.ResolveFullPath(id))) AddAsset(*meta, relative, true);
		}
	}
	return true;
}

void Engine::ProjectAssetIndex::ApplyFileChanges(const AssetDatabase& database, const ProjectAssetIndexChanges& changes) {

	const std::string prefix = root_.virtualPath + "/";
	const auto findParent = [this](const std::string& path) {
		return const_cast<ProjectDirectoryNode*>(FindDirectory(path.substr(0, path.find_last_of('/'))));
	};
	for (const auto& path : changes.removedFiles) {
		if (!path.starts_with(prefix)) continue;
		if (auto* parent = findParent(path)) {
			std::erase_if(parent->assets, [&](const auto& asset) { return asset.assetPath == path; });
		}
	}
	for (const auto& path : changes.removedDirectories) {
		if (!path.starts_with(prefix)) continue;
		if (auto* parent = findParent(path)) {
			std::erase_if(parent->children_, [&](const auto& child) { return child->virtualPath == path; });
		}
	}
	for (const auto& path : changes.addedDirectories) {
		if (path.starts_with(prefix)) EnsureDirectory(Algorithm::PathFromUTF8(path.substr(prefix.size())));
	}
	for (const auto& path : changes.visibleAssets) {
		if (!path.starts_with(prefix)) continue;
		if (const auto* meta = database.FindByPath(path)) {
			AddAsset(*meta, Algorithm::PathFromUTF8(path.substr(prefix.size())), true);
		}
	}
}

const Engine::ProjectDirectoryNode* Engine::ProjectAssetIndex::FindDirectory(const std::string& virtualPath) const {

	const ProjectDirectoryNode* current = &root_;
	std::string_view remaining = virtualPath;
	if (!remaining.starts_with(root_.virtualPath)) return nullptr;
	remaining.remove_prefix(root_.virtualPath.size());
	while (!remaining.empty()) {
		if (remaining.front() != '/') return nullptr;
		remaining.remove_prefix(1);
		const auto separator = remaining.find('/');
		const auto name = remaining.substr(0, separator);
		const auto child = std::ranges::lower_bound(current->children_, name, {}, &ProjectDirectoryNode::name);
		if (child == current->children_.end() || (*child)->name != name) return nullptr;
		current = child->get();
		remaining.remove_prefix(name.size());
	}
	return current;
}

const Engine::ProjectAssetEntry* Engine::ProjectAssetIndex::FindAssetByPath(const std::string& assetPath) const {

	const auto* directory = FindDirectory(assetPath.substr(0, assetPath.find_last_of('/')));
	if (!directory) return nullptr;
	const auto found = std::ranges::find(directory->assets, assetPath, &ProjectAssetEntry::assetPath);
	return found == directory->assets.end() ? nullptr : &*found;
}

std::optional<Engine::ProjectAssetSource> Engine::ProjectAssetIndex::ResolveAssetSource(const AssetDatabase& database, AssetID asset) {

	const auto* meta = database.Find(asset);
	if (!meta) return std::nullopt;
	const auto& path = meta->assetPath;
	if (!path.starts_with("GameAssets/") && !path.starts_with("Engine/Assets/")) return std::nullopt;

	const auto source = path.starts_with("GameAssets/") ? ProjectAssetSource::Game : ProjectAssetSource::Engine;
	if (!CanBrowseSource(source)) return std::nullopt;

	const auto fullPath = database.ResolveFullPath(asset);
	std::error_code error;
	if (!std::filesystem::is_regular_file(fullPath, error) || ShouldHideInBrowser(fullPath)) return std::nullopt;
	return source;
}

bool Engine::ProjectAssetIndex::CanBrowseSource(ProjectAssetSource source) {

	return source == ProjectAssetSource::Game || EditorSourceNavigation::IsEngineSourceProject();
}

bool Engine::ProjectAssetIndex::ShouldHideInBrowser(const std::filesystem::path& fullPath) {

	// ファイル名と拡張子を小文字化して取得
	const std::string fileName = Algorithm::ToLower(Algorithm::PathToUTF8(fullPath.filename()));
	const std::string extension = Algorithm::ToLower(Algorithm::PathToUTF8(fullPath.extension()));

	// .metaファイルは常に非表示
	if (Engine::Algorithm::EndsWith(fileName, ".meta") || fileName.find(".meta.") != std::string::npos) {
		return true;
	}

	// hlsliはinclude専用で直接編集対象にしないので非表示にする
	if (extension == ".hlsli") {
		return true;
	}

	// Fontの生成情報と同名Atlasを非表示にする
	if (Engine::Algorithm::EndsWith(fileName, ".font.json")) {
		return true;
	}
	if (extension == ".png" && ExistsSiblingWithSameStem(fullPath, ".font.json")) {
		return true;
	}

	// 固定の基底文字集合を非表示にする
	if (fileName == "base_charset.txt") {
		return true;
	}

	return false;
}

std::string Engine::ProjectAssetIndex::MakeDisplayName(const std::filesystem::path& fullPath) {

	const std::string fileName = Algorithm::PathToUTF8(fullPath.filename());
	const std::string_view suffix = AssetTypeResolver::FindCompoundSuffix(fullPath);
	if (!suffix.empty()) {
		return fileName.substr(0, fileName.size() - suffix.size());
	}
	// HLSLを含む通常拡張子は省略せず、ファイル種別まで判別できる表示にする
	return fileName;
}

Engine::ProjectDirectoryNode* Engine::ProjectAssetIndex::EnsureDirectory(const std::filesystem::path& relativeDirectory) {

	// 相対パスが空ならルートを返す
	ProjectDirectoryNode* current = &root_;
	if (relativeDirectory.empty() || relativeDirectory == ".") {
		return current;
	}

	// 相対パスの階層ごとにディレクトリを確保する
	std::string currentPath = root_.virtualPath;
	for (const auto& part : relativeDirectory) {

		const std::string name = Algorithm::PathToUTF8(part);
		currentPath += "/" + name;
		auto it = std::ranges::lower_bound(current->children_, name, {}, &ProjectDirectoryNode::name);

		// 存在しない場合は新規作成して移動、存在する場合はそのノードに移動
		if (it == current->children_.end() || (*it)->name != name) {

			auto child = std::make_unique<ProjectDirectoryNode>();
			child->name = name;
			child->virtualPath = currentPath;
			current = current->children_.insert(it, std::move(child))->get();
		} else {

			current = it->get();
		}
	}
	return current;
}

void Engine::ProjectAssetIndex::SortRecursive(ProjectDirectoryNode& node) {


	// ディレクトリ内のアセットを表示名順にソート
	std::sort(node.assets.begin(), node.assets.end(),
		[](const ProjectAssetEntry& a, const ProjectAssetEntry& b) { return a.displayName < b.displayName; });
	// 子ディレクトリも再帰的にソート
	for (auto& child : node.children_) {

		SortRecursive(*child);
	}
}
