#include "MeshFilterComponent.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Rendering/Primitive/PrimitiveMeshGenerator.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

// c++
#include <bit>

namespace {

	constexpr uint64_t kProceduralMeshNamespace = 0x4e454d2d53484150ull;
}

void Engine::from_json(const nlohmann::json& in, MeshFilterComponent& component) {

	component.sharedMesh = ParseAssetID(in, "sharedMesh");
	component.procedural = in.value("procedural", false);
	if (const auto it = in.find("shape"); it != in.end()) from_json(*it, component.shape);
}

void Engine::to_json(nlohmann::json& out, const MeshFilterComponent& component) {

	out["sharedMesh"] = ToAssetReferenceJson(component.sharedMesh);
	out["procedural"] = component.procedural;
	out["shape"] = component.shape;
}

Engine::AssetID Engine::ResolveMeshAsset(const ECSWorld& world, Entity entity, const MeshRendererComponent& renderer) {

	if (const auto* filter = world.TryGetComponent<MeshFilterComponent>(entity)) {
		return filter->procedural ? MakeProceduralMeshID(filter->shape) : filter->sharedMesh;
	}
	return renderer.mesh;
}

Engine::AssetID Engine::MakeProceduralMeshID(const PrimitiveMeshShape& shape) {

	uint64_t hash = PrimitiveMeshGenerator::ComputeHash(shape);
	if (shape.type == PrimitiveType::Cylinder) {
		for (const Color4& color : {shape.cylinder.bottomColor, shape.cylinder.centerColor, shape.cylinder.topColor}) {
			for (float channel : {color.r, color.g, color.b, color.a}) Algorithm::HashCombine(hash, std::bit_cast<uint32_t>(channel));
		}
	}
	return {kProceduralMeshNamespace, hash};
}

bool Engine::IsProceduralMeshID(AssetID mesh) {

	return mesh.high == kProceduralMeshNamespace;
}
