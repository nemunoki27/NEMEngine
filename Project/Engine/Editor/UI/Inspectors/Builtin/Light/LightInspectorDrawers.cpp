#include "LightInspectorDrawers.h"
#include "LightInfluenceFields.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>

//============================================================================
//	DirectionalLightInspectorDrawer classMethods
//============================================================================
void Engine::DirectionalLightInspectorDrawer::DrawFields(
	[[maybe_unused]] const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	// 光源の編集値を取得
	auto& draft = GetDraft();

	DrawField(anyItemActive, [&]() {
		return MyGUI::ColorEdit("Color", draft.color);
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragVector3("Direction", draft.direction,
			{ .dragSpeed = 0.01f,.minValue = -1.0f,.maxValue = 1.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Strength", draft.intensity,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 128.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Shadow Strength", draft.shadowStrength,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 1.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Source Angle", draft.shadowAngularRadius,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 5.0f });
		});
	DrawField(anyItemActive, [&] { return DrawLightInfluenceFields(context, world, entity, draft.influence); });
}

void Engine::DirectionalLightInspectorDrawer::OnBeforeCommit(
	[[maybe_unused]] const DirectionalLightComponent& beforeComponent,
	DirectionalLightComponent& afterComponent) {

	// 光源の方向を単位ベクトルへ補正
	afterComponent.direction = Vector3::Normalize(afterComponent.direction);
}

//============================================================================
//	PointLightInspectorDrawer classMethods
//============================================================================
void Engine::PointLightInspectorDrawer::DrawFields(
	[[maybe_unused]] const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	// 光源の編集値を取得
	auto& draft = GetDraft();

	DrawField(anyItemActive, [&]() {
		return MyGUI::ColorEdit("Color", draft.color);
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Strength", draft.intensity,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 128.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Radius", draft.radius,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 512.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Falloff", draft.decay,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 512.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Shadow Strength", draft.shadowStrength,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 1.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Source Radius", draft.shadowRadius,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 32.0f });
		});
	DrawField(anyItemActive, [&] { return DrawLightInfluenceFields(context, world, entity, draft.influence); });
}

//============================================================================
//	RectLightInspectorDrawer classMethods
//============================================================================
void Engine::RectLightInspectorDrawer::DrawFields(
	[[maybe_unused]] const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity,
	bool& anyItemActive) {

	// 光源の編集値を取得
	auto& draft = GetDraft();

	DrawField(anyItemActive, [&]() {
		return MyGUI::ColorEdit("Color", draft.color);
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Total Output", draft.intensity,
			{ .dragSpeed = 0.1f,.minValue = 0.0f,.maxValue = 1000000.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Attenuation Radius", draft.attenuationRadius,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 1024.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Source Width", draft.sourceWidth,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 512.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Source Height", draft.sourceHeight,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 512.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Barn Door Angle", draft.barnDoorAngle,
			{ .dragSpeed = 0.1f,.minValue = 0.0f,.maxValue = 89.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Barn Door Length", draft.barnDoorLength,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 128.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Shadow Strength", draft.shadowStrength,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 1.0f });
		});
	DrawField(anyItemActive, [&] { return DrawLightInfluenceFields(context, world, entity, draft.influence); });
}

//============================================================================
//	SpotLightInspectorDrawer classMethods
//============================================================================
void Engine::SpotLightInspectorDrawer::DrawFields(
	[[maybe_unused]] const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	// 光源の編集値を取得
	auto& draft = GetDraft();

	DrawField(anyItemActive, [&]() {
		return MyGUI::ColorEdit("Color", draft.color);
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragVector3("Direction", draft.direction,
			{ .dragSpeed = 0.01f,.minValue = -1.0f,.maxValue = 1.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Strength", draft.intensity,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 128.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Distance", draft.distance,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 1024.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Falloff", draft.decay,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 512.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Angle Cosine", draft.cosAngle,
			{ .dragSpeed = 0.01f,.minValue = -Math::pi,.maxValue = Math::pi });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Falloff Start Cosine", draft.cosFalloffStart,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 8.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Shadow Strength", draft.shadowStrength,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 1.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Source Radius", draft.shadowRadius,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 32.0f });
		});
	DrawField(anyItemActive, [&] { return DrawLightInfluenceFields(context, world, entity, draft.influence); });
}

void Engine::SpotLightInspectorDrawer::OnBeforeCommit(
	[[maybe_unused]] const SpotLightComponent& beforeComponent,
	SpotLightComponent& afterComponent) {

	// 光源の方向を単位ベクトルへ補正
	afterComponent.direction = Vector3::Normalize(afterComponent.direction);
}
