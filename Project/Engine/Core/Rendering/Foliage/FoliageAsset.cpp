#include "FoliageAsset.h"

#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

	float ReadFloat(const nlohmann::json& in, const char* name, float fallback, float upper = std::numeric_limits<float>::max()) {

		const float value = in.value(name, fallback);
		return std::isfinite(value) ? std::clamp(value, 0.0f, upper) : fallback;
	}
}

nlohmann::json Engine::ToJson(const FoliageAsset& asset) {

	nlohmann::json subMeshes = nlohmann::json::array();
	for (const auto& mesh : asset.subMeshes) {
		subMeshes.push_back({{"index", mesh.index}, {"material", ToAssetReferenceJson(mesh.material)}, {"role", EnumAdapter<FoliageRole>::ToString(mesh.role)}});
	}
	return {{"version", 1}, {"model", ToAssetReferenceJson(asset.model)}, {"material", ToAssetReferenceJson(asset.material)}, {"kind", EnumAdapter<FoliageKind>::ToString(asset.kind)},
		{"rootFraction", asset.rootFraction}, {"stiffness", asset.stiffness}, {"windStrength", asset.windStrength},
		{"flutterStrength", asset.flutterStrength}, {"recoverySpeed", asset.recoverySpeed}, {"damping", asset.damping},
		{"useVertexMask", asset.useVertexMask}, {"subMeshes", std::move(subMeshes)}};
}

bool Engine::FromJson(const nlohmann::json& in, FoliageAsset& asset) {

	if (!in.is_object()) return false;
	try {
		if (in.value("version", 1) != 1) return false;
		FoliageAsset value;
		value.model = ParseAssetID(in, "model");
		value.material = ParseAssetID(in, "material");
		const auto kind = EnumAdapter<FoliageKind>::FromString(in.value("kind", std::string("Grass")));
		if (!kind) return false;
		value.kind = *kind;
		value.rootFraction = ReadFloat(in, "rootFraction", value.rootFraction, 1.0f);
		value.stiffness = ReadFloat(in, "stiffness", value.stiffness);
		value.windStrength = ReadFloat(in, "windStrength", value.windStrength);
		value.flutterStrength = ReadFloat(in, "flutterStrength", value.flutterStrength);
		value.recoverySpeed = ReadFloat(in, "recoverySpeed", value.recoverySpeed);
		value.damping = ReadFloat(in, "damping", value.damping, 1.0f);
		value.useVertexMask = in.value("useVertexMask", false);
		if (const auto meshes = in.find("subMeshes"); meshes != in.end()) {
			if (!meshes->is_array()) return false;
			for (const auto& mesh : *meshes) {
				const auto role = EnumAdapter<FoliageRole>::FromString(mesh.at("role").get<std::string>());
				if (!role) return false;
				value.subMeshes.push_back({mesh.at("index").get<uint32_t>(), *role, ParseAssetID(mesh, "material")});
			}
		}
		asset = std::move(value);
		return true;
	} catch (const nlohmann::json::exception&) {
		return false;
	}
}

bool Engine::LoadFoliageAsset(const std::filesystem::path& path, FoliageAsset& asset) {

	nlohmann::json data;
	return JsonFile::TryLoad(path, data) && FromJson(data, asset);
}

const Engine::FoliageSubMesh* Engine::FindFoliageSubMesh(const FoliageAsset& asset, uint32_t index) {

	for (const auto& mesh : asset.subMeshes) {
		if (mesh.index == index) return &mesh;
	}
	return nullptr;
}

Engine::AssetID Engine::ResolveFoliageMaterial(const FoliageAsset& asset, uint32_t index) {

	const auto* mesh = FindFoliageSubMesh(asset, index);
	return mesh && mesh->material ? mesh->material : asset.material;
}

Engine::FoliageRole Engine::ResolveFoliageRole(const FoliageAsset& asset, uint32_t index) {

	if (const auto* mesh = FindFoliageSubMesh(asset, index)) return mesh->role;
	return asset.kind == FoliageKind::Tree ? FoliageRole::Branch : FoliageRole::Leaf;
}

const Engine::FoliageAsset* Engine::FoliageAssetCache::Find(const AssetDatabase& database, AssetID id) {

	if (!id) return nullptr;
	const auto lifetime = database.GetCacheLifetime();
	if (structureRevision_ != database.GetStructureRevision() || lifetime.owner_before(database_) || database_.owner_before(lifetime)) {
		entries_.clear();
		database_ = lifetime;
		structureRevision_ = database.GetStructureRevision();
	}
	const auto revision = database.GetContentRevision(id);
	const auto found = entries_.find(id);
	if (found != entries_.end() && found->second.revision == revision) {
		return found->second.asset ? &*found->second.asset : nullptr;
	}
	auto& entry = entries_[id];
	entry = {revision, std::nullopt};
	const auto* meta = database.Find(id);
	if (!meta || meta->type != AssetType::Foliage) return nullptr;
	FoliageAsset asset;
	if (!LoadFoliageAsset(database.ResolveFullPath(id), asset)) return nullptr;
	entry.asset = std::move(asset);
	return &*entry.asset;
}
