#include "FoliagePlacementTool.h"

#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Editor/Commands/Entity/CreateEntityCommand.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>

#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <algorithm>

using namespace Engine;

void FoliagePlacementTool::LoadPalette() {

	const auto path = RuntimePaths::GetUserSettingsPath("FoliagePalette.json");
	if (palettePath_ == path) return;
	palettePath_ = path;
	palette_.clear();
	active_ = {};
	paletteSaveFailed_ = false;
	nlohmann::json data;
	if (!JsonFile::TryLoad(path, data) || !data.is_object()) return;
	const auto entries = data.find("foliage");
	if (entries == data.end() || !entries->is_array()) return;
	for (const auto& value : *entries) {
		if (!value.is_string()) continue;
		const AssetID id = FromString32Hex(value.get_ref<const std::string&>());
		if (id && std::ranges::find(palette_, id) == palette_.end()) palette_.push_back(id);
	}
	const auto selected = ParseAssetID(data, "selected");
	if (std::ranges::find(palette_, selected) != palette_.end()) active_ = selected;
	else if (!palette_.empty()) active_ = palette_.front();
}

void FoliagePlacementTool::SavePalette() {

	nlohmann::json data = {{"foliage", nlohmann::json::array()}, {"selected", ToAssetReferenceJson(active_)}};
	for (AssetID asset : palette_) data["foliage"].push_back(ToAssetReferenceJson(asset));
	paletteSaveFailed_ = !JsonFile::SaveCanonical(palettePath_, data, 2);
}

void FoliagePlacementTool::EndScenePreview() {
	stroke_.reset();
	pendingPress_.reset();
	surface_.Clear();
}

void FoliagePlacementTool::DrawEditorTool(const EditorToolContext& context) {

	if (!openWindow_ || !context.panelContext || !context.CanEditScene()) { EndScenePreview(); return; }
	const auto& panel = *context.panelContext;
	auto& world = *panel.GetWorld();
	if (EditorWindowPresentation::Begin(MakeWindowName("FoliagePlacement").c_str(), &openWindow_)) {
		LoadPalette();
		MyGUI::ScopedPropertyLabelWidth width("FoliagePlacement");
		MyGUI::Checkbox("Place in Scene View", paintMode_);
		ImGui::BeginDisabled(stroke_.has_value());
		EntityEditSetting settings;
		settings.acceptEntity = [](ECSWorld& w, Entity e) { return w.HasComponent<FoliageRendererComponent>(e); };
		settings.rejectReason = "Requires a Foliage Renderer.";
		MyGUI::EntityReferenceField("Placement Target", target_, &world, settings);
		if (ImGui::Button("Create Placement Target", {-1, 0}) && panel.host &&
			panel.host->ExecuteEditorCommand(std::make_unique<CreateEntityCommand>("Foliage", UUID{}, EntityCreationPreset::Foliage)))
			target_ = world.GetUUID(panel.editorState->selectedEntity);

		EntityEditSetting surfaceSettings;
		surfaceSettings.acceptEntity = [](ECSWorld& world, Entity object) {
			const auto* transform = world.TryGetComponent<TransformComponent>(object);
			const auto* primitive = world.TryGetComponent<PrimitiveRendererComponent>(object);
			return transform && transform->dimension == Dimension::Type3D && !world.HasComponent<FoliageMotionComponent>(object) &&
				(world.HasComponent<MeshRendererComponent>(object) || (primitive && !IsPrimitiveScreen2D(*primitive)));
		};
		surfaceSettings.rejectReason = "Select a 3D mesh or primitive to use as ground.";
		MyGUI::EntityReferenceField("Surface Target", surfaceTarget_, &world, surfaceSettings);

		ImGui::SeparatorText("Foliage Palette");
		auto* database = context.toolContext.assetDatabase;
		AssetID add{};
		if (MyGUI::AssetReferenceField("Add to List", add, database, {AssetType::Foliage}).valueChanged && add) {
			if (std::ranges::find(palette_, add) == palette_.end()) palette_.push_back(add);
			active_ = add;
			SavePalette();
		}
		for (size_t i = 0; i < palette_.size(); ++i) {
			const auto* meta = database ? database->Find(palette_[i]) : nullptr;
			ImGui::PushID(static_cast<int>(i));
			if (ImGui::Selectable(meta ? meta->assetPath.c_str() : "Reference not found", active_ == palette_[i])) {
				active_ = palette_[i];
				SavePalette();
			}
			bool remove = false;
			if (ImGui::BeginPopupContextItem()) { remove = ImGui::MenuItem("Remove from Palette"); ImGui::EndPopup(); }
			ImGui::PopID();
			if (remove) {
				if (active_ == palette_[i]) active_ = {};
				palette_.erase(palette_.begin() + i);
				SavePalette();
				break;
			}
		}

		if (active_ && database) {
			const auto* asset = assets_.Find(*database, active_);
			if (!asset || !database->Find(asset->model)) MyGUI::Text("Status", "Assign a model in the foliage asset Inspector.");
		}
		if (paletteSaveFailed_) MyGUI::Text("Status", "Could not save the foliage palette.");
		ImGui::SeparatorText("Brush");
		MyGUI::Checkbox("Single Placement", single_);
		MyGUI::DragFloat("Radius", radius_, {.dragSpeed = 0.02f, .minValue = 0.01f, .maxValue = 100});
		MyGUI::DragFloat("Density (instances/m²)", density_, {.dragSpeed = 0.1f, .minValue = 0.01f, .maxValue = 1000});
		MyGUI::DragFloat("Min Spacing", spacing_, {.dragSpeed = 0.01f, .minValue = 0.01f, .maxValue = 100});
		MyGUI::DragFloat("Max Slope Angle", slope_, {.dragSpeed = 1, .minValue = 0, .maxValue = 180});
		MyGUI::DragFloat("Min Scale", minScale_, {.dragSpeed = 0.01f, .minValue = 0.01f, .maxValue = maxScale_});
		MyGUI::DragFloat("Max Scale", maxScale_, {.dragSpeed = 0.01f, .minValue = minScale_, .maxValue = 100});
		MyGUI::DragFloat("Min Rotation Angle", minYaw_, {.dragSpeed = 1, .minValue = -360, .maxValue = maxYaw_});
		MyGUI::DragFloat("Max Rotation Angle", maxYaw_, {.dragSpeed = 1, .minValue = minYaw_, .maxValue = 360});
		MyGUI::Checkbox("Align to Surface Normal", alignNormal_);
		ImGui::TextDisabled("Drag to place. Shift+drag to erase the selected type.");
		ImGui::EndDisabled();
	}
	ImGui::End();
	if (!openWindow_ || !paintMode_) EndScenePreview();
}
