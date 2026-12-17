#include "MeshRendererComponent.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Materials/MaterialParameterLookup.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

// c++
#include <algorithm>
#include <utility>
#include <vector>

namespace {

	using namespace Engine;

	bool HasSameSubMeshLayout(const SubMeshMaterial& a, const SubMeshMaterial& b) {

		return a.name == b.name && (!b.stableID || a.stableID == b.stableID) && a.sourceSubMeshIndex == b.sourceSubMeshIndex &&
			a.visible == b.visible && a.material == b.material && a.surfaceMode == b.surfaceMode &&
			a.sourceSurfaceMode == b.sourceSurfaceMode && a.alphaCutoff == b.alphaCutoff && a.uvPos == b.uvPos &&
			a.uvRotation == b.uvRotation && a.uvScale == b.uvScale && a.localPos == b.localPos &&
			a.localRotation == b.localRotation && a.localScale == b.localScale && a.sourcePivot == b.sourcePivot;
	}

	void ReadMeshRendererSettings(const nlohmann::json& in,
		Engine::MeshRendererComponent& component) {

		Engine::ReadRendererOverrides(in, component.materialOverrides);
		component.mesh = Engine::ParseAssetID(in, "mesh");
		component.material = Engine::ParseAssetID(in, "material");
		component.enableSharedMaterial = in.value("enableSharedMaterial", false);
		component.sharedMaterial = Engine::ParseAssetID(in, "sharedMaterial");
		component.enableSubMeshViewSelection = in.value("enableSubMeshViewSelection", false);
		Engine::ReadRenderCommonFields(in, component.layer, component.order,
			component.visible, component.blendMode, component.queue);
		Engine::ReadMeshRenderFlags(in, component.renderFlags);
		component.receiveDecals = in.value("receiveDecals", component.receiveDecals);
		component.renderingLayerMask =
			in.value("renderingLayerMask",
				component.renderingLayerMask) &
			Engine::kRenderingLayerMaskBits;
	}

	void WriteMeshRendererSettings(nlohmann::json& out,
		const Engine::MeshRendererComponent& component) {

		Engine::WriteRendererOverrides(out, component.materialOverrides);
		out["mesh"] = Engine::ToAssetReferenceJson(component.mesh);
		out["material"] = Engine::ToAssetReferenceJson(component.material);
		out["enableSharedMaterial"] = component.enableSharedMaterial;
		out["sharedMaterial"] = Engine::ToAssetReferenceJson(component.sharedMaterial);
		out["enableSubMeshViewSelection"] = component.enableSubMeshViewSelection;
		Engine::WriteRenderCommonFields(out, component.layer, component.order,
			component.visible, component.blendMode, component.queue);
		Engine::WriteMeshRenderFlags(out, component.renderFlags);
		out["receiveDecals"] = component.receiveDecals;
		out["renderingLayerMask"] =
			component.renderingLayerMask &
			Engine::kRenderingLayerMaskBits;
	}
}

//============================================================================
//	MeshRendererComponent classMethods
//============================================================================
void Engine::MeshRendererComponent::OnAdded(
	ECSWorld& world, const Entity& entity,
	[[maybe_unused]] MeshRendererComponent& component) {

	if (!world.HasBuffer<SubMeshMaterial>(entity)) {
		world.AddBuffer<SubMeshMaterial>(entity);
		const auto* filter = std::as_const(world).TryGetComponent<MeshFilterComponent>(entity);
		if (filter && filter->procedural && GetMeshSubMeshes(world, entity).empty()) {
			SubMeshMaterial surface;
			surface.name = "Surface";
			surface.stableID = UUID::New();
			SetMeshSubMeshes(world, entity, std::span(&surface, 1));
		}
	}
}

void Engine::MeshRendererComponent::OnRemoved(ECSWorld& world, const Entity& entity) {

	// サブメッシュ編集列はMeshRenderer本体と同じ寿命で破棄する
	if (world.HasBuffer<SubMeshMaterial>(entity)) {
		world.RemoveBuffer<SubMeshMaterial>(entity);
	}
}

void Engine::MeshRendererComponent::InitializeStorage(
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity,
	[[maybe_unused]] MeshRendererComponent& component) {
}

void Engine::MeshRendererComponent::ReleaseStorage(
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity,
	[[maybe_unused]] MeshRendererComponent& component) {
}

void Engine::MeshRendererComponent::DeserializeECS(
	ECSWorld& world, const Entity& entity, const nlohmann::json& in,
	MeshRendererComponent& component) {

	ReadMeshRendererSettings(in, component);
	std::vector<SubMeshMaterial> subMeshes;
	if (in.contains("subMeshes") && in["subMeshes"].is_array()) {
		subMeshes.reserve(in["subMeshes"].size());
		for (const nlohmann::json& subMeshJson : in["subMeshes"]) {
			subMeshes.emplace_back(subMeshJson.get<SubMeshMaterial>());
		}
	}
	if (subMeshes.empty()) {
		const auto* filter = std::as_const(world).TryGetComponent<MeshFilterComponent>(entity);
		if (filter && filter->procedural) subMeshes.emplace_back().name = "Surface";
	}
	SetMeshSubMeshes(world, entity, subMeshes);
}

void Engine::MeshRendererComponent::SerializeECS(
	const ECSWorld& world, const Entity& entity,
	const MeshRendererComponent& component, nlohmann::json& out) {

	SerializeMeshRenderer(component, world.TryGetBufferForBinding<SubMeshMaterial>(entity).GetSpan(), out);
}

void Engine::from_json(const nlohmann::json& in, SubMeshMaterial& subMeshMaterial) {

	subMeshMaterial.name = in.value("name", "");
	const std::string stableID = in.value("stableID", "");
	subMeshMaterial.stableID = stableID.empty() ? UUID{} : FromString16Hex(stableID);
	subMeshMaterial.sourceSubMeshIndex = in.value("sourceSubMeshIndex", 0u);
	subMeshMaterial.visible = in.value("visible", true);
	subMeshMaterial.material = ParseAssetID(in, "material");
	subMeshMaterial.surfaceMode = EnumAdapter<MaterialSurfaceMode>::FromString(
		in.value("surfaceMode", "Auto")).value_or(MaterialSurfaceMode::Auto);
	subMeshMaterial.sourceSurfaceMode = EnumAdapter<MaterialSurfaceMode>::FromString(
		in.value("sourceSurfaceMode", "Auto")).value_or(MaterialSurfaceMode::Auto);
	subMeshMaterial.alphaCutoff = std::clamp(in.value("alphaCutoff", 0.5f), 0.0f, 1.0f);

	// reflection駆動のパラメータ上書きを読む
	Engine::ReadRendererOverrides(in, subMeshMaterial.materialOverrides);
	ReadMaterialInstance(
		in.value("materialInstance", nlohmann::json::array()),
		subMeshMaterial.materialInstance);
	subMeshMaterial.uvPos = Vector2::FromJson(in.value("uvPos", nlohmann::json{}));
	subMeshMaterial.uvRotation = in.value("uvRotation", 0.0f);
	subMeshMaterial.uvScale = Vector2::FromJson(in.value("uvScale", nlohmann::json{}));

	subMeshMaterial.localPos = Vector3::FromJson(in.value("localPos", nlohmann::json{}));
	subMeshMaterial.localRotation = Vector3::FromJson(in.value("localRotation", nlohmann::json{}));
	subMeshMaterial.localScale = Vector3::FromJson(in.value("localScale", nlohmann::json{}));

	subMeshMaterial.sourcePivot = Vector3::FromJson(in.value("sourcePivot", nlohmann::json{}));
}

void Engine::to_json(nlohmann::json& out, const SubMeshMaterial& subMeshMaterial) {

	out["name"] = subMeshMaterial.name;
	out["stableID"] = subMeshMaterial.stableID ? ToString(subMeshMaterial.stableID) : "";
	out["sourceSubMeshIndex"] = subMeshMaterial.sourceSubMeshIndex;
	out["visible"] = subMeshMaterial.visible;
	out["material"] = ToAssetReferenceJson(subMeshMaterial.material);
	out["surfaceMode"] = EnumAdapter<MaterialSurfaceMode>::ToString(
		subMeshMaterial.surfaceMode);
	out["sourceSurfaceMode"] = EnumAdapter<MaterialSurfaceMode>::ToString(
		subMeshMaterial.sourceSurfaceMode);
	out["alphaCutoff"] = subMeshMaterial.alphaCutoff;

	// reflection駆動のパラメータ上書きを書き出す
	Engine::WriteRendererOverrides(out, subMeshMaterial.materialOverrides);
	out["materialInstance"] =
		WriteMaterialInstance(subMeshMaterial.materialInstance);

	out["uvPos"] = subMeshMaterial.uvPos.ToJson();
	out["uvRotation"] = subMeshMaterial.uvRotation;
	out["uvScale"] = subMeshMaterial.uvScale.ToJson();

	out["localPos"] = subMeshMaterial.localPos.ToJson();
	out["localRotation"] = subMeshMaterial.localRotation.ToJson();
	out["localScale"] = subMeshMaterial.localScale.ToJson();

	out["sourcePivot"] = subMeshMaterial.sourcePivot.ToJson();
}

void Engine::ReadMeshRenderFlags(const nlohmann::json& in, MeshRenderFlags& flags) {

	const auto readFlag = [&](const char* key, MeshRenderFlags flag) {
		SetMeshRenderFlag(flags, flag, in.value(key, HasMeshRenderFlag(flags, flag)));
		};
	readFlag("lighting", MeshRenderFlags::Lighting);
	readFlag("castShadow", MeshRenderFlags::CastShadow);
	readFlag("receiveShadow", MeshRenderFlags::ReceiveShadow);
	readFlag("receiveIBL", MeshRenderFlags::ReceiveIBL);
	readFlag("castReflection", MeshRenderFlags::CastReflection);
	readFlag("receiveReflection", MeshRenderFlags::ReceiveReflection);
}

void Engine::WriteMeshRenderFlags(nlohmann::json& out, MeshRenderFlags flags) {

	out["lighting"] = HasMeshRenderFlag(flags, MeshRenderFlags::Lighting);
	out["castShadow"] = HasMeshRenderFlag(flags, MeshRenderFlags::CastShadow);
	out["receiveShadow"] = HasMeshRenderFlag(flags, MeshRenderFlags::ReceiveShadow);
	out["receiveIBL"] = HasMeshRenderFlag(flags, MeshRenderFlags::ReceiveIBL);
	out["castReflection"] = HasMeshRenderFlag(flags, MeshRenderFlags::CastReflection);
	out["receiveReflection"] = HasMeshRenderFlag(flags, MeshRenderFlags::ReceiveReflection);
}

bool Engine::MeshRendererComponent::operator==(const MeshRendererComponent& other) const {

	return materialOverrides.GetContentHash() == other.materialOverrides.GetContentHash() &&
		mesh == other.mesh && material == other.material && layer == other.layer && order == other.order &&
		enableSharedMaterial == other.enableSharedMaterial && sharedMaterial == other.sharedMaterial &&
		enableSubMeshViewSelection == other.enableSubMeshViewSelection &&
		visible == other.visible && renderSettings == other.renderSettings && blendMode == other.blendMode &&
		queue == other.queue && enableZPrepass == other.enableZPrepass && renderFlags == other.renderFlags &&
		renderingLayerMask == other.renderingLayerMask && receiveDecals == other.receiveDecals;
}

void Engine::from_json(const nlohmann::json& in, MeshRendererComponent& component) {

	ReadMeshRendererSettings(in, component);
}

void Engine::to_json(nlohmann::json& out, const MeshRendererComponent& component) {

	WriteMeshRendererSettings(out, component);
}

std::span<Engine::SubMeshMaterial> Engine::GetMeshSubMeshes(
	ECSWorld& world, const Entity& entity) {

	return world.TryGetBuffer<SubMeshMaterial>(entity).GetSpan();
}

std::span<const Engine::SubMeshMaterial> Engine::GetMeshSubMeshes(
	const ECSWorld& world, const Entity& entity) {

	return world.GetBufferSpan<SubMeshMaterial>(entity);
}

Engine::MaterialParameterSet Engine::ResolveMeshMaterialParameters(const MeshRendererComponent* renderer,
	const SubMeshMaterial& subMesh) {

	const bool shared = renderer && renderer->HasSharedMaterial();
	const auto& block = renderer && subMesh.propertyBlock.empty() ? renderer->propertyBlock : subMesh.propertyBlock;
	const bool whole = renderer && !renderer->materialOverrides.empty();
	const bool local = !shared && !subMesh.materialOverrides.empty();
	if (!whole && !local && (shared || subMesh.materialInstance.empty())) return block;

	MaterialParameterSet parameters;
	if (!shared) parameters = subMesh.materialInstance;
	if (whole) parameters.Apply(renderer->materialOverrides);
	if (local) parameters.Apply(subMesh.materialOverrides);
	parameters.MergeFrom(block);
	return parameters;
}

bool Engine::SetMeshSubMesh(ECSWorld& world, const Entity& entity,
	uint32_t subMeshIndex, const SubMeshMaterial& subMesh) {

	DynamicBuffer<SubMeshMaterial> buffer =
		world.TryGetBufferForBinding<SubMeshMaterial>(entity);
	if (!buffer.IsValid() || buffer.GetSize() <= subMeshIndex) {
		return false;
	}

	auto& current = buffer.GetSpan()[subMeshIndex];
	if (HasSameSubMeshLayout(current, subMesh)) {
		if (current.materialInstance.GetContentHash() == subMesh.materialInstance.GetContentHash() &&
			current.materialOverrides.GetContentHash() == subMesh.materialOverrides.GetContentHash()) return true;
		if (MaterialParameterLookup::HasSameTextures(current.materialInstance, subMesh.materialInstance) &&
			MaterialParameterLookup::HasSameTextures(current.materialOverrides.parameters, subMesh.materialOverrides.parameters)) {
			current.materialInstance = subMesh.materialInstance;
			current.materialOverrides = subMesh.materialOverrides;
			world.MarkMeshMaterialModified(entity);
			return true;
		}
	}
	const UUID previousID = current.stableID;
	current = subMesh;
	if (!current.stableID) current.stableID = previousID ? previousID : UUID::New();
	world.MarkComponentModified<SubMeshMaterial>(entity);
	return true;
}

void Engine::SetMeshSubMeshes(ECSWorld& world, const Entity& entity,
	std::span<const SubMeshMaterial> subMeshes) {

	const auto current = GetMeshSubMeshes(world, entity);
	// 旧データと生成直後のSurfaceも編集前にIDを確定する
	std::vector<SubMeshMaterial> normalized;
	if (std::ranges::any_of(subMeshes, [](const auto& item) { return !item.stableID; })) {
		normalized.assign(subMeshes.begin(), subMeshes.end());
		for (size_t i = 0; i < normalized.size(); ++i) {
			auto& item = normalized[i];
			if (item.stableID) continue;
			const bool sameSlot = i < current.size() && current[i].name == item.name &&
				current[i].sourceSubMeshIndex == item.sourceSubMeshIndex && current[i].stableID;
			item.stableID = sameSlot ? current[i].stableID : UUID::New();
		}
		subMeshes = normalized;
	}
	if (current.size() == subMeshes.size() && std::ranges::equal(current, subMeshes,
		[](const SubMeshMaterial& a, const SubMeshMaterial& b) {
			return HasSameSubMeshLayout(a, b) && MaterialParameterLookup::HasSameTextures(a.materialInstance, b.materialInstance) &&
				MaterialParameterLookup::HasSameTextures(a.materialOverrides.parameters, b.materialOverrides.parameters);
		})) {
		bool changed = false;
		for (size_t i = 0; i < current.size(); ++i) {
			if (current[i].materialInstance.GetContentHash() == subMeshes[i].materialInstance.GetContentHash() &&
				current[i].materialOverrides.GetContentHash() == subMeshes[i].materialOverrides.GetContentHash()) continue;
			current[i].materialInstance = subMeshes[i].materialInstance;
			current[i].materialOverrides = subMeshes[i].materialOverrides;
			changed = true;
		}
		if (changed) world.MarkMeshMaterialModified(entity);
		return;
	}
	world.SetBuffer<SubMeshMaterial>(entity, subMeshes);
}

void Engine::SerializeMeshRenderer(
	const MeshRendererComponent& component,
	std::span<const SubMeshMaterial> subMeshes, nlohmann::json& out) {

	WriteMeshRendererSettings(out, component);
	out["subMeshes"] = nlohmann::json::array();
	for (const SubMeshMaterial& subMesh : subMeshes) {

		out["subMeshes"].push_back(subMesh);
	}
}

Engine::Matrix4x4 Engine::MeshSubMeshRuntime::BuildUVMatrix(
	const SubMeshMaterial& subMesh) {

	Vector3 scale(subMesh.uvScale.x, subMesh.uvScale.y, 1.0f);
	Vector3 rotation(0.0f, 0.0f, subMesh.uvRotation);
	Vector3 pos(subMesh.uvPos.x, subMesh.uvPos.y, 0.0f);
	return Matrix4x4::MakeAffineMatrix(scale, rotation, pos);
}

Engine::Matrix4x4 Engine::MeshSubMeshRuntime::BuildLocalMatrix(
	const SubMeshMaterial& subMesh) {

	return Matrix4x4::MakeAffineMatrix(subMesh.localScale, subMesh.localRotation, subMesh.localPos);
}

Engine::Matrix4x4 Engine::MeshSubMeshRuntime::BuildRenderLocalMatrix(const SubMeshMaterial& subMesh) {

	Matrix4x4 pivot = Matrix4x4::MakeTranslateMatrix(subMesh.sourcePivot);
	Matrix4x4 invPivot = Matrix4x4::MakeTranslateMatrix(Vector3(
		-subMesh.sourcePivot.x, -subMesh.sourcePivot.y, -subMesh.sourcePivot.z));
	return invPivot * BuildLocalMatrix(subMesh) * pivot;
}

//============================================================================
//	MeshRendererComponent classMethods
//============================================================================

namespace Engine {

	MeshRenderFlags operator|(MeshRenderFlags lhs, MeshRenderFlags rhs) {

		return static_cast<MeshRenderFlags>(static_cast<uint32_t>(lhs) | static_cast<uint32_t>(rhs));
	}

	bool HasMeshRenderFlag(MeshRenderFlags flags, MeshRenderFlags target) {

		return (static_cast<uint32_t>(flags) & static_cast<uint32_t>(target)) != 0;
	}

	void SetMeshRenderFlag(MeshRenderFlags& flags, MeshRenderFlags target, bool enabled) {

		if (enabled) {
			flags = static_cast<MeshRenderFlags>(static_cast<uint32_t>(flags) | static_cast<uint32_t>(target));
		} else {
			flags = static_cast<MeshRenderFlags>(static_cast<uint32_t>(flags) & ~static_cast<uint32_t>(target));
		}
	}
}
