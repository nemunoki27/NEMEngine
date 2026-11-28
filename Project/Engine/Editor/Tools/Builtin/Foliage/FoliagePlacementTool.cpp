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
		MyGUI::Checkbox("SceneViewで配置", paintMode_);
		ImGui::BeginDisabled(stroke_.has_value());
		EntityEditSetting settings;
		settings.acceptEntity = [](ECSWorld& w, Entity e) { return w.HasComponent<FoliageRendererComponent>(e); };
		settings.rejectReason = "Foliage Rendererが必要です";
		MyGUI::EntityReferenceField("配置先", target_, &world, settings);
		if (ImGui::Button("配置先を作成", {-1, 0}) && panel.host &&
			panel.host->ExecuteEditorCommand(std::make_unique<CreateEntityCommand>("Foliage", UUID{}, EntityCreationPreset::Foliage)))
			target_ = world.GetUUID(panel.editorState->selectedEntity);

		EntityEditSetting surfaceSettings;
		surfaceSettings.acceptEntity = [](ECSWorld& world, Entity object) {
			const auto* transform = world.TryGetComponent<TransformComponent>(object);
			const auto* primitive = world.TryGetComponent<PrimitiveRendererComponent>(object);
			return transform && transform->dimension == Dimension::Type3D && !world.HasComponent<FoliageMotionComponent>(object) &&
				(world.HasComponent<MeshRendererComponent>(object) || (primitive && !IsPrimitiveScreen2D(*primitive)));
		};
		surfaceSettings.rejectReason = "地面に使う3Dメッシュまたはプリミティブを指定してください";
		MyGUI::EntityReferenceField("判定対象", surfaceTarget_, &world, surfaceSettings);

		ImGui::SeparatorText("植生パレット");
		auto* database = context.toolContext.assetDatabase;
		AssetID add{};
		if (MyGUI::AssetReferenceField("リストに追加", add, database, {AssetType::Foliage}).valueChanged && add) {
			if (std::ranges::find(palette_, add) == palette_.end()) palette_.push_back(add);
			active_ = add;
			SavePalette();
		}
		for (size_t i = 0; i < palette_.size(); ++i) {
			const auto* meta = database ? database->Find(palette_[i]) : nullptr;
			ImGui::PushID(static_cast<int>(i));
			if (ImGui::Selectable(meta ? meta->assetPath.c_str() : "参照先が見つかりません", active_ == palette_[i])) {
				active_ = palette_[i];
				SavePalette();
			}
			bool remove = false;
			if (ImGui::BeginPopupContextItem()) { remove = ImGui::MenuItem("パレットから削除"); ImGui::EndPopup(); }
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
			if (!asset || !database->Find(asset->model)) MyGUI::Text("状態", "植生アセットのInspectorでモデルを設定してください");
		}
		if (paletteSaveFailed_) MyGUI::Text("状態", "植生パレットを保存できません");
		ImGui::SeparatorText("ブラシ");
		MyGUI::Checkbox("単体配置", single_);
		MyGUI::DragFloat("半径", radius_, {.dragSpeed = 0.02f, .minValue = 0.01f, .maxValue = 100});
		MyGUI::DragFloat("密度（本/m²）", density_, {.dragSpeed = 0.1f, .minValue = 0.01f, .maxValue = 1000});
		MyGUI::DragFloat("最小間隔", spacing_, {.dragSpeed = 0.01f, .minValue = 0.01f, .maxValue = 100});
		MyGUI::DragFloat("最大傾斜角", slope_, {.dragSpeed = 1, .minValue = 0, .maxValue = 180});
		MyGUI::DragFloat("最小スケール", minScale_, {.dragSpeed = 0.01f, .minValue = 0.01f, .maxValue = maxScale_});
		MyGUI::DragFloat("最大スケール", maxScale_, {.dragSpeed = 0.01f, .minValue = minScale_, .maxValue = 100});
		MyGUI::DragFloat("最小回転角", minYaw_, {.dragSpeed = 1, .minValue = -360, .maxValue = maxYaw_});
		MyGUI::DragFloat("最大回転角", maxYaw_, {.dragSpeed = 1, .minValue = minYaw_, .maxValue = 360});
		MyGUI::Checkbox("面の法線に合わせる", alignNormal_);
		ImGui::TextDisabled("左ドラッグで配置　Shift＋左ドラッグで選択中の種類を消去");
		ImGui::EndDisabled();
	}
	ImGui::End();
	if (!openWindow_ || !paintMode_) EndScenePreview();
}
