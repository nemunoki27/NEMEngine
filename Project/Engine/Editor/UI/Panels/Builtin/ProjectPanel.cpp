#include "ProjectPanel.h"
#include <Engine/Editor/Assets/Project/ProjectAssetOperations.h>
#include <Engine/Editor/Assets/Project/ProjectAssetPath.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Platform/Input/InputSystem.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Editor/Core/EditorContext.h>
#include <Engine/Editor/Core/EditorState.h>
#include <Engine/Core/Rendering/Textures/TextureUploadService.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <Engine/Editor/Utility/EditorTextureHelper.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>

// c++
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include <imgui_internal.h>

//============================================================================
//	ProjectPanel classMethods
//============================================================================
Engine::ProjectPanel::ProjectPanel(TextureUploadService& textureUploadService, const std::string& instanceID,
	bool primaryInstance, const std::string& displayName)
	: displayName_(displayName) {

	ConfigureInstance("Project", instanceID, primaryInstance);
	canBrowseEngine_ = ProjectAssetIndex::CanBrowseSource(ProjectAssetSource::Engine);
	thumbnailCache_.Init(textureUploadService);
	RegisterAssetActions();
	if (primaryInstance) {
		LoadPersistentState();
	}
	ValidateAssetSource();
	dirty_ = true;
}

Engine::ProjectPanel::~ProjectPanel() = default;

bool Engine::ProjectPanel::RebuildIndex(const AssetDatabase& database) {

	ValidateAssetSource();
	gridDirectory_ = nullptr;
	// 共有AssetDatabaseを変更せず、このパネルの表示インデックスだけを更新する
	if (!assetIndex_.Rebuild(database, assetSource_)) {
		PreserveIndexAfterFailure(database);
		return false;
	}
	failedStructureRevision_.reset();
	if (!assetIndex_.FindDirectory(selectedDirectory_)) {
		selectedDirectory_ = assetIndex_.GetRoot().virtualPath;
	}
	// 取り込んだ構造リビジョンを控えておき、外部のファイル追加削除との差分で再構築を判断する
	lastSeenStructureRevision_ = database.GetStructureRevision();
	dirty_ = false;
	return true;
}

bool Engine::ProjectPanel::RefreshDatabaseAndIndex(AssetDatabase& database) {

	if (!database.RebuildMeta()) {
		PreserveIndexAfterFailure(database);
		return false;
	}
	return RebuildIndex(database);
}

void Engine::ProjectPanel::HandleExternalFileDrop([[maybe_unused]] const EditorPanelContext& context, AssetDatabase& database) {

	Input* input = Input::GetInstance();
	if (!input) {
		return;
	}
	std::vector<std::string> droppedPaths;
	Vector2 dropPoint{};
	if (!input->PeekDroppedFiles(droppedPaths, dropPoint)) {
		return;
	}

	// ドロップ位置がProjectウィンドウ内のときだけ取り込む、それ以外は破棄する
	const ImVec2 windowPos = ImGui::GetWindowPos();
	const ImVec2 windowSize = ImGui::GetWindowSize();
	const bool insidePanel = dropPoint.x >= windowPos.x && dropPoint.x <= windowPos.x + windowSize.x &&
							 dropPoint.y >= windowPos.y && dropPoint.y <= windowPos.y + windowSize.y;
	if (!insidePanel) {
		return;
	}
	// ドロップ先のProjectパネルだけがファイルを消費する
	if (!input->TakeDroppedFiles(droppedPaths, dropPoint)) {
		return;
	}

	// カレントフォルダへコピー取り込みする、.metaはRebuildMetaで自動発番される
	// フォルダがドロップされたときは中身ごと再帰コピーする
	bool imported = false;
	for (const std::string& path : droppedPaths) {

		try {
			std::error_code ec;
			const std::filesystem::path externalPath = Algorithm::PathFromUTF8(path);
			const ProjectAssetFileResult result =
				std::filesystem::is_directory(externalPath, ec)
					? ProjectAssetFileUtility::ImportExternalDirectory(assetSource_, selectedDirectory_, externalPath)
					: ProjectAssetFileUtility::ImportExternalFile(assetSource_, selectedDirectory_, externalPath);
			if (result.success) {
				imported = true;
			}
		} catch (const std::exception& exception) {

			Logger::Output(LogType::Engine, spdlog::level::warn,
				"[ProjectPanel] DropされたPathのImportに失敗しました path={} 内容={}", path, exception.what());
		}
	}
	if (imported) {
		try {
			RefreshDatabaseAndIndex(database);
		} catch (const std::exception& exception) {

			Logger::Output(LogType::Engine, spdlog::level::warn, "[ProjectPanel] Import後のAsset更新に失敗しました 内容={}",
				exception.what());
		}
	}
}

void Engine::ProjectPanel::Draw(const EditorPanelContext& context) {

	// Panelを閉じてもGit設定の完了を取り込む
	if (const auto message = gitIgnore_.Poll(); !message.empty()) {
		Logger::Output(LogType::Engine, gitIgnore_.HasError() ? spdlog::level::err : spdlog::level::info,
			"[Project Git] {}", message);
	}
	// プロジェクトパネルの表示状態を確認
	bool* open = ResolveOpenState(&context.layoutState->showProject);
	if (!*open) {
		return;
	}

	const std::string windowName = MakeWindowName(displayName_);
	ApplyInitialDock();
	if (revealAsset_) ImGui::SetNextWindowFocus();
	const bool visible = Engine::EditorWindowPresentation::Begin(windowName.c_str(), open);
	if (context.host && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
		context.host->NotifyEditorCommandPanelFocused(EditorCommandPanelKind::Project);
	}
	if (!visible) {
		DrawTitleBarContextMenu(context);
		ImGui::End();
		return;
	}
	DrawTitleBarContextMenu(context);

	// アセットデータベースが利用できない場合はエラーメッセージを表示して終了
	if (!context.editorContext || !context.editorContext->assetDatabase) {
		ImGui::TextDisabled("AssetDatabase is not available.");
		ImGui::End();
		return;
	}

	// 自前のdirtyか、外部のファイル追加削除で進んだ構造リビジョンの差分でインデックスを再構築する
	AssetDatabase& database = *context.editorContext->assetDatabase;
	fileQueue_ = context.editorContext->projectFiles;
	const auto revealSource = ProjectAssetIndex::ResolveAssetSource(database, revealAsset_);
	if (revealSource && *revealSource != assetSource_) {
		assetSource_ = *revealSource;
		dirty_ = true;
	}
	thumbnailCache_.SetAssetDatabase(&database);
	const auto structureRevision = database.GetStructureRevision();
	if (structureRevision != lastSeenStructureRevision_) gridDirectory_ = nullptr;
	if (fileQueue_ && !dirty_ && !failedStructureRevision_ && structureRevision != lastSeenStructureRevision_) {
		fileQueue_->ApplyChanges(assetIndex_, database, lastSeenStructureRevision_);
	}
	if (!dirty_ && !failedStructureRevision_ && structureRevision != lastSeenStructureRevision_ &&
		assetIndex_.ApplyAdditions(database, lastSeenStructureRevision_)) {
		lastSeenStructureRevision_ = structureRevision;
	}
	if (dirty_ || (structureRevision != lastSeenStructureRevision_ && failedStructureRevision_ != structureRevision)) {
		RebuildIndex(database);
	}
	if (revealSource) {
		if (const auto* meta = database.Find(revealAsset_); meta && assetIndex_.FindAssetByPath(meta->assetPath)) {
			selectedDirectory_ = meta->assetPath.substr(0, meta->assetPath.find_last_of('/'));
			fileSearchFilter_.Clear();
			selectedAsset_ = scrollToAsset_ = revealAsset_;
		}
	}
	revealAsset_ = {};
	ApplyFileOperationCompletion(context, database);
	if (!dirty_ && !assetIndex_.FindDirectory(selectedDirectory_)) {
		selectedDirectory_ = assetIndex_.GetRoot().virtualPath;
		selectedAsset_ = {};
	}
	// 失敗した一覧は保持し、ユーザーの操作で再試行する
	if (failedStructureRevision_) {
		ImGui::TextUnformatted("Could not refresh the Project panel.");
		ImGui::SameLine();
		if (ImGui::Button("Retry")) {
			RefreshDatabaseAndIndex(database);
		}
	}

	// 外部エクスプローラーからドロップされたファイルをカレントフォルダへ取り込む
	if (!IsFileOperationBusy()) HandleExternalFileDrop(context, database);

	ImGui::SetWindowFontScale(0.8f);
	if (canBrowseEngine_) {
		DrawSourceSelector(context, database);
		ImGui::SameLine();
	}
	DrawSearchBar(context);
	ImGui::SetWindowFontScale(1.0f);
	ImGui::Separator();
	if (IsFileOperationBusy()) ImGui::TextDisabled("Updating project files...");
	if (!fileOperationError_.empty()) {
		ImGui::TextWrapped("%s", fileOperationError_.c_str());
		ImGui::SameLine();
		if (ImGui::SmallButton("Dismiss")) fileOperationError_.clear();
	}

	// 残り領域の高さを取り、内容表示の子領域へ渡す
	const float regionHeight = ImGui::GetContentRegionAvail().y;
	ImRect toolbarArea = ImGui::GetCurrentWindow()->InnerRect;
	toolbarArea.Max.y = ImGui::GetCursorScreenPos().y;

	// 選択ディレクトリの内容をアイコンで描画する、検索中は一致ファイルの一覧へ切り替える
	pendingPrefabDrop_.reset();
	hoveringProjectMoveDestination_ = false;
	if (ImGui::BeginChild("##ProjectContent", ImVec2(0.0f, regionHeight), true)) {

		// パンくずは右側コンテンツの一番上に置く
		ImGui::SetWindowFontScale(0.8f);
		DrawBreadcrumb(context, database);
		ImGui::SetWindowFontScale(1.0f);
		ImGui::Separator();

		if (fileSearchFilter_.IsActive()) {
			DrawGrid(context, database, assetIndex_.GetRoot());
		} else if (const ProjectDirectoryNode* node = assetIndex_.FindDirectory(selectedDirectory_)) {
			DrawGrid(context, database, *node);
			DrawDirectoryContextMenu(context, database, *node);
		}
		DrawPanelDropTarget(database, ImGui::GetCurrentWindow()->InnerRect);
	}
	ImGui::EndChild();

	DrawPanelDropTarget(database, toolbarArea);
	if (pendingPrefabDrop_) {
		SaveDroppedEntityAsPrefab(context, database, *pendingPrefabDrop_);
		ImGui::ClearDragDrop();
	}
	DrawCreateAssetPopup(database);
	DrawRenameAssetPopup(context, database);
	DrawDeleteAssetPopup(context, database);
	ApplyPendingFileOperationRefresh(database);

	ImGui::End();
}

void Engine::ProjectPanel::DrawSearchBar(const EditorPanelContext& context) {

	// 入力枠の左端に虫眼鏡アイコンを重ねて、その右に入力文字が並ぶようにする
	const ImTextureID searchIcon = EditorTextureHelper::GetSearchIcon(context.graphicsCore->GetTextureUploadService());
	fileSearchFilter_.DrawInput("##ProjectFileSearch", searchIcon, "Search files...");
}

void Engine::ProjectPanel::DrawSourceSelector([[maybe_unused]] const EditorPanelContext& context, AssetDatabase& database) {

	auto drawSourceButton = [&](ProjectAssetSource source, const char* label) {
		const bool selected = assetSource_ == source;
		if (selected) {
			ImGui::BeginDisabled();
		}
		if (ImGui::Button(label)) {

			assetSource_ = source;
			if (RebuildIndex(database)) {
				selectedDirectory_ = assetIndex_.GetRoot().virtualPath;
				selectedAsset_ = {};
			}
		}
		if (selected) {
			ImGui::EndDisabled();
		}
	};

	drawSourceButton(ProjectAssetSource::Engine, "Engine");
	ImGui::SameLine();
	drawSourceButton(ProjectAssetSource::Game, "Game");
}

void Engine::ProjectPanel::SaveDroppedEntityAsPrefab(const EditorPanelContext& context, AssetDatabase& database,
	const PendingPrefabDrop& drop) {

	if (!context.GetWorld()) return;

	ECSWorld& world = *context.GetWorld();
	const Entity entity = world.FindByUUID(drop.entityUUID);
	if (!world.IsAlive(entity)) return;

	ProjectAssetFileResult result;
	ProjectAssetOperations::SavePrefab(database, world, entity, assetSource_, drop.directoryVirtualPath, result);
	RefreshAfterFileOperation(database, result);
}

void Engine::ProjectPanel::DrawPrefabCreateDropTarget(const std::string& directoryVirtualPath) {

	if (!ImGui::BeginDragDropTarget()) return;
	AcceptPrefabDrop(directoryVirtualPath);
	ImGui::EndDragDropTarget();
}

void Engine::ProjectPanel::DrawPanelDropTarget(AssetDatabase& database, const ImRect& area) {

	const auto* payload = ImGui::GetDragDropPayload();
	if (!payload || (!payload->IsDataType(kHierarchyDragDropPayloadType) &&
		!payload->IsDataType(kProjectAssetDragDropPayloadType)) || !assetIndex_.FindDirectory(selectedDirectory_)) return;
	// 小さいフォルダ項目のドロップ判定を優先する
	if (!ImGui::BeginDragDropTargetCustom(area, ImGui::GetID("##ProjectPanelDrop"))) return;
	AcceptPrefabDrop(selectedDirectory_);
	if (!hoveringProjectMoveDestination_) AcceptProjectItemMoveDrop(database, selectedDirectory_);
	ImGui::EndDragDropTarget();
}

void Engine::ProjectPanel::AcceptPrefabDrop(const std::string& directoryVirtualPath) {

	if (IsFileOperationBusy()) return;

	const auto* active = ImGui::GetDragDropPayload();
	if (!active || !active->IsDataType(kHierarchyDragDropPayloadType)) return;
	const auto path = ProjectAssetPath::ResolveVirtualDirectory(assetSource_, directoryVirtualPath);
	if (path.empty() || !RuntimePaths::CanWritePath(path)) return;

	const auto* payload = ImGui::AcceptDragDropPayload(kHierarchyDragDropPayloadType, ImGuiDragDropFlags_AcceptBeforeDelivery);
	if (payload && payload->Data && payload->DataSize == sizeof(UUID) &&
		(payload->IsDelivery() || ImGui::IsMouseReleased(ImGuiMouseButton_Left))) {
		// EndDragDropTargetでペイロードが消える前にUUIDを控える
		pendingPrefabDrop_ = PendingPrefabDrop{ directoryVirtualPath, *static_cast<const UUID*>(payload->Data) };
	}
}

void Engine::ProjectPanel::DrawProjectItemMoveDropTarget(
	AssetDatabase& database, const std::string& targetDirectoryVirtualPath) {

	if (!GetProjectAssetDragPayload() || !ImGui::BeginDragDropTarget()) return;
	hoveringProjectMoveDestination_ = true;
	AcceptProjectItemMoveDrop(database, targetDirectoryVirtualPath);
	ImGui::EndDragDropTarget();
}

void Engine::ProjectPanel::AcceptProjectItemMoveDrop([[maybe_unused]] AssetDatabase& database,
	const std::string& targetDirectoryVirtualPath) {

	const auto* dragged = GetProjectAssetDragPayload();
	if (IsFileOperationBusy() || !dragged || !assetIndex_.FindDirectory(targetDirectoryVirtualPath)) return;

	const std::string sourcePath = dragged->assetPath;
	const size_t parentEnd = sourcePath.find_last_of("/\\");
	if (sourcePath.empty() || sourcePath == targetDirectoryVirtualPath ||
		(parentEnd != std::string::npos && sourcePath.compare(0, parentEnd, targetDirectoryVirtualPath) == 0)) return;

	const auto target = ProjectAssetPath::ResolveVirtualDirectory(assetSource_, targetDirectoryVirtualPath);
	if (target.empty() || !RuntimePaths::CanWritePath(target)) return;

	const auto* asset = dragged->isDirectory ? nullptr : assetIndex_.FindAssetByPath(sourcePath);
	const auto source = dragged->isDirectory ? ProjectAssetPath::ResolveVirtualDirectory(assetSource_, sourcePath) :
		(asset ? RuntimePaths::ResolveAssetPath(asset->assetPath) : std::filesystem::path{});
	if (source.empty() || !RuntimePaths::CanWritePath(source)) return;
	if (dragged->isDirectory && (!assetIndex_.FindDirectory(sourcePath) ||
		sourcePath == GetSourceRootPath() || ProjectAssetPath::IsSameOrChildPath(target, source))) return;

	const auto* payload = ImGui::AcceptDragDropPayload(kProjectAssetDragDropPayloadType);
	if (!payload || !payload->IsDelivery()) return;
	SubmitFileOperation({ProjectFileAction::Move, assetSource_, dragged->isDirectory ? sourcePath : std::string{},
		asset ? *asset : ProjectAssetEntry{}, targetDirectoryVirtualPath});
}

bool Engine::ProjectPanel::IsFileOperationBusy() const {

	return fileQueue_ && fileQueue_->IsBusy();
}

bool Engine::ProjectPanel::SubmitFileOperation(ProjectFileRequest request) {

	if (!fileQueue_ || !fileQueue_->Submit(std::move(request), GetInstanceID())) return false;
	fileOperationError_.clear();
	return true;
}

void Engine::ProjectPanel::ApplyFileOperationCompletion(const EditorPanelContext& context, AssetDatabase& database) {

	if (!fileQueue_) return;
	const auto& completed = fileQueue_->GetCompletion();
	if (completed.number == lastFileCompletion_) return;
	lastFileCompletion_ = completed.number;
	const bool origin = completed.panel == GetInstanceID();
	if (!completed.result.success) {
		if (origin) fileOperationError_ = completed.result.message;
		return;
	}

	const auto& request = completed.request;
	const auto& result = completed.result;
	if (result.isDirectory && !request.folder.empty()) {
		if (request.action != ProjectFileAction::Duplicate &&
			(selectedDirectory_ == request.folder || selectedDirectory_.starts_with(request.folder + "/"))) {
			selectedDirectory_ = request.action == ProjectFileAction::Delete ? result.assetPath :
				result.assetPath + selectedDirectory_.substr(request.folder.size());
		}
	} else if (request.action == ProjectFileAction::Delete && selectedAsset_ == request.asset.assetID) {
		selectedAsset_ = {};
	} else if (const auto* meta = database.FindByPath(result.assetPath);
		origin && meta && result.assetPath.substr(0, result.assetPath.find_last_of('/')) == selectedDirectory_) {
		selectedAsset_ = meta->guid;
	}
	if (origin && request.action == ProjectFileAction::Rename && request.asset.type == AssetType::Scene) {
		ProjectAssetOperations::UpdateLoadedSceneName(context, request.asset.assetID, result.fullPath);
	}
}

void Engine::ProjectPanel::RefreshAfterFileOperation(
	[[maybe_unused]] AssetDatabase& database, const ProjectAssetFileResult& result) {

	if (!result.success) {

		Logger::Output(
			LogType::Engine, spdlog::level::warn, "ProjectPanel: ファイル操作に失敗しました 内容={}", result.message);
		return;
	}

	// ProjectAssetIndexの参照を使っている描画中にRebuildすると、走査中のasset/nodeが破棄される
	pendingFileOperationResult_ = result;
	hasPendingFileOperationRefresh_ = true;
	dirty_ = true;
}

void Engine::ProjectPanel::ApplyPendingFileOperationRefresh(AssetDatabase& database) {

	if (!hasPendingFileOperationRefresh_) {
		return;
	}

	const ProjectAssetFileResult result = pendingFileOperationResult_;
	pendingFileOperationResult_ = {};
	hasPendingFileOperationRefresh_ = false;

	if (!RefreshDatabaseAndIndex(database)) {
		return;
	}

	if (result.isDirectory) {

		selectedDirectory_ = result.assetPath.empty() ? selectedDirectory_ : result.assetPath;
		selectedAsset_ = {};
		return;
	}

	if (const AssetMeta* meta = database.FindByPath(result.assetPath)) {
		selectedAsset_ = meta->guid;
	} else {
		selectedAsset_ = {};
	}
}

const char* Engine::ProjectPanel::GetSourceRootPath() const {

	switch (assetSource_) {
	case ProjectAssetSource::Engine:
		return "Engine/Assets";
	case ProjectAssetSource::Game:
		return "GameAssets";
	}
	return "Engine/Assets";
}
