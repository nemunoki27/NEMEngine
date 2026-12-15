#include "ProjectAssetOperations.h"
#include <Engine/Editor/Git/GitWorkspaceGuard.h>

//============================================================================
//	include
//============================================================================
#include "ProjectAssetFileUtility.h"
#include "ProjectAssetDocumentPatch.h"
#include "ProjectAssetPath.h"
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Database/AssetDocumentPublication.h>
#include <Engine/Core/Assets/Database/AssetDocumentRecovery.h>
#include <Engine/Core/Assets/Database/AssetFileUtility.h>
#include <Engine/Core/Assets/Utility/AssetTypeResolver.h>
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>
#include <Engine/Core/Foundation/Serialization/StorageFileUtility.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Prefab/Runtime/PrefabSystem.h>
#include <Engine/Core/World/Prefab/Serialization/PrefabSnapshotBuilder.h>
#include <Engine/Core/World/Systems/Hierarchy/HierarchyUtility.h>
#include <Engine/Core/World/Scene/Runtime/SceneInstanceManager.h>
#include <Engine/Core/World/Scene/Serialization/SceneHeader.h>
#include <Engine/Core/World/Scene/Serialization/SceneAssetStorage.h>
#include <Engine/Core/World/Components/Scene/NameComponent.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>

// c++
#include <exception>
#include <chrono>
#include <stdexcept>

namespace {

	using namespace Engine;
	using Path = std::filesystem::path;

	void CollectDirectory(const Path& root, std::vector<Path>& files,
		std::vector<Path>& directories, bool includeActors = false) {

		if (!std::filesystem::is_directory(root)) return;
		directories.push_back(root);
		for (auto it = std::filesystem::recursive_directory_iterator(root);
			it != std::filesystem::recursive_directory_iterator{}; ++it) {
			if (it->is_directory()) {
				if (AssetFileUtility::IsAssetCopyStagingDirectory(it->path()) ||
					(!includeActors && AssetFileUtility::IsExternalActorsDirectory(it->path()))) {
					it.disable_recursion_pending();
					continue;
				}
				directories.push_back(it->path());
			} else if (it->is_regular_file()) {
				files.push_back(it->path());
			}
		}
	}

	void CollectActorPaths(const AssetDatabase& database, const Path& file, std::vector<Path>& paths) {

		if (AssetTypeResolver::GuessByPath(file) != AssetType::Scene) return;
		const auto* meta = database.FindByPath(RuntimePaths::ToAssetPath(file));
		if (!meta) return;
		const Path actors = SceneAssetStorage::ResolveActorRoot(file, meta->guid);
		if (!actors.empty()) CollectDirectory(actors, paths, paths, true);
	}

	ProjectAssetFileResult PerformFileOperation(const ProjectFileRequest& request, const AssetDatabase& database,
		const std::shared_ptr<SceneAssetStorage>& storage) {

		using Files = ProjectAssetFileUtility;
		const auto& asset = request.asset;
		const auto source = request.source;
		const auto& folder = request.folder;
		const auto& destination = request.destination;
		switch (request.action) {
		case ProjectFileAction::Move:
			return folder.empty() ? Files::MoveAsset(asset, source, destination) : Files::MoveDirectory(source, folder, destination);
		case ProjectFileAction::Delete:
			return folder.empty() ? Files::DeleteAsset(asset, database, storage) : Files::DeleteDirectory(source, folder, database, storage);
		case ProjectFileAction::Duplicate:
			return folder.empty() ? Files::DuplicateAsset(asset, storage) : Files::DuplicateDirectory(source, folder, storage);
		case ProjectFileAction::Copy:
			return Files::CopyAsset(asset, source, destination, storage);
		case ProjectFileAction::Rename:
			return folder.empty() ? Files::RenameAsset(asset, destination) : Files::RenameDirectory(source, folder, destination);
		}
		return {};
	}
}

bool Engine::ProjectFileQueue::Submit(ProjectFileRequest request, const std::string& panel) {

	if (IsBusy() || GitWorkspaceGuard::IsWriting() || GitWorkspaceGuard::HasConflicts()) return false;
	pending_.emplace();
	pending_->panel = panel;
	pending_->request = std::move(request);
	return true;
}

void Engine::ProjectFileQueue::Execute(Prepared& prepared, const std::shared_ptr<SceneAssetStorage>& storage) {

	const auto& request = prepared.completion.request;
	const bool directory = !request.folder.empty();
	const auto source = directory ? ProjectAssetPath::ResolveVirtualDirectory(request.source, request.folder) :
		RuntimePaths::ResolveAssetPath(request.asset.assetPath);
	const bool copies = request.action == ProjectFileAction::Copy || request.action == ProjectFileAction::Duplicate;
	const auto sourceRoot = request.asset.assetPath.starts_with("Engine/") ?
		RuntimePaths::GetEngineAssetsRoot() : ProjectAssetPath::GetSourceRoot(directory ? request.source : ProjectAssetSource::Game);
	if (source.empty() || !ProjectAssetIndex::CanBrowseSource(request.source) ||
		(!ProjectAssetIndex::CanBrowseSource(ProjectAssetSource::Engine) && request.asset.assetPath.starts_with("Engine/")) ||
		source == sourceRoot || !StorageFileUtility::IsInside(source, sourceRoot) ||
		(request.action != ProjectFileAction::Copy && !RuntimePaths::CanWritePath(source)) || !storage) {
		throw std::runtime_error("The source is unavailable or read-only.");
	}
	if (request.action == ProjectFileAction::Move || request.action == ProjectFileAction::Copy) {
		const auto destination = ProjectAssetPath::ResolveVirtualDirectory(request.source, request.destination);
		const auto root = ProjectAssetPath::GetSourceRoot(request.source);
		if (destination.empty() || (destination != root && !StorageFileUtility::IsInside(destination, root)) ||
			!RuntimePaths::CanWritePath(destination)) {
			throw std::runtime_error("The destination is unavailable or read-only.");
		}
	}
	if (!directory) {
		const auto* meta = prepared.database->FindByPath(request.asset.assetPath);
		if (!meta || meta->guid != request.asset.assetID) throw std::runtime_error("The source asset changed.");
	}

	std::vector<Path> oldFiles, oldDirectories;
	if (!copies) {
		if (directory) CollectDirectory(source, oldFiles, oldDirectories);
		else {
			oldFiles.push_back(source);
			const auto sidecars = ProjectAssetDocumentPatch::BuildAssetSidecarPaths(request.asset, source);
			for (const auto& file : sidecars) {
				if (std::filesystem::is_regular_file(file)) oldFiles.push_back(file);
			}
		}
		if (request.action == ProjectFileAction::Delete) {
			for (const auto& file : oldFiles) CollectActorPaths(*prepared.database, file, prepared.watchedPaths);
		}
	}

	auto& result = prepared.completion.result;
	result = PerformFileOperation(request, *prepared.database, storage);
	if (!result.success) return;
	if (request.action != ProjectFileAction::Delete && !copies && result.fullPath == source) return;

	auto& browser = prepared.changes.browser;
	if (!oldDirectories.empty()) browser.removedDirectories.push_back(RuntimePaths::ToAssetPath(source));
	for (const auto& file : oldFiles) {
		if (!ProjectAssetDocumentPatch::ShouldSkipCopyFile(file)) browser.removedFiles.push_back(RuntimePaths::ToAssetPath(file));
	}
	prepared.watchedPaths.insert(prepared.watchedPaths.end(), oldFiles.begin(), oldFiles.end());
	prepared.watchedPaths.insert(prepared.watchedPaths.end(), oldDirectories.begin(), oldDirectories.end());
	if (!copies) prepared.watchedPaths.push_back(source.parent_path());
	if (request.action == ProjectFileAction::Delete) return;

	std::vector<Path> newFiles, newDirectories;
	const auto& target = result.fullPath;
	if (directory) CollectDirectory(target, newFiles, newDirectories);
	else {
		newFiles.push_back(target);
		const auto folder = target.parent_path();
		for (const auto& name : request.asset.sidecarFiles) {
			const auto sidecar = request.action == ProjectFileAction::Move ? folder / Algorithm::PathFromUTF8(name)
				: ProjectAssetPath::MakeSiblingPath(target, Algorithm::PathFromUTF8(name).extension());
			if (std::filesystem::is_regular_file(sidecar)) newFiles.push_back(sidecar);
		}
	}
	prepared.watchedPaths.push_back(target.parent_path());
	for (const auto& folder : newDirectories) {
		browser.addedDirectories.push_back(RuntimePaths::ToAssetPath(folder));
		prepared.watchedPaths.push_back(folder);
	}
	for (const auto& file : newFiles) {
		prepared.watchedPaths.push_back(file);
		if (ProjectAssetDocumentPatch::ShouldSkipCopyFile(file)) continue;
		prepared.addedFiles.push_back(file);
		prepared.watchedPaths.push_back(ProjectAssetPath::MakeMetaPath(file));
		if (!ProjectAssetIndex::ShouldHideInBrowser(file)) browser.visibleAssets.push_back(RuntimePaths::ToAssetPath(file));
	}
}

void Engine::ProjectFileQueue::Start(Prepared prepared, AssetDatabase& database,
	const std::shared_ptr<SceneAssetStorage>& storage, bool execute) {

	prepared.structureRevision = database.GetStructureRevision();
	prepared.contentRevision = database.GetContentRevision();
	prepared.source = std::make_unique<const AssetDatabase>(database);
	worker_ = std::async(std::launch::async, [prepared = std::move(prepared), storage, execute]() mutable {
		try {
			prepared.database = std::make_unique<AssetDatabase>(*prepared.source);
			if (execute) Execute(prepared, storage);
			if (!prepared.completion.result.success) {
				prepared.database.reset();
				return std::move(prepared);
			}
			if (!prepared.database->PrepareFileChanges(prepared.changes.browser.removedFiles, prepared.addedFiles)) {
				throw std::runtime_error("The file operation completed, but its assets could not be indexed.");
			}
			if (execute) {
				for (const auto& file : prepared.addedFiles) {
					if (prepared.completion.request.action == ProjectFileAction::Duplicate ||
						prepared.completion.request.action == ProjectFileAction::Copy) {
						CollectActorPaths(*prepared.database, file, prepared.watchedPaths);
					}
				}
				for (const auto& path : prepared.watchedPaths) {
					PublishedAssetChanges::CaptureFileVersion(prepared.versions, path);
				}
			}
		} catch (const std::exception& error) {
			prepared.completion.result.success = false;
			prepared.completion.result.message = error.what();
			prepared.database.reset();
		}
		return std::move(prepared);
	});
}

void Engine::ProjectFileQueue::Update(AssetDatabase& database, const std::shared_ptr<SceneAssetStorage>& storage, bool canStart) {

	if (worker_.valid()) {
		if (worker_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
		auto prepared = worker_.get();
		if (prepared.database) {
			if (!database.PublishFileChanges(*prepared.database, prepared.structureRevision, prepared.contentRevision)) {
				// 索引の準備だけを新しい世代でやり直す
				Start(std::move(prepared), database, storage, false);
				return;
			}
			prepared.changes.before = prepared.structureRevision;
			prepared.changes.after = database.GetStructureRevision();
			changes_.push_back(std::move(prepared.changes));
			if (changes_.size() > 32) changes_.pop_front();
			PublishedAssetChanges::RecordFileChanges(database, std::move(prepared.versions));
		}
		prepared.completion.number = completion_.number + 1;
		completion_ = std::move(prepared.completion);
		if (!completion_.result.success) {
			Logger::Output(LogType::Engine, spdlog::level::warn,
				"ProjectPanel: ファイル操作に失敗しました 内容={}", completion_.result.message);
		}
	}
	if (pending_ && canStart) {
		Prepared prepared;
		prepared.completion = std::move(*pending_);
		pending_.reset();
		Start(std::move(prepared), database, storage, true);
	}
}

void Engine::ProjectFileQueue::Wait(AssetDatabase& database, const std::shared_ptr<SceneAssetStorage>& storage) {

	Update(database, storage, true);
	while (worker_.valid()) {
		worker_.wait();
		Update(database, storage, true);
	}
}

bool Engine::ProjectFileQueue::ApplyChanges(ProjectAssetIndex& index, const AssetDatabase& database, uint64_t& revision) const {

	for (const auto& change : changes_) {
		if (change.before == revision) {
			index.ApplyFileChanges(database, change.browser);
			revision = change.after;
		}
	}
	return revision == database.GetStructureRevision();
}

bool Engine::ProjectAssetOperations::SavePrefab(AssetDatabase& database, ECSWorld& world, const Entity& entity,
	ProjectAssetSource source, const std::string& directoryVirtualPath, ProjectAssetFileResult& result) {

	result = {};
	const auto lifetime = world.GetLifetime();
	if (!world.IsAlive(entity) || world.IsPendingDestroy(entity)) {
		result.message = "Invalid prefab save target.";
		return false;
	}
	bool published = false;
	try {
		// 名前と公開先を決め、空のPrefabは作らない
		std::string prefabName = "NewPrefab";
		if (const auto* name = world.TryGetComponent<NameComponent>(entity); name && !name->name.empty()) {
			prefabName = name->name;
		}
		result = ProjectAssetFileUtility::PlanCreate(source, directoryVirtualPath, ProjectAssetFileKind::Prefab, prefabName);
		if (!result.success) {
			return false;
		}
		result.success = false;
		AssetDocumentChange change;
		if (!AssetDocumentPublication::Prepare(database, result.assetPath, AssetType::Prefab, change, result.message)) {
			return false;
		}
		if (change.fileRevision != "missing" || change.metaRevision != "missing" || database.FindByPath(result.assetPath)) {
			result.message = "The prefab destination changed.";
			return false;
		}
		// 同じGUIDで本体とmetaを準備する
		const auto entities = HierarchyUtility::CollectLogicalSubtree(world, entity);
		const UUID prefabInstanceID = UUID::New();
		if (!PrefabSnapshotBuilder::BuildDocument(
				database, world, entity, entities, result.assetPath, prefabInstanceID, change.metadata.guid, change.document)) {
			result.message = "Could not create the prefab document.";
			return false;
		}
		if (!world.IsAlive(entity) || world.IsPendingDestroy(entity)) {
			result.message = "The target changed while saving the prefab.";
			return false;
		}
		// 保存失敗では文書とmetaと索引を元へ戻す
		change.canonicalize = true;
		if (!AssetDocumentPublication::Commit(database, std::span<const AssetDocumentChange>(&change, 1),
				AssetDocumentRecovery::MakeScope(AssetDocumentSaveKind::Prefab), result.message)) {
			return false;
		}
		published = true;
		PrefabSystem prefabSystem;
		prefabSystem.SetPrefabLinkToSubtree(world, entity, change.metadata.guid, prefabInstanceID);
		result.success = true;
		return true;
	} catch (const std::exception& error) {
		// 終了したWorldへUI処理を戻さない
		if (!lifetime->IsAlive()) {
			throw;
		}
		result.message = published ? "Prefab saved, but could not link it to the scene: " + std::string(error.what()) : error.what();
		Logger::Output(
			LogType::Engine, spdlog::level::warn, "ProjectPanel: Prefabの保存に失敗しました 内容={}", result.message);
		return false;
	}
}

void Engine::ProjectAssetOperations::UpdateLoadedSceneName(
	const EditorPanelContext& context, AssetID assetID, const std::filesystem::path& path) {

	if (!context.editorContext || !context.editorContext->sceneInstances) {
		return;
	}

	const std::string sceneName = MakeSceneAssetName(path);
	SceneInstanceManager& scenes = *context.editorContext->sceneInstances;
	for (const SceneInstance& scene : scenes.GetAll()) {
		if (scene.sceneAsset != assetID) {
			continue;
		}
		if (SceneInstance* loadedScene = scenes.Find(scene.instanceID)) {
			loadedScene->header.name = sceneName;
		}
	}
}
