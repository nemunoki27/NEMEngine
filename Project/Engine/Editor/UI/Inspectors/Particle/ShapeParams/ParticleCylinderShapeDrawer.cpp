#include "ParticleCylinderShapeDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

//============================================================================
//	ParticleCylinderShapeDrawer classMethods
//============================================================================
bool Engine::ParticleCylinderShapeDrawer::DrawImGui(ParticleSystemSettings& group) const {

	bool changed = false;
	changed |= MyGUI::DragFloat("Top Radius", group.cylinder.topRadius, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	changed |= MyGUI::DragFloat("Middle Radius", group.cylinder.centerRadius, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	changed |= MyGUI::DragFloat("Bottom Radius", group.cylinder.bottomRadius, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	changed |= MyGUI::DragFloat("Top Weight", group.cylinder.topRadiusWeight, ParticleGUI::MakeDragSetting(0.0f, 1.0f)).valueChanged;
	changed |= MyGUI::DragFloat("Bottom Weight", group.cylinder.bottomRadiusWeight, ParticleGUI::MakeDragSetting(0.0f, 1.0f)).valueChanged;
	changed |= MyGUI::ColorEdit("Top Color", group.cylinder.topColor).valueChanged;
	changed |= MyGUI::ColorEdit("Middle Color", group.cylinder.centerColor).valueChanged;
	changed |= MyGUI::ColorEdit("Bottom Color", group.cylinder.bottomColor).valueChanged;
	changed |= MyGUI::DragFloat("Height", group.cylinder.height, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	changed |= MyGUI::DragFloat("Sweep Angle", group.cylinder.maxAngle, ParticleGUI::MakeDragSetting(0.0f, 360.0f, 0.5f)).valueChanged;
	changed |= MyGUI::DragInt("Radial Segments", group.cylinder.radialDivide,
		{ .minValue = 3,.maxValue = kMaxPrimitiveDivide }).valueChanged;
	changed |= MyGUI::DragInt("Height Segments", group.cylinder.heightDivide,
		{ .minValue = 2,.maxValue = kMaxPrimitiveDivide }).valueChanged;
	changed |= MyGUI::EnumCombo("Caps", group.cylinder.cap).valueChanged;
	changed |= MyGUI::EnumCombo("UV Mode", group.cylinder.uvMode).valueChanged;
	return changed;
}
