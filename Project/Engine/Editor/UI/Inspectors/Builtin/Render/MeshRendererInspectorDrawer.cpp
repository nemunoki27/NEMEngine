#include "MeshRendererInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Database/AssetDocumentPublication.h>
#include <Engine/Core/Assets/Database/AssetDocumentRecovery.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Editor/Assets/Project/ProjectAssetFileUtility.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

//============================================================================
//	MeshRendererInspectorDrawer classMethods
//============================================================================
void Engine::MeshRendererInspectorDrawer::DrawFields(const EditorPanelContext& context, ECSWorld& world,
	const Entity& entity, bool& anyItemActive) {

	// ドラフトコンポーネントを参照
	auto& draft = GetDraft();
	previewSubMeshIndex_ = UINT32_MAX;
	previewMaterialValues_ = false;


	// 現在のメッシュに合わせてサブメッシュ配列を整える
	const MeshFilterComponent* filter = world.TryGetComponent<MeshFilterComponent>(entity);
	const AssetID meshAssetID = ResolveMeshAsset(world, entity, draft);
	SyncDraftSubMeshes(context, meshAssetID, true);

	if (selectionWorld_ != &world || selectedOwner_ != entity || selectedModel_ != meshAssetID) {
		selectionWorld_ = &world;
		selectedOwner_ = entity;
		selectedModel_ = meshAssetID;
		selectedSubMesh_ = {};
		materialExtractionMessage_.clear();
	}

	InspectorDrawerCommon::DrawCommonRenderFields(
		[&](auto&& field) { DrawField(anyItemActive, field); }, draft.layer, draft.order);

	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField("Enable Shared Material", draft.enableSharedMaterial);
	});
	ImGui::BeginDisabled(!draft.enableSharedMaterial);
	DrawField(anyItemActive, [&]() {
		AssetEditSetting setting;
		setting.acceptAsset = [&](AssetID id) {
			const auto* asset = context.renderPipeline ? context.renderPipeline->GetRenderAssetLibrary().LoadMaterial(id) : nullptr;
			return asset && asset->domain == MaterialDomain::Surface &&
				(asset->usage == MaterialUsage::Mesh || asset->usage == MaterialUsage::Generic);
		};
		return MyGUI::AssetReferenceField("Shared Material", draft.sharedMaterial,
			context.editorContext->assetDatabase, {AssetType::Material}, setting);
	});
	ImGui::EndDisabled();

	if (!filter) MyGUI::Text("Assign a mesh in Mesh Filter.");
	if (subMeshDraft_.empty()) {
		DrawField(anyItemActive, [&]() { return DrawMaterialSlot(context, "Material", draft.material); });
	}

	const auto* surface = !draft.HasSharedMaterial() && subMeshDraft_.size() == 1 ? &subMeshDraft_.front() : nullptr;
	const auto materialID = draft.HasSharedMaterial() ? draft.sharedMaterial :
		(surface && surface->material ? surface->material : draft.material);
	const MaterialParameterSet empty{};
	const auto edit = materialParameterDrawer_.DrawOverrides(context, materialID,
		InspectorDrawerCommon::ResolveDefaultMaterial(context, DefaultMaterialSlot::Mesh),
		draft.materialOverrides, surface ? surface->materialInstance : empty);
	previewMaterialValues_ = edit.valueChanged && !edit.editFinished;
	PushEditResult(edit, anyItemActive);

	if (MyGUI::CollapsingHeader("Lighting", false)) {
		ImGui::Indent();
		const auto drawFlag = [&](const char* label, MeshRenderFlags flag) {
			DrawField(anyItemActive, [&]() {
				bool enabled = HasMeshRenderFlag(draft.renderFlags, flag);
				const auto result = InspectorDrawerCommon::DrawCheckboxField(label, enabled);
				if (result.valueChanged) SetMeshRenderFlag(draft.renderFlags, flag, enabled);
				return result;
				});
			};
		drawFlag("Lighting", MeshRenderFlags::Lighting);
		drawFlag("Cast Shadows", MeshRenderFlags::CastShadow);
		drawFlag("Receive Shadows", MeshRenderFlags::ReceiveShadow);
		drawFlag("Receive IBL", MeshRenderFlags::ReceiveIBL);
		drawFlag("Visible in Reflections", MeshRenderFlags::CastReflection);
		drawFlag("Receive Reflections", MeshRenderFlags::ReceiveReflection);
		DrawField(anyItemActive, [&]() { return InspectorDrawerCommon::DrawCheckboxField("Receive Decals", draft.receiveDecals); });
		ImGui::Unindent();
	}
	bool revealSelection = false;
	if (context.editorState && context.editorState->selectedEntity == entity) {
		if (context.editorState->selectionKind == EditorSelectionKind::MeshSubMesh) {
			const UUID selected = context.editorState->selectedSubMeshStableID;
			revealSelection = selected && selected != selectedSubMesh_;
			selectedSubMesh_ = selected;
		} else if (context.editorState->selectionKind == EditorSelectionKind::Entity) {
			selectedSubMesh_ = {};
		}
	}
	if (revealSelection) ImGui::SetNextItemOpen(true);
	if (!subMeshDraft_.empty() && MyGUI::CollapsingHeader("Submeshes", false)) {
		ImGui::Indent();
		ImGui::PushID("SubMeshes");
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField("Enable View Selection", draft.enableSubMeshViewSelection);
		});
		DrawSubMeshTree(context, entity, revealSelection);
		const int32_t index = MeshSubMeshAuthoring::FindSubMeshIndexByStableID(subMeshDraft_, selectedSubMesh_);
		if (0 <= index) {
			previewSubMeshIndex_ = static_cast<uint32_t>(index);
			auto& subMesh = subMeshDraft_[index];
			if (ImGui::Button("Back to Owner Object", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {
				selectedSubMesh_ = {};
				if (context.editorState && context.editorState->selectedEntity == entity) {
					context.editorState->SelectEntity(entity);
				}
			}
			DrawSubMeshFields(context, world, entity, subMesh, anyItemActive);
			if (!draft.HasSharedMaterial() && context.editorContext && context.editorContext->assetDatabase &&
				static_cast<size_t>(index) < cachedSubMeshLayout_.size() &&
				ImGui::Button("Extract Material", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {
				auto material = MeshSubMeshAuthoring::BuildImportedMaterial(cachedSubMeshLayout_[index]);
				auto& database = *context.editorContext->assetDatabase;
				const auto target = ProjectAssetFileUtility::PlanCreate(ProjectAssetSource::Game,
					"GameAssets", ProjectAssetFileKind::Material, material.name);
				if (!target.success) {
					materialExtractionMessage_ = target.message;
				} else {
					AssetDocumentChange change;
					if (AssetDocumentPublication::Prepare(database, target.assetPath, AssetType::Material,
						change, materialExtractionMessage_)) {
						change.document = ToJson(material);
						if (AssetDocumentPublication::Commit(database, std::span(&change, 1),
							AssetDocumentRecovery::MakeScope(AssetDocumentSaveKind::Material), materialExtractionMessage_)) {
							subMesh.material = change.metadata.guid;
							subMesh.materialInstance.clear();
							PushEditResult({ .valueChanged = true, .editFinished = true }, anyItemActive);
							materialExtractionMessage_.clear();
						}
					}
				}
			}
			if (!materialExtractionMessage_.empty()) ImGui::TextWrapped("%s", materialExtractionMessage_.c_str());
		}
		ImGui::PopID();
		ImGui::Unindent();
	}
}

void Engine::MeshRendererInspectorDrawer::ApplyPreview(
	ECSWorld& world, const Entity& entity, const MeshRendererComponent& previewComponent) {

	if (!world.IsAlive(entity) || !world.HasComponent<MeshRendererComponent>(entity)) {
		return;
	}

	// サブメッシュ選択中も表示と描画レイヤーの共通項目を反映する
	if (previewMaterialValues_) {
		world.GetComponent<MeshRendererComponent>(entity).materialOverrides = previewComponent.materialOverrides;
		world.MarkMeshMaterialModified(entity);
		return;
	}
	if (world.GetComponent<MeshRendererComponent>(entity) != previewComponent) {
		SerializedComponentInspectorDrawer<MeshRendererComponent>::ApplyPreview(world, entity, previewComponent);
	}
	if (previewSubMeshIndex_ < subMeshDraft_.size() &&
		SetMeshSubMesh(world, entity, previewSubMeshIndex_, subMeshDraft_[previewSubMeshIndex_])) {
		return;
	}

	SetMeshSubMeshes(world, entity, subMeshDraft_);
}

void Engine::MeshRendererInspectorDrawer::OnSyncDraftFromWorld(
	ECSWorld& world, const Entity& entity, [[maybe_unused]] const MeshRendererComponent& component) {

	if (previewMaterialValues_ && selectionWorld_ == &world && selectedOwner_ == entity) {
		previewMaterialValues_ = false;
		return;
	}
	const std::span<const SubMeshMaterial> subMeshes = GetMeshSubMeshes(world, entity);
	subMeshDraft_.assign(subMeshes.begin(), subMeshes.end());
}

void Engine::MeshRendererInspectorDrawer::SerializeDraft([[maybe_unused]] ECSWorld& world,
	[[maybe_unused]] const Entity& entity, const MeshRendererComponent& component, nlohmann::json& out) const {

	SerializeMeshRenderer(component, subMeshDraft_, out);
}

void Engine::MeshRendererInspectorDrawer::RefreshSubMeshLayoutCache(
	Engine::AssetDatabase* assetDatabase, Engine::AssetID meshAssetID) {

	const auto lifetime = assetDatabase ? assetDatabase->GetCacheLifetime() : std::weak_ptr<const uint8_t>{};
	const uint64_t revision = assetDatabase ? assetDatabase->GetStructureRevision() : 0;
	const uint64_t contentRevision = assetDatabase ? assetDatabase->GetContentRevision(meshAssetID) : 0;
	if (cachedMeshAssetID_ == meshAssetID && !cachedDatabaseLifetime_.expired() &&
		!cachedDatabaseLifetime_.owner_before(lifetime) && !lifetime.owner_before(cachedDatabaseLifetime_) &&
		cachedDatabaseRevision_ == revision && cachedMeshContentRevision_ == contentRevision) {
		return;
	}
	// 同じMeshの再読込とProject切替も反映する
	cachedMeshAssetID_ = meshAssetID;
	cachedDatabaseLifetime_ = lifetime;
	cachedMeshContentRevision_ = contentRevision;
	cachedSubMeshLayout_.clear();
	// キャッシュを更新
	MeshAssetAuthoringInfo info;
	cachedSubMeshLayoutResolved_ = MeshSubMeshAuthoring::TryBuildLayout(assetDatabase, meshAssetID, cachedSubMeshLayout_, &info);
	cachedSubMeshHierarchy_ = std::move(info.subMeshHierarchy);
	cachedDatabaseRevision_ = assetDatabase ? assetDatabase->GetStructureRevision() : 0;
}

void Engine::MeshRendererInspectorDrawer::SyncDraftSubMeshes(
	const EditorPanelContext& context, AssetID meshAssetID, bool preserveOverrides) {

	if (!context.editorContext || !context.editorContext->assetDatabase) {
		return;
	}

	AssetDatabase* assetDatabase = context.editorContext->assetDatabase;

	// メッシュアセットの変更を検知してキャッシュを更新する
	RefreshSubMeshLayoutCache(assetDatabase, meshAssetID);

	if (!meshAssetID) {
		if (!subMeshDraft_.empty()) {
			subMeshDraft_.clear();
		}
		return;
	}

	// レイアウト未解決なら既存内容は壊さない
	if (!cachedSubMeshLayoutResolved_) {
		return;
	}

	// レイアウトに合わせてドラフトのサブメッシュを正規化する
	MeshSubMeshAuthoring::SyncComponentToLayout(cachedSubMeshLayout_, subMeshDraft_, preserveOverrides);
}

Engine::ValueEditResult Engine::MeshRendererInspectorDrawer::DrawMaterialSlot(const EditorPanelContext& context,
	const char* label, AssetID& material, const char* modelSlot) {

	AssetEditSetting setting{};
	if (!material && modelSlot && !GetDraft().material) {
		setting.resolvedLabel = std::string("Embedded: ") + modelSlot;
	} else {
		setting.defaultAssetID = GetDraft().material ? GetDraft().material :
			InspectorDrawerCommon::ResolveDefaultMaterial(context, DefaultMaterialSlot::Mesh);
	}
	return MyGUI::AssetReferenceField(label, material, context.editorContext->assetDatabase, { AssetType::Material }, setting);
}

void Engine::MeshRendererInspectorDrawer::DrawSubMeshTree(const EditorPanelContext& context,
	const Entity& entity, bool revealSelection) {

	std::unordered_map<uint32_t, uint32_t> slotIndices;
	for (uint32_t index = 0; index < subMeshDraft_.size(); ++index) {
		slotIndices.try_emplace(subMeshDraft_[index].sourceSubMeshIndex, index);
	}
	std::unordered_set<uint32_t> assigned;
	std::unordered_set<const MeshNode*> selectedNodes;
	const auto collect = [&](auto&& self, const MeshNode& node) -> bool {
		bool selected = false;
		for (const uint32_t sourceIndex : node.sourceMeshIndices) {
			if (const auto slot = slotIndices.find(sourceIndex); slot != slotIndices.end()) {
				assigned.insert(slot->second);
				selected |= revealSelection && subMeshDraft_[slot->second].stableID == selectedSubMesh_;
			}
		}
		for (const auto& child : node.children) selected |= self(self, child);
		if (selected) selectedNodes.insert(&node);
		return selected;
	};
	const auto drawSlot = [&](uint32_t index) {
		const auto& subMesh = subMeshDraft_[index];
		const std::string label = subMesh.name.empty() ? "SubMesh " + std::to_string(index) : subMesh.name;
		ImGui::PushID(static_cast<int>(index));
		if (ImGui::Selectable((label + "###SubMeshSlot").c_str(), selectedSubMesh_ == subMesh.stableID)) {
			selectedSubMesh_ = subMesh.stableID;
			if (context.editorState) context.editorState->SelectMeshSubMesh(entity, index, subMesh.stableID);
		} else if (revealSelection && selectedSubMesh_ == subMesh.stableID && !ImGui::IsItemVisible()) {
			ImGui::SetScrollHereY();
		}
		ImGui::PopID();
	};
	const auto drawNode = [&](auto&& self, const MeshNode& node) -> void {
		if (selectedNodes.contains(&node)) ImGui::SetNextItemOpen(true);
		const char* name = node.name.empty() ? "Node" : node.name.c_str();
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (node.children.empty() && node.sourceMeshIndices.empty()) flags |= ImGuiTreeNodeFlags_Leaf;
		if (!ImGui::TreeNodeEx("##ModelNode", flags, "%s", name)) return;
		for (const auto sourceIndex : node.sourceMeshIndices) {
			if (const auto slot = slotIndices.find(sourceIndex); slot != slotIndices.end()) drawSlot(slot->second);
		}
		for (size_t index = 0; index < node.children.size(); ++index) {
			ImGui::PushID(static_cast<int>(index));
			self(self, node.children[index]);
			ImGui::PopID();
		}
		ImGui::TreePop();
	};
	if (cachedSubMeshHierarchy_) {
		collect(collect, *cachedSubMeshHierarchy_);
		drawNode(drawNode, *cachedSubMeshHierarchy_);
	}
	for (uint32_t index = 0; index < subMeshDraft_.size(); ++index) {
		if (!assigned.contains(index)) drawSlot(index);
	}
}

void Engine::MeshRendererInspectorDrawer::DrawSubMeshFields(const EditorPanelContext& context, ECSWorld& world,
	const Entity& entity, SubMeshMaterial& subMesh, bool& anyItemActive) {

	ImGui::Separator();

	const auto& renderer = GetDraft();
	ImGui::BeginDisabled(renderer.HasSharedMaterial());
	DrawField(anyItemActive, [&]() {
		const auto result = DrawMaterialSlot(context, "Material", subMesh.material,
			subMesh.name.empty() || cachedSubMeshLayout_.empty() ? nullptr : subMesh.name.c_str());
		if (result.valueChanged) {
			subMesh.materialInstance.clear();
			if (!subMesh.material) MeshSubMeshAuthoring::ApplyModelMaterialParameters(cachedSubMeshLayout_, std::span(&subMesh, 1));
		}
		return result;
		});

	ImGui::EndDisabled();
	if (!renderer.HasSharedMaterial()) {
		PushEditResult(materialParameterDrawer_.DrawOverrides(context, subMesh.material,
			renderer.material ? renderer.material : InspectorDrawerCommon::ResolveDefaultMaterial(context, DefaultMaterialSlot::Mesh),
			subMesh.materialOverrides, subMesh.materialInstance, &renderer.materialOverrides), anyItemActive);
	}

	// パラメータ
	{
		// ローカル変換
		{
			FloatEditSetting editSetting{
				.minValue = -100000.0f,
				.maxValue = 100000.0f,
				.closeOnProperty = false,
				.reserveRightWidth = 80.0f,
			};
			ImVec2 resetButtonSize = ImVec2(editSetting.reserveRightWidth, ImGui::GetFrameHeight());

			DrawField(anyItemActive, [&]() {
				editSetting.dragSpeed = 0.01f;
				auto result = MyGUI::DragVector3("Local Position", subMesh.localPos, editSetting);
				ImGui::SameLine();
				if (ImGui::Button("Reset##SubMeshLocalPos", resetButtonSize)) {
					subMesh.localPos.Init();
					result.valueChanged = true;
					result.editFinished = true;
				}
				MyGUI::EndPropertyRow();
				return result;
				});
			DrawField(anyItemActive, [&]() {
				editSetting.dragSpeed = 0.1f;
				auto result = MyGUI::DragVector3("Local Rotation", subMesh.localRotation, editSetting);
				ImGui::SameLine();
				if (ImGui::Button("Reset##SubMeshLocalRotation", resetButtonSize)) {
					subMesh.localRotation.Init();
					result.valueChanged = true;
					result.editFinished = true;
				}
				MyGUI::EndPropertyRow();
				return result;
				});
			DrawField(anyItemActive, [&]() {
				editSetting.dragSpeed = 0.01f;
				editSetting.minValue = 0.0f;
				auto result = MyGUI::DragVector3("Local Scale", subMesh.localScale, editSetting);
				ImGui::SameLine();
				if (ImGui::Button("Reset##SubMeshLocalScale", resetButtonSize)) {
					subMesh.localScale = Vector3::AnyInit(1.0f);
					result.valueChanged = true;
					result.editFinished = true;
				}
				MyGUI::EndPropertyRow();
				return result;
				});
		}
		Matrix4x4 parentWorld = Matrix4x4::Identity();
		if (world.HasComponent<TransformComponent>(entity)) {
			parentWorld = world.GetComponent<TransformComponent>(entity).worldMatrix;
		}
		const Matrix4x4 worldMatrix = MeshSubMeshRuntime::BuildRenderLocalMatrix(subMesh) * parentWorld;
		MyGUI::TextMatrix4x4("World Matrix", worldMatrix);
		ImGui::Separator();

		// UV
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragVector2(
				"UV Offset", subMesh.uvPos, { .dragSpeed = 0.01f, .minValue = -100000.0f, .maxValue = 100000.0f });
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat(
				"UV Rotation", subMesh.uvRotation, { .dragSpeed = 0.01f, .minValue = -100000.0f, .maxValue = 100000.0f });
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragVector2(
				"UV Scale", subMesh.uvScale, { .dragSpeed = 0.01f, .minValue = -100000.0f, .maxValue = 100000.0f });
			});
		const Matrix4x4 uvMatrix = MeshSubMeshRuntime::BuildUVMatrix(subMesh);
		MyGUI::TextMatrix4x4("UV Matrix", uvMatrix);
		ImGui::Separator();
	}
}
