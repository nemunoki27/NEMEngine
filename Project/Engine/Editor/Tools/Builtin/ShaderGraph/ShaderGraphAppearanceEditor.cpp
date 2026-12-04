#include "ShaderGraphAppearanceEditor.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/UI/ImGui/EditorPalette.h>

// imgui
#include <imgui.h>

namespace {

	// 外観の数値編集に使う範囲を作る
	Engine::FloatEditSetting AppearanceFloatSetting(float minValue, float maxValue, float dragSpeed = 0.1f) {

		return Engine::FloatEditSetting{
			.dragSpeed = dragSpeed,
			.minValue = minValue,
			.maxValue = maxValue,
		};
	}

	void EditColor(const char* label, const char* key, std::string& status) {

		const auto current = Engine::EditorPalette::Get(key);
		Engine::Color4 color(current.x, current.y, current.z, current.w);
		ImGui::PushID(key);
		const auto edit = Engine::MyGUI::ColorEdit(label, color);
		ImGui::PopID();
		if (edit.valueChanged) Engine::EditorPalette::Set(key, ImVec4(color.r, color.g, color.b, color.a));
		if (edit.editFinished && !Engine::EditorPalette::SaveUser()) status = "Could not save the personal color settings.";
	}
} // namespace

Engine::ShaderGraphAppearanceEditor::ShaderGraphAppearanceEditor() {

	// 保存済み設定を既定値へ重ねる
	ShaderGraphAppearance::RestoreDefaultAppearance(settings_);
	ShaderGraphAppearance::LoadAppearanceSettings(settings_);
}

bool Engine::ShaderGraphAppearanceEditor::Draw(std::string& status) {

	bool invalidatePreviews = false;
	ImGui::TextUnformatted("Layout Settings");
	const float buttonWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2.0f) / 3.0f;
	if (ImGui::Button("Save##Appearance", ImVec2(buttonWidth, 0.0f))) {

		const bool saved = ShaderGraphAppearance::SaveAppearanceSettings(settings_);
		status = saved ? "Saved layout settings." : "Could not save the layout settings.";
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##Appearance", ImVec2(buttonWidth, 0.0f))) {

		const int32_t previousTextureSize = settings_.nodePreviewTextureSize;
		const bool loaded = ShaderGraphAppearance::LoadAppearanceSettings(settings_);
		if (loaded && previousTextureSize != settings_.nodePreviewTextureSize) {

			invalidatePreviews = true;
		}
		status = loaded ? "Loaded layout settings." : "No saved layout settings.";
	}
	ImGui::SameLine();
	if (ImGui::Button("Reset##Appearance", ImVec2(buttonWidth, 0.0f))) {

		const int32_t previousTextureSize = settings_.nodePreviewTextureSize;
		ShaderGraphAppearance::RestoreDefaultAppearance(settings_);
		if (previousTextureSize != settings_.nodePreviewTextureSize) {

			invalidatePreviews = true;
		}
		status = "Restored default layout settings.";
	}

	if (MyGUI::CollapsingHeader("Canvas", true)) {

		MyGUI::ScopedPropertyLabelWidth labelWidth("ShaderGraphCanvasAppearance");
		EditColor("Background", "Graph.canvasBackground", status);
		EditColor("Grid", "Graph.grid", status);
		MyGUI::DragFloat("Grid Spacing", settings_.gridSpacing, AppearanceFloatSetting(4.0f, 256.0f, 1.0f));
		MyGUI::DragFloat("Node Snap Spacing", settings_.nodeSnapGridSize, AppearanceFloatSetting(0.0f, 256.0f, 1.0f));
	}
	if (MyGUI::CollapsingHeader("Node", true)) {

		MyGUI::ScopedPropertyLabelWidth labelWidth("ShaderGraphNodeAppearance");
		EditColor("Background", "Graph.nodeBackground", status);
		EditColor("Border", "Graph.nodeBorder", status);
		EditColor("Hovered Border", "Graph.hoveredNodeBorder", status);
		EditColor("Selected Border", "Graph.selectedNodeBorder", status);
		EditColor("Box Selection", "Graph.nodeSelection", status);
		EditColor("Box Selection Border", "Graph.nodeSelectionBorder", status);
		MyGUI::DragVector4("Padding", settings_.nodePadding, AppearanceFloatSetting(0.0f, 64.0f));
		MyGUI::DragFloat("Text Scale", settings_.nodeTextScale, AppearanceFloatSetting(0.5f, 2.0f, 0.01f));
		MyGUI::DragFloat("Min Node Width", settings_.nodeMinimumWidth, AppearanceFloatSetting(0.0f, 0.0f, 1.0f));
		MyGUI::DragFloat("Preview Size", settings_.nodePreviewDisplaySize, AppearanceFloatSetting(64.0f, 512.0f, 1.0f));
		const ValueEditResult previewTextureSizeResult = MyGUI::DragInt("Preview Resolution", settings_.nodePreviewTextureSize,
			{
				.dragSpeed = 1.0f,
				.minValue = 32,
				.maxValue = 1024,
			});
		if (previewTextureSizeResult.editFinished) {
			ShaderGraphAppearance::ClampAppearanceSettings(settings_);
			invalidatePreviews = true;
		}
		MyGUI::DragFloat("Corner Radius", settings_.nodeRounding, AppearanceFloatSetting(0.0f, 32.0f));
		MyGUI::DragFloat("Border Width", settings_.nodeBorderWidth, AppearanceFloatSetting(0.0f, 10.0f));
		MyGUI::DragFloat("Hovered Border Width", settings_.hoveredNodeBorderWidth, AppearanceFloatSetting(0.0f, 10.0f));
		MyGUI::DragFloat("Selected Border Width", settings_.selectedNodeBorderWidth, AppearanceFloatSetting(0.0f, 10.0f));
	}
	if (MyGUI::CollapsingHeader("Connections", true)) {

		MyGUI::ScopedPropertyLabelWidth labelWidth("ShaderGraphConnectionAppearance");
		EditColor("Link", "Graph.link", status);
		EditColor("Hovered Link", "Graph.hoveredLinkBorder", status);
		EditColor("Selected Link", "Graph.selectedLinkBorder", status);
		EditColor("Highlighted Link", "Graph.highlightedLinkBorder", status);
		EditColor("Link Box Selection", "Graph.linkSelection", status);
		EditColor("Link Selection Border", "Graph.linkSelectionBorder", status);
		EditColor("Pin Box Selection", "Graph.pinSelection", status);
		EditColor("Pin Selection Border", "Graph.pinSelectionBorder", status);
		MyGUI::DragVector2("Start Offset", settings_.linkStartOffset, AppearanceFloatSetting(-128.0f, 128.0f));
		MyGUI::DragVector2("End Offset", settings_.linkEndOffset, AppearanceFloatSetting(-128.0f, 128.0f));
		MyGUI::DragFloat("Pin Corner Radius", settings_.pinRounding, AppearanceFloatSetting(0.0f, 16.0f));
		MyGUI::DragFloat("Pin Border Width", settings_.pinBorderWidth, AppearanceFloatSetting(0.0f, 10.0f));
		MyGUI::DragFloat("Link Curvature", settings_.linkStrength, AppearanceFloatSetting(0.0f, 500.0f, 1.0f));
		MyGUI::DragFloat("Link Thickness", settings_.linkThickness, AppearanceFloatSetting(0.1f, 10.0f));
	}
	ShaderGraphAppearance::ClampAppearanceSettings(settings_);
	return invalidatePreviews;
}

void Engine::ShaderGraphAppearanceEditor::Apply() const {

	ShaderGraphAppearance::ApplyAppearanceSettings(settings_);
}
