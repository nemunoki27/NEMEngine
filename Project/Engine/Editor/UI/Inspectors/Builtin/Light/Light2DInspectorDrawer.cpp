#include "Light2DInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>

void Engine::Light2DInspectorDrawer::DrawFields(const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& light = GetDraft();
	DrawField(anyItemActive, [&] { return MyGUI::CheckboxField("有効", light.enabled); });
	DrawField(anyItemActive, [&] { return MyGUI::EnumCombo("種類", light.type); });
	DrawField(anyItemActive, [&] { return MyGUI::ColorEdit("色", light.color); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("強度", light.intensity, {.dragSpeed = 0.05f, .minValue = 0.0f}); });
	DrawField(anyItemActive, [&] { return InspectorDrawerCommon::DrawLayerMaskField(context, "照射対象レイヤー", light.renderingLayerMask); });
	DrawField(anyItemActive, [&] { return MyGUI::EnumCombo("ブレンドスタイル", light.blend); });
	if (light.type == Light2DType::Global) return;

	DrawField(anyItemActive, [&] { return MyGUI::EnumCombo("重なり方", light.overlap); });
	DrawField(anyItemActive, [&] { return MyGUI::DragInt("描画順", light.order); });
	if (light.type == Light2DType::Spot) {
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("内側半径", light.innerRadius, {.minValue = 0.0f}); });
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("外側半径", light.outerRadius, {.minValue = 0.001f}); });
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("内側角度", light.innerAngle, {.minValue = 0.0f, .maxValue = 360.0f}); });
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("外側角度", light.outerAngle, {.minValue = 0.0f, .maxValue = 360.0f}); });
	}
	if (light.type == Light2DType::Freeform || light.type == Light2DType::Spot) {
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("減衰", light.falloff, {.dragSpeed = 0.01f, .minValue = 0.0f}); });
	}
	if (light.type == Light2DType::Sprite) {
		DrawField(anyItemActive, [&] { return MyGUI::AssetReferenceField("テクスチャ", light.spriteTexture,
			context.editorContext->assetDatabase, {AssetType::Texture}); });
		DrawField(anyItemActive, [&] { return MyGUI::DragVector2("大きさ", light.spriteSize, {.minValue = 0.001f}); });
	}
	if (light.type == Light2DType::Freeform) {
		for (size_t i = 0; i < light.shape.size(); ++i) {
			ImGui::PushID(static_cast<int>(i));
			DrawField(anyItemActive, [&] { return MyGUI::DragVector2("頂点", light.shape[i]); });
			ImGui::PopID();
		}
		ImGui::BeginDisabled(!(light.shape.size() < Light2DComponent::kMaxShapePoints));
		if (ImGui::Button("頂点を追加")) {
			light.shape.push_back({});
			PushEditResult({.valueChanged = true, .editFinished = true}, anyItemActive);
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(light.shape.size() <= 3);
		if (ImGui::Button("末尾の頂点を削除")) {
			light.shape.pop_back();
			PushEditResult({.valueChanged = true, .editFinished = true}, anyItemActive);
		}
		ImGui::EndDisabled();
	}
	DrawField(anyItemActive, [&] { return MyGUI::CheckboxField("法線マップを使用", light.useNormalMap); });
	if (light.useNormalMap) {
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("法線マップとの距離", light.normalMapDistance, {.minValue = 0.001f}); });
	}
}
