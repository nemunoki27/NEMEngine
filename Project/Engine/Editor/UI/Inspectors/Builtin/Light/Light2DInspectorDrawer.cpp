#include "Light2DInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>

void Engine::Light2DInspectorDrawer::DrawFields(const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& light = GetDraft();
	DrawField(anyItemActive, [&] { return MyGUI::CheckboxField("Enabled", light.enabled); });
	DrawField(anyItemActive, [&] { return MyGUI::EnumCombo("Type", light.type); });
	DrawField(anyItemActive, [&] { return MyGUI::ColorEdit("Color", light.color); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Strength", light.intensity, {.dragSpeed = 0.05f, .minValue = 0.0f}); });
	DrawField(anyItemActive, [&] { return InspectorDrawerCommon::DrawLayerMaskField(context, "Light Layers", light.renderingLayerMask); });
	DrawField(anyItemActive, [&] { return MyGUI::EnumCombo("Blend Style", light.blend); });
	if (light.type == Light2DType::Global) return;

	DrawField(anyItemActive, [&] { return MyGUI::EnumCombo("Overlap Mode", light.overlap); });
	DrawField(anyItemActive, [&] { return MyGUI::DragInt("Order in Layer", light.order); });
	if (light.type == Light2DType::Spot) {
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Inner Radius", light.innerRadius, {.minValue = 0.0f}); });
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Outer Radius", light.outerRadius, {.minValue = 0.001f}); });
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Inner Angle", light.innerAngle, {.minValue = 0.0f, .maxValue = 360.0f}); });
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Outer Angle", light.outerAngle, {.minValue = 0.0f, .maxValue = 360.0f}); });
	}
	if (light.type == Light2DType::Freeform || light.type == Light2DType::Spot) {
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Falloff", light.falloff, {.dragSpeed = 0.01f, .minValue = 0.0f}); });
	}
	if (light.type == Light2DType::Sprite) {
		DrawField(anyItemActive, [&] { return MyGUI::AssetReferenceField("Texture", light.spriteTexture,
			context.editorContext->assetDatabase, {AssetType::Texture}); });
		DrawField(anyItemActive, [&] { return MyGUI::DragVector2("Size", light.spriteSize, {.minValue = 0.001f}); });
	}
	if (light.type == Light2DType::Freeform) {
		for (size_t i = 0; i < light.shape.size(); ++i) {
			ImGui::PushID(static_cast<int>(i));
			DrawField(anyItemActive, [&] { return MyGUI::DragVector2("Vertex", light.shape[i]); });
			ImGui::PopID();
		}
		ImGui::BeginDisabled(!(light.shape.size() < Light2DComponent::kMaxShapePoints));
		if (ImGui::Button("Add Vertex")) {
			light.shape.push_back({});
			PushEditResult({.valueChanged = true, .editFinished = true}, anyItemActive);
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(light.shape.size() <= 3);
		if (ImGui::Button("Remove Last Vertex")) {
			light.shape.pop_back();
			PushEditResult({.valueChanged = true, .editFinished = true}, anyItemActive);
		}
		ImGui::EndDisabled();
	}
	DrawField(anyItemActive, [&] { return MyGUI::CheckboxField("Use Normal Map", light.useNormalMap); });
	if (light.useNormalMap) {
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Normal Map Distance", light.normalMapDistance, {.minValue = 0.001f}); });
	}
}
