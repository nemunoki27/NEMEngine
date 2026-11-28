#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/AssetTypes.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace Engine {

	enum class FoliageKind : uint8_t { Grass, Tree };
	enum class FoliageRole : uint8_t { Trunk, Branch, Leaf };

	struct FoliageSubMesh {
		uint32_t index = 0;
		FoliageRole role = FoliageRole::Leaf;
		AssetID material{};
		bool operator==(const FoliageSubMesh&) const = default;
	};

	struct FoliageAsset {
		AssetID model{};
		AssetID material{};
		FoliageKind kind = FoliageKind::Grass;
		float rootFraction = 0.1f, stiffness = 1.0f;
		float windStrength = 0.25f, flutterStrength = 0.05f;
		float recoverySpeed = 6.0f, damping = 0.8f;
		bool useVertexMask = false;
		std::vector<FoliageSubMesh> subMeshes;
		bool operator==(const FoliageAsset&) const = default;
	};

	nlohmann::json ToJson(const FoliageAsset& asset);
	bool FromJson(const nlohmann::json& in, FoliageAsset& asset);
	bool LoadFoliageAsset(const std::filesystem::path& path, FoliageAsset& asset);
	const FoliageSubMesh* FindFoliageSubMesh(const FoliageAsset& asset, uint32_t index);
	AssetID ResolveFoliageMaterial(const FoliageAsset& asset, uint32_t index);
	FoliageRole ResolveFoliageRole(const FoliageAsset& asset, uint32_t index);

	class FoliageAssetCache {
	public:
		const FoliageAsset* Find(const AssetDatabase& database, AssetID id);
	private:
		struct Entry {
			uint64_t revision;
			std::optional<FoliageAsset> asset;
		};
		std::weak_ptr<const uint8_t> database_;
		uint64_t structureRevision_ = 0;
		std::unordered_map<AssetID, Entry> entries_;
	};
}
