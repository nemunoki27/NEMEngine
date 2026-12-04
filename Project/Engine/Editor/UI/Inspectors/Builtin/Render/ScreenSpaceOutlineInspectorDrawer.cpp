#include "ScreenSpaceOutlineInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Rendering/Renderer/Outline/ScreenSpaceOutlineConstants.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/SpriteRendererComponent.h>

//============================================================================
//	ScreenSpaceOutlineInspectorDrawer classMethods
//============================================================================
void Engine::ScreenSpaceOutlineInspectorDrawer::DrawFields(
	[[maybe_unused]] const EditorPanelContext& context,
	ECSWorld& world, const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();

	DrawField(anyItemActive, [&]() {
		return MyGUI::ColorEdit("Color", draft.color);
		});
	DrawField(anyItemActive, [&]() {
		FloatEditSetting setting{};
		// 幅は[0,上限px]に固定する、巨大値はDilationのGPU Hang原因になる
		setting.minValue = 0.0f;
		setting.maxValue = static_cast<float>(kMaxScreenSpaceOutlineRadiusPixels);
		setting.dragSpeed = 0.1f;
		return MyGUI::DragFloat("Width (px)", draft.widthPixels, setting);
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragInt("Priority", draft.priority);
		});
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawEnumComboField("Display Mode", draft.visibilityMode);
		});
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawEnumComboField("Region Mode", draft.regionMode);
		});
	const PrimitiveRendererComponent* primitive =
		world.TryGetComponent<PrimitiveRendererComponent>(entity);
	const bool supportsAlphaSource =
		world.TryGetComponent<SpriteRendererComponent>(entity) != nullptr ||
		(primitive && IsPrimitiveScreen2D(*primitive));
	if (supportsAlphaSource) {
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawEnumComboField("Alpha Source", draft.alphaSource);
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat(Engine::GetInspectorLabel(Engine::InspectorFieldID::AlphaThreshold), draft.alphaThreshold,
				{ .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f });
			});
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawEnumComboField("UI Overlap", draft.uiOcclusionMode);
			});
	}
}
