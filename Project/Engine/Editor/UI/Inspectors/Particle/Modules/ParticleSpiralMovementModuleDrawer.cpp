#include "ParticleSpiralMovementModuleDrawer.h"

#include <Engine/Core/Rendering/Particle/Module/Builtin/ParticleSpiralMovementModule.h>
#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

using namespace Engine;

bool ParticleSpiralMovementModuleDrawer::Draw(IParticleModule& module) {

	auto* concrete = dynamic_cast<ParticleSpiralMovementModule*>(&module);
	if (!concrete) {
		return false;
	}
	auto settings = concrete->GetSettings();

	bool changed = false;
	changed |= ParticleFloatAnimationDrawer::Draw(
		"Vortex Radius", "Radius", "Start Radius", "End Radius", settings.radius, radiusState_, 0.0f, 10000.0f);
	changed |= ParticleFloatAnimationDrawer::Draw(
		"Spiral Turns", "Turns", "Start Turns", "End Turns", settings.turns, turnsState_, 0.0f, 1000.0f);

	if (MyGUI::CollapsingHeader("Angle", false)) {

		ImGui::Indent();
		changed |= MyGUI::DragFloat(
			"Start Angle", settings.startAngle, ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f)).valueChanged;
		changed |= MyGUI::DragFloat(
			"Angle Offset per Particle", settings.particleAngleOffset,
			ParticleGUI::MakeDragSetting(-360.0f, 360.0f)).valueChanged;
		changed |= MyGUI::Checkbox("Reverse Rotation", settings.reverse);
		ImGui::Unindent();
	}
	if (changed) {
		concrete->SetSettings(settings);
	}
	return changed;

}
