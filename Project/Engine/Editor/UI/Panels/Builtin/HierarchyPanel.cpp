#include "HierarchyPanel.h"
#include "HierarchyDropTargets.h"
#include <Engine/Editor/UI/Common/EntityCreationMenu.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <Engine/Core/World/Components/Transform/HierarchyComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Core/World/Components/Prefab/PrefabLinkComponent.h>
#include <Engine/Core/World/Scene/Runtime/SceneInstanceManager.h>
#include <Engine/Core/World/Components/Animation/JointAttachmentComponent.h>
#include <Engine/Core/World/Systems/Animation/JointAttachmentUtility.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <algorithm>
#include <vector>

using namespace Engine::EntityCreationMenu;

//============================================================================
//	HierarchyPanel classMethods
//============================================================================
Engine::HierarchyPanel::HierarchyPanel(TextureUploadService& textureUploadService) : entityTree_(textureUploadService) {
}

void Engine::HierarchyPanel::RefreshRoots(ECSWorld& world, bool grouped) {

	if (lifetime_ == world.GetLifetime() && revision_ == world.GetDataRevision() && grouped_ == grouped) return;

	for (auto& [scene, roots] : roots_) roots.clear();
	world.ForEach<SceneObjectComponent>([&](Entity entity, const SceneObjectComponent& scene) {
		const auto* hierarchy = world.TryGetComponent<HierarchyComponent>(entity);
		if (hierarchy && world.IsAlive(hierarchy->parent)) return;
		auto& roots = roots_[grouped ? scene.sceneInstanceID : UUID{}];
		roots.push_back({entity, hierarchy ? hierarchy->siblingOrder : 0, world.HasComponent<JointAttachmentComponent>(entity)});
	});
	std::erase_if(roots_, [](const auto& pair) { return pair.second.empty(); });
	// 同順位は従来のEntity列挙順を維持する
	const auto earlier = [](const RootEntry& lhs, const RootEntry& rhs) {
		return lhs.order == rhs.order ? lhs.entity.index < rhs.entity.index : lhs.order < rhs.order;
	};
	for (auto& [scene, roots] : roots_) {
		if (!std::is_sorted(roots.begin(), roots.end(), earlier)) std::sort(roots.begin(), roots.end(), earlier);
	}
	lifetime_ = world.GetLifetime();
	revision_ = world.GetDataRevision();
	grouped_ = grouped;
}

void Engine::HierarchyPanel::Draw(const EditorPanelContext& context) {

	// ヒエラルキーパネルの表示状態を確認
	if (!context.layoutState->showHierarchy) {
		return;
	}

	const bool visible = Engine::EditorWindowPresentation::Begin(MakeWindowName("Hierarchy").c_str(), &context.layoutState->showHierarchy);
	if (context.host && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
		context.host->NotifyEditorCommandPanelFocused(EditorCommandPanelKind::Scene);
	}
	if (!visible) {
		ImGui::End();
		return;
	}

	// プレファブ編集中はバナーを出し、戻るボタンで一回の操作で元のシーン編集へ戻る
	if (context.editorContext && context.editorContext->isPrefabEditing) {

		if (ImGui::Button("< Back") && context.host) {
			context.host->RequestExitPrefabEditAll();
		}
		ImGui::SameLine();
		if (context.editorContext->isPrefabInContext) {
			ImGui::Text("Prefab: %s  (In-Context)", context.editorContext->prefabEditName.c_str());
		} else {
			ImGui::Text("Prefab: %s", context.editorContext->prefabEditName.c_str());
		}
		ImGui::Separator();
	}

	// 検索欄の左端にProjectPanelと同じ虫眼鏡アイコンを重ねる
	entityTree_.DrawSearch();

	ImGui::Separator();

	//============================================================================
	//	ワールドのルートエンティティを列挙して表示
	//============================================================================
	DrawBackgroundContextMenu(context);

	ECSWorld* world = context.GetWorld();
	if (!world) {
		ImGui::TextDisabled("Active World is null.");
		ImGui::End();
		return;
	}

	// プレファブ編集中の表示制御、隔離編集は環境を隠し、In-Context編集は編集中のプレファブだけを出す
	const bool prefabEditing = context.editorContext && context.editorContext->isPrefabEditing;
	const bool inContext = context.editorContext && context.editorContext->isPrefabInContext;
	const UUID inContextInstanceID = context.editorContext ? context.editorContext->prefabInContextInstanceID : UUID{};
	const std::vector<Entity>* environmentEntities =
		context.editorContext ? context.editorContext->prefabEnvironmentEntities : nullptr;

	SceneInstanceManager* sceneInstances = context.editorContext ? context.editorContext->sceneInstances : nullptr;
	const bool grouped = sceneInstances && !prefabEditing && !sceneInstances->GetAll().empty();
	bool hasVisibleEntity = false;
	bool hasRoots = false;
	bool entitySectionOpen = true;
	bool prepared = false;
	auto drawSceneRoots = [&](UUID sceneInstanceID) {
		if (!prepared) {
			RefreshRoots(*world, grouped);
			entityTree_.BeginFrame(*world);
			prepared = true;
		}
		const auto it = roots_.find(sceneInstanceID);
		if (it == roots_.end()) return;

		Entity lastVisibleRoot = Entity::Null();
		for (const auto& root : it->second) {

			const Entity entity = root.entity;
			if (!world->IsAlive(entity)) continue;
			// 非同期で骨格を読み込んだ後も解決済みの接続はジョイント側だけに表示する
			if (root.joint) {
				Entity skinned = Entity::Null();
				Matrix4x4 jointSkeletonSpace{};
				if (JointAttachmentUtility::ResolveAttachedJoint(*world, entity, skinned, jointSkeletonSpace)) continue;
			}
			if (prefabEditing && inContext) {
				const auto* link = world->TryGetComponent<PrefabLinkComponent>(entity);
				if (!link || link->prefabInstanceID != inContextInstanceID) continue;
			} else if (prefabEditing && environmentEntities &&
				std::find(environmentEntities->begin(), environmentEntities->end(), entity) != environmentEntities->end()) {
				continue;
			}
			hasRoots = true;
			if (!entityTree_.ShouldDrawEntityNode(*world, entity)) continue;
			HierarchyDropTargets::DrawSiblingDropTarget(context, *world, entity, false);
			entityTree_.DrawEntityNode(context, *world, entity, false);
			hasVisibleEntity = true;
			lastVisibleRoot = entity;
		}
		if (grouped && world->IsAlive(lastVisibleRoot)) {
			HierarchyDropTargets::DrawSiblingDropTarget(context, *world, lastVisibleRoot, true);
		}
	};

	if (grouped) {

		entitySectionOpen = false;
		for (const SceneInstance& scene : sceneInstances->GetAll()) {

			ImGui::PushID(ToString(scene.instanceID).c_str());
			const bool open = MyGUI::CollapsingHeader(scene.header.name.c_str(), true);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
				sceneInstances->SetActive(scene.instanceID);
			}
			if (open) {
				entitySectionOpen = true;
				drawSceneRoots(scene.instanceID);
			}
			ImGui::PopID();
		}
	} else {
		drawSceneRoots({});
	}
	if (entitySectionOpen) {
		if (!hasRoots) {
			ImGui::TextDisabled("No objects");
		} else if (!hasVisibleEntity) {
			ImGui::TextDisabled("No matches");
		}
	}

	// 親子関係のないエンティティをドロップしてルートエンティティにするためのドロップ目標
	HierarchyDropTargets::DrawRootDropTarget(context, *world);

	ImGui::End();
}

void Engine::HierarchyPanel::DrawBackgroundContextMenu(const EditorPanelContext& context) {

	//============================================================================
	//	右クリックのコンテキストメニュー
	//============================================================================
	if (ImGui::BeginPopupContextWindow(
			"HierarchyWindowContextMenu", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {

		DrawEntityCreationMenu(context, UUID{}, "Create Object",
			ResolveSceneViewCameraDimension(context.editorState->sceneViewPickDimension));
		// コピーエンティティを作成
		const bool canPaste = context.editorState && context.editorState->HasClipboard() && context.CanEditScene();
		if (ImGui::MenuItem("Paste", "Ctrl+V", false, canPaste)) {

			context.host->PasteClipboard();
		}
		ImGui::EndPopup();
	}
}
