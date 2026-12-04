#include "ParticlePaintReceiverInspectorDrawer.h"

void Engine::ParticlePaintReceiverInspectorDrawer::DrawFields([[maybe_unused]] const EditorPanelContext& context,
	ECSWorld& world, const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	DrawField(anyItemActive, [&]() { return MyGUI::EnumCombo("Projection Mode", draft.projection); });
	int32_t resolution = static_cast<int32_t>(draft.resolution);
	DrawField(anyItemActive, [&]() {
		auto result = MyGUI::DragInt("Texture Resolution", resolution, {.minValue = 32, .maxValue = 2048});
		if (result.valueChanged) draft.resolution = static_cast<uint32_t>(resolution);
		return result;
	});
	DrawField(anyItemActive, [&]() { return MyGUI::DragVector2("Projection Bounds", draft.planarSize, {.minValue = 0.001f}); });
	DrawField(anyItemActive, [&]() { return MyGUI::DragFloat("Paint Opacity", draft.opacity, {.minValue = 0.0f, .maxValue = 1.0f}); });
	if (ImGui::Button("Clear Paint")) ClearParticlePaint(world, entity);
	Engine::MyGUI::Text("Paint is cleared when playback stops or the scene unloads.");
}
