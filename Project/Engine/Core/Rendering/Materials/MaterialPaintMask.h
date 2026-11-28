#pragma once

#include <Engine/Core/Assets/AssetTypes.h>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace Engine {

	struct MaterialPaintAtlas;
	struct AssetMeta;
	class ECSWorld;
	struct Entity;
	bool ReadMaterialPaintSource(const AssetDatabase& database, AssetID id, AssetType type, std::string& bytes);
	bool RestoreMaterialPaintSource(AssetDatabase& database, AssetID id, AssetType type, const std::string& bytes);
	void SetMaterialPaintMaskImportSettings(AssetMeta& meta);
	bool EncodeMaterialPaintMask(uint32_t resolution, const std::vector<uint8_t>& rgba, std::string& png);
	AssetID QueueMaterialPaintMask(AssetDatabase& database, uint32_t resolution,
		std::vector<uint8_t>&& rgba, std::shared_ptr<const MaterialPaintAtlas> atlas);
	bool FindMaterialPaintMaskPixels(const AssetDatabase& database, AssetID mask, uint32_t resolution,
		std::vector<uint8_t>& rgba, bool forStroke);
	bool PublishMaterialPaintMasks(AssetDatabase& database, bool wait);
	bool PublishMaterialPaintMasks(AssetDatabase& database, const ECSWorld& world, std::span<const Entity> objects);
	bool MaterialPaintSaveQueueFull();
	// エディターを閉じたときにストローク履歴を回収する
	void CloseMaterialPaintSessions();
	bool LoadMaterialPaintMask(const AssetDatabase& database, AssetID mask, uint32_t resolution,
		std::vector<uint8_t>& rgba, bool* preparing = nullptr);
	AssetID SaveMaterialPaintMask(AssetDatabase& database, uint32_t resolution, const std::vector<uint8_t>& rgba);
}
