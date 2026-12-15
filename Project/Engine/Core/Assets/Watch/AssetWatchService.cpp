#include "AssetWatchService.h"
#include "PublishedAssetChanges.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Watch/AssetChangeWatcher.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Utility/AssetTypeResolver.h>
#include <Engine/Core/Rendering/Textures/TextureUploadService.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <algorithm>

//============================================================================
//	AssetWatchService classMethods
//============================================================================
namespace {

	// 検知は毎フレームではなくこの間隔のフレームごとに行う
	constexpr uint32_t kPollIntervalFrames = 20;
	// 変更検知から実際のリロードまで待つ時間で、エディタの書き込み途中を読まないための猶予
	constexpr std::chrono::milliseconds kDebounceDuration{ 300 };

	// 対象とするモデル拡張子か
	bool IsModelExtension(const std::string& extension) {

		return extension == ".obj" || extension == ".gltf" || extension == ".glb" ||
			extension == ".fbx" || extension == ".mtl";
	}
}

Engine::AssetWatchService::AssetWatchService() = default;

Engine::AssetWatchService::~AssetWatchService() {
	Stop();
}

void Engine::AssetWatchService::Start(AssetDatabase* assetDatabase, TextureUploadService* textureUploadService,
	const std::vector<std::filesystem::path>& roots) {

	Stop();

	assetDatabase_ = assetDatabase;
	textureUploadService_ = textureUploadService;

	// 監視ルートごとにwatcherを張る、存在しないルートはスキップする
	for (const std::filesystem::path& root : roots) {

		auto watcher = std::make_unique<AssetChangeWatcher>();
		if (watcher->Start(root)) {

			watchers_.emplace_back(std::move(watcher));
			Logger::Output(LogType::Engine, "[AssetWatch] 監視を開始しました: {}",
				Algorithm::PathToUTF8(root));
		}
	}
}

void Engine::AssetWatchService::Stop() {

	++sessionRevision_;
	if (rebuild_.valid()) {
		rebuild_.wait();
		rebuild_ = {};
	}
	rebuildSource_.reset();
	for (std::unique_ptr<AssetChangeWatcher>& watcher : watchers_) {
		watcher->Stop();
	}
	watchers_.clear();
	pendingChanges_.clear();
	importerReloads_.clear();
	assetDatabase_ = nullptr;
	textureUploadService_ = nullptr;
	meshReloadCallback_ = {};
	renderAssetReloadCallback_ = {};
	pathDeferred_ = {};
	frameCounter_ = 0;
	rebuildPending_ = false;
}

void Engine::AssetWatchService::Update(bool projectFilesChanging, bool deferRebuild) {

	if (watchers_.empty()) {
		return;
	}

	const auto now = std::chrono::steady_clock::now();
	// 数フレームに一度だけ監視スレッドから通知を回収する
	if (++frameCounter_ >= kPollIntervalFrames) {
		frameCounter_ = 0;
		std::vector<std::filesystem::path> changed;
		for (const auto& watcher : watchers_) {
			watcher->DrainChanges(changed);
			if (!watcher->IsRunning()) {
				const auto directory = watcher->GetDirectory();
				watcher->Start(directory);
				rebuildPending_ = true;
			}
		}
		for (const auto& path : changed) pendingChanges_[path] = now;
	}
	if (projectFilesChanging) return;
	if (rebuild_.valid()) {
		if (deferRebuild) {
			if (rebuild_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
				rebuild_.get();
				rebuildSource_.reset();
				rebuildPending_ = true;
			}
			return;
		}
		UpdateRebuild();
		if (rebuild_.valid()) return;
	}

	// debounce窓を過ぎて安定した変更だけを処理へ回す
	// 内容リロードできなかった変更(追加/削除/リネーム等)はアセット集合の構造変更とみなす
	std::vector<std::filesystem::path> ready;
	constexpr size_t kMaxNotificationsPerFrame = 32;
	for (auto it = pendingChanges_.begin(); it != pendingChanges_.end() && ready.size() < kMaxNotificationsPerFrame;) {

		if (now - it->second >= kDebounceDuration && (!pathDeferred_ || !pathDeferred_(it->first))) {

			ready.emplace_back(it->first);
			it = pendingChanges_.erase(it);
		} else {
			++it;
		}
	}

	// callback内で停止・再開始したら旧sessionの残りを破棄する
	const uint64_t sessionRevision = sessionRevision_;
	for (const auto& path : ready) {
		const bool rootChanged = std::any_of(watchers_.begin(), watchers_.end(), [&](const auto& watcher) {
			return watcher->GetDirectory() == path;
		});
		if (!rootChanged && assetDatabase_ && PublishedAssetChanges::Matches(*assetDatabase_, path)) continue;
		const bool reloaded = DispatchReload(path);
		if (sessionRevision != sessionRevision_) {
			return;
		}
		rebuildPending_ |= !reloaded;
	}
	if (!deferRebuild && rebuildPending_ && frameCounter_ == 0) UpdateRebuild();
}

void Engine::AssetWatchService::UpdateRebuild() {

	if (rebuild_.valid()) {
		if (rebuild_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
		auto prepared = rebuild_.get();
		rebuildSource_.reset();
		if (!prepared || !assetDatabase_->PublishFileChanges(*prepared, rebuildStructureRevision_, rebuildContentRevision_)) {
			rebuildPending_ = true;
			return;
		}
		for (const auto& file : importerReloads_) {
			const auto* meta = assetDatabase_->FindByPath(RuntimePaths::ToAssetPath(file));
			if (textureUploadService_ && meta && meta->type == AssetType::Texture) {
				const auto settings = ParseTextureImportSettings(meta->importerSettings);
				textureUploadService_->RequestReloadByFile(file, &settings);
			}
		}
		importerReloads_.clear();
		return;
	}
	if (!assetDatabase_) return;
	rebuildPending_ = false;
	rebuildStructureRevision_ = assetDatabase_->GetStructureRevision();
	rebuildContentRevision_ = assetDatabase_->GetContentRevision();
	rebuildSource_ = std::make_shared<const AssetDatabase>(*assetDatabase_);
	rebuild_ = std::async(std::launch::async, [source = rebuildSource_]() {
		auto candidate = std::make_unique<AssetDatabase>(*source);
		return candidate->PrepareWatchedRescan() ? std::move(candidate) : nullptr;
	});
}

bool Engine::AssetWatchService::DispatchReload(const std::filesystem::path& path) {

	if (!assetDatabase_) {
		return false;
	}

	// 削除されたパスやディレクトリは内容リロードの対象にできない、構造変更として扱わせる
	std::error_code ec{};
	const bool isRegularFile = std::filesystem::is_regular_file(path, ec) && !ec;

	const std::string extension = Algorithm::ToLower(
		Algorithm::PathToUTF8(path.extension()));
	if (extension == ".meta") {

		// 索引の再走査後に新しいImporter設定でGPUテクスチャを更新する
		std::filesystem::path assetFullPath = path;
		assetFullPath.replace_extension();
		if (isRegularFile) importerReloads_.insert(std::move(assetFullPath));
		return false;
	}

	// 内容リロードは実ファイルが存在するときだけ行う、削除やディレクトリ変更は構造変更へ回す
	if (!isRegularFile) {
		return false;
	}

	// .mtlはアセットそのものではないので、同じstemの.objを探してそのモデルを再ロードする
	if (extension == ".mtl") {

		if (!meshReloadCallback_) {
			return false;
		}
		std::filesystem::path objPath = path;
		objPath.replace_extension(".obj");
		const std::string objAssetPath = RuntimePaths::ToAssetPath(objPath);
		if (const AssetMeta* objMeta = objAssetPath.empty() ? nullptr : assetDatabase_->FindByPath(objAssetPath)) {

			const auto callback = meshReloadCallback_;
			callback(objMeta->guid);
			Logger::Output(LogType::Engine, "[AssetWatch] mtl変更によりModelの再読み込みを要求します: {}", objAssetPath);
		}
		return true;
	}

	// 監視ルート外のパスはアセットパスへ変換できないので無視する
	const std::string assetPath = RuntimePaths::ToAssetPath(path);
	if (assetPath.empty()) {
		return false;
	}

	// AssetDatabaseに未登録なら新規追加とみなし、内容リロードではなく構造変更として扱わせる
	const AssetMeta* meta = assetDatabase_->FindByPath(assetPath);
	if (!meta) {
		return false;
	}

	const bool isTexture = AssetTypeResolver::IsTextureExtension(extension);
	const bool isModel = IsModelExtension(extension);
	if (meta->type == AssetType::Texture && isTexture && textureUploadService_) {

		// このファイルを指す全キー(描画用base/sRGBやProjectPanelサムネイル)をまとめて差し替える
		textureUploadService_->RequestReloadByFile(path);
		Logger::Output(LogType::Engine, "[AssetWatch] Texture変更により再読み込みを要求します: {}", assetPath);
	} else if (meta->type == AssetType::Mesh && isModel && meshReloadCallback_) {

		// モデルはbackend側のmesh管理へAssetIDで委譲する
		const auto callback = meshReloadCallback_;
		callback(meta->guid);
		Logger::Output(LogType::Engine, "[AssetWatch] Model変更により再読み込みを要求します: {}", assetPath);
	} else if (meta->type == AssetType::PaintMaterial || meta->type == AssetType::Foliage) {

		const AssetID id = meta->guid;
		if (!assetDatabase_->RefreshDependencies(id)) return false;
		assetDatabase_->NotifyContentChanged(id);
	} else if ((meta->type == AssetType::Material || meta->type == AssetType::Shader ||
		meta->type == AssetType::RenderPipeline || meta->type == AssetType::Font) &&
		renderAssetReloadCallback_) {

		// 描画アセットは依存関係を含めてRenderPipelineRunner側で再ロードする
		const auto callback = renderAssetReloadCallback_;
		callback(meta->guid);
		Logger::Output(LogType::Engine, "[AssetWatch] 描画Asset変更により再読み込みを要求します: {}", assetPath);
	} else {
		return false;
	}
	return true;
}
