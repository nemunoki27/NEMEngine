#include "ParticleCubeShapeDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

//============================================================================
//	ParticleCubeShapeDrawer classMethods
//============================================================================
bool Engine::ParticleCubeShapeDrawer::DrawImGui(ParticleSystemSettings& group) const {

	return MyGUI::DragVector3("Size", group.cube.size, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
}
