#include "HierarchyMeshTree.h"
#include "HierarchyEntityOperations.h"

#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <Engine/Editor/Commands/Entity/ReparentEntityCommand.h>
#include <Engine/Core/World/Components/Animation/SkinnedAnimationComponent.h>
#include <Engine/Core/World/Components/Animation/JointAttachmentComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Core/World/Systems/Animation/JointAttachmentUtility.h>
#include <Engine/Core/Rendering/Meshes/SkeletonBuilder.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

#include <unordered_map>

using namespace Engine::HierarchyEntityOperations;

namespace Engine::HierarchyMeshTree {

	// Joint階層を再帰描画する
	void DrawJointNode(const EditorPanelContext& context, ECSWorld& world, const Entity& skinnedEntity,
		int32_t jointIndex, const std::unordered_map<int32_t, std::vector<Entity>>& attachedByJoint,
		const DrawEntityCallback& drawEntity);
}

void Engine::HierarchyMeshTree::DrawSkinnedMeshNodes(const EditorPanelContext& context,
	ECSWorld& world, const Entity& entity, const DrawEntityCallback& drawEntity) {

	if (!world.HasComponent<SkinnedAnimationComponent>(entity)) {
		return;
	}
	const SkinnedAnimationRuntimeData* runtime =
		TryGetSkinnedAnimationRuntime(world, entity);
	if (!runtime) {
		return;
	}
	const Skeleton& skeleton = runtime->skeleton;
	if (skeleton.joints.empty()) {
		return;
	}

	// このスキンメッシュへ親子付けされたエンティティをジョイントindexごとに集める
	UUID skinnedLocalFileID{};
	if (world.HasComponent<SceneObjectComponent>(entity)) {
		skinnedLocalFileID = world.GetComponent<SceneObjectComponent>(entity).localFileID;
	}
	std::unordered_map<int32_t, std::vector<Entity>> attachedByJoint;
	if (skinnedLocalFileID) {
		world.ForEachAliveEntity([&](Entity other) {

			if (!world.HasComponent<JointAttachmentComponent>(other)) {
				return;
			}
			Entity attachedSkinned = Entity::Null();
			Matrix4x4 jointSkeletonSpace{};
			if (!JointAttachmentUtility::ResolveAttachedJoint(
				world, other, attachedSkinned, jointSkeletonSpace) || attachedSkinned != entity) {
				return;
			}
			const auto& attachment = world.GetComponent<JointAttachmentComponent>(other);
			const int32_t jointIndex =
				FindSkeletonJointIndex(skeleton, attachment.jointName);
			if (0 <= jointIndex) {
				attachedByJoint[jointIndex].emplace_back(other);
			}
			});
	}

	ImGui::PushID("SkinnedMeshRoot");
	ImGui::Indent();
	if (MyGUI::CollapsingHeader("Skinned Mesh", false)) {

		ImGui::Indent();
		// ルートジョイントから描画する、rootが無効なら親のいないジョイントを全て描く
		if (skeleton.root >= 0 && skeleton.root < static_cast<int32_t>(skeleton.joints.size())) {
			DrawJointNode(context, world, entity, skeleton.root, attachedByJoint, drawEntity);
		} else {
			for (int32_t i = 0; i < static_cast<int32_t>(skeleton.joints.size()); ++i) {
				if (!skeleton.joints[i].parent) {
					DrawJointNode(context, world, entity, i, attachedByJoint, drawEntity);
				}
			}
		}
		ImGui::Unindent();
	}
	ImGui::Unindent();
	ImGui::PopID();
}

void Engine::HierarchyMeshTree::DrawJointNode(const EditorPanelContext& context, ECSWorld& world,
	const Entity& skinnedEntity, int32_t jointIndex,
	const std::unordered_map<int32_t, std::vector<Entity>>& attachedByJoint, const DrawEntityCallback& drawEntity) {

	if (!world.HasComponent<SkinnedAnimationComponent>(skinnedEntity)) {
		return;
	}
	const SkinnedAnimationRuntimeData* runtime =
		TryGetSkinnedAnimationRuntime(world, skinnedEntity);
	if (!runtime) {
		return;
	}
	const Skeleton& skeleton = runtime->skeleton;
	if (jointIndex < 0 || jointIndex >= static_cast<int32_t>(skeleton.joints.size())) {
		return;
	}
	const Joint& joint = skeleton.joints[jointIndex];

	ImGui::PushID(jointIndex);

	// 子ジョイントまたは親子付けエンティティを持つか
	auto attachedIt = attachedByJoint.find(jointIndex);
	const bool hasAttached = attachedIt != attachedByJoint.end() && !attachedIt->second.empty();
	const bool hasChildren = !joint.children.empty() || hasAttached;

	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
	if (!hasChildren) {
		flags |= ImGuiTreeNodeFlags_Leaf;
	}
	const bool selected = context.editorState && context.editorState->IsJointSelected(skinnedEntity, jointIndex);
	if (selected) {
		flags |= ImGuiTreeNodeFlags_Selected;
	}

	const std::string label = joint.name.empty() ? ("Joint_" + std::to_string(jointIndex)) : joint.name;
	const bool opened = ImGui::TreeNodeEx("##JointNode", flags, "%s", label.c_str());
	if (ImGui::IsItemClicked() && context.editorState) {
		context.editorState->SelectJoint(skinnedEntity, jointIndex);
	}

	// ドロップ目標、別エンティティをこのジョイントへ親子付けする
	if (ImGui::BeginDragDropTarget()) {

		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(IEditorPanel::kHierarchyDragDropPayloadType)) {
			if (payload->IsDelivery() && context.CanEditScene()) {

				const Entity dragged = ResolveDraggedEntity(world, payload);
				if (world.IsAlive(dragged) && dragged != skinnedEntity) {

					context.host->ExecuteEditorCommand(
						std::make_unique<ReparentEntityCommand>(dragged, skinnedEntity, joint.name));
				}
			}
		}
		ImGui::EndDragDropTarget();
	}

	if (opened) {

		// 子ジョイントを再帰描画する
		for (int32_t childJoint : joint.children) {
			DrawJointNode(context, world, skinnedEntity, childJoint, attachedByJoint, drawEntity);
		}
		// 親子付けエンティティを実エンティティノードとして表示する
		if (hasAttached) {
			for (const Entity& attached : attachedIt->second) {
				if (world.IsAlive(attached)) {
					drawEntity(attached);
				}
			}
		}
		ImGui::TreePop();
	}
	ImGui::PopID();
}
