#include "CameraControllerInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Common/SceneEntityReferenceFields.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <algorithm>
#include <string>

#include <imgui.h>

//============================================================================
//	CameraControllerInspectorDrawer classMethods
//============================================================================

namespace {

	// 編集結果を集約する
	void Accumulate(Engine::ValueEditResult& result, const Engine::ValueEditResult& item) {

		result.valueChanged |= item.valueChanged;
		result.anyItemActive |= item.anyItemActive;
		result.editFinished |= item.editFinished;
	}
}

void Engine::CameraControllerInspectorDrawer::DrawFields([[maybe_unused]] const EditorPanelContext& context,
	ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();

	// CameraController全体の設定
	DrawField(anyItemActive, [&]() {
		return DrawModeField(draft.mode);
		});
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField(Engine::GetInspectorLabel(Engine::InspectorFieldID::EditorPreview), draft.editorPreview);
		});

	// 選択中のモードのパラメータだけを表示する、FollowLookAtは専用パラメータを表示する
	if (draft.mode == CameraControlMode::Follow) {
		InspectorIndentScope section("Follow");
		if (MyGUI::CollapsingHeader("Follow")) {

			PushEditResult(DrawFollowSettings(world, draft.follow), anyItemActive);
		}
	} else if (draft.mode == CameraControlMode::LookAt) {
		InspectorIndentScope section("LookAt");
		if (MyGUI::CollapsingHeader("LookAt")) {

			PushEditResult(DrawLookAtSettings(world, draft.lookAt), anyItemActive);
		}
	} else if (draft.mode == CameraControlMode::FollowLookAt) {
		{
			InspectorIndentScope section("Follow");
			if (MyGUI::CollapsingHeader("Follow")) {

				PushEditResult(DrawFollowSettings(world, draft.followLookAt.follow), anyItemActive);
			}
		}
		{
			InspectorIndentScope section("LookAt");
			if (MyGUI::CollapsingHeader("LookAt")) {

				PushEditResult(DrawLookAtSettings(world, draft.followLookAt.lookAt), anyItemActive);
			}
		}
	}
}

void Engine::CameraControllerInspectorDrawer::OnBeforeCommit(
	[[maybe_unused]] const CameraControllerComponent& beforeComponent, CameraControllerComponent& afterComponent) {

	// 入力値を実行時に扱いやすい範囲へ収める
	afterComponent.follow.posLerpSpeed = (std::max)(0.0f, afterComponent.follow.posLerpSpeed);
	afterComponent.lookAt.rotationLerpSpeed = (std::max)(0.0f, afterComponent.lookAt.rotationLerpSpeed);
	afterComponent.followLookAt.follow.posLerpSpeed = (std::max)(0.0f, afterComponent.followLookAt.follow.posLerpSpeed);
	afterComponent.followLookAt.lookAt.rotationLerpSpeed = (std::max)(0.0f, afterComponent.followLookAt.lookAt.rotationLerpSpeed);
}

Engine::ValueEditResult Engine::CameraControllerInspectorDrawer::DrawModeField(CameraControlMode& mode) {

	return InspectorDrawerCommon::DrawEnumComboField("Mode", mode);
}

Engine::ValueEditResult Engine::CameraControllerInspectorDrawer::DrawEntityTargetField(
	const char* label, ECSWorld& world, UUID& target) {

	return SceneEntityReferenceFields::DrawLocal(label, world, target);
}

Engine::ValueEditResult Engine::CameraControllerInspectorDrawer::DrawFollowSettings(
	ECSWorld& world, CameraFollowSettings& settings) {

	ValueEditResult result{};
	Accumulate(result, InspectorDrawerCommon::DrawCheckboxField(Engine::GetInspectorLabel(Engine::InspectorFieldID::Enabled), settings.enabled));
	Accumulate(result, DrawEntityTargetField("Target", world, settings.target));
	Accumulate(result, MyGUI::DragVector3("Offset", settings.offset, { .dragSpeed = 0.01f }));
	Accumulate(result, MyGUI::DragVector3("Axis Mask", settings.axisMask, { .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f }));
	Accumulate(result, MyGUI::DragFloat("Position Smoothing", settings.posLerpSpeed, { .dragSpeed = 0.01f, .minValue = 0.0f }));

	// 入力でのオービット回転
	Accumulate(result, InspectorDrawerCommon::DrawCheckboxField("Rotate with Input", settings.enableInputRotation));
	if (settings.enableInputRotation) {

		Accumulate(result, MyGUI::DragFloat("Input Smoothing", settings.inputLerpRate, { .dragSpeed = 0.01f, .minValue = 0.0f }));
		Accumulate(result, MyGUI::DragVector2("Gamepad Sensitivity", settings.padSensitivity, { .dragSpeed = 0.01f, .minValue = 0.0f }));
		Accumulate(result, MyGUI::DragVector2("Mouse Sensitivity", settings.mouseSensitivity, { .dragSpeed = 0.001f, .minValue = 0.0f }));
		Accumulate(result, InspectorDrawerCommon::DrawCheckboxField("Enable Gamepad", settings.padEnabled));
		Accumulate(result, InspectorDrawerCommon::DrawCheckboxField("Enable Mouse", settings.mouseEnabled));
		Accumulate(result, InspectorDrawerCommon::DrawCheckboxField("Detect Input Device", settings.autoInputDevice));
		Accumulate(result, InspectorDrawerCommon::DrawCheckboxField("Invert Vertical Rotation", settings.invertPitch));
	}
	return result;
}

Engine::ValueEditResult Engine::CameraControllerInspectorDrawer::DrawLookAtSettings(
	ECSWorld& world, CameraLookAtSettings& settings) {

	ValueEditResult result{};
	Accumulate(result, InspectorDrawerCommon::DrawCheckboxField(Engine::GetInspectorLabel(Engine::InspectorFieldID::Enabled), settings.enabled));
	Accumulate(result, DrawEntityTargetField("Target", world, settings.target));
	Accumulate(result, MyGUI::DragVector3("Offset", settings.offset, { .dragSpeed = 0.01f }));
	Accumulate(result, MyGUI::DragFloat("Rotation Smoothing", settings.rotationLerpSpeed, { .dragSpeed = 0.01f, .minValue = 0.0f }));
	Accumulate(result, InspectorDrawerCommon::DrawCheckboxField("Lock Roll", settings.lockRoll));
	return result;
}
