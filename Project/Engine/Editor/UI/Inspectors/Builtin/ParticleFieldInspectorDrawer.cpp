#include "ParticleFieldInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

using namespace Engine;

void ForceFieldInspectorDrawer::DrawFields([[maybe_unused]] const EditorPanelContext& context, [[maybe_unused]] ECSWorld& world,
	[[maybe_unused]] const Entity& entity, bool& active) {

	auto& draft = GetDraft();
	DrawField(active, [&]() { return MyGUI::EnumCombo("Type", draft.type); });
	DrawField(active, [&]() { return MyGUI::DragVector3("Axis Direction", draft.axis); });
	DrawField(active, [&]() { return MyGUI::DragFloat("Strength", draft.strength); });
	DrawField(active, [&]() { return MyGUI::EnumCombo("Shape", draft.shape); });
	if (draft.shape == ParticleFieldShape::Sphere) {
		DrawField(active, [&]() { return MyGUI::DragFloat("Radius", draft.range, ParticleGUI::MakeDragSetting(0.001f, 100000)); });
	} else {
		DrawField(active, [&]() { return MyGUI::DragVector3("Size", draft.size, ParticleGUI::MakeDragSetting(0.001f, 100000)); });
	}
	DrawField(active, [&]() { return MyGUI::DragFloat("Falloff", draft.falloff, ParticleGUI::MakeDragSetting(0, 16)); });
}

void VectorFieldInspectorDrawer::DrawFields(const EditorPanelContext& context, [[maybe_unused]] ECSWorld& world,
	[[maybe_unused]] const Entity& entity, bool& active) {

	auto& draft = GetDraft();
	DrawField(active, [&]() { return MyGUI::EnumCombo("Type", draft.preset); });
	if (draft.preset == ParticleVectorFieldPreset::Asset) DrawField(active, [&]() {
		return MyGUI::AssetReferenceField("FGA", draft.field, context.editorContext->assetDatabase, {AssetType::DefaultAsset});
	});
	DrawField(active, [&]() { return MyGUI::EnumCombo("Shape", draft.shape); });
	if (draft.shape == ParticleFieldShape::Sphere) {
		DrawField(active, [&]() { return MyGUI::DragFloat("Radius", draft.range, ParticleGUI::MakeDragSetting(0.001f, 100000)); });
	} else {
		DrawField(active, [&]() { return MyGUI::DragVector3("Size", draft.size, ParticleGUI::MakeDragSetting(0.001f, 100000)); });
	}
	DrawField(active, [&]() { return MyGUI::DragFloat("Strength", draft.intensity); });
	DrawField(active, [&]() { return MyGUI::DragFloat("Follow", draft.tightness, ParticleGUI::MakeDragSetting(0, 1)); });
}

void HeightmapColliderInspectorDrawer::DrawFields(const EditorPanelContext& context, [[maybe_unused]] ECSWorld& world,
	[[maybe_unused]] const Entity& entity, bool& active) {

	auto& draft = GetDraft();
	DrawField(active, [&]() { return MyGUI::AssetReferenceField("Height Map", draft.heightmap,
		context.editorContext->assetDatabase, {AssetType::Texture}); });
	DrawField(active, [&]() { return MyGUI::DragVector3("Range and Height", draft.size, ParticleGUI::MakeDragSetting(0.001f, 100000)); });
}
