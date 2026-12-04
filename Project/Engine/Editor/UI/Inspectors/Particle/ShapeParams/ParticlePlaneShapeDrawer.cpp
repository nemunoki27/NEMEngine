#include "ParticlePlaneShapeDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

//============================================================================
//	ParticlePlaneShapeDrawer classMethods
//============================================================================
bool Engine::ParticlePlaneShapeDrawer::DrawImGui(ParticleSystemSettings& group) const {

	bool changed = false;
	changed |= MyGUI::EnumCombo("Surface Type", group.plane.axis).valueChanged;
	changed |= MyGUI::DragVector2("Size", group.plane.size, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	return changed;
}
