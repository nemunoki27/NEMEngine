#include "InspectorPanel.h"
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include "InspectorSelectionDisplay.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Commands/Entity/EntityPropertyCommands.h>
#include <Engine/Editor/Assets/Importer/Font/FontCharacterUpdates.h>
#include <Engine/Editor/Assets/Importer/Font/MSDFFontGenerator.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Editor/Commands/Components/SetSerializedComponentCommand.h>
#include <Engine/Editor/Settings/ProjectTagSettings.h>
#include <Engine/Editor/Tools/Core/IEditorTool.h>
#include <Engine/Editor/Tools/Core/EditorToolUI.h>
#include <Engine/Editor/Git/GitWorkspaceGuard.h>
#include <Engine/Core/Tools/Registry/ToolRegistry.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Watch/PublishedAssetChanges.h>
#include <Engine/Core/World/Components/Scene/NameComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Inspectors/Builtin/Asset/TextureAssetInspectorDrawer.h>
#include <Engine/Editor/UI/Inspectors/Builtin/Asset/RenderTextureAssetInspectorDrawer.h>
#include <Engine/Editor/UI/Inspectors/Builtin/Asset/FoliageAssetInspectorDrawer.h>
#include <Engine/Editor/UI/Inspectors/Builtin/Asset/PaintMaterialInspectorDrawer.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>

// c++
#include <memory>
#include <string>
#include <vector>

//============================================================================
//	InspectorPanel classMethods
//============================================================================

Engine::InspectorPanel::InspectorPanel(const std::string& instanceID, bool primaryInstance) {

	ConfigureInstance("Inspector", instanceID, primaryInstance);

	componentSession_.Init();

	// アセット種別ごとのInspector表示を登録する
	assetInspectorRegistry_.Register(std::make_unique<TextureAssetInspectorDrawer>());
	assetInspectorRegistry_.Register(std::make_unique<RenderTextureAssetInspectorDrawer>());
	assetInspectorRegistry_.Register(std::make_unique<FoliageAssetInspectorDrawer>());
	assetInspectorRegistry_.Register(std::make_unique<PaintMaterialInspectorDrawer>());
}

nlohmann::json Engine::InspectorPanel::SaveLayoutState() const {

	if (lockedInspection_.IsSet()) return {{"mode", "LockedTool"}, {"inspectionTarget", lockedInspection_}};
	return {
		{"mode", lockedEntityUUID_ ? "LockedEntity" : "FollowSelection"},
		{"lockedEntityUUID", lockedEntityUUID_ ? ToString(lockedEntityUUID_) : std::string{}},
	};
}

void Engine::InspectorPanel::LoadLayoutState(const nlohmann::json& state) {

	lockedEntityUUID_ = {};
	lockedInspection_ = {};
	if (state.is_object() && state.value("mode", std::string{}) == "LockedTool") {
		const auto found = state.find("inspectionTarget");
		if (found != state.end()) lockedInspection_ = found->get<EditorInspectionTarget>();
		return;
	}
	if (!state.is_object() || state.value("mode", std::string{}) != "LockedEntity") {
		return;
	}
	lockedEntityUUID_ = FromString16Hex(state.value("lockedEntityUUID", std::string{}));
}

nlohmann::json Engine::InspectorPanel::MakeDuplicateState(const EditorPanelContext& context) const {

	if (lockedInspection_.IsSet()) return {{"mode", "LockedTool"}, {"inspectionTarget", lockedInspection_}};
	if (!lockedEntityUUID_ && context.editorState && context.editorState->selectionKind == EditorSelectionKind::Tool)
		return {{"mode", "LockedTool"}, {"inspectionTarget", context.editorState->inspectionTarget}};
	UUID targetUUID = lockedEntityUUID_;
	ECSWorld* world = context.GetWorld();
	const Entity selected = context.editorState ? context.editorState->ResolveComponentSelection(world) : Entity::Null();
	if (!targetUUID && world && world->IsAlive(selected)) {
		targetUUID = world->GetUUID(selected);
	}

	return {
		{"mode", "LockedEntity"},
		{"lockedEntityUUID", targetUUID ? ToString(targetUUID) : std::string{}},
	};
}

bool Engine::InspectorPanel::CanDuplicate(const EditorPanelContext& context) const {

	if (lockedInspection_.IsSet()) return EditorToolUI::IsInspectionTargetValid(lockedInspection_);
	if (!lockedEntityUUID_ && context.editorState && context.editorState->selectionKind == EditorSelectionKind::Tool)
		return EditorToolUI::IsInspectionTargetValid(context.editorState->inspectionTarget);
	ECSWorld* world = context.GetWorld();
	if (!world) {
		return false;
	}
	if (lockedEntityUUID_) {
		return world->IsAlive(world->FindByUUID(lockedEntityUUID_));
	}
	return context.editorState && world->IsAlive(context.editorState->ResolveComponentSelection(world));
}

void Engine::InspectorPanel::EndPreview() {

	componentSession_.EndPreview();
	materialSession_.EndEdit();
}

void Engine::InspectorPanel::Draw(const EditorPanelContext& context) {

	const MyGUI::ScopedAssetReveal assetReveal(context.host);
	// インスペクターパネルの表示状態を確認
	bool* open = ResolveOpenState(&context.layoutState->showInspector);
	ECSWorld* previewWorld = context.GetWorld();
	Entity previewEntity = Entity::Null();
	if (*open && previewWorld) {
		if (lockedEntityUUID_) {
			previewEntity = previewWorld->FindByUUID(lockedEntityUUID_);
		} else if (context.editorState) {
			previewEntity = context.editorState->ResolveComponentSelection(previewWorld);
		}
	}
	componentSession_.SyncPreviewOwner(previewWorld, previewEntity);
	if (!*open || lockedEntityUUID_ || lockedInspection_.IsSet() || !context.editorState ||
		context.editorState->selectionKind != EditorSelectionKind::Asset) {
		materialSession_.EndEdit();
	}
	if (!*open) {
		EndPreview();
	}
	assetEditSession_.KeepPanelOpen(*open);
	if (!*open) {
		prefabSession_.Clear();
		return;
	}

	ECSWorld* world = context.GetWorld();
	Entity lockedEntity = Entity::Null();
	std::string displayName = "Inspector";
	if (lockedInspection_.IsSet()) displayName = "Inspector: Timeline";
	if (lockedEntityUUID_) {

		lockedEntity = world ? world->FindByUUID(lockedEntityUUID_) : Entity::Null();
		displayName = world && world->IsAlive(lockedEntity) ? "Inspector: " + GetEntityDisplayName(*world, lockedEntity)
															: "Inspector: Missing Entity";
	}

	const std::string windowName = MakeWindowName(displayName);
	ApplyInitialDock();
	const bool visible = Engine::EditorWindowPresentation::Begin(windowName.c_str(), open);
	assetEditSession_.KeepPanelOpen(*open);
	if (assetEditSession_.ResolvePanelClose(context, *open)) {
		materialSession_.EndEdit();
		ImGui::End();
		return;
	}
	if (context.host && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
		context.host->NotifyEditorCommandPanelFocused(EditorCommandPanelKind::Scene);
	}
	if (!visible) {
		materialSession_.EndEdit();
		DrawTitleBarContextMenu(context);
		ImGui::End();
		return;
	}
	DrawTitleBarContextMenu(context);

	if (lockedInspection_.IsSet() || (!lockedEntityUUID_ && context.editorState->selectionKind == EditorSelectionKind::Tool)) {

		if (context.host && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
			context.host->NotifyEditorCommandPanelFocused(EditorCommandPanelKind::Tool);
		ImGui::SetWindowFontScale(fontScale_);
		const auto& target = lockedInspection_.IsSet() ? lockedInspection_ : context.editorState->inspectionTarget;
		if (!EditorToolUI::DrawInspection(context, target)) MyGUI::Text("Selection", "The item being edited could not be found.");
		ImGui::SetWindowFontScale(1.0f);
		ImGui::End();
		return;
	}

	if (!lockedEntityUUID_ && context.editorState->selectionKind == EditorSelectionKind::Asset) {

		ImGui::SetWindowFontScale(fontScale_);
		DrawSelectedAssetInspector(context);
		ImGui::SetWindowFontScale(1.0f);
		ImGui::End();
		return;
	}
	// スキンメッシュのジョイント選択時は専用のインスペクターを出す
	if (!lockedEntityUUID_ && context.editorState->selectionKind == EditorSelectionKind::Joint) {

		ImGui::SetWindowFontScale(fontScale_);
		InspectorSelectionDisplay::DrawJointInspector(context);
		ImGui::SetWindowFontScale(1.0f);
		ImGui::End();
		return;
	}

	if (lockedEntityUUID_ && (!world || !world->IsAlive(lockedEntity))) {

		ImGui::TextDisabled("The pinned object could not be found.");
		ImGui::End();
		return;
	}
	if (!lockedEntityUUID_ && !context.editorState->HasValidSelection(world)) {

		ImGui::TextDisabled("No object selected");
		ImGui::End();
		return;
	}

	// 選択されているエンティティを取得
	Entity selected = lockedEntityUUID_ ? lockedEntity : context.editorState->selectedEntity;

	ImGui::SetWindowFontScale(fontScale_);

	// エンティティのヘッダー部分を描画
	DrawEntityHeader(context, *world, selected);
	// コンポーネント操作UI
	componentSession_.DrawComponentToolbar(context, *world, selected);

	// プレファブインスタンスならオーバーライド一覧UIを描画する
	prefabSession_.Draw(context, *world, selected);

	// Entity情報と操作ボタンを固定し、コンポーネント一覧だけを残り領域でスクロールする
	const bool componentsVisible = ImGui::BeginChild("##InspectorComponents", ImVec2(0.0f, 0.0f), true);
	// Childは別Windowとして扱われるため、Inspectorの文字倍率を明示的に引き継ぐ
	ImGui::SetWindowFontScale(fontScale_);
	if (componentsVisible) {

		// D&D中もコンポーネント一覧上のホイール操作を受け付ける
		if (ImGui::GetDragDropPayload() != nullptr && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {

			const float wheel = ImGui::GetIO().MouseWheel;
			if (wheel != 0.0f) {
				ImGui::SetScrollY(ImGui::GetScrollY() - wheel * ImGui::GetFontSize() * 3.0f);
			}
		}

		componentSession_.DrawComponents(context, *world, selected);
	}
	ImGui::EndChild();
	componentSession_.DrawScriptAssetDropTarget(context, selected);

	ImGui::SetWindowFontScale(1.0f);

	ImGui::End();
}

void Engine::InspectorPanel::SyncNameBufferIfNeeded(ECSWorld& world, const Entity& entity) {

	// 同じEntityの編集中はバッファを保持する
	const UUID stableUUID = world.GetUUID(entity);
	if (editingNameEntityStableUUID_ == stableUUID) {
		return;
	}

	// 名前編集対象のエンティティが変わったので、バッファを同期する
	editingNameEntityStableUUID_ = stableUUID;
	if (world.HasComponent<NameComponent>(entity)) {

		nameEditBuffer_ = world.GetComponent<NameComponent>(entity).name;
	} else {

		nameEditBuffer_ = "GameObject";
	}
}

void Engine::InspectorPanel::DrawEntityHeader(const EditorPanelContext& context, ECSWorld& world, const Entity& entity) {

	//============================================================================
	//	エンティティの名前編集
	//============================================================================
	// 現在の名前を取得する
	std::string currentName = "GameObject";
	if (world.HasComponent<NameComponent>(entity)) {
		currentName = world.GetComponent<NameComponent>(entity).name;
	}

	// 編集対象のエンティティが変わったらバッファを同期する
	UUID stableUUID = world.GetUUID(entity);
	if (editingNameEntityStableUUID_ != stableUUID) {
		SyncNameBufferIfNeeded(world, entity);
	}

	// 名前の入力欄を表示する
	auto editResult = MyGUI::InputText("Name", nameEditBuffer_);
	if (editResult.editFinished) {
		if (nameEditBuffer_ != currentName) {
			if (context.IsPlaying()) {
				// Play中は実行Worldの名前だけを書き換える
				if (auto* name = world.TryGetComponent<NameComponent>(entity)) {
					name->name = nameEditBuffer_;
					world.MarkComponentModified<NameComponent>(entity);
				}
			} else {
				context.host->ExecuteEditorCommand(std::make_unique<RenameEntityCommand>(entity, nameEditBuffer_));
			}
		}
	}

	// アクティブ中は同期
	if (!editResult.anyItemActive) {
		SyncNameBufferIfNeeded(world, entity);
	}

	//============================================================================
	//	タグ、固定リストから選ぶ
	//============================================================================
	std::string currentTag = "Untagged";
	if (world.HasComponent<SceneObjectComponent>(entity)) {
		currentTag = world.GetComponent<SceneObjectComponent>(entity).tag;
	}

	const std::vector<std::string>& tags = context.tagSettings->GetTags();
	std::string editTag = currentTag;
	auto tagResult = MyGUI::StringCombo("Tag", editTag, std::span<const std::string>(tags.data(), tags.size()));
	if (tagResult.valueChanged && editTag != currentTag) {
		if (context.IsPlaying()) {
			// Play中は実行Worldのタグだけを書き換える
			if (auto* sceneObject = world.TryGetComponent<SceneObjectComponent>(entity)) {
				sceneObject->tag = editTag;
				world.MarkComponentModified<SceneObjectComponent>(entity);
			}
		} else {
			context.host->ExecuteEditorCommand(std::make_unique<SetEntityTagCommand>(entity, editTag));
		}
	}

	// タグ管理ツールを開く
	ImGui::SameLine();
	if (ImGui::SmallButton("...##OpenTagManager")) {
		if (ITool* tool = ToolRegistry::GetInstance().Find("engine.tag_manager")) {
			if (auto* tagManager = dynamic_cast<IEditorTool*>(tool)) {
				tagManager->OpenEditorTool();
			}
		}
	}

	if (const auto* object = world.TryGetComponent<SceneObjectComponent>(entity)) {
		int layer = static_cast<int>(object->layer);
		const auto edit = MyGUI::DragInt("Layer", layer, {.minValue = 0, .maxValue = 31});
		if (edit.editFinished && static_cast<uint32_t>(layer) != object->layer) {
			nlohmann::json before;
			world.SerializeComponentToJson(entity, "SceneObject", before);
			auto after = before;
			after["layer"] = layer;
			context.host->ExecuteEditorCommand(std::make_unique<SetSerializedComponentCommand>(entity, "SceneObject", before, after));
		}
	}
	ImGui::Spacing();
	ImGui::Separator();
}

void Engine::InspectorPanel::DrawSelectedAssetInspector(const EditorPanelContext& context) {

	if (!context.editorContext || !context.editorContext->assetDatabase || !context.editorState->selectedAsset) {
		materialSession_.EndEdit();
		ImGui::TextDisabled("Asset is not selected.");
		return;
	}

	AssetDatabase* database = context.editorContext->assetDatabase;
	const AssetMeta* meta = database->Find(context.editorState->selectedAsset);
	if (!meta) {

		materialSession_.EndEdit();
		ImGui::TextDisabled("Selected asset was not found.");
		return;
	}

	if (GitWorkspaceGuard::IsConflicted(database->ResolveFullPath(meta->guid))) {
		ImGui::TextWrapped("Resolve the Git conflict before editing this asset.");
		return;
	}
	if (meta->type == AssetType::Material) {
		assetEditSession_.TrackDrawer(nullptr, {});
		materialSession_.DrawMaterialAssetInspector(context, *meta);
		return;
	}

	materialSession_.EndEdit();
	ImGui::Text("Asset");
	ImGui::Separator();
	MyGUI::Text("Path", meta->assetPath);
	MyGUI::Text("Type", EnumAdapter<AssetType>::ToString(meta->type));
	MyGUI::Text("ID", ToString(meta->guid));
	ImGui::Spacing();

	const bool readOnly = !RuntimePaths::CanWritePath(database->ResolveFullPath(meta->guid));
	if (readOnly) { ImGui::TextWrapped("Copy this engine asset to GameAssets to edit it."); }
	ImGui::BeginDisabled(readOnly);
	const auto drawDetails = [&] {
		if (meta->type == AssetType::Font && MSDFFontGenerator::IsFontSourceExtension(database->ResolveFullPath(meta->guid))) {
			assetEditSession_.TrackDrawer(nullptr, {});
			const auto id = meta->guid;
			const auto saved = meta->importerSettings.value("additionalCharacters", std::string{});
			if (fontSettingsAsset_ != id) {
				fontSettingsAsset_ = id;
				additionalFontCharacters_ = saved;
			}
			MyGUI::InputText("Additional Characters", additionalFontCharacters_, { .multiLine = true });
			ImGui::BeginDisabled(additionalFontCharacters_ == saved);
			if (ImGui::Button("Apply")) {
				auto settings = meta->importerSettings;
				settings["additionalCharacters"] = additionalFontCharacters_;
				if (database->UpdateImporterSettings(id, settings, meta->importerVersion)) {
					PublishedAssetChanges::RecordMetadataWrite(*database, id);
					if (auto* updates = context.editorContext->fontCharacterUpdates) updates->Request(database->ResolveFullPath(id));
				} else {
					Logger::Output(LogType::Engine, spdlog::level::warn, "[フォント] 追加文字の設定を保存できません");
				}
			}
			ImGui::EndDisabled();
			return;
		}
		// Asset種別の編集Drawerへ渡す
		if (IAssetInspectorDrawer* drawer = assetInspectorRegistry_.Find(meta->type)) {

			const AssetID mesh = meta->type == AssetType::Mesh ? meta->guid : AssetID{};
			assetEditSession_.TrackDrawer(drawer, meta->guid);
			drawer->Draw(context, *meta);
			// 保存で索引が更新された場合も最新のメタデータで描画する
			if (mesh) {
				if (const auto* current = database->Find(mesh)) modelPreview_.DrawMeshAssetInspector(context, *current);
			}
			return;
		}
		assetEditSession_.TrackDrawer(nullptr, {});

		if (meta->type == AssetType::Mesh) {

			modelPreview_.DrawMeshAssetInspector(context, *meta);
			return;
		}

		ImGui::TextDisabled("This asset type has no editable properties.");
	};
	drawDetails();
	ImGui::EndDisabled();
}

bool Engine::InspectorPanel::HasPendingEdits() const {

	return assetEditSession_.HasPendingEdits();
}

void Engine::InspectorPanel::RequestResolvePendingEdits() {

	assetEditSession_.RequestResolvePendingEdits();
}

Engine::EditorPanelCloseResult Engine::InspectorPanel::ConsumePendingEditCloseResult() {

	return assetEditSession_.ConsumePendingEditCloseResult();
}
