#include "EditorManager.h"
#include "ViewportPanelSettings.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Renderer/Views/ViewportRenderService.h>
#include <Engine/Editor/UI/Panels/Builtin/BuiltinEditorPanelRegistration.h>
#include <Engine/Editor/UI/Panels/Builtin/ProjectPanel.h>
#include <Engine/Editor/UI/Panels/Builtin/GitPanel.h>
#include <Engine/Editor/Git/GitWorkspaceGuard.h>
#include <Engine/Editor/Tools/Core/EditorToolUI.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>

// c++
#include <algorithm>
#include <filesystem>
#include <optional>

//============================================================================
//	EditorManager layout methods
//============================================================================
void Engine::EditorManager::RequestDuplicatePanel(const std::string& instanceID) {

	pendingDuplicatePanelID_ = instanceID;
}

void Engine::EditorManager::RequestRevealProjectAsset(AssetID asset) {

	if (auto* project = dynamic_cast<ProjectPanel*>(FindPanelByInstanceID("project.primary"))) {
		layoutState_.showProject = true;
		project->RequestRevealAsset(asset);
	}
}

const std::vector<Engine::EditorLayoutMenuEntry>& Engine::EditorManager::GetEditorLayoutEntries() const {

	return editorLayoutManager_.GetMenuEntries();
}

const std::string& Engine::EditorManager::GetActiveEditorLayoutID() const {

	return editorLayoutManager_.GetActiveLayoutID();
}

bool Engine::EditorManager::IsEngineLayoutSaveAvailable() const {

	return editorLayoutManager_.IsEngineSourceProject();
}

bool Engine::EditorManager::RequestSaveEditorLayout(const std::string& name, std::string& outError) {

	EditorLayoutSnapshot layout = CaptureEditorLayout();
	std::string layoutID;
	if (!editorLayoutManager_.SaveUserLayout(name, layout, layoutID, outError)) {
		return false;
	}

	if (const EditorLayoutSnapshot* savedLayout = editorLayoutManager_.FindLayout(layoutID)) {
		editorLayoutManager_.SaveSession(*savedLayout);
	}
	return true;
}

void Engine::EditorManager::RequestSaveAllEngineLayouts() {

	std::string error;
	if (!editorLayoutManager_.SaveAllEngineLayouts(error)) {
		Logger::Output(LogType::Engine, spdlog::level::warn,
			"Editor LayoutのExportに失敗しました: {}", error);
	}
}

void Engine::EditorManager::RequestApplyEditorLayout(const std::string& layoutID) {

	const EditorLayoutSnapshot* layout = editorLayoutManager_.FindLayout(layoutID);
	if (!layout) {
		return;
	}
	pendingEditorLayout_ = *layout;
	editorLayoutManager_.SetActiveLayoutID(layoutID);
}

void Engine::EditorManager::RequestDeleteEditorLayout(const std::string& layoutID) {

	const bool deletingActive = editorLayoutManager_.GetActiveLayoutID() == layoutID;
	if (!editorLayoutManager_.DeleteLayout(layoutID) || !deletingActive) {
		return;
	}

	if (const EditorLayoutSnapshot* defaultLayout = editorLayoutManager_.FindLayout(
		editorLayoutManager_.GetActiveLayoutID())) {
		pendingEditorLayout_ = *defaultLayout;
	}
}

void Engine::EditorManager::RequestImportEditorLayouts() {

	EditorLayoutSnapshot defaultLayout{};
	std::string error;
	if (editorLayoutManager_.ImportEngineLayouts(defaultLayout, error)) {
		pendingEditorLayout_ = std::move(defaultLayout);
	}
}

void Engine::EditorManager::NotifyEditorCommandPanelFocused(EditorCommandPanelKind kind) {

	editorCommandPanelKind_ = kind;
}

void Engine::EditorManager::DrawPanelsByPhase(const EditorPanelContext& context, EditorPanelPhase phase) {

	if (context.layoutState && context.layoutState->hidePanels) {
		return;
	}

	for (const auto& panel : panels_) {
		if (panel->GetPhase() != phase) {
			continue;
		}
		const bool blocked = GitWorkspaceGuard::IsWriting() && !dynamic_cast<const GitPanel*>(panel.get());
		if (blocked) ImGui::BeginDisabled();
		panel->Draw(context);
		if (blocked) ImGui::EndDisabled();
	}
}

void Engine::EditorManager::EndPanelPreviews() {

	for (const auto& panel : panels_) { panel->EndPreview(); }
	EditorToolUI::EndScenePreviews();
}

Engine::EditorLayoutSnapshot Engine::EditorManager::CaptureEditorLayout() const {

	EditorLayoutSnapshot layout{};
	layout.layoutID = editorLayoutManager_.GetActiveLayoutID();
	if (const EditorLayoutSnapshot* active = editorLayoutManager_.FindLayout(layout.layoutID)) {
		layout.displayName = active->displayName;
	}
	if (layout.displayName.empty()) {
		layout.displayName = "Current";
	}

	layout.visibility.showHierarchy = layoutState_.showHierarchy;
	layout.visibility.showInspector = layoutState_.showInspector;
	layout.visibility.showProject = layoutState_.showProject;
	layout.visibility.showConsole = layoutState_.showConsole;
	layout.visibility.showGit = layoutState_.showGit;
	layout.visibility.gitPinned = layoutState_.gitPinned;
	layout.visibility.gitWidth = layoutState_.gitWidth;
	layout.visibility.showSceneView = layoutState_.showSceneView;
	layout.visibility.showGameView = layoutState_.showGameView;
	layout.visibility.showToolbar = layoutState_.showToolbar;
	layout.tools = EditorToolUI::CaptureLayoutState();

	for (const auto& panel : panels_) {

		if (panel->GetPanelTypeID() != "Project" && panel->GetPanelTypeID() != "Inspector") {
			continue;
		}

		bool open = panel->IsInstanceOpen();
		if (panel->IsPrimaryInstance()) {
			open = panel->GetPanelTypeID() == "Project" ?
				layoutState_.showProject : layoutState_.showInspector;
		}
		layout.panels.push_back({
			.typeID = panel->GetPanelTypeID(),
			.instanceID = panel->GetInstanceID(),
			.primary = panel->IsPrimaryInstance(),
			.open = open,
			.state = panel->SaveLayoutState(),
			});
	}

	size_t iniSize = 0;
	const char* iniData = ImGui::SaveIniSettingsToMemory(&iniSize);
	if (iniData && iniSize != 0) {
		layout.imguiIniData.assign(iniData, iniSize);
	}
	return layout;
}

void Engine::EditorManager::ApplyEditorLayout(const EditorLayoutSnapshot& layout, GraphicsCore& graphicsCore) {

	layoutState_.showHierarchy = layout.visibility.showHierarchy;
	layoutState_.showInspector = layout.visibility.showInspector;
	layoutState_.showProject = layout.visibility.showProject;
	layoutState_.showConsole = layout.visibility.showConsole;
	layoutState_.showGit = layout.visibility.showGit;
	layoutState_.gitPinned = layout.visibility.gitPinned;
	layoutState_.gitWidth = layout.visibility.gitWidth;
	layoutState_.showSceneView = layout.visibility.showSceneView;
	layoutState_.showGameView = layout.visibility.showGameView;
	layoutState_.showToolbar = layout.visibility.showToolbar;

	// 適用前の複製パネルを破棄しスナップショットから作り直す
	panels_.erase(std::remove_if(panels_.begin(), panels_.end(), [](const std::unique_ptr<IEditorPanel>& panel) {
		return !panel->IsPrimaryInstance() && !panel->GetPanelTypeID().empty();
		}), panels_.end());

	EditorPanelCreateContext createContext{ graphicsCore.GetTextureUploadService() };
	for (const EditorPanelLayoutSnapshot& panelLayout : layout.panels) {

		if (panelLayout.typeID != "Project" && panelLayout.typeID != "Inspector") {
			continue;
		}

		if (panelLayout.primary) {

			auto found = std::find_if(panels_.begin(), panels_.end(), [&](const std::unique_ptr<IEditorPanel>& panel) {
				return panel->IsPrimaryInstance() && panel->GetPanelTypeID() == panelLayout.typeID;
				});
			if (found != panels_.end()) {
				(*found)->LoadLayoutState(panelLayout.state);
			}
			continue;
		}

		std::unique_ptr<IEditorPanel> panel = CreateBuiltinEditorPanelInstance(
			createContext, panelLayout.typeID, panelLayout.instanceID);
		if (!panel) {
			continue;
		}
		panel->SetInstanceOpen(panelLayout.open);
		panel->LoadLayoutState(panelLayout.state);
		panels_.emplace_back(std::move(panel));
	}

	ImGui::ClearIniSettings();
	if (!layout.imguiIniData.empty()) {
		ImGui::LoadIniSettingsFromMemory(layout.imguiIniData.c_str(), layout.imguiIniData.size());
		requestBuildDefaultDockLayout_ = false;
	} else {
		requestBuildDefaultDockLayout_ = layout.builtinDefault;
	}
	EditorToolUI::ApplyLayoutState(layout.tools);
}

void Engine::EditorManager::ApplyPendingEditorLayout(GraphicsCore& graphicsCore) {

	if (!pendingEditorLayout_) {
		return;
	}
	if (HasPendingPanelEdits() && !pendingPanelEditResolution_) {
		RequestResolvePendingPanelEdits();
		return;
	}
	if (pendingPanelEditResolution_) {
		const EditorPanelCloseResult result = ConsumePendingPanelEditResult();
		if (result == EditorPanelCloseResult::None) {
			return;
		}
		if (result == EditorPanelCloseResult::Cancelled) {
			pendingEditorLayout_.reset();
			return;
		}
	}
	ApplyEditorLayout(pendingEditorLayout_.value(), graphicsCore);
	editorLayoutManager_.SaveSession(pendingEditorLayout_.value());
	pendingEditorLayout_.reset();
}

void Engine::EditorManager::ApplyPendingPanelDuplicate(const EditorPanelContext& context) {

	if (pendingDuplicatePanelID_.empty()) {
		return;
	}

	IEditorPanel* source = FindPanelByInstanceID(pendingDuplicatePanelID_);
	pendingDuplicatePanelID_.clear();
	if (!source || !source->CanDuplicate(context)) {
		return;
	}

	const std::string typeID = source->GetPanelTypeID();
	int32_t panelCount = 0;
	for (const auto& panel : panels_) {
		if (panel->GetPanelTypeID() == typeID) {
			++panelCount;
		}
	}

	const std::string instanceID = typeID + "." + ToString(UUID::New());
	const std::string displayName = typeID == "Project" ?
		"Project " + std::to_string(panelCount + 1) : std::string{};
	EditorPanelCreateContext createContext{ context.graphicsCore->GetTextureUploadService() };
	std::unique_ptr<IEditorPanel> duplicated = CreateBuiltinEditorPanelInstance(
		createContext, typeID, instanceID, displayName);
	if (!duplicated) {
		return;
	}

	duplicated->LoadLayoutState(source->MakeDuplicateState(context));
	duplicated->SetInitialDockID(source->GetCurrentDockID());
	panels_.emplace_back(std::move(duplicated));
	ImGui::GetIO().WantSaveIniSettings = true;
}

void Engine::EditorManager::RemoveClosedDuplicatedPanels() {

	panels_.erase(std::remove_if(panels_.begin(), panels_.end(), [](const std::unique_ptr<IEditorPanel>& panel) {
		if (panel->IsPrimaryInstance() || panel->IsInstanceOpen()) {
			return false;
		}
		if (panel->HasPendingEdits()) {
			panel->SetInstanceOpen(true);
			panel->RequestResolvePendingEdits();
			return false;
		}
		return true;
		}), panels_.end());
}

Engine::IEditorPanel* Engine::EditorManager::FindPanelByInstanceID(const std::string& instanceID) const {

	const auto found = std::find_if(panels_.begin(), panels_.end(), [&](const std::unique_ptr<IEditorPanel>& panel) {
		return panel->GetInstanceID() == instanceID;
		});
	return found != panels_.end() ? found->get() : nullptr;
}

void Engine::EditorManager::UpdateSceneViewManualCamera() {

	editorState_.sceneCameraNavigating = false;
	auto stopNavigation = [&] { sceneViewCameraController_->CancelNavigation(); };
	const auto& axisMin = editorState_.sceneOrientationMin;
	const auto& axisMax = editorState_.sceneOrientationMax;
	const bool overOrientation = axisMax.x > axisMin.x &&
		ImGui::IsMouseHoveringRect(ImVec2(axisMin.x, axisMin.y), ImVec2(axisMax.x, axisMax.y), false);

	// ビューが非表示なら更新しない
	// カメラモードがマニュアルでないなら更新しない
	// 左ドラッグによるギズモ操作中だけカメラを止める
	if (!layoutState_.showSceneView || !editorState_.sceneViewportVisible ||
		editorState_.sceneViewCamera.mode != SceneViewCameraMode::DebugManual ||
		(editorState_.useSceneGizmo && ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::GetIO().KeyAlt) ||
		(overOrientation && ImGui::IsMouseDown(ImGuiMouseButton_Left) && !sceneViewCameraController_->IsNavigating()) ||
		editorState_.sceneOrientationActive ||
		ImGui::GetIO().WantTextInput || ImGui::GetDragDropPayload() ||
		ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
		stopNavigation();
		return;
	}

	// アイコンや表示名に依存せず操作先のパネルを内部IDで判定する
	const ImGuiContext& imguiContext = *ImGui::GetCurrentContext();
	if (imguiContext.HoveredWindow && imguiContext.HoveredWindow->RootWindow->ID != ImHashStr("SceneView")) {
		stopNavigation();
		return;
	}

	// カメラの状態を更新する
	sceneViewCameraController_->Update(
		ResolveSceneViewCameraDimension(editorState_.sceneViewPickDimension), InputViewArea::Scene);
	editorState_.sceneCameraNavigating = sceneViewCameraController_->IsNavigating();
	if (editorState_.sceneCameraNavigating && !editorState_.scenePickPressGameView) {
		// 周回の左ドラッグをクリック選択へ持ち越さない
		editorState_.scenePickPressActive = false;
		editorState_.scenePickClickPending = false;
		editorState_.scenePickDragEntity = Entity::Null();
		editorState_.scenePickCandidateRequestID = 0;
	}
}

void Engine::EditorManager::LoadViewportPanelState() {

	ViewportPanelSettings::Load(editorState_);
}

void Engine::EditorManager::SaveViewportPanelState() const {

	ViewportPanelSettings::Save(editorState_);
}
