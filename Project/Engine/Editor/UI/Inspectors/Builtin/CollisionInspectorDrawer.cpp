#include "CollisionInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/ImGuiEnum.h>
#include <Engine/Core/Physics/Collision/CollisionSettings.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// imgui
#include <imgui.h>

//============================================================================
//	CollisionInspectorDrawer classMethods
//============================================================================
void Engine::CollisionInspectorDrawer::DrawFields([[maybe_unused]] const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	CollisionSettings::GetInstance().EnsureLoaded();

	// CollisionComponent全体の設定
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField("Static", draft.isStatic);
		});
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField("Depenetration", draft.enablePushback);
		});
	DrawField(anyItemActive, [&]() {
		return DrawTypeMaskField(draft);
		});

	ImGui::Indent();
	if (MyGUI::CollapsingHeader("Shape")) {
		PushEditResult(DrawShapeField(draft.shape), anyItemActive);
	}
	ImGui::Unindent();
}

Engine::ValueEditResult Engine::CollisionInspectorDrawer::DrawTypeMaskField(CollisionComponent& component) {

	ValueEditResult result{};
	if (!MyGUI::BeginPropertyRow("Collision Type")) {
		return result;
	}

	CollisionSettings& settings = CollisionSettings::GetInstance();
	const auto& types = settings.GetTypes();

	// 付与済みのタイプを1行ずつ縦に並べ、各行で解除できるようにする
	int32_t removeIndex = -1;
	uint32_t assignedCount = 0;
	for (uint32_t i = 0; i < static_cast<uint32_t>(types.size()); ++i) {

		if (!HasCollisionType(component.typeMask, i)) {
			continue;
		}
		++assignedCount;

		ImGui::PushID(static_cast<int32_t>(i));
		ImGui::AlignTextToFramePadding();
		MyGUI::Text(types[i].name.c_str());

		// 解除ボタンを行末へ寄せる
		ImGui::SameLine();
		const float buttonWidth = 48.0f;
		const float pad = ImGui::GetContentRegionAvail().x - buttonWidth;
		if (0.0f < pad) {
			ImGui::Dummy(ImVec2(pad, 0.0f));
			ImGui::SameLine();
		}
		if (ImGui::SmallButton("Delete")) {
			removeIndex = static_cast<int32_t>(i);
		}
		result.anyItemActive |= ImGui::IsItemActive();
		ImGui::PopID();
	}
	if (assignedCount == 0) {
		Engine::MyGUI::Text("None");
	}

	// 解除指定があればビットを下ろす
	if (0 <= removeIndex) {
		component.typeMask &= ~MakeCollisionTypeBit(static_cast<uint32_t>(removeIndex));
		result.valueChanged = true;
		result.editFinished = true;
	}

	// まだ付与していないタイプをコンボから選んで追加する、選択した時点で付与する
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	if (ImGui::BeginCombo("##AddCollisionType", "+ Add Type", ImGuiComboFlags_HeightLargest)) {
		for (uint32_t i = 0; i < static_cast<uint32_t>(types.size()); ++i) {

			if (HasCollisionType(component.typeMask, i)) {
				continue;
			}
			if (ImGui::Selectable(types[i].name.c_str())) {
				component.typeMask |= MakeCollisionTypeBit(i);
				result.valueChanged = true;
				result.editFinished = true;
			}
		}
		ImGui::EndCombo();
	}
	result.anyItemActive |= ImGui::IsItemActive();
	MyGUI::EndPropertyRow();
	return result;
}

Engine::ValueEditResult Engine::CollisionInspectorDrawer::DrawShapeTypeField(ColliderShapeType& type) {

	ValueEditResult result{};
	if (!MyGUI::BeginPropertyRow("Type")) {
		return result;
	}

	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	if (Engine::ImGuiUtility::EnumCombo<ColliderShapeType>("##Value", &type)) {
		result.valueChanged = true;
		result.editFinished = true;
	}
	result.anyItemActive = ImGui::IsItemActive();
	MyGUI::EndPropertyRow();
	return result;
}

Engine::ValueEditResult Engine::CollisionInspectorDrawer::DrawCapsuleAxisField(
	CapsuleAxis& axis, bool is2D) {

	ValueEditResult result{};
	if (!MyGUI::BeginPropertyRow("Direction")) {
		return result;
	}

	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	if (is2D) {

		const bool horizontal = axis == CapsuleAxis::X;
		if (ImGui::BeginCombo("##Value", horizontal ? "Horizontal" : "Vertical")) {
			if (ImGui::Selectable("Horizontal", horizontal)) {
				axis = CapsuleAxis::X;
				result.valueChanged = true;
				result.editFinished = true;
			}
			if (ImGui::Selectable("Vertical", !horizontal)) {
				axis = CapsuleAxis::Y;
				result.valueChanged = true;
				result.editFinished = true;
			}
			ImGui::EndCombo();
		}
	} else if (Engine::ImGuiUtility::EnumCombo<CapsuleAxis>("##Value", &axis)) {
		result.valueChanged = true;
		result.editFinished = true;
	}
	result.anyItemActive = ImGui::IsItemActive();
	MyGUI::EndPropertyRow();
	return result;
}

Engine::ValueEditResult Engine::CollisionInspectorDrawer::DrawShapeField(
	CollisionShape& shape) {

	ValueEditResult result{};
	auto accumulate = [&](const ValueEditResult& item) {
		result.valueChanged |= item.valueChanged;
		result.anyItemActive |= item.anyItemActive;
		result.editFinished |= item.editFinished;
		};

	accumulate(DrawShapeTypeField(shape.type));
	accumulate(InspectorDrawerCommon::DrawCheckboxField(Engine::GetInspectorLabel(Engine::InspectorFieldID::Enabled), shape.enabled));
	accumulate(InspectorDrawerCommon::DrawCheckboxField("Callbacks Only", shape.isTrigger));
	accumulate(InspectorDrawerCommon::DrawCheckboxField("Use Transform Rotation", shape.useTransformRotation));
	if (shape.type == ColliderShapeType::Capsule2D) {

		Vector2 offset(shape.offset.x, shape.offset.y);
		const ValueEditResult offsetResult =
			MyGUI::DragVector2("Offset", offset);
		if (offsetResult.valueChanged) {
			shape.offset.x = offset.x;
			shape.offset.y = offset.y;
		}
		accumulate(offsetResult);

		const ValueEditResult rotationResult = MyGUI::DragFloat(
			"Rotation", shape.rotationDegrees.z, { .dragSpeed = 0.1f });
		accumulate(rotationResult);
		if (shape.offset.z != 0.0f ||
			shape.rotationDegrees.x != 0.0f ||
			shape.rotationDegrees.y != 0.0f) {

			shape.offset.z = 0.0f;
			shape.rotationDegrees.x = 0.0f;
			shape.rotationDegrees.y = 0.0f;
			result.valueChanged = true;
			result.editFinished = true;
		}
	} else {

		accumulate(MyGUI::DragVector3("Offset", shape.offset));
		accumulate(MyGUI::DragVector3(
			"Rotation", shape.rotationDegrees, { .dragSpeed = 0.1f }));
	}

	// 形状タイプに必要なパラメータだけを表示する
	if (shape.type == ColliderShapeType::Circle2D ||
		shape.type == ColliderShapeType::Sphere3D ||
		shape.type == ColliderShapeType::Capsule3D) {
		accumulate(MyGUI::DragFloat("Radius", shape.radius, { .dragSpeed = 0.1f, .minValue = 0.0f }));
	}
	if (shape.type == ColliderShapeType::Quad2D) {
		accumulate(InspectorDrawerCommon::DrawCheckboxField("Oriented Box", shape.rotatedQuad));
		accumulate(MyGUI::DragVector2("Half Extents", shape.halfSize2D, { .dragSpeed = 0.1f, .minValue = 0.0f }));
	}
	if (shape.type == ColliderShapeType::AABB3D || shape.type == ColliderShapeType::OBB3D) {
		accumulate(MyGUI::DragVector3("Half Extents", shape.halfExtents3D, { .dragSpeed = 0.01f, .minValue = 0.0f }));
	}
	if (shape.type == ColliderShapeType::Capsule2D) {
		accumulate(MyGUI::DragVector2(
			"Size", shape.capsuleSize2D, { .dragSpeed = 0.1f, .minValue = 0.0f }));
		accumulate(DrawCapsuleAxisField(shape.capsuleAxis, true));
	}
	if (shape.type == ColliderShapeType::Capsule3D) {
		accumulate(MyGUI::DragFloat(
			"Height", shape.capsuleHeight, { .dragSpeed = 0.1f, .minValue = 0.0f }));
		accumulate(DrawCapsuleAxisField(shape.capsuleAxis, false));
	}
	return result;
}
