#include "ParticlePendulumMovementModuleDrawer.h"

#include <Engine/Core/Rendering/Particle/Module/Builtin/ParticlePendulumMovementModule.h>
#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

using namespace Engine;

bool ParticlePendulumMovementModuleDrawer::Draw(IParticleModule& module) {

	auto* concrete = dynamic_cast<ParticlePendulumMovementModule*>(&module);
	if (!concrete) {
		return false;
	}
	auto settings = concrete->GetSettings();

	bool changed = false;
	changed |= ParticleFloatAnimationDrawer::Draw(
		"Pendulum Length", "Length", "Start Length", "End Length", settings.length, lengthState_, 0.0f, 10000.0f);
	changed |= ParticleFloatAnimationDrawer::Draw(
		"Max Swing Angle", "MaxAngle", "Start Angle", "End Angle", settings.maxAngle, maxAngleState_, 0.0f, 180.0f);
	changed |= ParticleFloatAnimationDrawer::Draw(
		"Oscillation Count", "Cycles", "Start Count", "End Count", settings.cycles, cyclesState_, 0.0f, 1000.0f);

	if (MyGUI::CollapsingHeader("Path", false)) {

		ImGui::Indent();
		changed |= MyGUI::DragFloat(
			"Pendulum Plane Angle", settings.planeAngle,
			ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f)).valueChanged;
		changed |= MyGUI::DragFloat(
			"Start Phase", settings.startPhase,
			ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f)).valueChanged;
		changed |= MyGUI::DragFloat(
			"Phase Offset per Particle", settings.particlePhaseOffset,
			ParticleGUI::MakeDragSetting(-360.0f, 360.0f)).valueChanged;
		changed |= MyGUI::DragFloat(
			"Arc Strength", settings.arcStrength,
			ParticleGUI::MakeDragSetting(-1.0f, 1.0f)).valueChanged;
		changed |= MyGUI::Checkbox("Reverse Direction", settings.reverse);
		ImGui::Unindent();
	}
	if (changed) {
		concrete->SetSettings(settings);
	}
	return changed;

}
