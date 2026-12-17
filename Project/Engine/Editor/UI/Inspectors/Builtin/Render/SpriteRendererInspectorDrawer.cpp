#include "SpriteRendererInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Rendering/Textures/RuntimeTextureResolver.h>

//============================================================================
//	SpriteRendererInspectorDrawer internal
//============================================================================
namespace {

	const std::string kBaseColorTextureParameter(Engine::MaterialParameterNames::BaseColorTexture);

	// 設定中テクスチャの実サイズを取得する
	bool TryResolveTextureSize(const Engine::EditorPanelContext& context,
		Engine::AssetID textureID, Engine::Vector2& outSize) {

		if (!context.graphicsCore || !context.editorContext) {
			return false;
		}
		return Engine::RuntimeTextureResolver::TryResolveSourceSize(
			*context.graphicsCore, context.editorContext->assetDatabase, textureID, outSize);
	}
}

//============================================================================
//	SpriteRendererInspectorDrawer classMethods
//============================================================================
void Engine::SpriteRendererInspectorDrawer::DrawFields(const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	// ドラフトコンポーネントを参照
	auto& draft = GetDraft();
	InspectorDrawerCommon::DrawCommonRenderFields(
		[&](auto&& field) { DrawField(anyItemActive, field); }, draft.layer, draft.order);

	//============================================================================
	//	アセットファイル
	//============================================================================
	{
		DrawField(anyItemActive, [&]() {
			AssetEditSetting setting{};
			setting.defaultAssetID = InspectorDrawerCommon::ResolveDefaultMaterial(context, DefaultMaterialSlot::Sprite);
			return MyGUI::AssetReferenceField("Material", draft.material,
				context.editorContext->assetDatabase, { AssetType::Material }, setting);
			});
	}
	//============================================================================
	//	スプライト見た目パラメータ
	//============================================================================
	{
		const AssetID defaultMaterialID = InspectorDrawerCommon::ResolveDefaultMaterial(context, DefaultMaterialSlot::Sprite);
		PushEditResult(materialParameterDrawer_.DrawOverrides(context, draft.material, defaultMaterialID,
			draft.materialOverrides, draft.materialInstance), anyItemActive);
		const AssetID baseColorTexture = materialParameterDrawer_.ResolveTextureParameter(context,
			draft.material, defaultMaterialID, draft.materialInstance, draft.materialOverrides.parameters, kBaseColorTextureParameter);

		DrawField(anyItemActive, [&]() {
			PropertyRowButton button{ "Re Resolution", static_cast<bool>(baseColorTexture) };
			auto result = MyGUI::DragVector2("Size", draft.size,
				{ .dragSpeed = 0.1f, .minValue = 0.0f, .maxValue = 100000.0f }, &button);
			Vector2 textureSize;
			if (button.pressed && TryResolveTextureSize(context, baseColorTexture, textureSize) &&
				draft.size != textureSize) {
				draft.size = textureSize;
				result.valueChanged = true;
				result.editFinished = true;
			}
			return result;
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragVector2("Pivot", draft.pivot,
				{ .dragSpeed = 0.01f, .minValue = -1.0f, .maxValue = 1.0f });
			});
	}
}
