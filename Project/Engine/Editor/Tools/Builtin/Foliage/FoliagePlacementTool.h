#pragma once

#include "FoliageStrokeCommand.h"
#include <Engine/Core/Rendering/Foliage/FoliageAsset.h>
#include <Engine/Editor/Tools/Builtin/MaterialPaint/MaterialPaintSurface.h>
#include <Engine/Editor/Tools/Core/IEditorTool.h>

#include <array>
#include <map>
#include <filesystem>
#include <optional>
#include <random>

namespace Engine {

	class FoliagePlacementTool final : public IEditorTool {
	public:
		const ToolDescriptor& GetDescriptor() const override { return descriptor_; }
		void DrawEditorTool(const EditorToolContext& context) override;
		void EndScenePreview() override;
		bool DrawScene(const EditorPanelContext& context, ImVec2 origin, ImVec2 size, bool hovered);
	private:
		using Cell = std::array<int, 3>;
		struct NearbyInstance { Vector3 world; size_t index; };
		struct Stroke {
			std::map<Cell, std::vector<NearbyInstance>> cells;
			std::vector<FoliageStrokeInstance> edits;
			std::vector<bool> removed;
			size_t originalCount = 0;
			Vector3 lastPosition;
			bool erase = false, stamped = false;
			ImGuiID view = 0;
		};
		ToolDescriptor descriptor_{.id = "engine.foliage", .name = "Foliage Placement", .category = "Rendering",
			.owner = ToolOwner::Engine, .flags = ToolFlags::EditOnly};
		UUID target_{};
		UUID surfaceTarget_{};
		AssetID active_{};
		std::vector<AssetID> palette_;
		std::filesystem::path palettePath_;
		bool paletteSaveFailed_ = false;
		void LoadPalette();
		void SavePalette();
		std::weak_ptr<const ECSWorldLifetime> world_;
		bool paintMode_ = true, alignNormal_ = true, single_ = false;
		float radius_ = 1.0f, density_ = 4.0f, spacing_ = 0.2f, slope_ = 60.0f;
		float minScale_ = 0.8f, maxScale_ = 1.2f, minYaw_ = 0, maxYaw_ = 360;
		std::mt19937 random_{std::random_device{}()};
		FoliageAssetCache assets_;
		MaterialPaintSurface surface_;
		std::optional<Stroke> stroke_;
		std::optional<Vector2> pendingPress_;
		bool pendingErase_ = false;

		Cell GetCell(Vector3 point, float side) const;
		void Stamp(const MaterialPaintPositionImage& image, Vector3 center, Vector3 normal,
			Vector3 eyeDirection, const Matrix4x4& inverse, const FoliageLayer* layer);
	};
}
