#include "ParticleSourceDrawer.h"
#include <Engine/Editor/UI/Common/SceneEntityReferenceFields.h>

//============================================================================
//	include
//============================================================================
#include "GUI/ParticleGUIHelpers.h"
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Components/Scene/NameComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/Components/Camera/CameraComponent.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <algorithm>

using namespace Engine;

namespace {

	// 既存の保存参照を保ちながらScene内の候補を選ぶ
	template <typename Component>
	bool DrawReference(const EditorPanelContext& context, const char* label, SceneEntityReference& reference) {

		auto* world = context.GetWorld();
		if (!world) return false;
		const auto owner = context.editorState ? context.editorState->selectedEntity : Entity::Null();
		EntityEditSetting setting;
		setting.acceptEntity = [](ECSWorld& source, Entity target) { return source.HasComponent<Component>(target); };
		setting.rejectReason = "A required component is missing.";
		return SceneEntityReferenceFields::Draw(label, *world, owner, reference, setting).valueChanged;
	}

	// 空の配列は全SubMeshを意味する
	bool DrawSubMeshes(std::vector<uint32_t>& subMeshes) {

		bool changed = false;
		Engine::MyGUI::Text("Leave this empty to emit from the whole mesh.");
		for (size_t i = 0; i < subMeshes.size(); ++i) {
			ImGui::PushID(static_cast<int32_t>(i));
			int32_t value = static_cast<int32_t>(subMeshes[i]);
			if (MyGUI::DragInt("SubMesh", value).valueChanged) { subMeshes[i] = static_cast<uint32_t>((std::max)(0, value)); changed = true; }
			ImGui::SameLine();
			if (ImGui::SmallButton("Delete")) {
				subMeshes.erase(subMeshes.begin() + i);
				changed = true;
				ImGui::PopID();
				break;
			}
			ImGui::PopID();
		}
		if (subMeshes.size() < 1024 && ImGui::Button("Add Submesh")) {
			subMeshes.push_back(subMeshes.empty() ? 0 : subMeshes.back() + 1);
			changed = true;
		}
		return changed;
	}

}

bool Engine::ParticleSourceDrawer::Draw(const EditorPanelContext& context, ParticleSourceSettings& settings) {

	using ParticleGUI::MakeDragSetting;
	if (!MyGUI::CollapsingHeader("GPU Emission Source", false)) return false;
	bool changed = MyGUI::EnumCombo("Emission Source", settings.kind).valueChanged;
	if (settings.kind == ParticleSourceKind::Analytic) return changed;
	auto* database = context.editorContext ? context.editorContext->assetDatabase : nullptr;
	AssetEditSetting edit;
	const bool geometry = settings.kind == ParticleSourceKind::MeshVertex || settings.kind == ParticleSourceKind::MeshEdge ||
		settings.kind == ParticleSourceKind::MeshSurface;
	if (geometry) {
		changed |= MyGUI::AssetReferenceField("Mesh", settings.mesh, database, {AssetType::Mesh}, edit).valueChanged;
		changed |= DrawReference<MeshRendererComponent>(context, "Renderer", settings.renderer);
		changed |= DrawSubMeshes(settings.subMeshes);
	} else if (settings.kind == ParticleSourceKind::Texture) {
		changed |= MyGUI::AssetReferenceField("Image", settings.texture, database, {AssetType::Texture, AssetType::RenderTexture}, edit).valueChanged;
		changed |= MyGUI::DragVector2("Image Plane Size", settings.textureSize, MakeDragSetting(0.0001f, 100000)).valueChanged;
	} else changed |= DrawReference<PerspectiveCameraComponent>(context, "Camera", settings.camera);
	changed |= MyGUI::DragFloat("Distance from Surface", settings.surfaceOffset).valueChanged;
	changed |= MyGUI::Checkbox("Emit in Order", settings.sequential);
	const bool cameraSurface = settings.kind == ParticleSourceKind::CameraSurface;
	if (cameraSurface && (settings.attachToSurface || settings.inheritVelocity != 0)) {
		settings.attachToSurface = false;
		settings.inheritVelocity = 0;
		changed = true;
	}
	ImGui::BeginDisabled(cameraSurface);
	changed |= MyGUI::Checkbox("Attach to Surface", settings.attachToSurface);
	changed |= MyGUI::DragFloat("Inherit Motion", settings.inheritVelocity, MakeDragSetting(0, 10)).valueChanged;
	ImGui::EndDisabled();
	if (cameraSurface) Engine::MyGUI::Text("Camera surfaces do not track surface points, so attachment and velocity inheritance are unavailable.");
	changed |= MyGUI::Checkbox("Inherit Surface Color", settings.inheritColor);
	changed |= MyGUI::Checkbox("Use Mask", settings.useMask);
	if (settings.useMask) {
		if (geometry) changed |= MyGUI::Checkbox("Use Vertex Color as Mask", settings.maskFromVertexColors);
		if (!geometry || !settings.maskFromVertexColors)
			changed |= MyGUI::AssetReferenceField("Mask Texture", settings.maskTexture, database, {AssetType::Texture}, edit).valueChanged;
		changed |= MyGUI::EnumCombo("Channel", settings.maskChannel).valueChanged;
		changed |= MyGUI::DragFloat("Minimum", settings.maskMinimum, MakeDragSetting(0, 1)).valueChanged;
		changed |= MyGUI::DragFloat("Maximum", settings.maskMaximum, MakeDragSetting(settings.maskMinimum, 1)).valueChanged;
	}
	return changed;
}
