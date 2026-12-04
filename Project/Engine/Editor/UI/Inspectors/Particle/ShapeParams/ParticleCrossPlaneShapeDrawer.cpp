#include "ParticleCrossPlaneShapeDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

//============================================================================
//	ParticleCrossPlaneShapeDrawer classMethods
//============================================================================
bool Engine::ParticleCrossPlaneShapeDrawer::DrawImGui(ParticleSystemSettings& group) const {

	bool changed = false;
	changed |= MyGUI::DragVector2("Size", group.crossPlane.size, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	changed |= MyGUI::DragInt("Plane Count", group.crossPlane.planeCount).valueChanged;
	return changed;
}
