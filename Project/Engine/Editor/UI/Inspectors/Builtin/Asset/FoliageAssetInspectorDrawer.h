#pragma once

#include <Engine/Editor/UI/Inspectors/Core/IAssetInspectorDrawer.h>
#include <Engine/Core/Rendering/Foliage/FoliageAsset.h>
#include <Engine/Core/Rendering/Meshes/MeshSubMeshAuthoring.h>

namespace Engine {

	class FoliageAssetInspectorDrawer final : public IAssetInspectorDrawer {
	public:
		AssetType GetAssetType() const override { return AssetType::Foliage; }
		void Draw(const EditorPanelContext& context, const AssetMeta& meta) override;
		bool HasPendingChanges() const override { return loaded_ && draft_ != saved_; }
		bool ApplyPendingChanges(const EditorPanelContext& context) override;
		void DiscardPendingChanges() override { draft_ = saved_; }
		AssetID GetEditingAsset() const override { return selected_; }

	private:
		void DrawSubMeshes(AssetDatabase& database, AssetID inheritedMaterial);

		AssetID selected_{}, layoutModel_{};
		std::filesystem::path projectRoot_;
		std::weak_ptr<const uint8_t> databaseLifetime_;
		uint64_t contentRevision_ = 0, layoutRevision_ = 0, layoutStructureRevision_ = 0;
		std::vector<MeshSubMeshLayoutItem> layout_;
		nlohmann::json sourceDocument_;
		FoliageAsset saved_{}, draft_{};
		std::string status_;
		bool loaded_ = false;
	};
}
