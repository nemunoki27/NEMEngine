#include "InvertedHullOutlineInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

//============================================================================
//	InvertedHullOutlineInspectorDrawer classMethods
//============================================================================
void Engine::InvertedHullOutlineInspectorDrawer::DrawFields(const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();

	//============================================================================
	//	基本設定
	//============================================================================
	{
		DrawField(anyItemActive, [&]() {
			return MyGUI::ColorEdit("Color", draft.color);
			});

		// ScreenPixelsのときは単位がpxであることをラベルで示す
		const bool screenPixels = draft.widthMode == OutlineWidthMode::ScreenPixels;
		DrawField(anyItemActive, [&]() {
			FloatEditSetting setting{};
			// 幅は負値を許容しない
			setting.minValue = 0.0f;
			setting.dragSpeed = screenPixels ? 0.1f : 0.001f;
			return MyGUI::DragFloat(screenPixels ? "Expansion Width (px)" : "Expansion Width", draft.width, setting);
			});
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawEnumComboField("Width Mode", draft.widthMode);
			});
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawEnumComboField("Expansion Mode", draft.expansionMode);
			});
		DrawField(anyItemActive, [&]() {
			FloatEditSetting setting{};
			setting.dragSpeed = 0.001f;
			return MyGUI::DragFloat("Camera Z Offset", draft.cameraZOffset, setting);
			});
	}
	//============================================================================
	//	テクスチャ設定
	//============================================================================
	{
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField("Use Baked Normals", draft.useBakedNormal);
			});
		DrawField(anyItemActive, [&]() {
			AssetEditSetting setting{};
			setting.graphicsCore = context.graphicsCore;
			return MyGUI::AssetReferenceField("Baked Normal Texture", draft.bakedNormalTexture,
				context.editorContext->assetDatabase, { AssetType::Texture }, setting);
			});
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField("Use Width Mask", draft.useOutlineSampler);
			});
		DrawField(anyItemActive, [&]() {
			AssetEditSetting setting{};
			setting.graphicsCore = context.graphicsCore;
			return MyGUI::AssetReferenceField("Width Mask Texture", draft.outlineSamplerTexture,
				context.editorContext->assetDatabase, { AssetType::Texture }, setting);
			});
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField(
				"Use Material Opacity", draft.respectMaterialSurface);
			});
		if (draft.respectMaterialSurface) {
			DrawField(anyItemActive, [&]() {
				return MyGUI::DragFloat(Engine::GetInspectorLabel(Engine::InspectorFieldID::AlphaThreshold), draft.alphaThreshold,
					{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 1.0f });
				});
		}
	}
	//============================================================================
	//	ステンシル設定
	//============================================================================
	{
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField("Stencil Suppression", draft.useStencil);
			});
	}
}
