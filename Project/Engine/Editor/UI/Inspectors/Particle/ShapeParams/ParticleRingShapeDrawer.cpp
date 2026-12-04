#include "ParticleRingShapeDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

//============================================================================
//	ParticleRingShapeDrawer classMethods
//============================================================================
bool Engine::ParticleRingShapeDrawer::DrawImGui(ParticleSystemSettings& group) const {

	bool changed = false;
	changed |= MyGUI::DragFloat("Outer Radius", group.ring.outerRadius, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	changed |= MyGUI::DragFloat("Inner Radius", group.ring.innerRadius, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	changed |= MyGUI::DragFloat("Start Angle", group.ring.startAngle, ParticleGUI::MakeDragSetting(0.0f, 360.0f, 0.5f)).valueChanged;
	changed |= MyGUI::DragFloat("End Angle", group.ring.endAngle, ParticleGUI::MakeDragSetting(0.0f, 360.0f, 0.5f)).valueChanged;
	changed |= MyGUI::DragInt("Subdivisions", group.ring.divide).valueChanged;
	return changed;
}
