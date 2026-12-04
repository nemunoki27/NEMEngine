#include "DayNightCycleInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Utility/EditorDiagnosticText.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Inspectors/Common/TimeSourceFields.h>
#include <Engine/Editor/UI/Common/SceneEntityReferenceFields.h>
#include <Engine/Core/World/Components/Lighting/DirectionalLightComponent.h>
#include <Engine/Core/World/Components/Lighting/SkyAtmosphereComponent.h>

// c++
#include <format>

void Engine::DayNightCycleInspectorDrawer::ApplyPreview(ECSWorld& world, const Entity& entity,
	const DayNightCycleComponent& component) {

	if (auto* current = world.TryGetComponent<DayNightCycleComponent>(entity)) {
		ApplyDayNightSettings(component, *current);
		world.MarkComponentModified<DayNightCycleComponent>(entity);
	}
}

void Engine::DayNightCycleInspectorDrawer::DrawFields(const EditorPanelContext& context, ECSWorld& world,
	const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	DrawField(anyItemActive, [&] { return DrawTimeSourceField(context, world, entity, draft.timeSource); });
	DrawField(anyItemActive, [&] { return InspectorDrawerCommon::DrawCheckboxField("Advance Time in Edit Mode", draft.playInEditMode); });
	EntityEditSetting lightSetting;
	lightSetting.acceptEntity = [](ECSWorld& source, Entity target) {
		return source.TryGetComponentForBinding<DirectionalLightComponent>(target) != nullptr;
	};
	lightSetting.rejectReason = "Requires a Directional Light component.";
	DrawField(anyItemActive, [&] { return SceneEntityReferenceFields::Draw("Sun", world,
		entity, draft.sunEntity, lightSetting); });
	DrawField(anyItemActive, [&] { return SceneEntityReferenceFields::Draw("Moon", world, entity, draft.moonEntity, lightSetting); });
	EntityEditSetting skySetting;
	skySetting.acceptEntity = [](ECSWorld& source, Entity target) {
		return source.TryGetComponentForBinding<SkyAtmosphereComponent>(target) != nullptr;
	};
	skySetting.rejectReason = "Requires a Sky Atmosphere component.";
	DrawField(anyItemActive, [&] { return SceneEntityReferenceFields::Draw("Sky", world, entity, draft.atmosphereEntity, skySetting); });
	DrawField(anyItemActive, [&] { return InspectorDrawerCommon::DrawCheckboxField("Lock Time", draft.fixedTime); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat(draft.fixedTime ? "Fixed Time" : "Start Time", draft.startHour,
		{.dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 24.0f}); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Day Length (s)", draft.dayDurationSeconds,
		{.dragSpeed = 1.0f, .minValue = 0.01f, .maxValue = 8640000.0f}); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Orbit Azimuth (deg)", draft.orbitAzimuth,
		{.dragSpeed = 0.1f, .minValue = -360.0f, .maxValue = 360.0f}); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Noon Elevation (deg)", draft.noonAltitude,
		{.dragSpeed = 0.1f, .minValue = 0.1f, .maxValue = 90.0f}); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Moon Time Offset (hours)", draft.moonTimeOffset,
		{.dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 24.0f}); });
	auto& current = world.GetComponent<DayNightCycleComponent>(entity);
	const auto action = DrawInspectorPlaybackControls(!draft.fixedTime && (context.IsPlaying() || draft.playInEditMode), true);
	if (action != InspectorPlaybackAction::None) current.runtimeRequest = static_cast<int32_t>(action);
	const int32_t seconds = static_cast<int32_t>(current.runtimeCurrentHour * 3600.0f) % 86400;
	MyGUI::Text("Current Time", std::format("{:02}:{:02}:{:02}", seconds / 3600, (seconds / 60) % 60, seconds % 60));
	MyGUI::TextVector3("Sun Direction", current.runtimeSunDirection);
	MyGUI::TextVector3("Moon Direction", current.runtimeMoonDirection);
	MyGUI::Text(GetInspectorLabel(InspectorFieldID::PlaybackState), draft.fixedTime ? "Time Locked" :
		GetInspectorPlaybackState(current.runtimePlaying, current.runtimePaused, false, true));
	if (!current.runtimeDiagnostic.empty()) MyGUI::Text("Day-Night Cycle", FormatEditorDiagnostic(current.runtimeDiagnostic));
}
