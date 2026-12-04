#include "MeshFilterInspectorDrawer.h"
#include "PrimitiveMeshShapeFields.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Commands/Core/CompositeEditorCommand.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Core/Rendering/Meshes/MeshSubMeshAuthoring.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <utility>

namespace {

	bool ApplyMeshSource(const Engine::EditorPanelContext& context, Engine::ECSWorld& world,
		const Engine::Entity& entity, const Engine::MeshFilterComponent& next) {

		using namespace Engine;
		const auto& current = world.GetComponent<MeshFilterComponent>(entity);
		const auto* renderer = std::as_const(world).TryGetComponent<MeshRendererComponent>(entity);
		std::vector<SubMeshMaterial> subMeshes;
		if (renderer) {
			const AssetID mesh = next.procedural ? MakeProceduralMeshID(next.shape) : next.sharedMesh;
			MeshSubMeshAuthoring::SyncComponent(context.editorContext->assetDatabase, mesh, subMeshes, false);
		}
		if (context.IsPlaying()) {
			world.GetComponent<MeshFilterComponent>(entity) = next;
			world.MarkComponentModified<MeshFilterComponent>(entity);
			if (renderer) SetMeshSubMeshes(world, entity, subMeshes);
			return true;
		}
		std::vector<std::unique_ptr<IEditorCommand>> edits;
		edits.push_back(std::make_unique<SetSerializedComponentCommand>(entity, "MeshFilter",
			nlohmann::json(current), nlohmann::json(next)));
		if (renderer) {
			nlohmann::json before, after;
			SerializeMeshRenderer(*renderer, GetMeshSubMeshes(std::as_const(world), entity), before);
			SerializeMeshRenderer(*renderer, subMeshes, after);
			if (before != after) edits.push_back(std::make_unique<SetSerializedComponentCommand>(entity, "MeshRenderer", before, after));
		}
		return context.host->ExecuteEditorCommand(std::make_unique<CompositeEditorCommand>(std::move(edits)));
	}
}

void Engine::MeshFilterInspectorDrawer::DrawFields(const EditorPanelContext& context,
	ECSWorld& world, const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	MeshFilterComponent source = draft;
	const auto procedural = InspectorDrawerCommon::DrawCheckboxField("Generate Shape", source.procedural);
	if (procedural.valueChanged) {
		if (ApplyMeshSource(context, world, entity, source)) draft = source;
		return;
	}
	if (!draft.procedural) {
		const auto sharedMesh = MyGUI::AssetReferenceField("Shared Mesh", source.sharedMesh,
			context.editorContext->assetDatabase, {AssetType::Mesh});
		if (sharedMesh.valueChanged && ApplyMeshSource(context, world, entity, source)) draft = source;
		return;
	}
	DrawField(anyItemActive, [&] { return InspectorDrawerCommon::DrawEnumComboField("Shape", draft.shape.type); });
	PrimitiveMeshShapeFields::DrawParameters(draft.shape, [&](auto&& field) { DrawField(anyItemActive, field); });
}
