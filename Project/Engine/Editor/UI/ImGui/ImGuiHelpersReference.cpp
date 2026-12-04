#include "ImGuiHelpersInternal.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Components/Scene/NameComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Editor/Core/EditorState.h>
#include <Engine/Editor/Assets/Project/ProjectAssetIndex.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>

// c++
#include <algorithm>
#include <format>

namespace Engine {


	namespace {

		IEditorPanelHost* assetRevealHost = nullptr;

		void DrawAssetRevealMenu(const AssetDatabase* database, AssetID asset) {

			if (!assetRevealHost || !asset) return;
			const bool available = database && ProjectAssetIndex::ResolveAssetSource(*database, asset).has_value();
			if (ImGui::MenuItem("Show in Project", nullptr, false, available)) assetRevealHost->RequestRevealProjectAsset(asset);
		}

		// AssetTypeごとに受け付ける主な拡張子を返す
		// ドロップ先で何を渡せばよいか分かるようプレースホルダへ添えて使う
		std::string_view AcceptedExtensionsForType(AssetType type) {
			switch (type) {
			case AssetType::Texture:          return ".png/.jpg/.dds/.exr/.renderTexture";
			case AssetType::Text:             return ".csv/.json/.txt";
			case AssetType::Material:         return ".material";
			case AssetType::PaintMaterial:    return ".paintmaterial";
			case AssetType::ShaderGraph:      return ".shadergraph";
			case AssetType::Mesh:             return ".obj/.gltf/.glb/.fbx";
			case AssetType::Font:             return ".font";
			case AssetType::Audio:            return ".wav/.mp3";
			case AssetType::AnimationClip:    return ".animclip";
			case AssetType::Timeline:         return ".timeline.json";
			case AssetType::Prefab:           return ".prefab";
			case AssetType::Scene:            return ".scene";
			case AssetType::Shader:           return ".hlsl/.shader";
			case AssetType::RenderPipeline:   return ".pipeline";
			case AssetType::Script:           return ".cs";
			case AssetType::RenderPasses:    return ".renderpasses";
			case AssetType::Foliage:           return ".foliage";
			case AssetType::RenderTexture:     return ".renderTexture";
			default:                          return "";
			}
		}

		// 受付AssetType一覧から拡張子ヒント文字列を構築する
		std::string BuildAcceptedExtensionsHint(const std::initializer_list<AssetType>& acceptedTypes) {
			std::string hint;
			for (AssetType type : acceptedTypes) {

				const std::string_view extensions = AcceptedExtensionsForType(type);
				if (extensions.empty()) { continue; }
				if (!hint.empty()) { hint += " "; }
				hint += extensions;
			}
			return hint;
		}

		// アセット参照のラベルテキストを構築する
		std::string BuildAssetReferenceLabel(AssetID assetID, const AssetDatabase* assetDatabase,
			const std::initializer_list<AssetType>& acceptedTypes) {
			// アセットが未設定の場合は受付拡張子を添える
			if (!assetID) {
				const std::string hint = BuildAcceptedExtensionsHint(acceptedTypes);
				return hint.empty() ? "None" : std::format("None ({})", hint);
			}
			// データベースがない場合はIDのみ表示
			if (!assetDatabase) { return std::format("GUID: {}", Engine::ToString(assetID)); }

			const AssetMeta* meta = assetDatabase->Find(assetID);
			// アセットが見つからないリンク切れ
			if (!meta) { return std::format("Asset not found | GUID: {}", Engine::ToString(assetID)); }

			// アセット名を表示
			return std::format("Name: {}", MakeAssetDisplayNameFromPath(meta->assetPath));
		}

		// アセット参照のツールチップテキストを構築する
		std::string BuildAssetReferenceTooltip(AssetID assetID, const AssetDatabase* assetDatabase,
			const std::initializer_list<AssetType>& acceptedTypes) {
			if (!assetID) {
				const std::string hint = BuildAcceptedExtensionsHint(acceptedTypes);
				return hint.empty() ? "Drop an asset here" : std::format("Drop an asset here\nSupported extensions: {}", hint);
			}
			if (!assetDatabase) { return std::format("GUID: {}", Engine::ToString(assetID)); }
			const AssetMeta* meta = assetDatabase->Find(assetID);
			if (!meta) { return std::format("Asset not found\nGUID: {}", Engine::ToString(assetID)); }
			// パスとGUIDを含む詳細情報をツールチップに表示
			return std::format("Name: {}\nPath: {}\nGUID: {}", MakeAssetDisplayNameFromPath(meta->assetPath), meta->assetPath, Engine::ToString(assetID));
		}

		// エンティティ参照のラベルテキストを構築する
		std::string BuildEntityReferenceLabel(UUID entityUUID, ECSWorld* world) {
			if (!entityUUID) { return "Drop an object here"; }
			if (!world) { return std::format("UUID: {}", Engine::ToString(entityUUID)); }

			const Entity entity = world->FindByUUID(entityUUID);
			if (!world->IsAlive(entity)) { return std::format("Object not found | UUID: {}", Engine::ToString(entityUUID)); }

			if (NameComponent* name = world->TryGetComponent<NameComponent>(entity)) {
				return std::format("Name: {}", name->name);
			}
			return std::format("Object ({})", Engine::ToString(entityUUID));
		}

		// エンティティ参照のツールチップテキストを構築する
		std::string BuildEntityReferenceTooltip(UUID entityUUID, ECSWorld* world) {
			if (!entityUUID) { return {}; }
			if (!world) { return std::format("UUID: {}", Engine::ToString(entityUUID)); }

			const Entity entity = world->FindByUUID(entityUUID);
			if (!world->IsAlive(entity)) { return std::format("Object not found\nUUID: {}", Engine::ToString(entityUUID)); }

			if (NameComponent* name = world->TryGetComponent<NameComponent>(entity)) {
				return std::format("Name: {}\nUUID: {}", name->name, Engine::ToString(entityUUID));
			}
			return std::format("UUID : {}", Engine::ToString(entityUUID));
		}

	} // namespace
} // Engine

Engine::MyGUI::ScopedAssetReveal::ScopedAssetReveal(IEditorPanelHost* host) : previous_(assetRevealHost) {

	assetRevealHost = host;
}

Engine::MyGUI::ScopedAssetReveal::~ScopedAssetReveal() {

	assetRevealHost = previous_;
}

Engine::ValueEditResult Engine::MyGUI::AssetReferenceField(const char* label, AssetID& value, const AssetDatabase* assetDatabase, const std::initializer_list<AssetType>& acceptedTypes, const AssetEditSetting& setting) {
	ValueEditResult result{};
	// 行の開始
	if (setting.useAutoPropertyRow) { if (!BeginPropertyRow(label, setting.propertyRow)) { return result; } }

	const bool hasValue = static_cast<bool>(value);
	// 値が未設定でも既定アセットが渡されていれば、描画で効く既定の名前を表示する
	const bool usesDefault = !hasValue && static_cast<bool>(setting.defaultAssetID);
	std::string displayText = setting.resolvedLabel.empty() ? BuildAssetReferenceLabel(value, assetDatabase, acceptedTypes) : setting.resolvedLabel;
	if (usesDefault) {

		const AssetMeta* defaultMeta = assetDatabase ? assetDatabase->Find(setting.defaultAssetID) : nullptr;
		const std::string defaultName = defaultMeta ?
			MakeAssetDisplayNameFromPath(defaultMeta->assetPath) : Engine::ToString(setting.defaultAssetID);
		displayText = std::format("Default: {}", defaultName);
	}

	// プレビュー画像の解決で設定がなければデータベースから検索
	const AssetID previewAssetID = hasValue ? value : setting.defaultAssetID;
	ImTextureID resolvedPreviewID = setting.previewTextureID;
	if (resolvedPreviewID == ImTextureID{}) {
		resolvedPreviewID = ResolveTextureAssetPreview(setting.graphicsCore, assetDatabase, previewAssetID);
	}

	// 完全な未設定時のみグレーアウトし、既定が効くときは通常表示にする
	if (!hasValue && !usesDefault) { ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)); }

	float buttonWidth = (std::max)(1.0f, ImGui::GetContentRegionAvail().x - setting.reserveRightWidth);
	ImVec2 button = setting.buttonSize.has_value() ? setting.buttonSize.value() : ImVec2(buttonWidth, ImGui::GetFrameHeight());
	ImGui::Button(displayText.c_str(), button);

	if (!hasValue && !usesDefault) { ImGui::PopStyleColor(); }

	result.anyItemActive = ImGui::IsItemActive();
	const bool editable = (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) == 0;

	const bool canDelete = hasValue && setting.allowDelete && editable;
	if ((canDelete || (assetRevealHost && previewAssetID)) && ImGui::BeginPopupContextItem("##AssetReferenceMenu")) {
		DrawAssetRevealMenu(assetDatabase, previewAssetID);
		if (canDelete && ImGui::MenuItem("Delete")) { value = AssetID{}; result.valueChanged = true; result.editFinished = true; }
		ImGui::EndPopup();
	}

	// ツールチップとプレビュー画像の表示
	if (setting.showTooltip && !ImGui::GetDragDropPayload() && ImGui::BeginItemTooltip()) {
		const std::string tooltip = setting.resolvedLabel.empty() ? BuildAssetReferenceTooltip(value, assetDatabase, acceptedTypes) : setting.resolvedLabel;
		ImGui::TextUnformatted(tooltip.c_str());
		if (resolvedPreviewID != ImTextureID{}) {
			ImGui::Image(resolvedPreviewID, ImVec2(128.0f, 128.0f));
		}
		ImGui::EndTooltip();
	}

	// ドラッグ＆ドロップ受け入れ処理
	const auto* dropped = IEditorPanel::GetProjectAssetDragPayload();
	if (editable && dropped && !dropped->isDirectory && dropped->assetID && ImGui::BeginDragDropTarget()) {
		if ((!assetDatabase || assetDatabase->Find(dropped->assetID)) &&
			IsAcceptedAssetType(ResolveDroppedAssetType(*dropped, assetDatabase), acceptedTypes) &&
			(!setting.acceptAsset || setting.acceptAsset(dropped->assetID))) {
			const auto* payload = ImGui::AcceptDragDropPayload(IEditorPanel::kProjectAssetDragDropPayloadType);
			if (payload && payload->IsDelivery() && value != dropped->assetID) {
				value = dropped->assetID;
				result.valueChanged = result.editFinished = true;
			}
		}
		ImGui::EndDragDropTarget();
	}
	if (setting.useAutoPropertyRow) { EndPropertyRow(); }
	return result;
}

Engine::ValueEditResult Engine::MyGUI::EntityReferenceField(const char* label, UUID& value,
	ECSWorld* world, const EntityEditSetting& setting) {

	ValueEditResult result;
	if (setting.useAutoPropertyRow && !BeginPropertyRow(label, setting.propertyRow)) return result;
	ImGui::PushID(label);
	const bool hasValue = value || setting.hasStoredReference;
	const std::string display = !value && setting.hasStoredReference ?
		"Reference not found: " + std::string(setting.missingReferenceID) : BuildEntityReferenceLabel(value, world);
	if (!hasValue) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
	const ImVec2 size = setting.buttonSize.value_or(ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight()));
	if (ImGui::Button((display + "###EntityValue").c_str(), size) && world) ImGui::OpenPopup("##EntityCandidates");
	if (!hasValue) ImGui::PopStyleColor();
	result.anyItemActive = ImGui::IsItemActive();
	if (ImGui::BeginPopupContextItem("##EntityReferenceMenu")) {
		ImGui::BeginDisabled(!hasValue);
		if (ImGui::MenuItem("Clear Reference")) {
			value = {};
			result.valueChanged = result.editFinished = true;
		}
		ImGui::EndDisabled();
		ImGui::EndPopup();
	}
	if (ImGui::BeginDragDropTarget()) {
		const auto* payload = ImGui::GetDragDropPayload();
		UUID candidate;
		const bool valid = world && payload && payload->IsDataType(IEditorPanel::kHierarchyDragDropPayloadType) && TryReadEntityPayload(payload, candidate) && world->IsAlive(world->FindByUUID(candidate));
		const bool accepted = valid && (!setting.acceptEntity || setting.acceptEntity(*world, world->FindByUUID(candidate)));
		if (accepted) {
			if (const auto* delivered = ImGui::AcceptDragDropPayload(IEditorPanel::kHierarchyDragDropPayloadType);
				delivered && delivered->IsDelivery() && value != candidate) {
				value = candidate;
				result.valueChanged = result.editFinished = true;
			}
		} else if (valid && setting.rejectReason) ImGui::SetTooltip("%s", setting.rejectReason);
		ImGui::EndDragDropTarget();
	}
	if (hasValue && ImGui::BeginItemTooltip()) {
		ImGui::TextUnformatted(!value && setting.hasStoredReference ? display.c_str() : BuildEntityReferenceTooltip(value, world).c_str());
		ImGui::EndTooltip();
	}
	if (ImGui::BeginPopup("##EntityCandidates")) {
		if (world) world->ForEach<SceneObjectComponent>([&](Entity entity, SceneObjectComponent&) {
			if (setting.acceptEntity && !setting.acceptEntity(*world, entity)) return;
			ImGui::PushID(static_cast<int>(entity.index));
			const UUID id = world->GetUUID(entity);
			if (ImGui::Selectable(BuildEntityReferenceLabel(id, world).c_str(), value == id)) {
				value = id;
				result.valueChanged = result.editFinished = true;
			}
			ImGui::PopID();
		});
		ImGui::EndPopup();
	}
	ImGui::PopID();
	if (setting.useAutoPropertyRow) EndPropertyRow();
	return result;
}

namespace Engine {
	ValueEditResult MyGUI::ObjectOrAssetReferenceField(const char* label, UUID& object, AssetID& asset,
		ECSWorld* world, const AssetDatabase* database, const std::initializer_list<AssetType>& acceptedTypes,
		const EntityEditSetting& setting, const std::function<const char*(AssetID)>& validateAsset) {

		ValueEditResult result;
		if (!BeginPropertyRow(label, setting.propertyRow)) return result;
		ImGui::PushID(label);
		const bool hasValue = object || asset || setting.hasStoredReference;
		std::string display;
		if (object) display = BuildEntityReferenceLabel(object, world);
		else if (asset) display = BuildAssetReferenceLabel(asset, database, acceptedTypes);
		else if (setting.hasStoredReference) display = std::format("Reference not found: {}", setting.missingReferenceID);
		else display = std::format("None (Object {})", BuildAcceptedExtensionsHint(acceptedTypes));
		if (!hasValue) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		const ImVec2 size = setting.buttonSize.value_or(ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight()));
		if (ImGui::Button((display + "###Source").c_str(), size)) ImGui::OpenPopup("Candidates");
		if (!hasValue) ImGui::PopStyleColor();
		result.anyItemActive = ImGui::IsItemActive();
		const bool editable = (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) == 0;
		const auto select = [&](UUID candidate, AssetID selectedAsset) {
			if (object == candidate && asset == selectedAsset && !(setting.hasStoredReference && !object)) return;
			object = candidate;
			asset = selectedAsset;
			result.valueChanged = result.editFinished = true;
		};
		if (hasValue && ImGui::BeginPopupContextItem("SourceMenu")) {
			DrawAssetRevealMenu(database, asset);
			if (ImGui::MenuItem("Delete")) select({}, {});
			ImGui::EndPopup();
		}
		if (editable && ImGui::BeginDragDropTarget()) {
			const auto* payload = ImGui::GetDragDropPayload();
			UUID candidate;
			EditorAssetDragDropPayload dropped;
			if (payload && payload->IsDataType(IEditorPanel::kHierarchyDragDropPayloadType) && world &&
				TryReadEntityPayload(payload, candidate) && world->IsAlive(world->FindByUUID(candidate))) {
				if (!setting.acceptEntity || setting.acceptEntity(*world, world->FindByUUID(candidate))) {
					if (const auto* delivered = ImGui::AcceptDragDropPayload(IEditorPanel::kHierarchyDragDropPayloadType);
						delivered && delivered->IsDelivery()) select(candidate, {});
				} else if (setting.rejectReason) ImGui::SetTooltip("%s", setting.rejectReason);
			} else if (payload && payload->IsDataType(IEditorPanel::kProjectAssetDragDropPayloadType) &&
				TryReadAssetPayload(payload, dropped) && !dropped.isDirectory && dropped.assetID &&
				(!database || database->Find(dropped.assetID))) {
				const bool accepts = IsAcceptedAssetType(ResolveDroppedAssetType(dropped, database), acceptedTypes);
				const char* reason = !accepts ? "Choose a supported asset type." :
					validateAsset ? validateAsset(dropped.assetID) : nullptr;
				if (!reason) {
					if (const auto* delivered = ImGui::AcceptDragDropPayload(IEditorPanel::kProjectAssetDragDropPayloadType);
						delivered && delivered->IsDelivery()) select({}, dropped.assetID);
				}
			}
			ImGui::EndDragDropTarget();
		}
		if (hasValue && !ImGui::GetDragDropPayload() && ImGui::BeginItemTooltip()) {
			const auto tooltip = object ? BuildEntityReferenceTooltip(object, world) :
				asset ? BuildAssetReferenceTooltip(asset, database, acceptedTypes) : display;
			ImGui::TextUnformatted(tooltip.c_str());
			ImGui::EndTooltip();
		}
		if (ImGui::BeginPopup("Candidates")) {
			if (ImGui::BeginMenu("Object")) {
				if (world) world->ForEach<SceneObjectComponent>([&](Entity entity, SceneObjectComponent&) {
					if (setting.acceptEntity && !setting.acceptEntity(*world, entity)) return;
					ImGui::PushID(static_cast<int>(entity.index));
					const auto id = world->GetUUID(entity);
					if (ImGui::Selectable(BuildEntityReferenceLabel(id, world).c_str(), object == id)) select(id, {});
					ImGui::PopID();
				});
				ImGui::EndMenu();
			}
			for (AssetType type : acceptedTypes) {
				if (!ImGui::BeginMenu(EnumAdapter<AssetType>::ToString(type))) continue;
				if (database) for (const auto& [id, meta] : database->GetAssets()) {
					if (meta.type != type || meta.assetPath.starts_with("Library/") || (validateAsset && validateAsset(id))) continue;
					ImGui::PushID(ToString(id).c_str());
					if (ImGui::Selectable(meta.assetPath.c_str(), asset == id)) select({}, id);
					ImGui::PopID();
				}
				ImGui::EndMenu();
			}
			ImGui::EndPopup();
		}
		ImGui::PopID();
		EndPropertyRow();
		return result;
	}
}
