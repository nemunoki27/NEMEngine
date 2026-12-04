#include "Rigidbody2DInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

//============================================================================
//	Rigidbody2DInspectorDrawer classMethods
//============================================================================

void Engine::Rigidbody2DInspectorDrawer::DrawFields([[maybe_unused]] const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();

	//============================================================================
	//	運動設定
	//============================================================================
	{
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawEnumComboField("Type", draft.bodyType);
			});
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawEnumComboField("Collision Detection", draft.collisionDetection);
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat("Mass", draft.mass,
				{ .dragSpeed = 0.01f, .minValue = 0.0f });
			});
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField("Use Gravity", draft.useGravity);
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat("Gravity Scale", draft.gravityScale,
				{ .dragSpeed = 0.01f });
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat("Linear Damping", draft.linearDamping,
				{ .dragSpeed = 0.01f, .minValue = 0.0f });
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat(Engine::GetInspectorLabel(Engine::InspectorFieldID::Restitution), draft.restitution,
				{ .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f });
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat(Engine::GetInspectorLabel(Engine::InspectorFieldID::Friction), draft.friction,
				{ .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f });
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat("Angular Damping", draft.angularDamping,
				{ .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f });
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragVector2("Initial Velocity", draft.linearVelocity,
				{ .dragSpeed = 0.01f });
			});
	}

	//============================================================================
	//	移動拘束
	//============================================================================
	{
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField("Freeze Position X", draft.freezePositionX);
			});
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField("Freeze Position Y", draft.freezePositionY);
			});
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField("Freeze Rotation", draft.freezeRotation);
			});
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField(Engine::GetInspectorLabel(Engine::InspectorFieldID::AllowTopple), draft.allowTopple);
			});
	}
}
