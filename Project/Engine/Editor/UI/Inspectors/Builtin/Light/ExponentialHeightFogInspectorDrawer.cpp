#include "ExponentialHeightFogInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>

//============================================================================
//	ExponentialHeightFogInspectorDrawer classMethods
//============================================================================
void Engine::ExponentialHeightFogInspectorDrawer::DrawFields([[maybe_unused]] const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Density (/m)", draft.density, { .dragSpeed = 0.001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Height Falloff (/m)", draft.heightFalloff, { .dragSpeed = 0.001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::ColorEdit("Fog Color", draft.color);
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Start Distance (m)", draft.startDistance, { .dragSpeed = 0.001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Max Opacity", draft.maxOpacity, { .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Cutoff Distance (m)", draft.cutoffDistance, { .dragSpeed = 0.001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::ColorEdit("Sun Scattering Color", draft.directionalColor);
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Sun Scattering Exponent", draft.directionalExponent, { .dragSpeed = 0.001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Sun Scattering Start Distance (m)", draft.directionalStartDistance, { .dragSpeed = 0.001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Sun Scattering Intensity", draft.directionalIntensity, { .dragSpeed = 0.001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Sky Color Contribution", draft.skyContribution, { .dragSpeed = 0.001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Second Layer Density (/m)", draft.secondDensity, { .dragSpeed = 0.001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Second Layer Height Falloff (/m)", draft.secondHeightFalloff, { .dragSpeed = 0.001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Second Layer Height (m)", draft.secondHeightOffset, { .dragSpeed = 0.01f, .minValue = -100000.0f });
	});
}
