#include "RendererRenderSettingsFields.h"

//============================================================================
//	include
//============================================================================
#include "InspectorDrawerCommon.h"

// c++
#include <algorithm>

namespace {

	Engine::ValueEditResult DrawByteField(const char* label, uint8_t& value) {

		int32_t number = value;
		auto result = Engine::MyGUI::DragInt(label, number, { .minValue = 0, .maxValue = 255 });
		if (result.valueChanged) value = static_cast<uint8_t>(std::clamp(number, 0, 255));
		return result;
	}

	void DrawStencilFace(Engine::ValueEditResult& result, Engine::RendererStencilFace& face) {

		using namespace Engine;
		using InspectorDrawerCommon::DrawFieldEdit;
		DrawFieldEdit(result, [&] { return MyGUI::EnumCombo("Stencil Comparison", face.comparison); });
		DrawFieldEdit(result, [&] { return MyGUI::EnumCombo("Stencil Fail", face.fail); });
		DrawFieldEdit(result, [&] { return MyGUI::EnumCombo("Depth Fail", face.depthFail); });
		DrawFieldEdit(result, [&] { return MyGUI::EnumCombo("Pass", face.pass); });
	}
}

//============================================================================
//	RendererRenderSettingsFields functions
//============================================================================
Engine::ValueEditResult Engine::DrawRendererRenderSettingsFields(RendererRenderSettings& settings, bool* enableZPrepass) {

	ValueEditResult result;
	using InspectorDrawerCommon::DrawFieldEdit;
	ImGui::PushID("RendererRenderSettings");
	DrawFieldEdit(result, [&] { return MyGUI::CheckboxField("Inherit from Material", settings.inheritMaterial); });
	if (enableZPrepass) {
		DrawFieldEdit(result, [&] { return MyGUI::CheckboxField("Z Prepass", *enableZPrepass); });
	}
	if (settings.inheritMaterial) MyGUI::Text("Saved Overrides");
	ImGui::BeginDisabled(settings.inheritMaterial);
	DrawFieldEdit(result, [&] { return MyGUI::EnumCombo("Render Mode", settings.fillMode); });
	ImGui::BeginDisabled(!settings.depthTest);
	DrawFieldEdit(result, [&] { return MyGUI::CheckboxField("Depth Write", settings.depthWrite); });
	ImGui::EndDisabled();
	ImGui::BeginDisabled(!settings.depthTest);
	DrawFieldEdit(result, [&] { return MyGUI::EnumCombo("Depth Comparison", settings.depthComparison); });
	ImGui::EndDisabled();
	DrawFieldEdit(result, [&] { return MyGUI::EnumCombo("Culling", settings.cullMode); });
	DrawFieldEdit(result, [&] { return MyGUI::CheckboxField("Depth Test", settings.depthTest); });
	DrawFieldEdit(result, [&] { return MyGUI::CheckboxField("Stencil Settings", settings.stencilEnabled); });
	if (settings.stencilEnabled && ImGui::CollapsingHeader("Advanced Stencil Settings")) {
		ImGui::Indent();
		DrawFieldEdit(result, [&] { return DrawByteField("Reference Value", settings.stencilReference); });
		DrawFieldEdit(result, [&] { return DrawByteField("Read Mask", settings.stencilReadMask); });
		DrawFieldEdit(result, [&] { return DrawByteField("Write Mask", settings.stencilWriteMask); });
		DrawFieldEdit(result, [&] { return MyGUI::CheckboxField("Separate Front and Back Faces", settings.separateBackFace); });
		if (settings.separateBackFace) ImGui::SeparatorText("Front Face");
		ImGui::PushID("FrontFace");
		DrawStencilFace(result, settings.frontFace);
		ImGui::PopID();
		if (settings.separateBackFace) {
			ImGui::SeparatorText("Back Face");
			ImGui::PushID("BackFace");
			DrawStencilFace(result, settings.backFace);
			ImGui::PopID();
		}
		ImGui::Unindent();
	}
	ImGui::EndDisabled();
	ImGui::PopID();
	return result;
}
