#include "ParticleSurfaceDrawer.h"

//============================================================================
//	include
//============================================================================
#include "GUI/ParticleGUIHelpers.h"
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

bool Engine::ParticleSurfaceDrawer::Draw(const EditorPanelContext& context, ParticleSurfaceSettings& settings) {

	using ParticleGUI::MakeDragSetting;
	ImGui::SeparatorText("Front Face");
	bool changed = MyGUI::Checkbox("Depth Fade", settings.softParticles);
	if (settings.softParticles) {
		changed |= MyGUI::DragFloat("Fade Distance", settings.softDistance, MakeDragSetting(0.0001f, 10000.0f)).valueChanged;
	}
	changed |= MyGUI::Checkbox("Receive Lighting", settings.lit);
	if (settings.lit) {
		changed |= MyGUI::Checkbox("Receive Shadows", settings.receiveShadows);
		changed |= MyGUI::Checkbox("Receive Ambient Light", settings.receiveIBL);
		AssetEditSetting edit;
		changed |= MyGUI::AssetReferenceField("Normal Texture", settings.normalTexture,
			context.editorContext->assetDatabase, {AssetType::Texture, AssetType::RenderTexture}, edit).valueChanged;
		changed |= MyGUI::DragFloat("Normal Strength", settings.normalScale, MakeDragSetting(0.0f, 10.0f)).valueChanged;
		changed |= MyGUI::DragFloat("Metallic", settings.metallic, MakeDragSetting(0.0f, 1.0f)).valueChanged;
		changed |= MyGUI::DragFloat("Roughness", settings.roughness, MakeDragSetting(0.04f, 1.0f)).valueChanged;
	}
	return changed;
}
