#include "ParticleEmitterShapeDrawers.h"

#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

bool Engine::ParticleEmitterShapeDrawers::DrawSphere([[maybe_unused]] ParticleEmitterSettings& settings) {

	bool result = MyGUI::DragFloat("Radius", settings.sphere.radius, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;

	return result;

}

bool Engine::ParticleEmitterShapeDrawers::DrawHemisphere([[maybe_unused]] ParticleEmitterSettings& settings) {

	return MyGUI::DragFloat("Radius", settings.sphere.radius, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;

}

bool Engine::ParticleEmitterShapeDrawers::DrawBox([[maybe_unused]] ParticleEmitterSettings& settings) {

	bool changed = false;
	changed |= MyGUI::DragVector3("Size", settings.box.size, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	changed |= MyGUI::Checkbox("+X Face", settings.box.facePosX);
	changed |= MyGUI::Checkbox("-X Face", settings.box.faceNegX);
	ImGui::Spacing();
	changed |= MyGUI::Checkbox("+Y Face", settings.box.facePosY);
	changed |= MyGUI::Checkbox("-Y Face", settings.box.faceNegY);
	ImGui::Spacing();
	changed |= MyGUI::Checkbox("+Z Face", settings.box.facePosZ);
	changed |= MyGUI::Checkbox("-Z Face", settings.box.faceNegZ);
	return changed;

}

bool Engine::ParticleEmitterShapeDrawers::DrawTorus([[maybe_unused]] ParticleEmitterSettings& settings) {

	bool changed = false;
	changed |= MyGUI::DragFloat("Major Radius", settings.torus.radius, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	changed |= MyGUI::DragFloat("Tube Radius", settings.torus.thickness, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	return changed;

}

bool Engine::ParticleEmitterShapeDrawers::DrawCircle([[maybe_unused]] ParticleEmitterSettings& settings) {

	ParticleEmitterCircleParams& circle = settings.circle;
	bool changed = false;
	changed |= MyGUI::DragFloat("Radius", circle.radius, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	changed |= MyGUI::DragFloat("Min Angle", circle.angleMin, ParticleGUI::MakeDragSetting(-360.0f, 360.0f, 0.5f)).valueChanged;
	changed |= MyGUI::DragFloat("Max Angle", circle.angleMax, ParticleGUI::MakeDragSetting(-360.0f, 360.0f, 0.5f)).valueChanged;
	changed |= MyGUI::Checkbox("Clockwise", circle.clockwise);

	changed |= MyGUI::EnumCombo("Emission Mode", circle.spawnMode).valueChanged;
	if (circle.spawnMode == ParticleEmitterSpawnMode::Progressive) {
		changed |= MyGUI::DragFloat("Step Angle", circle.stepAngle, ParticleGUI::MakeDragSetting(0.0f, 360.0f, 0.5f)).valueChanged;
	}

	changed |= MyGUI::EnumCombo("Velocity Direction", circle.velocityMode).valueChanged;
	if (circle.velocityMode == ParticleEmitterVelocityMode::NextPoint) {
		changed |= MyGUI::Checkbox("Keep Direction on Return", circle.usePrevSegmentDirectionOnWrap);
	}
	return changed;

}

bool Engine::ParticleEmitterShapeDrawers::DrawCone([[maybe_unused]] ParticleEmitterSettings& settings) {

	bool changed = false;
	changed |= MyGUI::DragFloat("Spread Angle", settings.cone.angle, ParticleGUI::MakeDragSetting(0.0f, 89.0f, 0.5f)).valueChanged;
	changed |= MyGUI::DragFloat("Base Radius", settings.cone.radius, ParticleGUI::MakeDragSetting(0.0f, 10000.0f)).valueChanged;
	return changed;

}

bool Engine::ParticleEmitterShapeDrawers::DrawPoint([[maybe_unused]] ParticleEmitterSettings& settings) {

	bool result = MyGUI::DragVector3("Launch Direction", settings.point.direction, ParticleGUI::MakeDragSetting(-1.0f, 1.0f)).valueChanged;;
	return result;

}

bool Engine::ParticleEmitterShapeDrawers::DrawRect([[maybe_unused]] ParticleEmitterSettings& settings) {

	bool changed = false;
	changed |= MyGUI::DragVector2("Size", settings.rect.size, ParticleGUI::MakeDragSetting(0.0f, 100000.0f)).valueChanged;
	changed |= MyGUI::Checkbox("+X Edge", settings.rect.edgePosX);
	ImGui::SameLine();
	changed |= MyGUI::Checkbox("-X Edge", settings.rect.edgeNegX);
	changed |= MyGUI::Checkbox("+Y Edge", settings.rect.edgePosY);
	ImGui::SameLine();
	changed |= MyGUI::Checkbox("-Y Edge", settings.rect.edgeNegY);
	return changed;

}

bool Engine::ParticleEmitterShapeDrawers::DrawCone2D([[maybe_unused]] ParticleEmitterSettings& settings) {

	bool changed = false;
	changed |= MyGUI::DragFloat("Spread Angle", settings.cone.angle, ParticleGUI::MakeDragSetting(0.0f, 89.0f, 0.5f)).valueChanged;
	changed |= MyGUI::DragFloat("Base Radius", settings.cone.radius, ParticleGUI::MakeDragSetting(0.0f, 100000.0f)).valueChanged;
	return changed;

}
