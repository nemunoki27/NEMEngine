#include "ParticleWorldModuleDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Particle/Module/Builtin/ParticleWorldModules.h>
#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Common/SceneEntityReferenceFields.h>
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>

using namespace Engine;

namespace {

	// 共有する場と衝突対象のマスクを選ぶ
	bool DrawLayerMask(const EditorPanelContext& context, uint32_t& mask, bool collision = false) {

		return DrawInspectorMask(context, collision ? "Collision Mask" : "Target Collision Types", mask,
			InspectorMaskDomain::Collision).valueChanged;
	}

	// 保存参照を保ちながらHierarchyのEntityで編集する
	bool DrawReference(const EditorPanelContext& context, const char* label, SceneEntityReference& reference) {

		auto* world = context.GetWorld();
		if (!world) return false;
		const auto owner = context.editorState ? context.editorState->selectedEntity : Entity::Null();
		return SceneEntityReferenceFields::Draw(label, *world, owner, reference).valueChanged;
	}

	// 力場の種類と共有範囲を編集する
	bool DrawForce(const EditorPanelContext& context, ParticleForceFieldSettings& settings) {

		bool changed = MyGUI::Checkbox("Use Scene Force Fields", settings.useSceneFields);
		changed |= MyGUI::DragFloat("Strength", settings.strength).valueChanged;
		if (settings.useSceneFields) changed |= DrawLayerMask(context, settings.layerMask);
		if (!settings.useSceneFields) {
			changed |= MyGUI::EnumCombo("Type", settings.type).valueChanged;
			changed |= MyGUI::DragVector3("Center", settings.center).valueChanged;
			changed |= MyGUI::DragVector3("Axis Direction", settings.axis).valueChanged;
			changed |= MyGUI::DragFloat("Range", settings.range, ParticleGUI::MakeDragSetting(0.001f, 100000)).valueChanged;
			changed |= MyGUI::DragFloat("Falloff", settings.falloff, ParticleGUI::MakeDragSetting(0, 16)).valueChanged;
		}
		return changed;
	}

	// 弧長に沿う移動と接線姿勢を編集する
	bool DrawSpline(const EditorPanelContext& context, ParticleSplineMovementSettings& settings) {

		bool changed = DrawReference(context, "Spline", settings.spline);
		changed |= MyGUI::DragFloat("Speed", settings.speed).valueChanged;
		changed |= MyGUI::DragFloat("Start Distance", settings.startDistance).valueChanged;
		changed |= MyGUI::DragFloat("Orbit Radius", settings.orbitRadius, ParticleGUI::MakeDragSetting(0, 10000)).valueChanged;
		changed |= MyGUI::DragFloat("Turns per Unit Distance", settings.orbitTurnsPerMeter).valueChanged;
		changed |= MyGUI::Checkbox(Engine::GetInspectorLabel(Engine::InspectorFieldID::Loop), settings.loop);
		changed |= MyGUI::Checkbox("Align to Tangent", settings.orientToTangent);
		return changed;
	}

	// 移動後に実行する衝突と応答を編集する
	bool DrawCollision(const EditorPanelContext& context, ParticleCollisionSettings& settings) {

		bool changed = MyGUI::Checkbox(Engine::GetInspectorLabel(Engine::InspectorFieldID::Enabled), settings.enabled);
		changed |= MyGUI::Checkbox("CollisionComponent", settings.sceneColliders);
		changed |= MyGUI::Checkbox("Include Triggers", settings.includeTriggers);
		changed |= MyGUI::Checkbox("Plane", settings.plane);
		if (settings.plane) {
			changed |= MyGUI::DragVector3("Plane Normal", settings.planeNormal).valueChanged;
			changed |= MyGUI::DragFloat("Plane Distance", settings.planeDistance).valueChanged;
		}
		changed |= MyGUI::Checkbox("Heightmap", settings.heightmap);
		if (settings.sceneColliders || settings.heightmap) {
			changed |= DrawLayerMask(context, settings.layerMask, settings.sceneColliders);
			if (settings.sceneColliders && settings.heightmap)
				MyGUI::Text("Target Mask", "Use the same collision types for height maps.");
		}
		changed |= MyGUI::Checkbox("Camera Depth", settings.depth);
		if (settings.depth) {
			changed |= DrawReference(context, "Collision Camera", settings.depthCamera);
			Engine::MyGUI::Text("Defaults to the main game camera.");
			changed |= MyGUI::DragFloat("Depth Thickness", settings.depthThickness, ParticleGUI::MakeDragSetting(0.001f, 100)).valueChanged;
		}
		changed |= MyGUI::DragFloat("Particle Radius", settings.radius, ParticleGUI::MakeDragSetting(0, 100)).valueChanged;
		changed |= MyGUI::DragFloat("Bounce", settings.bounce, ParticleGUI::MakeDragSetting(0, 1)).valueChanged;
		changed |= MyGUI::DragFloat(Engine::GetInspectorLabel(Engine::InspectorFieldID::Friction), settings.friction, ParticleGUI::MakeDragSetting(0, 1)).valueChanged;
		changed |= MyGUI::EnumCombo("Response", settings.response).valueChanged;
		return changed;
	}
}

bool ParticleWorldModuleDrawer::Draw(IParticleModule& module) {

	return Draw(module, EditorPanelContext{});
}

bool ParticleWorldModuleDrawer::Draw(IParticleModule& module, const EditorPanelContext& context) {

	bool changed = false;
	if (auto* force = dynamic_cast<ParticleForceFieldModule*>(&module)) {
		auto settings = force->GetSettings();
		changed = DrawForce(context, settings);
		if (changed) force->SetSettings(settings);
	} else if (auto* vector = dynamic_cast<ParticleVectorFieldModule*>(&module)) {
		auto settings = vector->GetSettings();
		changed |= MyGUI::DragFloat("Strength", settings.intensity).valueChanged;
		changed |= MyGUI::DragFloat("Follow", settings.tightness, ParticleGUI::MakeDragSetting(0, 1)).valueChanged;
		changed |= DrawLayerMask(context, settings.layerMask);
		if (changed) vector->SetSettings(settings);
	} else if (auto* spline = dynamic_cast<ParticleSplineMovementModule*>(&module)) {
		auto settings = spline->GetSettings();
		changed = DrawSpline(context, settings);
		if (changed) spline->SetSettings(settings);
	} else if (auto* collision = dynamic_cast<ParticleCollisionModule*>(&module)) {
		auto settings = collision->GetSettings();
		changed = DrawCollision(context, settings);
		if (changed) collision->SetSettings(settings);
	}
	return changed;
}
