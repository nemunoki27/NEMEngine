#include "ParticleTextureDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include "ParticleMaterialResolver.h"
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

bool Engine::ParticleTextureDrawer::HasOverrides(const ParticlePhaseMaterialSettings& settings) {

	return settings.baseColorTexture || !settings.textureOverrides.empty() || !settings.parameters.empty();
}

bool Engine::ParticleTextureDrawer::Draw(const EditorPanelContext& context,
	ParticlePhaseMaterialSettings& settings, AssetID materialID) {

	using namespace ParticleMaterialResolver;
	AssetDatabase* database = context.editorContext->assetDatabase;
	AssetEditSetting editSetting{};
	const bool reload = MaterialParameterEditor::DrawReloadButton(HasOverrides(settings));
	if (reload) settings = {};
	bool changed = reload;
	changed |= MyGUI::AssetReferenceField("Base Color Texture", settings.baseColorTexture,
		database, { AssetType::Texture, AssetType::RenderTexture }, editSetting).valueChanged;
	AssetID normalTexture{};
	if (const auto found = settings.textureOverrides.find("particleNormalTexture"); found != settings.textureOverrides.end()) {
		normalTexture = found->second;
	}
	if (MyGUI::AssetReferenceField("Normal Texture", normalTexture, database,
		{AssetType::Texture, AssetType::RenderTexture}, editSetting).valueChanged) {
		if (normalTexture) settings.textureOverrides["particleNormalTexture"] = normalTexture;
		else settings.textureOverrides.erase("particleNormalTexture");
		changed = true;
	}
	const auto material = LoadMaterialAsset(context, materialID);
	if (!material) {
		Engine::MyGUI::Text("Could not resolve the material.");
		return changed;
	}
	const ShaderReflectionInfo* reflection = FindParticleMaterialReflection(context, *material);
	if (!reflection) {
		Engine::MyGUI::Text("Could not get shader reflection data.");
		return changed;
	}
	// Shaderが公開するTextureだけを名前で対応付ける
	for (const ShaderResourceBinding& texture : CollectMaterialTextures(*reflection, material->usesGraphParameters)) {
		if (texture.name == "particleNormalTexture") continue;
		ImGui::PushID(texture.name.c_str());
		AssetID textureID{};
		if (auto found = settings.textureOverrides.find(texture.name); found != settings.textureOverrides.end()) {
			textureID = found->second;
		}
		if (MyGUI::AssetReferenceField(texture.name.c_str(), textureID, database,
			{ AssetType::Texture, AssetType::RenderTexture }, editSetting).valueChanged) {
			// 空の入力はoverrideを解除し、Materialの値へ戻す
			if (textureID) { settings.textureOverrides[texture.name] = textureID; }
			else { settings.textureOverrides.erase(texture.name); }
			changed = true;
		}
		ImGui::PopID();
	}
	return changed;
}
