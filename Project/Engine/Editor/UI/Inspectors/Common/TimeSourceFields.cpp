#include "TimeSourceFields.h"

//============================================================================
//	include
//============================================================================
#include "InspectorPresentation.h"
#include <Engine/Editor/UI/Common/SceneEntityReferenceFields.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Components/Time/TimeScaleComponent.h>

Engine::ValueEditResult Engine::DrawPlaybackStartFields(const EditorPanelContext& context, ECSWorld& world,
	Entity owner, TimeSourceSettings& settings, bool& playInEditMode, bool* playOnStart) {

	auto result = DrawTimeSourceField(context, world, owner, settings);
	if (playOnStart) result.Merge(MyGUI::CheckboxField(GetInspectorLabel(InspectorFieldID::PlayOnStart), *playOnStart));
	result.Merge(MyGUI::CheckboxField(GetInspectorLabel(InspectorFieldID::PlayInEditMode), playInEditMode));
	return result;
}

Engine::ValueEditResult Engine::DrawTimeSourceField([[maybe_unused]] const EditorPanelContext& context,
	ECSWorld& world, Entity owner, TimeSourceSettings& settings) {

	ValueEditResult result;
	if (MyGUI::BeginPropertyRow("Time Source")) {
		const char* labels[]{"Self and Parents", "Specified Time Scale", "Global Time Only", "Unscaled Time"};
		int mode = static_cast<int>(settings.mode);
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		result.valueChanged = ImGui::Combo("##TimeSource", &mode, labels, 4);
		result.anyItemActive = ImGui::IsItemActive();
		result.editFinished = result.valueChanged;
		if (result.valueChanged) settings.mode = static_cast<TimeSourceMode>(mode);
		MyGUI::EndPropertyRow();
	}
	if (settings.mode == TimeSourceMode::Explicit) {
		EntityEditSetting referenceSetting;
		referenceSetting.acceptEntity = [](ECSWorld& source, Entity target) {
			return source.TryGetComponentForBinding<TimeScaleComponent>(target) != nullptr;
		};
		referenceSetting.rejectReason = "Requires a Time Scale component.";
		auto referenceEdit = SceneEntityReferenceFields::Draw("Time Source Object", world, owner, settings.source,
			referenceSetting, &settings.runtimeSourceID);
		result.Merge(referenceEdit);
		const Entity source = ResolveTimeSourceEntity(world, owner, settings);
		if (!world.TryGetComponentForBinding<TimeScaleComponent>(source))
			MyGUI::Text("Time Source Status", "Time is paused until a Time Scale is assigned.");
	}
	return result;
}
