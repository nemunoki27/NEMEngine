#include "MotionAnimationInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Utility/EditorDiagnosticText.h>
#include <Engine/Core/Animation/Motion/MotionAnimationEvaluation.h>
#include <Engine/Core/World/Components/Transform/SplineComponent.h>
#include <Engine/Editor/UI/Common/SceneEntityReferenceFields.h>
#include <Engine/Editor/UI/Inspectors/Common/TimeSourceFields.h>
#include <Engine/Editor/UI/Inspectors/Common/SimpleAnimationFields.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>

// c++
#include <algorithm>

using namespace Engine;

namespace {

	// MyGUIのプロパティ行で列挙値を選択する
	template <typename T, size_t N>
	ValueEditResult Select(const char* label, T& value, const char* const (&names)[N]) {

		ValueEditResult edit;
		if (!MyGUI::BeginPropertyRow(label)) return edit;
		ImGui::PushID(label);
		int selected = static_cast<int>(value);
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		edit.valueChanged = ImGui::Combo("##Value", &selected, names, static_cast<int>(N));
		edit.editFinished = edit.valueChanged;
		edit.anyItemActive = ImGui::IsItemActive();
		if (edit.valueChanged) value = static_cast<T>(selected);
		ImGui::PopID();
		MyGUI::EndPropertyRow();
		return edit;
	}
}

void MotionAnimationInspectorDrawer::OnSyncDraftFromWorld(ECSWorld& world, const Entity& entity,
	[[maybe_unused]] const MotionAnimationComponent& component) {

	const auto* record = TryGetMotionAnimation(world, entity);
	settings_ = record ? record->settings : MotionAnimationSettings{};
	targetRuntimeID_ = record && record->runtime.hasTargetOverride && world.IsAlive(record->runtime.targetOverride) ?
		world.GetUUID(record->runtime.targetOverride) : UUID{};
	splineRuntimeID_ = record && record->runtime.hasSplineOverride && world.IsAlive(record->runtime.splineOverride) ?
		world.GetUUID(record->runtime.splineOverride) : UUID{};
}

void MotionAnimationInspectorDrawer::SerializeDraft([[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity,
	[[maybe_unused]] const MotionAnimationComponent& component, nlohmann::json& out) const {

	out = settings_;
}

void MotionAnimationInspectorDrawer::ApplyPreview(ECSWorld& world, const Entity& entity,
	[[maybe_unused]] const MotionAnimationComponent& component) {

	SetMotionAnimationSettings(world, entity, settings_);
	if (auto* record = TryGetMotionAnimation(world, entity)) {
		auto& runtime = record->runtime;
		const Entity target = world.FindByUUID(targetRuntimeID_);
		const Entity spline = world.FindByUUID(splineRuntimeID_);
		if (runtime.targetOverride != target || runtime.hasTargetOverride != static_cast<bool>(targetRuntimeID_))
			runtime.resourcesDirty = true;
		if (runtime.splineOverride != spline || runtime.hasSplineOverride != static_cast<bool>(splineRuntimeID_)) {
			runtime.splineSamples.clear();
			runtime.resourcesDirty = true;
		}
		runtime.hasTargetOverride = static_cast<bool>(targetRuntimeID_);
		runtime.targetOverride = target;
		runtime.hasSplineOverride = static_cast<bool>(splineRuntimeID_);
		runtime.splineOverride = spline;
	}
}

void MotionAnimationInspectorDrawer::DrawFields(const EditorPanelContext& context, ECSWorld& world, const Entity& entity, bool& active) {

	auto& settings = settings_;
	const auto check = [&](const char* label, bool& value) {
		DrawField(active, [&] { return InspectorDrawerCommon::DrawCheckboxField(label, value); });
	};
	const auto number = [&](const char* label, float& value, float minimum = 0.0f) {
		DrawField(active, [&] { return MyGUI::DragFloat(label, value, {.dragSpeed = 0.01f, .minValue = minimum, .maxValue = 1000000.0f}); });
	};
	check(GetInspectorLabel(InspectorFieldID::Enabled), settings.enabled);
	DrawField(active, [&] {
		return DrawPlaybackStartFields(context, world, entity, settings.timeSource, settings.playInEditMode, &settings.playOnStart);
	});
	const char* modes[]{"Offset from Start", "Approach Target", "Move by Segment", "Move Along Spline"};
	DrawField(active, [&] { return Select("Movement Mode", settings.mode, modes); });
	const char* planes[]{"3D", "Ground Plane (Keep Y)", "2D XY"};
	DrawField(active, [&] { return Select("Movement Plane", settings.plane, planes); });
	if (settings.mode == MotionAnimationMode::Relative) DrawField(active, [&] { return MyGUI::DragVector3("Distance from Start", settings.offset); });
	if (settings.mode == MotionAnimationMode::ApproachTarget ||
		(settings.applyRotation && settings.rotation == MotionAnimationRotation::LookAtTarget)) {
		DrawField(active, [&] { return SceneEntityReferenceFields::Draw("Target", world, entity, settings.target, {}, &targetRuntimeID_); });
		check("Track Moving Target", settings.trackTarget);
	}
	if (settings.mode == MotionAnimationMode::ApproachTarget) number("Stopping Distance", settings.stoppingDistance);
	if (settings.mode == MotionAnimationMode::Spline) {
		EntityEditSetting referenceSetting;
		referenceSetting.acceptEntity = [](ECSWorld& source, Entity target) {
			return source.TryGetComponentForBinding<SplineComponent>(target) != nullptr;
		};
		referenceSetting.rejectReason = "Requires a Spline component.";
		DrawField(active, [&] {
			return SceneEntityReferenceFields::Draw("Spline", world, entity, settings.spline, referenceSetting, &splineRuntimeID_);
		});
		number("Start Distance", settings.splineStart);
		number("End Distance", settings.splineEnd);
	}
	if (settings.mode == MotionAnimationMode::Segments) {
		for (size_t i = 0; i < settings.segments.size(); ++i) {
			ImGui::PushID(static_cast<int>(i));
			if (ImGui::TreeNode("Segment", "Segment %zu", i + 1)) {
				auto& segment = settings.segments[i];
				DrawField(active, [&] { return MyGUI::DragVector3("End Offset from Start", segment.offset); });
				number("Duration", segment.duration, 0.0001f);
				DrawField(active, [&] { return MyGUI::EnumCombo("Easing", segment.easing); });
				if (settings.segments.size() > 1 && ImGui::Button("Remove Segment")) {
					settings.segments.erase(settings.segments.begin() + i); PushEditResult({true, false, true}, active);
					ImGui::TreePop();
					ImGui::PopID();
					break;
				}
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		if (settings.segments.size() < 1024 && ImGui::Button("Add Segment")) {
			settings.segments.push_back({settings.segments.back().offset + Vector3(0, 0, 1)}); PushEditResult({true, false, true}, active);
		}
	} else number("Duration", settings.duration, 0.0001f);
	DrawField(active, [&] { return MyGUI::EnumCombo("Easing", settings.easing); });
	check("Apply Position", settings.applyPosition);
	check("Apply Rotation", settings.applyRotation);
	if (settings.applyRotation) {
		const char* rotations[]{"Rotation from Start", "Face Target", "Face Movement Direction"};
		DrawField(active, [&] { return Select("Rotation Mode", settings.rotation, rotations); });
		if (settings.rotation == MotionAnimationRotation::Relative) {
			const char* editModes[]{"Axis and Angle", "Euler Angles"};
			DrawField(active, [&] {
				auto mode = settings.rotationEdit;
				const auto edit = Select("Rotation Editing", mode, editModes);
				if (edit.valueChanged) SetMotionAnimationRotationEdit(settings, mode);
				return edit;
			});
			if (settings.rotationEdit == SimpleAnimationRotationMode::Euler)
				DrawField(active, [&] { return MyGUI::DragVector3("Angle", settings.euler); });
			else {
				DrawField(active, [&] { return MyGUI::DragVector3("Rotation Axis", settings.axis); });
				number("Angle", settings.angle, -1000000.0f);
			}
		}
	}
	number(GetInspectorLabel(InspectorFieldID::PlaybackSpeed), settings.speed);
	number(GetInspectorLabel(InspectorFieldID::StartDelay), settings.delay);
	DrawField(active, [&] { return MyGUI::EnumCombo(GetInspectorLabel(InspectorFieldID::PlaybackMode), settings.repeat); });
	if (settings.repeat != SimpleAnimationRepeat::Once) {
		int cycles = static_cast<int>((std::min)(settings.cycleCount, 1000000u));
		DrawField(active, [&] {
			auto edit = MyGUI::DragInt("Repeat Count (0 = Unlimited)", cycles);
			if (edit.valueChanged) settings.cycleCount = static_cast<uint32_t>((std::max)(0, cycles));
			return edit;
		});
	}
	check("Auto Apply", settings.autoApply);
	check("Debug Draw", settings.drawDebug);
	ImGui::Separator();
	auto* record = TryGetMotionAnimation(world, entity);
	if (!record) return;
	auto& runtime = record->runtime;
	const bool previewDisabled = !context.IsPlaying() && !settings.playInEditMode;
	const auto action = DrawInspectorPlaybackControls(!previewDisabled);
	if (action != InspectorPlaybackAction::None) runtime.request = static_cast<int32_t>(action);
	ImGui::BeginDisabled(previewDisabled);
	float time = static_cast<float>(runtime.time);
	if (MyGUI::DragFloat("Playback Time", time, {.dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1000000.0f}).valueChanged) {
		runtime.seekTime = time;
		runtime.request = 6;
	}
	ImGui::EndDisabled();
	if (previewDisabled) MyGUI::Text("Controls", "Enable Playback in Edit Mode.");
	SimpleAnimationFields::DrawCurrentValue("Current Position", runtime.position);
	SimpleAnimationFields::DrawCurrentValue("Current Rotation", Quaternion::ToEulerDegrees(runtime.rotation));
	MyGUI::Text(GetInspectorLabel(InspectorFieldID::PlaybackState),
		GetInspectorPlaybackState(runtime.playing, runtime.paused, runtime.finished));
	if (!runtime.diagnostic.empty()) MyGUI::Text("Applied State", FormatEditorDiagnostic(runtime.diagnostic));
}
