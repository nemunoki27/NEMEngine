#include "TimerInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Utility/EditorDiagnosticText.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Inspectors/Common/TimeSourceFields.h>
#include <Engine/Editor/UI/ImGui/ImGuiEnum.h>

// c++
#include <limits>

void Engine::TimerInspectorDrawer::ApplyPreview(ECSWorld& world, const Entity& entity, const TimerComponent& component) {

	if (auto* current = world.TryGetComponent<TimerComponent>(entity)) {
		ApplyTimerSettings(component, *current);
		world.MarkComponentModified<TimerComponent>(entity);
	}
}

void Engine::TimerInspectorDrawer::DrawFields(const EditorPanelContext& context, ECSWorld& world,
	const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	DrawField(anyItemActive, [&] { return DrawTimeSourceField(context, world, entity, draft.timeSource); });
	DrawField(anyItemActive, [&] { return InspectorDrawerCommon::DrawCheckboxField(
		GetInspectorLabel(InspectorFieldID::PlayOnStart), draft.playOnStart); });
	DrawField(anyItemActive, [&] { return InspectorDrawerCommon::DrawCheckboxField(
		GetInspectorLabel(InspectorFieldID::PlayInEditMode), draft.playInEditMode); });
	DrawField(anyItemActive, [&] { return MyGUI::EnumCombo("Measurement Mode", draft.mode); });
	if (draft.mode == TimerMode::Seconds) {
		DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Target Time", draft.targetSeconds,
			{.dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = std::numeric_limits<float>::max()}); });
	} else {
		DrawField(anyItemActive, [&] { return MyGUI::DragInt("Target Frame Count", draft.targetFrames,
			{.minValue = 0, .maxValue = std::numeric_limits<int>::max()}); });
	}
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Reference Frame Rate", draft.baseFPS,
		{.dragSpeed = 1.0f, .minValue = 0.01f, .maxValue = 100000.0f}); });
	auto& current = world.GetComponent<TimerComponent>(entity);
	const bool playbackEnabled = context.IsPlaying() || draft.playInEditMode;
	const auto action = DrawInspectorPlaybackControls(playbackEnabled, true);
	if (action != InspectorPlaybackAction::None) current.runtimeRequest = static_cast<int>(action);
	MyGUI::TextDouble("Elapsed Time (s)", current.runtimeSeconds);
	MyGUI::TextInt("Elapsed Frames", current.runtimeFrames);
	MyGUI::Text("Target Reached", current.runtimeReached ? "Reached" : "Pending");
	MyGUI::Text(GetInspectorLabel(InspectorFieldID::PlaybackState), GetInspectorPlaybackState(current.runtimePlaying, current.runtimePaused, false, true));
	if (!current.runtimeDiagnostic.empty()) MyGUI::Text("Time Settings", FormatEditorDiagnostic(current.runtimeDiagnostic));
}
