#include "ParticleFeedbackDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Common/SceneEntityReferenceFields.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>

using namespace Engine;

bool ParticleFeedbackDrawer::Draw(const EditorPanelContext& context, ECSWorld& world,
	Entity owner, ParticleFeedbackSettings& settings) {

	if (!ImGui::BeginTabItem("GPU Events")) return false;
	bool changed = false;
	int32_t capacity = static_cast<int32_t>(settings.eventCapacity);
	if (MyGUI::DragInt("Max Events", capacity, {.minValue = 1, .maxValue = 65536}).valueChanged) {
		settings.eventCapacity = static_cast<uint32_t>(capacity);
		changed = true;
	}
	Engine::MyGUI::Text("Particles in another system are emitted on its next update.");
	for (size_t index = 0; index < settings.events.size();) {
		auto& event = settings.events[index];
		ImGui::PushID(static_cast<int>(index));
		if (MyGUI::CollapsingHeader("Emission Route")) {
			changed |= MyGUI::Checkbox(Engine::GetInspectorLabel(Engine::InspectorFieldID::Enabled), event.enabled);
			if (MyGUI::BeginPropertyRow("Trigger")) {
				const char* kinds[]{"Collision", "Death", "Elapsed Time", "Phase End"};
				int kind = static_cast<int>(event.kind);
				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
				if (ImGui::Combo("##EventKind", &kind, kinds, 4)) {
					event.kind = static_cast<ParticleEventKind>(kind);
					changed = true;
				}
				MyGUI::EndPropertyRow();
			}
			if (event.kind == ParticleEventKind::PhaseTransition) Engine::MyGUI::Text("Emits at the end of the selected phase.");
			changed |= SceneEntityReferenceFields::Draw("Target System", world, owner, event.target).valueChanged;
			int32_t phase = event.phase == UINT32_MAX ? -1 : static_cast<int32_t>(event.phase);
			if (MyGUI::DragInt("Phase Index", phase, {.minValue = -1, .maxValue = 255}).valueChanged) {
				event.phase = phase < 0 ? UINT32_MAX : static_cast<uint32_t>(phase);
				changed = true;
			}
			int32_t count = static_cast<int32_t>(event.count);
			if (MyGUI::DragInt("Emission Count", count, {.minValue = 1, .maxValue = 256}).valueChanged) {
				event.count = static_cast<uint32_t>(count);
				changed = true;
			}
			if (event.kind == ParticleEventKind::Time) changed |= MyGUI::DragFloat("Elapsed Time (s)", event.time, {.minValue = 0.0f}).valueChanged;
			changed |= MyGUI::DragFloat("Emission Probability", event.probability, {.minValue = 0.0f, .maxValue = 1.0f}).valueChanged;
			changed |= MyGUI::Checkbox("Inherit Position", event.inheritPosition);
			changed |= MyGUI::Checkbox("Inherit Normal", event.inheritNormal);
			changed |= MyGUI::Checkbox("Inherit Velocity", event.inheritVelocity);
			changed |= MyGUI::Checkbox("Inherit Color", event.inheritColor);
			changed |= MyGUI::Checkbox("Inherit Seed", event.inheritSeed);
			if (ImGui::Button("Remove Emission Route")) {
				settings.events.erase(settings.events.begin() + index);
				changed = true;
				ImGui::PopID();
				continue;
			}
		}
		ImGui::PopID();
		++index;
	}
	if (settings.events.size() < ParticleFeedbackSettings::kMaxRoutes && ImGui::Button("Add Emission Route")) {
		settings.events.emplace_back();
		changed = true;
	}
	if (MyGUI::CollapsingHeader("Runtime Painting")) {
		changed |= MyGUI::Checkbox("Enable Painting", settings.paint.enabled);
		changed |= MyGUI::DragFloat("Radius", settings.paint.radius, {.minValue = 0.001f}).valueChanged;
		changed |= MyGUI::DragFloat("Edge Hardness", settings.paint.hardness, {.minValue = 0.0f, .maxValue = 1.0f}).valueChanged;
		changed |= MyGUI::ColorEdit("Paint Color", settings.paint.color).valueChanged;
		Engine::MyGUI::Text("Add a Particle Paint Receiver to the receiving surface.");
	}
	if (MyGUI::CollapsingHeader("Collision Decals")) {
		changed |= MyGUI::Checkbox("Leave Decals", settings.decal.enabled);
		changed |= MyGUI::AssetReferenceField("Material", settings.decal.material,
			context.editorContext->assetDatabase, {AssetType::Material}).valueChanged;
		changed |= MyGUI::DragVector3("Size and Depth", settings.decal.size, {.minValue = 0.001f}).valueChanged;
		changed |= MyGUI::ColorEdit("Tint", settings.decal.color).valueChanged;
		changed |= MyGUI::DragFloat("Hold Duration (s)", settings.decal.lifetime, {.minValue = 0.001f}).valueChanged;
		changed |= MyGUI::DragFloat("Fade-Out Duration (s)", settings.decal.fadeDuration, {.minValue = 0.0f}).valueChanged;
		changed |= InspectorDrawerCommon::DrawLayerMaskField(context, "Receiver Layers",
			settings.decal.receiverRenderingLayerMask).valueChanged;
		int32_t count = static_cast<int32_t>(settings.decal.capacity);
		if (MyGUI::DragInt("Max Decals", count, {.minValue = 1, .maxValue = 16384}).valueChanged) {
			settings.decal.capacity = static_cast<uint32_t>(count);
			changed = true;
		}
	}
	if (changed) SanitizeParticleFeedbackSettings(settings);
	ImGui::EndTabItem();
	return changed;
}
