#include "HierarchyEntityTree.h"
#include "HierarchyEntityOperations.h"
#include "HierarchyMeshTree.h"
#include "HierarchyDropTargets.h"
#include "HierarchyEntityMenu.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <Engine/Editor/Commands/Entity/ReparentEntitiesCommand.h>
#include <Engine/Core/World/Components/Transform/HierarchyComponent.h>
#include <Engine/Core/World/Components/Scene/NameComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Core/World/Components/Prefab/PrefabLinkComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/World/Scene/Runtime/SceneInstanceManager.h>
#include <Engine/Core/World/Components/Animation/SkinnedAnimationComponent.h>
#include <Engine/Core/World/Components/Animation/JointAttachmentComponent.h>
#include <Engine/Core/World/Systems/Animation/JointAttachmentUtility.h>
#include <Engine/Core/Rendering/Textures/TextureUploadService.h>
#include <Engine/Editor/Utility/EditorTextureHelper.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>
#include <vector>

using namespace Engine::HierarchyEntityOperations;

namespace {

	constexpr const char* kActiveEyeTextureKey = "editor:hierarchy:entityActiveEye";
	constexpr const char* kInactiveEyeTextureKey = "editor:hierarchy:entityActiveOffEye";
	constexpr float kActiveIconScale = 0.92f;
	constexpr float kEntityNodeFontScale = 0.88f;
}

Engine::HierarchyEntityTree::HierarchyEntityTree(TextureUploadService& textureUploadService)
	: textureUploadService_(textureUploadService) {

	RequestActiveIconTextures();
}

void Engine::HierarchyEntityTree::DrawSearch() {

	const ImTextureID searchIcon = EditorTextureHelper::GetSearchIcon(textureUploadService_);
	if (searchFilter_.DrawInput("##HierarchySearch", searchIcon, "Search...")) {
		searchMatches_.clear();
	}
}

void Engine::HierarchyEntityTree::BeginFrame(ECSWorld& world) {

	if (searchFilter_.IsActive() && (searchWorld_ != world.GetLifetime() || searchRevision_ != world.GetDataRevision())) {

		searchMatches_.clear();
		searchWorld_ = world.GetLifetime();
		searchRevision_ = world.GetDataRevision();
	}
	activeTexture_ = EditorTextureHelper::GetImTextureID(textureUploadService_, kActiveEyeTextureKey);
	inactiveTexture_ = EditorTextureHelper::GetImTextureID(textureUploadService_, kInactiveEyeTextureKey);
	clipLeafRows_ = !ImGui::IsAnyItemActive() && !ImGui::GetDragDropPayload() &&
		!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && !ImGui::IsKeyDown(ImGuiKey_Tab) &&
		!ImGui::GetCurrentContext()->NavMoveSubmitted;

	visibleEntityRowIndex_ = 0;
	rowHeight_ = std::ceil(ImGui::GetFrameHeight()) - 6.0f;
	activeIconSize_ = ImGui::GetTextLineHeight() * kActiveIconScale;
	entityNodeFontScale_ = ImGui::GetCurrentWindow()->FontWindowScale * kEntityNodeFontScale;
}

void Engine::HierarchyEntityTree::RequestActiveIconTextures() {

	textureUploadService_.RequestTextureFile(
		kActiveEyeTextureKey, EditorTextureHelper::MakeEditorTexturePath("Hierarchy", "entityActiveEye.dds"));
	textureUploadService_.RequestTextureFile(
		kInactiveEyeTextureKey, EditorTextureHelper::MakeEditorTexturePath("Hierarchy", "entityActiveOffEye.dds"));
}

void Engine::HierarchyEntityTree::DrawActiveToggleIcon(const EditorPanelContext& context, ECSWorld& world, const Entity& entity,
	bool activeSelf, bool& leftClicked, bool& rightClicked) {

	leftClicked = false;
	rightClicked = false;

	const ImTextureID textureID = activeSelf ? activeTexture_ : inactiveTexture_;

	bool toggled = false;
	if (textureID != ImTextureID{}) {

		const float paddingY = (rowHeight_ - activeIconSize_) * 0.5f;
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, paddingY));
		ImGui::PushStyleColor(ImGuiCol_Button, Engine::EditorPalette::Get("Panels.Hierarchy.eye"));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Engine::EditorPalette::Get("Panels.Hierarchy.eyeHover"));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, Engine::EditorPalette::Get("Panels.Hierarchy.eyePress"));
		toggled = ImGui::ImageButton("##ActiveEye", textureID, ImVec2(activeIconSize_, activeIconSize_));
		ImGui::PopStyleColor(3);
		ImGui::PopStyleVar();
	} else {

		// 行の基準線に代替のチェックボックスを揃える
		const float previousFontScale = ImGui::GetCurrentWindow()->FontWindowScale;
		ImGui::SetWindowFontScale(entityNodeFontScale_);
		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (rowHeight_ - ImGui::GetTextLineHeight()) * 0.5f);
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.0f);
		bool editedActiveSelf = activeSelf;
		toggled = ImGui::Checkbox("##Active", &editedActiveSelf);
		ImGui::PopStyleVar(2);
		ImGui::SetWindowFontScale(previousFontScale);
	}

	leftClicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
	rightClicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);

	if (toggled && world.IsAlive(entity)) {

		// 選択中のエンティティなら全選択へ同じ状態を適用する
		const bool newActive = !activeSelf;
		SetEntityActiveFromHierarchy(context, world, entity, newActive);
	}
}

void Engine::HierarchyEntityTree::DrawEntityNode(
	const EditorPanelContext& context, ECSWorld& world, const Entity& entity, bool forceVisible) {

	const auto* sceneObject = world.TryGetComponent<SceneObjectComponent>(entity);
	if (!sceneObject) return;
	const auto* hierarchy = world.TryGetComponent<HierarchyComponent>(entity);
	const Entity firstChild = hierarchy ? hierarchy->firstChild : Entity::Null();
	const bool hasChildren = world.IsAlive(firstChild);
	// スキンメッシュのジョイントを持っているか
	bool hasSkinnedMeshChildren = false;
	if (world.HasComponent<SkinnedAnimationComponent>(entity)) {

		const SkinnedAnimationRuntimeData* runtime = TryGetSkinnedAnimationRuntime(world, entity);
		hasSkinnedMeshChildren = runtime && !runtime->skeleton.joints.empty();
	}

	// ツリー表示できる子がいるか
	const bool hasAnyTreeChildren = hasChildren || hasSkinnedMeshChildren;
	// 子を開閉しない行は表示範囲外でも交互色と高さだけ進める
	if (!hasAnyTreeChildren && clipLeafRows_) {
		const auto& clip = ImGui::GetCurrentWindow()->ClipRect;
		const float y = ImGui::GetCursorScreenPos().y;
		if (y + rowHeight_ < clip.Min.y || clip.Max.y < y) {

			++visibleEntityRowIndex_;
			ImGui::Dummy(ImVec2(0.0f, rowHeight_));
			return;
		}
	}

	const bool drawDescendants = forceVisible || EntityMatchesSearch(world, entity);
	const bool activeSelf = sceneObject->activeSelf;
	const bool activeInHierarchy = sceneObject->activeInHierarchy;
	const bool isSelected = context.editorState && context.editorState->IsEntitySelected(entity);

	// ノードのフラグを設定
	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding;
	if (isSelected) {
		flags |= ImGuiTreeNodeFlags_Selected;
	}
	if (!hasAnyTreeChildren) {
		flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
	}
	if (searchFilter_.IsActive() && hasAnyTreeChildren) {
		ImGui::SetNextItemOpen(true, ImGuiCond_Always);
	}

	// 表示名はNameComponentの文字列を直接参照して行ごとの確保を避ける
	const char* displayName = "GameObject";
	if (const NameComponent* name = world.TryGetComponent<NameComponent>(entity); name && !name->name.empty()) {
		displayName = name->name.c_str();
	}

	// 階層全体の左側にアクティブ切り替えの固定列を確保する
	const bool isRootNode = ImGui::GetCurrentWindow()->DC.TreeDepth == 0;
	const float activeColumnWidth = activeIconSize_ + ImGui::GetStyle().ItemSpacing.x;
	if (isRootNode) {
		ImGui::Indent(activeColumnWidth);
	}

	ImGui::PushID(static_cast<int>(entity.index));
	ImGui::PushID(static_cast<int>(entity.generation));

	// 行を交互に塗り、深い階層でも横方向を追いやすくする
	if ((visibleEntityRowIndex_++ & 1u) != 0u) {

		const ImVec4 rowColor = Engine::EditorPalette::Get("Panels.Hierarchy.alternateRow");
		const ImVec2 windowPosition = ImGui::GetWindowPos();
		const ImVec2 contentMin = ImGui::GetWindowContentRegionMin();
		const ImVec2 contentMax = ImGui::GetWindowContentRegionMax();
		const float rowY = ImGui::GetCursorScreenPos().y;
		ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(windowPosition.x + contentMin.x, rowY),
			ImVec2(windowPosition.x + contentMax.x, rowY + rowHeight_), ImGui::GetColorU32(rowColor));
	}

	const bool additiveSelect = ImGui::IsKeyDown(ImGuiKey_LeftShift);
	auto selectEntityInHierarchy = [&]() {
		if (context.editorContext && context.editorContext->sceneInstances &&
			world.HasComponent<SceneObjectComponent>(entity)) {
			const UUID sceneInstanceID = world.GetComponent<SceneObjectComponent>(entity).sceneInstanceID;
			if (sceneInstanceID) {
				context.editorContext->sceneInstances->SetActive(sceneInstanceID);
			}
		}
		if (additiveSelect && context.editorState->selectKind == EditorSelectionKind::Entity &&
			context.editorState->CanMultiSelect(world, entity)) {
			context.editorState->ToggleEntityInSelection(entity);
		} else {
			context.editorState->SelectEntity(entity);
		}
		};

	//============================================================================
	//	ツリーノード本体
	//============================================================================

	// 非アクティブとPrefabを文字色で区別
	const bool isPrefabInstance = world.HasComponent<PrefabLinkComponent>(entity);
	bool isBrokenPrefab = false;
	if (isPrefabInstance && context.editorContext && context.editorContext->assetDatabase) {

		const AssetID prefabAsset = world.GetComponent<PrefabLinkComponent>(entity).prefabAsset;
		isBrokenPrefab = !prefabAsset || !context.editorContext->assetDatabase->Find(prefabAsset);
	}
	bool pushedTextColor = false;
	if (isBrokenPrefab) {
		ImGui::PushStyleColor(ImGuiCol_Text, Engine::EditorPalette::Get("Panels.error"));
		pushedTextColor = true;
	} else if (!activeInHierarchy) {
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		pushedTextColor = true;
	} else if (isPrefabInstance) {
		ImGui::PushStyleColor(ImGuiCol_Text, Engine::EditorPalette::Get("Panels.Hierarchy.prefab"));
		pushedTextColor = true;
	}

	const std::string_view name(displayName);
	const size_t labelLength = (std::min)(name.find_first_of("\r\n"), name.size());
	const float previousFontScale = ImGui::GetCurrentWindow()->FontWindowScale;
	ImGui::SetWindowFontScale(entityNodeFontScale_);
	const float paddingY = (rowHeight_ - ImGui::GetTextLineHeight()) * 0.5f;
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, paddingY));
	ImGui::SetNextItemAllowOverlap();
	bool opened = ImGui::TreeNodeEx("##HierarchyNode", flags, "%.*s", static_cast<int>(labelLength), displayName);
	ImGui::PopStyleVar();
	ImGui::SetWindowFontScale(previousFontScale);

	if (pushedTextColor) {
		ImGui::PopStyleColor();
	}

	// 右クリックは押した時に判定する
	bool nodeRightClicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);
	// ドラッグせずボタンを離した時だけ選択
	bool nodeLeftClickedNoDrag = ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
		!ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left);

	// 右クリックでは既存の複数選択を維持
	if (nodeLeftClickedNoDrag) {
		selectEntityInHierarchy();
	} else if (nodeRightClicked && !context.editorState->IsEntitySelected(entity)) {
		context.editorState->SelectEntity(entity);
	}

	// ダブルクリックでシーンカメラをそのエンティティへ寄せる
	if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
		const std::optional<Dimension> dimension = ResolveEntityDimension(world, entity);
		if (dimension && *dimension == Dimension::Type3D) {
			context.editorState->cameraFocusRequest = entity;
		}
	}

	// ノード右クリックでもコンテキストメニューを開く
	if (nodeRightClicked) {
		ImGui::OpenPopup("HierarchyEntityContextMenu");
	}

	//============================================================================
	//	ドラッグ開始
	//============================================================================
	// ツリーの行をドラッグ元に登録
	if (ImGui::BeginDragDropSource()) {

		const UUID stableUUID = world.GetUUID(entity);
		ImGui::SetDragDropPayload(IEditorPanel::kHierarchyDragDropPayloadType, &stableUUID, sizeof(UUID));
		ImGui::Text("%s", displayName);
		ImGui::EndDragDropSource();
	}

	//============================================================================
	//	ドラッグ目標
	//============================================================================
	if (ImGui::BeginDragDropTarget()) {
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(IEditorPanel::kHierarchyDragDropPayloadType)) {
			if (payload->IsDelivery()) {

				std::vector<Entity> draggedEntities = ResolveDraggedEntities(context, world, payload);
				draggedEntities.erase(std::remove_if(draggedEntities.begin(), draggedEntities.end(),
					[&](const Entity& dragged) { return !CanReparent(context, world, dragged, entity); }),
					draggedEntities.end());
				if (!draggedEntities.empty()) {
					context.host->ExecuteEditorCommand(
						std::make_unique<ReparentEntitiesCommand>(std::move(draggedEntities), world.GetUUID(entity)));
				}
			}
		}
		HierarchyDropTargets::AcceptProjectAssetDrop(context, world, entity);
		ImGui::EndDragDropTarget();
	}

	// 子階層でも目アイコンをパネルの左端へ固定する
	ImGui::SameLine();
	ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMin().x);
	bool checkboxLeftClicked = false;
	bool checkboxRightClicked = false;
	DrawActiveToggleIcon(context, world, entity, activeSelf, checkboxLeftClicked, checkboxRightClicked);
	if (checkboxLeftClicked || checkboxRightClicked) {
		selectEntityInHierarchy();
	}
	if (checkboxRightClicked) {
		ImGui::OpenPopup("HierarchyEntityContextMenu");
	}

	//============================================================================
	//	右クリックのコンテキストメニュー
	//============================================================================
	HierarchyEntityMenu::Draw(context, world, entity, activeSelf);

	//============================================================================
	//	子ノードの表示
	//============================================================================
	if (hasAnyTreeChildren && opened) {

		Entity child = firstChild;
		Entity lastVisibleChild = Entity::Null();
		while (child.IsValid() && world.IsAlive(child)) {

			if (world.HasComponent<SceneObjectComponent>(child) && (drawDescendants || ShouldDrawEntityNode(world, child))) {

				HierarchyDropTargets::DrawSiblingDropTarget(context, world, child, false);
				DrawEntityNode(context, world, child, drawDescendants);
				lastVisibleChild = child;
			}
			if (!world.HasComponent<HierarchyComponent>(child)) {
				break;
			}
			child = world.GetComponent<HierarchyComponent>(child).nextSibling;
		}
		if (world.IsAlive(lastVisibleChild)) {

			HierarchyDropTargets::DrawSiblingDropTarget(context, world, lastVisibleChild, true);
		}

		// スキンメッシュのジョイント階層の表示
		if (hasSkinnedMeshChildren) {

			ImGui::SetWindowFontScale(previousFontScale * 0.72f);

			HierarchyMeshTree::DrawSkinnedMeshNodes(
				context, world, entity, [&](const Entity& attached) { DrawEntityNode(context, world, attached, true); });

			ImGui::SetWindowFontScale(previousFontScale);
		}
		ImGui::TreePop();
	}

	ImGui::PopID();
	ImGui::PopID();
	if (isRootNode) {
		ImGui::Unindent(activeColumnWidth);
	}
}

bool Engine::HierarchyEntityTree::EntityMatchesSearch(ECSWorld& world, const Entity& entity) const {

	if (!searchFilter_.IsActive()) {
		return true;
	}
	return searchFilter_.Matches(GetEntityDisplayName(world, entity));
}

bool Engine::HierarchyEntityTree::ShouldDrawEntityNode(ECSWorld& world, const Entity& entity) {

	if (!world.IsAlive(entity) || !world.HasComponent<SceneObjectComponent>(entity)) {
		return false;
	}
	if (!searchFilter_.IsActive()) return true;

	auto [it, inserted] = searchMatches_.try_emplace(entity.index, false);
	if (!inserted) return it->second;
	// 再帰中に再ハッシュされても参照は維持される
	bool& matches = it->second;
	if (EntityMatchesSearch(world, entity)) {
		matches = true;
		return true;
	}
	const auto* hierarchy = world.TryGetComponent<HierarchyComponent>(entity);
	if (!hierarchy) return false;
	Entity child = hierarchy->firstChild;
	while (child.IsValid() && world.IsAlive(child)) {

		if (ShouldDrawEntityNode(world, child)) {
			matches = true;
			return true;
		}
		if (!world.HasComponent<HierarchyComponent>(child)) {
			break;
		}
		child = world.GetComponent<HierarchyComponent>(child).nextSibling;
	}
	return false;
}
