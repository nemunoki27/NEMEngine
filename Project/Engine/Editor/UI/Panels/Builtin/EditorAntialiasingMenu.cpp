#include "EditorAntialiasingMenu.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>


//============================================================================
//	EditorAntialiasingMenu functions
//============================================================================

void Engine::EditorAntialiasingMenu::Draw(const EditorPanelContext& context) {

	ImGui::SetNextWindowSizeConstraints(ImVec2(420.0f, 0.0f), ImVec2(FLT_MAX, FLT_MAX));
	if (!ImGui::BeginMenu("Anti-Aliasing")) return;
	auto& controller = context.graphicsPlatform->GetFeatureController();
	const auto& preferences = controller.GetPreferences();
	AntialiasingMethod method = preferences.antialiasing;
	if (MyGUI::EnumCombo("Method", method).valueChanged) controller.SetAntialiasing(method);
	if (method == AntialiasingMethod::FXAA) {
		ImGui::Separator();
		auto settings = preferences.fxaa;
		const FloatEditSetting setting{.dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f};
		bool changed = MyGUI::DragFloat("Strength", settings.strength, setting).valueChanged;
		changed |= MyGUI::DragFloat("Edge Threshold", settings.edgeThreshold, setting).valueChanged;
		changed |= MyGUI::DragFloat("Minimum Threshold", settings.minimumThreshold, setting).valueChanged;
		changed |= MyGUI::DragFloat("Subpixel Strength", settings.subpixelStrength, setting).valueChanged;
		if (changed) controller.SetFXAASettings(settings);
	}
	ImGui::EndMenu();
}
