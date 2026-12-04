#include "ViewportToolbar.h"
#include "ViewportCameraSelection.h"
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Editor/Tools/Core/EditorToolUI.h>
#include "ViewportOrientationGizmo.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <Engine/Editor/Utility/EditorTextureHelper.h>
#include <Engine/Core/Rendering/Textures/TextureUploadService.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/UI/ImGui/EditorWindowPresentation.h>
#include <Engine/Editor/UI/Common/EditorIconButton.h>

// c++
#include <algorithm>
#include <array>

namespace {

	enum class ToolAction {
		None, Translate, Rotate, Scale, Pick, Dimension, Pivot, Snap, Grid,
		Manual, Camera, CameraSettings, Prefab, SelectionOutline, Orientation,
	};
	struct ToolButton {

		ToolAction action;
		const std::string* icon;
		const char* tooltip;
		bool selected;
		int group;
	};

	// 三軸のアイコンで軸表示を切り替える
	bool DrawOrientationToggle(const Engine::EditorState& state, const ImVec2& size) {

		const bool toggled = Engine::EditorIconButton::Draw(
			"SceneOrientationToggle", "", "Show Axes", state.drawSceneViewOrientation, size);
		const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
		const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f + size.y * 0.1f);
		const float scale = size.y / 24.0f;
		const ImVec2 ends[]{ImVec2(center.x + 7 * scale, center.y + 3 * scale),
			ImVec2(center.x, center.y - 8 * scale), ImVec2(center.x - 7 * scale, center.y + 3 * scale)};
		for (int index = 0; index < 3; ++index) {
			const ImU32 color = Engine::ViewportOrientationGizmo::GetAxisColor(index);
			ImGui::GetWindowDrawList()->AddLine(center, ends[index], color, 2 * scale);
			ImGui::GetWindowDrawList()->AddCircleFilled(ends[index], 2 * scale, color);
		}
		return toggled;
	}
}

Engine::ViewportToolbar::ViewportToolbar(TextureUploadService& textureUploadService)
	: textureUploadService_(textureUploadService) {

	RequestIcons();
}

void Engine::ViewportToolbar::Draw(const EditorPanelContext& context) {

	if (!context.editorState) return;
	auto& state = *context.editorState;
	std::array<ToolButton, 15> buttons{};
	size_t count = 0;
	auto add = [&](ToolAction action, const std::string& icon, const char* tip, bool selected, int group) {
		buttons[count++] = {action, &icon, tip, selected, group};
	};
	if (context.editorContext && context.editorContext->isPrefabEditing)
		add(ToolAction::Prefab, icons_.prefabExitKey, "Toggle In-Context Editing", context.editorContext->isPrefabInContext, -1);
	add(ToolAction::Dimension, state.sceneViewPickDimension == SceneViewPickDimension::Type2D ? icons_.selection2DKey :
		state.sceneViewPickDimension == SceneViewPickDimension::Type3D ? icons_.selection3DKey : icons_.selection2DAnd3DKey,
		"Selectable Objects: 3D, 2D, or Both", state.sceneViewPickDimension != SceneViewPickDimension::Type3D, 0);
	add(ToolAction::None, icons_.noneKey, "Hide Manipulator (H)", state.sceneViewManipulatorMode == SceneViewManipulatorMode::None, 0);
	add(ToolAction::Translate, icons_.translateKey, "Move (T)", state.sceneViewManipulatorMode == SceneViewManipulatorMode::Translate, 0);
	add(ToolAction::Rotate, icons_.rotateKey, "Rotate (R)", state.sceneViewManipulatorMode == SceneViewManipulatorMode::Rotate, 0);
	add(ToolAction::Scale, icons_.scaleKey, "Scale (S)", state.sceneViewManipulatorMode == SceneViewManipulatorMode::Scale, 0);
	add(ToolAction::Pivot, state.gizmoPivotAtCenter ? icons_.gizmoCenterPivotKey : icons_.eachEntityOriginKey,
		"Pivot: Selection Center or Individual Origins", state.gizmoPivotAtCenter, 2);
	add(ToolAction::Snap, icons_.snapEditEntityKey, "Snap (G). Right-click for settings.", state.enableSnapEditEntity, 2);
	add(ToolAction::Manual, icons_.debugCameraKey, "Manual Camera Controls", state.sceneViewCamera.mode == SceneViewCameraMode::DebugManual, 3);
	add(ToolAction::Camera, icons_.entityCameraKey, "Control with Object Camera",
		state.sceneViewCamera.mode == SceneViewCameraMode::SelectedEntityCamera, 3);

	add(ToolAction::CameraSettings, icons_.cameraSettingsKey, "Scene Camera Settings", false, 3);
	const size_t leftCount = count;
	add(ToolAction::Pick, icons_.enablePickKey, "Toggle Scene Object Selection", state.enableScenePick, 4);
	buttons[count++] = {ToolAction::SelectionOutline, nullptr, "Show Selection Outline", state.drawSceneViewSelectionOutline, 4};
	buttons[count++] = {ToolAction::Orientation, nullptr, "Show Axes", state.drawSceneViewOrientation, 4};
	add(ToolAction::Grid, icons_.drawGridKey, "Show Scene View Grid", state.drawSceneViewDefaultGrid, 4);

	bool cameraPopup = false, snapPopup = false;
	auto apply = [&](ToolAction action) {
		switch (action) {
		case ToolAction::None: state.sceneViewManipulatorMode = SceneViewManipulatorMode::None; break;
		case ToolAction::Translate: state.sceneViewManipulatorMode = SceneViewManipulatorMode::Translate; break;
		case ToolAction::Rotate: state.sceneViewManipulatorMode = SceneViewManipulatorMode::Rotate; break;
		case ToolAction::Scale: state.sceneViewManipulatorMode = SceneViewManipulatorMode::Scale; break;
		case ToolAction::Pick: state.enableScenePick = !state.enableScenePick; break;
		case ToolAction::Dimension:
			state.sceneViewPickDimension = state.sceneViewPickDimension == SceneViewPickDimension::Type3D ? SceneViewPickDimension::Type2D :
				state.sceneViewPickDimension == SceneViewPickDimension::Type2D ? SceneViewPickDimension::Both : SceneViewPickDimension::Type3D;
			break;
		case ToolAction::Pivot: state.gizmoPivotAtCenter = !state.gizmoPivotAtCenter; break;
		case ToolAction::Snap: state.enableSnapEditEntity = !state.enableSnapEditEntity; break;
		case ToolAction::Grid: state.drawSceneViewDefaultGrid = !state.drawSceneViewDefaultGrid; break;
		case ToolAction::Manual:
			state.sceneViewCamera.mode = SceneViewCameraMode::DebugManual;
			state.sceneViewCamera.ClearAssignedCameras();
			break;
		case ToolAction::Camera:
			state.sceneViewCamera.mode = SceneViewCameraMode::SelectedEntityCamera;
			cameraPopup = true;
			break;
		case ToolAction::CameraSettings: EditorToolUI::OpenSceneCameraSettings(context); break;
		case ToolAction::Prefab: if (context.host) context.host->RequestTogglePrefabInContext(); break;
		case ToolAction::SelectionOutline: state.drawSceneViewSelectionOutline = !state.drawSceneViewSelectionOutline; break;
		case ToolAction::Orientation:
			state.drawSceneViewOrientation = !state.drawSceneViewOrientation;
			state.sceneOrientationHovered = state.sceneOrientationActive = false;
			state.sceneOrientationMin = state.sceneOrientationMax = {};
			break;
		}
	};
	const float scale = ImGui::GetFontSize() / 20.0f;
	const ImVec2 size(36.0f * scale, 24.0f * scale);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleColor(ImGuiCol_ChildBg, Engine::EditorPalette::Get("Panels.Viewport.toolbar"));
	ImGui::BeginChild("SceneToolbar", ImVec2(0, size.y), ImGuiChildFlags_None,
		ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleVar();
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const float available = ImGui::GetContentRegionAvail().x;
	const float right = origin.x + available;
	const size_t slots = static_cast<size_t>((std::max)(0.0f, available) / size.x);
	const size_t visibleRight = (std::min)(count - leftCount, slots > 0 ? slots - 1 : 0);
	const size_t visibleLeft = count <= slots ? leftCount :
		(std::min)(leftCount, slots > visibleRight ? slots - visibleRight - 1 : 0);
	auto drawButton = [&](const ToolButton& item) {
		ImGui::PushID(static_cast<int>(item.action));
		ImGui::BeginDisabled(item.action == ToolAction::CameraSettings && context.IsPlaying());
		bool clicked = false;
		if (item.action == ToolAction::Orientation) {
			clicked = DrawOrientationToggle(state, size);
		} else if (item.action == ToolAction::SelectionOutline) {
			const char* glyph = EditorWindowPresentation::HasIconFont() ? "\xef\x89\x87" : "O";
			clicked = EditorIconButton::Draw("Tool", glyph, item.tooltip, item.selected, size);
		} else {
			clicked = EditorIconButton::DrawImage("Tool", GetTextureID(*item.icon), item.tooltip, item.selected, size);
		}
		if (clicked) apply(item.action);
		if (item.action == ToolAction::Snap && ImGui::IsItemClicked(ImGuiMouseButton_Right)) snapPopup = true;
		ImGui::EndDisabled();
		ImGui::PopID();
	};
	for (size_t index = 0; index < visibleLeft; ++index) {
		drawButton(buttons[index]);
		ImGui::SameLine();
	}
	if (visibleLeft + visibleRight < count &&
		EditorIconButton::Draw("ToolOverflowButton", "...", "More Controls", false,
			ImVec2((std::min)(size.x, (std::max)(available, 1.0f)), size.y))) ImGui::OpenPopup("ToolOverflow");
	if (visibleRight != 0) {
		ImGui::SetCursorScreenPos(ImVec2(right - size.x * static_cast<float>(visibleRight), origin.y));
		for (size_t index = 0; index < visibleRight; ++index) {
			if (index != 0) ImGui::SameLine();
			drawButton(buttons[leftCount + index]);
		}
	}
	ImGui::PopStyleVar();
	if (ImGui::BeginPopup("ToolOverflow")) {
		int previousGroup = -1;
		for (size_t hidden = visibleLeft; hidden < count; ++hidden) {
			if (leftCount <= hidden && hidden < leftCount + visibleRight) continue;
			const auto& item = buttons[hidden];
			if (previousGroup != -1 && item.group != previousGroup) ImGui::Separator();
			previousGroup = item.group;
			if (ImGui::MenuItem(item.tooltip, nullptr, item.selected, item.action != ToolAction::CameraSettings || !context.IsPlaying())) apply(item.action);
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Snap Settings")) snapPopup = true;
		ImGui::EndPopup();
	}
	if (cameraPopup) ImGui::OpenPopup("##SceneEntityCameraPopup");
	if (snapPopup) ImGui::OpenPopup("SnapSettingsPopup");
	DrawSnapSettingsPopup(context);
	ViewportCameraSelection::DrawPopup(context);
	ImGui::EndChild();
	ImGui::PopStyleColor();
}

void Engine::ViewportToolbar::RequestIcons() {

	// 同じ順でアイコンの読込を要求する
	const std::string* keys[] = {
		&icons_.enablePickKey,
		&icons_.noneKey,
		&icons_.translateKey,
		&icons_.rotateKey,
		&icons_.scaleKey,
		&icons_.debugCameraKey,
		&icons_.entityCameraKey,
		&icons_.cameraSettingsKey,
		&icons_.entitySelectKey,
		&icons_.subMeshSelectKey,
		&icons_.selection2DKey,
		&icons_.selection3DKey,
		&icons_.selection2DAnd3DKey,
		&icons_.drawGridKey,
		&icons_.gizmoCenterPivotKey,
		&icons_.eachEntityOriginKey,
		&icons_.snapEditEntityKey,
		&icons_.prefabExitKey,
	};
	for (const std::string* key : keys) {
		textureUploadService_.RequestTextureFile(*key, EditorTextureHelper::MakeEditorTexturePath("Tool", *key));
	}
}

ImTextureID Engine::ViewportToolbar::GetTextureID(const std::string& key) const {

	return EditorTextureHelper::GetImTextureID(textureUploadService_, key);
}

void Engine::ViewportToolbar::DrawSnapSettingsPopup(const EditorPanelContext& context) {

	if (!context.editorState) {
		return;
	}

	if (!ImGui::BeginPopup("SnapSettingsPopup")) {
		return;
	}

	EntitySnapSettings& settings = context.editorState->snapSettings;

	// スナップ単位と絶対座標を同じ行で編集する
	auto drawSnapRow = [](const char* id, const char* label, GridSnapAxis& axis, float dragSpeed) {
		ImGui::PushID(id);
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(label);
		ImGui::SameLine();

		ImGui::SetNextItemWidth(150.0f);
		ImGui::DragFloat("##size", &axis.size, dragSpeed, 0.0001f, 1000.0f, "%.3f");
		if (axis.size < 0.0001f) {
			axis.size = 0.0001f;
		}
		ImGui::SameLine();
		ImGui::Checkbox("##absolute", &axis.absolute);
		ImGui::PopID();
	};

	ImGui::TextDisabled("Snap Increments. Enable the checkbox to force snapping to the nearest grid point.");

	ImGui::SeparatorText("2D");
	drawSnapRow("t2d", "Move", settings.translate2D, 0.01f);
	drawSnapRow("r2d", "Rotation", settings.rotate2D, 0.1f);
	drawSnapRow("s2d", "Scale", settings.scale2D, 0.01f);

	ImGui::SeparatorText("3D");
	drawSnapRow("t3d", "Move", settings.translate3D, 0.01f);
	drawSnapRow("r3d", "Rotation", settings.rotate3D, 0.1f);
	drawSnapRow("s3d", "Scale", settings.scale3D, 0.01f);

	ImGui::Separator();
	ImGui::Checkbox("Show Snap Grid", &settings.drawSnapGrid);

	ImGui::EndPopup();
}
