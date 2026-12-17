#include "DecalProjectorInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>

void Engine::DecalProjectorInspectorDrawer::DrawFields(const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	const AssetID defaultMaterial = InspectorDrawerCommon::ResolveDefaultMaterial(context, DefaultMaterialSlot::Decal);
	AssetEditSetting materialSetting{};
	materialSetting.defaultAssetID = defaultMaterial;
	materialSetting.acceptAsset = [&](AssetID id) {
		const auto* material = context.renderPipeline ? context.renderPipeline->GetRenderAssetLibrary().LoadMaterial(id) : nullptr;
		return material && material->domain == MaterialDomain::Decal;
	};
	DrawField(anyItemActive, [&]() {
		return MyGUI::AssetReferenceField("Material", draft.material,
			context.editorContext->assetDatabase, {AssetType::Material}, materialSetting);
	});
	PushEditResult(materialParameterDrawer_.DrawOverrides(context, draft.material,
		defaultMaterial, draft.materialOverrides, draft.materialInstance), anyItemActive);
	DrawField(anyItemActive, [&]() {
		const auto id = InspectorFieldID::ReceiverLayer;
		return DrawInspectorMask(context, GetInspectorLabel(id), draft.receiverRenderingLayerMask,
			InspectorMaskDomain::Rendering, GetInspectorFieldKey(id));
	});
	// 寸法とPivotは親Transformのローカル空間で指定する
	DrawField(anyItemActive, [&]() { return MyGUI::DragVector3("Size and Depth", draft.size, {.minValue = 0.001f}); });
	DrawField(anyItemActive, [&]() { return MyGUI::DragVector3("Center Offset", draft.pivot); });
	DrawField(anyItemActive, [&]() { return MyGUI::DragInt("Overlap Order", draft.sortOrder); });
	DrawField(anyItemActive, [&]() { return MyGUI::DragFloat("Render Distance", draft.drawDistance, {.minValue = 0.0f}); });
	DrawField(anyItemActive, [&]() { return MyGUI::DragFloat("Distance Fade Start", draft.fadeScale, {.minValue = 0.0f, .maxValue = 1.0f}); });
	DrawField(anyItemActive, [&]() { return MyGUI::DragFloat("Angle Fade Start", draft.startAngleFade, {.minValue = 0.0f, .maxValue = 89.9f}); });
	DrawField(anyItemActive, [&]() { return MyGUI::DragFloat("Angle Fade End", draft.endAngleFade, {.minValue = 0.01f, .maxValue = 90.0f}); });

}
