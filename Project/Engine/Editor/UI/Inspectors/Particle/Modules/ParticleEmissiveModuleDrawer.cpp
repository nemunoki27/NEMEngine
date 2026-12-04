#include "ParticleEmissiveModuleDrawer.h"

#include <Engine/Core/Rendering/Particle/Module/Builtin/ParticleEmissiveModule.h>
#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

using namespace Engine;

bool ParticleEmissiveModuleDrawer::Draw(IParticleModule& module) {

	auto* concrete = dynamic_cast<ParticleEmissiveModule*>(&module);
	if (!concrete) {
		return false;
	}
	auto settings = concrete->GetSettings();

	bool changed = MyGUI::Checkbox("Emit Using Current Color", settings.useParticleColor);
	ImGui::BeginDisabled(settings.useParticleColor);
	ImGui::PushID("Color");
	changed |= MyGUI::ColorEdit("Start Color", settings.startColor).valueChanged;
	changed |= MyGUI::ColorEdit("End Color", settings.endColor).valueChanged;
	changed |= ParticleGUI::DrawInterpolationEasing(settings.colorEasingType);
	ImGui::PopID();
	ImGui::EndDisabled();

	ImGui::PushID("Strength");
	changed |= MyGUI::DragFloat("Start Intensity", settings.startIntensity, ParticleGUI::MakeDragSetting(0.0f, 100.0f)).valueChanged;
	changed |= MyGUI::DragFloat("End Intensity", settings.endIntensity, ParticleGUI::MakeDragSetting(0.0f, 100.0f)).valueChanged;
	changed |= ParticleGUI::DrawInterpolationEasing(settings.intensityEasingType);
	ImGui::PopID();
	if (changed) {
		concrete->SetSettings(settings);
	}
	return changed;
}
