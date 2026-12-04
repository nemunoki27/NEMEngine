#include "SkyAtmosphereInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Lighting/AtmosphereLighting.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Common/SceneEntityReferenceFields.h>
#include <Engine/Core/World/Components/Lighting/DirectionalLightComponent.h>

//============================================================================
//	SkyAtmosphereInspectorDrawer classMethods
//============================================================================
void Engine::SkyAtmosphereInspectorDrawer::DrawFields([[maybe_unused]] const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	EntityEditSetting sunSetting;
	sunSetting.acceptEntity = [](ECSWorld& source, Entity target) {
		return source.TryGetComponentForBinding<DirectionalLightComponent>(target) != nullptr;
	};
	sunSetting.rejectReason = "Requires a Directional Light component.";
	DrawField(anyItemActive, [&]() {
		return SceneEntityReferenceFields::Draw("Sun", world, entity, draft.sunEntity, sunSetting);
	});
	if (!world.IsAlive(AtmosphereLighting::ResolveSun(world, entity, draft))) {
		MyGUI::Text("Sun", "No active Directional Light");
	}
	DrawField(anyItemActive, [&] { return InspectorDrawerCommon::DrawCheckboxField("Show Moon", draft.moonDiskEnabled); });
	DrawField(anyItemActive, [&] {
		return SceneEntityReferenceFields::Draw("Moon", world, entity, draft.moonEntity, sunSetting);
	});
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Moon Angular Radius (deg)", draft.moonAngularRadius,
		{.dragSpeed = 0.001f, .minValue = 0.01f, .maxValue = 45.0f}); });
	DrawField(anyItemActive, [&] { return MyGUI::ColorEdit("Moon Color", draft.moonDiskColor); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Moon Brightness", draft.moonDiskBrightness,
		{.dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 10000.0f}); });
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Planet Radius (km)", draft.planetRadiusKm, { .dragSpeed = 0.01f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Atmosphere Height (km)", draft.atmosphereHeightKm, { .dragSpeed = 0.01f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::ColorEdit("Rayleigh Scattering (/km)", draft.rayleighScattering);
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Rayleigh Density Height (km)", draft.rayleighScaleHeightKm, { .dragSpeed = 0.01f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Mie Scattering (/km)", draft.mieScattering, { .dragSpeed = 0.0001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Mie Absorption (/km)", draft.mieAbsorption, { .dragSpeed = 0.00001f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Mie Density Height (km)", draft.mieScaleHeightKm, { .dragSpeed = 0.01f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Mie Anisotropy", draft.mieAnisotropy, { .dragSpeed = 0.01f, .minValue = -0.95f, .maxValue = 0.95f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::ColorEdit("Ozone Absorption (/km)", draft.ozoneAbsorption);
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Ozone Center Height (km)", draft.ozoneCenterHeightKm, { .dragSpeed = 0.01f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Ozone Layer Thickness (km)", draft.ozoneWidthKm, { .dragSpeed = 0.01f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::ColorEdit("Ground Color", draft.groundAlbedo);
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("IBL Intensity", draft.iblIntensity, { .dragSpeed = 0.01f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Aerial Perspective Distance (m)", draft.aerialPerspectiveDistance, { .dragSpeed = 0.01f, .minValue = 0.0f });
	});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Aerial Perspective Strength", draft.aerialPerspectiveStrength, { .dragSpeed = 0.01f, .minValue = 0.0f });
	});
}