#include "SkyboxRendererInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

//============================================================================
//	SkyboxRendererInspectorDrawer classMethods
//============================================================================
void Engine::SkyboxRendererInspectorDrawer::DrawFields(const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();


	DrawField(anyItemActive, [&]() {
		AssetEditSetting setting;
		setting.acceptAsset = [&](AssetID id) {
			const auto* material = context.renderPipeline ? context.renderPipeline->GetRenderAssetLibrary().LoadMaterial(id) : nullptr;
			return material && material->domain == MaterialDomain::Skybox;
		};
		return MyGUI::AssetReferenceField("Material", draft.material, context.editorContext->assetDatabase,
			{ AssetType::Material }, setting);
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("IBL Intensity", draft.iblIntensity, { .dragSpeed = 0.01f, .minValue = 0.0f });
		});
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField("Physical Ambient Lighting", draft.physicalEnvironmentEnabled);
		});
}
