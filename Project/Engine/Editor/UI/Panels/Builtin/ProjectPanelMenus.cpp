#include "ProjectPanel.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Editor/Core/EditorContext.h>
#include <Engine/Editor/Core/EditorState.h>
#include <Engine/Editor/Assets/Project/ProjectAssetOperations.h>
#include <Engine/Editor/Scripting/ManagedIDELauncher.h>
#include <Engine/Editor/Utility/EditorShell.h>
#include <Engine/Editor/Assets/Importer/Font/MSDFFontGenerator.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Rendering/Textures/TextureUploadService.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <array>

void Engine::ProjectPanel::DrawDirectoryContextMenu(
	const EditorPanelContext& context, AssetDatabase& database, const ProjectDirectoryNode& node) {

	if (!ImGui::BeginPopupContextWindow(
			"ProjectDirectoryContextMenu", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
		return;
	}

	if (ImGui::BeginMenu("Create", RuntimePaths::CanWritePath(RuntimePaths::ResolveAssetPath(node.virtualPath)))) {

		DrawCreateMenuItems(node.virtualPath);
		ImGui::EndMenu();
	}
	DrawPasteAssetMenuItem(context, database, node.virtualPath);
	ImGui::EndPopup();
}

void Engine::ProjectPanel::DrawFolderContextMenu(
	const EditorPanelContext& context, AssetDatabase& database, const ProjectDirectoryNode& node) {

	if (!ImGui::BeginPopupContextItem("ProjectFolderContextMenu", ImGuiPopupFlags_MouseButtonRight)) {
		return;
	}

	if (ImGui::MenuItem("Show in Explorer")) {

		EditorShell::OpenDirectory(RuntimePaths::ResolveAssetPath(node.virtualPath));
	}
	const bool writable = RuntimePaths::CanWritePath(RuntimePaths::ResolveAssetPath(node.virtualPath));
	if (writable) { DrawGitContextMenu(RuntimePaths::ResolveAssetPath(node.virtualPath), true); }
	if (ImGui::MenuItem("Rename", nullptr, false, writable)) {

		BeginRenameDirectory(node);
	}
	DrawPasteAssetMenuItem(context, database, node.virtualPath);
	if (ImGui::BeginMenu("Create", writable)) {

		DrawCreateMenuItems(node.virtualPath);
		ImGui::EndMenu();
	}
	if (ImGui::MenuItem("Duplicate", nullptr, false, writable)) {

		ProjectAssetFileResult result =
			ProjectAssetFileUtility::DuplicateDirectory(assetSource_, node.virtualPath, context.editorContext->sceneStorage);
		RefreshAfterFileOperation(database, result);
	}
	if (ImGui::MenuItem("Delete", nullptr, false, writable)) {

		ProjectAssetFileResult result = ProjectAssetFileUtility::DeleteDirectory(
			assetSource_, node.virtualPath, database, context.editorContext->sceneStorage);
		if (!result.success) {
			Logger::Output(LogType::Engine, spdlog::level::err, "[Project] {}", result.message);
		}
		RefreshAfterFileOperation(database, result);
	}
	ImGui::EndPopup();
}

void Engine::ProjectPanel::DrawAssetContextMenu(
	const EditorPanelContext& context, AssetDatabase& database, const ProjectAssetEntry& asset) {

	if (!ImGui::BeginPopupContextItem("ProjectAssetContextMenu", ImGuiPopupFlags_MouseButtonRight)) {
		return;
	}

	selectedAsset_ = asset.assetID;
	const bool writable = RuntimePaths::CanWritePath(RuntimePaths::ResolveAssetPath(asset.assetPath));
	if (writable) { DrawGitContextMenu(RuntimePaths::ResolveAssetPath(asset.assetPath), false); }

	if (ImGui::MenuItem("Rename", nullptr, false, writable)) {

		BeginRenameAsset(asset);
	}
	ImGui::Separator();
	if (ImGui::MenuItem("Show in Explorer")) {

		const std::filesystem::path assetPath = RuntimePaths::ResolveAssetPath(asset.assetPath);
		EditorShell::OpenDirectory(assetPath.parent_path());
	}
	if (ImGui::MenuItem("Open")) {

		context.editorState->SelectAsset(asset.assetID);
		HandleAssetDoubleClick(context, asset);
	}
	if (ImGui::MenuItem("Copy")) {

		// 貼り付けるまではファイルを作成しない
		copiedAssetID_ = asset.assetID;
	}
	DrawPasteAssetMenuItem(context, database, Algorithm::PathToUTF8(Algorithm::PathFromUTF8(asset.assetPath).parent_path()));
	if (!writable && ImGui::MenuItem("Copy to GameAssets")) {

		const auto result = ProjectAssetFileUtility::CopyAsset(asset, ProjectAssetSource::Game, "GameAssets", context.editorContext->sceneStorage);
		RefreshAfterFileOperation(database, result);
	}
	if (ImGui::MenuItem("Duplicate", nullptr, false, writable)) {

		ProjectAssetFileResult result = ProjectAssetFileUtility::DuplicateAsset(asset, context.editorContext->sceneStorage);
		RefreshAfterFileOperation(database, result);
	}
	if (ImGui::MenuItem("Delete", nullptr, false, writable)) {

		// 削除前に参照元を集めて確認ポップアップを開く
		pendingDeleteAsset_ = asset;
		deleteErrorMessage_.clear();
		pendingDeleteReferencers_.clear();
		for (const AssetID& referencer : database.FindReferencers(asset.assetID)) {

			const AssetMeta* meta = database.Find(referencer);
			pendingDeleteReferencers_.emplace_back(meta ? meta->assetPath : ToString(referencer));
		}
		requestOpenDeletePopup_ = true;
	}
	// アセット種別固有の右クリック項目はRegistryへ委ねる
	if (const AssetActionDescriptor* action = assetActionRegistry_.Find(asset.type)) {
		if (action->onContextMenu) {
			action->onContextMenu(context, asset);
		}
	}
	// 文字集合の変更後にFontを再生成する
	if (writable && MSDFFontGenerator::IsFontSourceExtension(asset.assetPath)) {

		ImGui::Separator();
		if (ImGui::MenuItem("Regenerate Font Data")) {

			// Fontの生成物を作り直す
			const std::filesystem::path sourcePath = RuntimePaths::ResolveAssetPath(asset.assetPath);
			const MSDFFontGenerator::Result result = MSDFFontGenerator::EnsureGenerated(database, sourcePath, true);
			if (!result.success) {

				Logger::Output(
					LogType::Engine, spdlog::level::warn, "ProjectPanel: フォントの再生成に失敗しました {}", result.message);
			} else {

				// Atlasの転送後にFontの世代を揃える
				const std::filesystem::path atlasPath = database.ResolveFullPath(result.atlasAssetID);
				TextureUploadService& textureUploadService = context.graphicsCore->GetTextureUploadService();
				textureUploadService.RequestReloadByFile(atlasPath);
				context.renderPipeline->ReloadAsset(database, result.fontAssetID);

				Logger::Output(LogType::Engine, spdlog::level::info, "ProjectPanel: フォントデータを再生成しました path={}",
					result.fontAssetPath);
			}
		}
	}
	ImGui::EndPopup();
}

void Engine::ProjectPanel::DrawPasteAssetMenuItem(
	const EditorPanelContext& context, AssetDatabase& database, const std::string& directoryVirtualPath) {

	const AssetMeta* meta = copiedAssetID_ ? database.Find(copiedAssetID_) : nullptr;
	if (!ImGui::MenuItem("Paste", nullptr, false, meta != nullptr && RuntimePaths::CanWritePath(RuntimePaths::ResolveAssetPath(directoryVirtualPath)))) {
		return;
	}

	// 名前変更や移動後の情報をIDから取得する
	const ProjectAssetEntry* asset = assetIndex_.FindAssetByPath(meta->assetPath);
	ProjectAssetIndex sourceIndex;
	if (!asset) {
		const ProjectAssetSource source = meta->assetPath.starts_with("Engine/") ?
			ProjectAssetSource::Engine : ProjectAssetSource::Game;
		if (sourceIndex.Rebuild(database, source)) {
			asset = sourceIndex.FindAssetByPath(meta->assetPath);
		}
	}
	if (!asset) {
		Logger::Output(LogType::Engine, spdlog::level::err, "[Project] コピー元のアセットが見つかりません");
		return;
	}

	// 複製と同じ処理で付随ファイルとSceneも扱う
	const ProjectAssetFileResult result = ProjectAssetFileUtility::CopyAsset(
		*asset, assetSource_, directoryVirtualPath, context.editorContext->sceneStorage);
	if (!result.success) {
		Logger::Output(LogType::Engine, spdlog::level::err, "[Project] {}", result.message);
	}
	RefreshAfterFileOperation(database, result);
}

void Engine::ProjectPanel::DrawCreateAssetPopup(AssetDatabase& database) {

	if (requestOpenCreatePopup_) {

		ImGui::OpenPopup("Create Asset###アセットの作成");
		requestOpenCreatePopup_ = false;
	}

	if (!MyGUI::BeginPopupModal("Create Asset###アセットの作成", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}

	const char* kindLabel = ProjectAssetFileUtility::GetCreateMenuLabel(pendingCreateKind_);
	ImGui::Text("Create %s", kindLabel);
	ImGui::TextDisabled("%s", pendingCreateDirectory_.c_str());
	ImGui::Separator();

	TextInputPopupResult inputResult = MyGUI::InputTextPopupContent(
		"Name", createNameBuffer_, createErrorMessage_.empty() ? nullptr : createErrorMessage_.c_str());

	if (inputResult.submitted) {

		ProjectAssetFileResult result =
			ProjectAssetFileUtility::Create(assetSource_, pendingCreateDirectory_, pendingCreateKind_, createNameBuffer_);

		if (result.success) {

			createErrorMessage_.clear();
			RefreshAfterFileOperation(database, result);
			// 作成したScriptをIDEで開く
			if (pendingCreateKind_ == ProjectAssetFileKind::Script && !result.fullPath.empty()) {
				ManagedIDELauncher::OpenFile(result.fullPath, 1, 1);
			}
			ImGui::CloseCurrentPopup();
		} else {

			createErrorMessage_ = result.message.empty() ? "Failed to create asset." : result.message;
		}
	}
	if (inputResult.canceled) {

		createErrorMessage_.clear();
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void Engine::ProjectPanel::DrawRenameAssetPopup(const EditorPanelContext& context, AssetDatabase& database) {

	if (requestOpenRenamePopup_) {

		ImGui::OpenPopup("Rename Asset###アセットの名前変更");
		requestOpenRenamePopup_ = false;
	}

	if (!MyGUI::BeginPopupModal("Rename Asset###アセットの名前変更", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}

	ImGui::Text(pendingRenameIsDirectory_ ? "Rename Folder" : "Rename Asset");
	ImGui::TextDisabled(
		"%s", pendingRenameIsDirectory_ ? pendingRenameDirectoryPath_.c_str() : pendingRenameAsset_.assetPath.c_str());
	if (!renameProtectedSuffix_.empty()) {
		ImGui::TextDisabled("Fixed Extension: %s", renameProtectedSuffix_.c_str());
	}
	ImGui::Separator();

	TextInputPopupResult inputResult = MyGUI::InputTextPopupContent(
		"Name", renameNameBuffer_, renameErrorMessage_.empty() ? nullptr : renameErrorMessage_.c_str());

	if (inputResult.submitted) {

		ProjectAssetFileResult result =
			pendingRenameIsDirectory_
				? ProjectAssetFileUtility::RenameDirectory(assetSource_, pendingRenameDirectoryPath_, renameNameBuffer_)
				: ProjectAssetFileUtility::RenameAsset(pendingRenameAsset_, renameNameBuffer_);

		if (result.success) {

			renameErrorMessage_.clear();
			RefreshAfterFileOperation(database, result);
			if (!pendingRenameIsDirectory_ && pendingRenameAsset_.type == AssetType::Scene) {
				ProjectAssetOperations::UpdateLoadedSceneName(context, pendingRenameAsset_.assetID, result.fullPath);
			}
			ImGui::CloseCurrentPopup();
		} else {

			renameErrorMessage_ = result.message.empty() ? "Could not rename the file." : result.message;
		}
	}
	if (inputResult.canceled) {

		renameErrorMessage_.clear();
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void Engine::ProjectPanel::DrawDeleteAssetPopup(const EditorPanelContext& context, AssetDatabase& database) {

	if (requestOpenDeletePopup_) {

		ImGui::OpenPopup("Delete Assets###アセットの削除");
		requestOpenDeletePopup_ = false;
	}

	if (!MyGUI::BeginPopupModal("Delete Assets###アセットの削除", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}

	ImGui::Text("Delete Asset");
	ImGui::TextDisabled("%s", pendingDeleteAsset_.assetPath.c_str());
	for (const auto& referencer : pendingDeleteReferencers_) {
		ImGui::TextWrapped("Referenced by: %s", referencer.c_str());
	}
	if (!deleteErrorMessage_.empty()) {
		ImGui::TextWrapped("%s", deleteErrorMessage_.c_str());
	}
	ImGui::Separator();

	if (ImGui::Button("Delete")) {

		ProjectAssetFileResult result =
			ProjectAssetFileUtility::DeleteAsset(pendingDeleteAsset_, database, context.editorContext->sceneStorage);
		deleteErrorMessage_ = result.message;
		RefreshAfterFileOperation(database, result);
		if (result.success) {
			pendingDeleteReferencers_.clear();
			ImGui::CloseCurrentPopup();
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Cancel")) {

		pendingDeleteReferencers_.clear();
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void Engine::ProjectPanel::BeginCreateAsset(ProjectAssetFileKind kind, const std::string& directoryVirtualPath) {

	pendingCreateKind_ = kind;
	pendingCreateDirectory_ = directoryVirtualPath;
	createNameBuffer_ = ProjectAssetFileUtility::GetDefaultName(kind);
	createErrorMessage_.clear();
	requestOpenCreatePopup_ = true;
}

void Engine::ProjectPanel::BeginRenameAsset(const ProjectAssetEntry& asset) {

	pendingRenameIsDirectory_ = false;
	pendingRenameAsset_ = asset;
	renameNameBuffer_ = ProjectAssetFileUtility::GetEditableAssetName(asset);
	renameProtectedSuffix_ = ProjectAssetFileUtility::GetProtectedAssetSuffix(asset);
	renameErrorMessage_.clear();
	requestOpenRenamePopup_ = true;
}

void Engine::ProjectPanel::BeginRenameDirectory(const ProjectDirectoryNode& node) {

	pendingRenameIsDirectory_ = true;
	pendingRenameDirectoryPath_ = node.virtualPath;
	renameNameBuffer_ = node.name;
	renameProtectedSuffix_.clear();
	renameErrorMessage_.clear();
	requestOpenRenamePopup_ = true;
}

void Engine::ProjectPanel::DrawCreateMenuItems(const std::string& directoryVirtualPath) {

	// 作成項目の数を列挙内容から決める
	constexpr std::array kCreateKinds{
		ProjectAssetFileKind::Folder,
		ProjectAssetFileKind::Script,
		ProjectAssetFileKind::Scene,
		ProjectAssetFileKind::Prefab,
		ProjectAssetFileKind::Material,
		ProjectAssetFileKind::Foliage,
		ProjectAssetFileKind::AnimationClip,
		ProjectAssetFileKind::Timeline,
		ProjectAssetFileKind::Shader,
		ProjectAssetFileKind::ShaderGraph,
		ProjectAssetFileKind::RenderPipeline,
		ProjectAssetFileKind::RenderPasses,
		ProjectAssetFileKind::RenderTexture,
		ProjectAssetFileKind::Text,
	};

	for (ProjectAssetFileKind kind : kCreateKinds) {

		if (ImGui::MenuItem(ProjectAssetFileUtility::GetCreateMenuLabel(kind))) {
			BeginCreateAsset(kind, directoryVirtualPath);
		}
	}
}
