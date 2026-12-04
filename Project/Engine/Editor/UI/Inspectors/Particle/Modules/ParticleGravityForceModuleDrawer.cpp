#include "ParticleGravityForceModuleDrawer.h"

#include <Engine/Core/Rendering/Particle/Module/Builtin/ParticleGravityForceModule.h>
#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

using namespace Engine;

bool ParticleGravityForceModuleDrawer::Draw(IParticleModule& module) {

	auto* concrete = dynamic_cast<ParticleGravityForceModule*>(&module);
	if (!concrete) {
		return false;
	}
	auto settings = concrete->GetSettings();

	bool changed = false;
	changed |= MyGUI::DragVector3("Gravity", settings.gravity, ParticleGUI::MakeDragSetting(-1000.0f, 1000.0f)).valueChanged;
	changed |= MyGUI::Checkbox("Bounce on Ground", settings.reflectGround);
	if (settings.reflectGround) {

		changed |= MyGUI::DragFloat("Ground Height", settings.reflectGroundY, ParticleGUI::MakeDragSetting(-10000.0f, 10000.0f)).valueChanged;
		changed |= MyGUI::DragFloat("Restitution", settings.restitution, ParticleGUI::MakeDragSetting(0.0f, 1.0f, 0.005f)).valueChanged;
	}
	if (changed) {
		concrete->SetSettings(settings);
	}
	return changed;
}
