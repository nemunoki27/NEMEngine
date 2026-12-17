#include "ParticleSystemInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Animation/Timeline/TimelineControl.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Inspectors/Common/TimeSourceFields.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/UI/Inspectors/Particle/ParticleEmitterDrawer.h>
#include <Engine/Editor/UI/Inspectors/Particle/ParticlePhaseDrawer.h>
#include <Engine/Editor/UI/Inspectors/Particle/ParticleFeedbackDrawer.h>
#include <Engine/Core/Rendering/Particle/ParticleGPUState.h>
#include <Engine/Core/Rendering/Particle/ParticleGPUTrailTypes.h>

// c++
#include <algorithm>
#include <string>
#include <bit>

#include <imgui.h>

//============================================================================
//	ParticleSystemInspectorDrawer classMethods
//============================================================================
void Engine::ParticleSystemInspectorDrawer::DrawFields(
	const EditorPanelContext& context, ECSWorld& world,
	const Entity& entity, bool& anyItemActive) {

	ParticleSystemComponent& draft = GetDraft();
	InspectorDrawerCommon::DrawCommonRenderFields(
		[&](auto&& field) { DrawField(anyItemActive, field); }, draft.layer, draft.order);
	auto& settings = settingsEditor_.GetDraft();
	ParticleEmitterDrawer emitter(settingsEditor_, status_);
	bool changed = emitter.DrawMaterialFields(context, settings);
	const auto defaultMaterial = settings.space == PrimitiveRenderSpace::Screen2D ?
		BuiltinAssets::Materials::DefaultParticle2D : BuiltinAssets::Materials::DefaultParticle;
	const auto materialEdit = materialParameterDrawer_.DrawOverrides(context, settings.material, defaultMaterial,
		settings.materialOverrides);
	PushEditResult(materialEdit, anyItemActive);
	DrawField(anyItemActive, [&] {
		if (draft.useUnscaledTime) timeSourceDraft_.mode = TimeSourceMode::Unscaled;
		auto result = DrawTimeSourceField(context, world, entity, timeSourceDraft_);
		if (result.valueChanged) draft.useUnscaledTime = false;
		return result;
	});
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField(
			Engine::GetInspectorLabel(Engine::InspectorFieldID::PlayOnStart), draft.playOnAwake);
		});
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField(
			Engine::GetInspectorLabel(Engine::InspectorFieldID::PlayInEditMode), draft.playInEditMode);
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat(Engine::GetInspectorLabel(Engine::InspectorFieldID::PlaybackSpeed), draft.playbackSpeed,
			{ .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 100.0f });
		});
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField(
			"Auto Random Seed", draft.useAutoRandomSeed);
		});
	if (!draft.useAutoRandomSeed) {
		DrawField(anyItemActive, [&]() {
			ValueEditResult result{};
			if (MyGUI::BeginPropertyRow("Random Seed")) {
				result.valueChanged = ImGui::InputScalar("##RandomSeed", ImGuiDataType_U32, &draft.randomSeed);
				result.anyItemActive = ImGui::IsItemActive();
				result.editFinished = ImGui::IsItemDeactivatedAfterEdit();
				MyGUI::EndPropertyRow();
			}
			return result;
			});
	}
	DrawField(anyItemActive, [&]() {
		return MyGUI::EnumCombo("Simulation Space", draft.simulationSpace);
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::EnumCombo("Stop Action", draft.stopAction);
		});
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField(
			"Show Emitter Shape", draft.drawEmitterShape);
		});

	// 設定の所有とUndoは通常のComponent編集へまとめる
	DrawField(anyItemActive, [&]() { return MyGUI::EnumCombo("Execution Mode", draft.simulationTarget); });
	const bool gpu = draft.simulationTarget == ParticleSimulationTarget::GPU;
	const uint64_t capacity = (std::max)(1u, settings.emitter.maxParticles);
	const uint64_t attributeBytes = (gpu ? std::bit_ceil(capacity) * sizeof(ParticleAttributesGPU) :
		capacity * ParticleStorage::GetAttributeBytesPerParticle());
	MyGUI::TextDouble("Estimated Particle Attributes (MB)", static_cast<double>(attributeBytes) / (1024.0 * 1024.0));
	if (settings.trail.enabled) {
		const auto trail = MakeParticleGPUTrailConstants(settings.trail, static_cast<uint32_t>(capacity));
		const uint64_t cpuPointCount = uint64_t(std::clamp(settings.trail.maxPoints, 2, 4096));
		const uint64_t cpuBudget = uint64_t(settings.trail.memoryBudgetMB) * 1024 * 1024;
		const uint64_t cpuTrails = (std::min)(settings.trail.mode == ParticleTrailMode::Ribbon ? 1ull :
			uint64_t(settings.trail.maxTrails), cpuBudget / (cpuPointCount * sizeof(ParticleTrailPoint)));
		const uint64_t bytes = gpu ? std::bit_ceil(uint64_t(trail.trailCapacity) * trail.pointCapacity) * sizeof(ParticleTrailPointGPU) :
			cpuTrails * cpuPointCount * sizeof(ParticleTrailPoint);
		MyGUI::TextDouble("Estimated Trail Point Capacity (MB)", static_cast<double>(bytes) / (1024.0 * 1024.0));
	}
	ImGui::Separator();
	if (ImGui::BeginTabBar("##ParticleSystemSettings")) {
		ParticlePhaseDrawer phases(settingsEditor_, status_, moduleSearch_);
		changed |= emitter.Draw(context, settings, draft.simulationTarget);
		changed |= phases.Draw(context, settings, settingsEditor_.GetEditorState(), draft.simulationTarget);
		if (gpu) changed |= ParticleFeedbackDrawer::Draw(context, world, entity, settings.feedback);
		ImGui::EndTabBar();
	}
	materialPreview_ = materialEdit.valueChanged && !changed;
	const bool active = ImGui::IsAnyItemActive();
	PushEditResult({.valueChanged = changed, .anyItemActive = active, .editFinished = changed && !active}, anyItemActive);
	if (!status_.empty()) MyGUI::Text("Configuration Status", status_);
	ImGui::Separator();
	using Action = InspectorPlaybackAction;
	constexpr Action actions[]{Action::PreviousFrame, Action::Play, Action::NextFrame, Action::EmitOnce,
		Action::Pause, Action::Stop, Action::Clear};
	auto* runtime = TryGetParticleSystemRuntime(world, entity);
	const bool canStep = !context.IsPlaying() && draft.playInEditMode && draft.enabled && runtime &&
		!IsTimelineControlled(world, entity, "ParticleSystem");
	switch (DrawInspectorPlaybackControls(context.IsPlaying() || draft.playInEditMode, false, actions, canStep)) {
	case Action::PreviousFrame: --runtime->previewStep; break;
	case Action::NextFrame: ++runtime->previewStep; break;
	case Action::Play: RequestParticleSystemPlay(world, entity); break;
	case Action::EmitOnce: RequestParticleSystemRestart(world, entity, true); break;
	case Action::Pause: RequestParticleSystemPause(world, entity); break;
	case Action::Stop: RequestParticleSystemStop(world, entity); break;
	case Action::Clear: RequestParticleSystemClear(world, entity); break;
	default: break;
	}
	const char* state = GetInspectorPlaybackState(IsParticleSystemPlaying(world, entity), runtime && runtime->paused);
	if (runtime && !runtime->paused && !IsParticleSystemPlaying(world, entity) && IsParticleSystemAlive(world, entity)) state = "Stopping";
	MyGUI::Text(GetInspectorLabel(InspectorFieldID::PlaybackState), state);
	ImGui::Separator();
	const bool statisticsValid = HasParticleSystemStatistics(world, entity);
	if (statisticsValid) {
		MyGUI::TextInt("Particle Count", GetParticleSystemParticleCount(world, entity));
		MyGUI::TextInt("Trail Count", GetParticleSystemTrailCount(world, entity));
	} else {
		MyGUI::Text("Particle Count", "Readback Pending");
		MyGUI::Text("Trail Count", "Readback Pending");
	}
	MyGUI::TextInt("Trail Capacity Exceeded", GetParticleSystemDroppedTrailCount(world, entity));
	if (runtime && runtime->instance.emitter.gpu && !runtime->instance.emitter.gpu->diagnostic.empty())
		MyGUI::Text("GPU Status", runtime->instance.emitter.gpu->diagnostic);
	if (runtime && !runtime->instance.rejectedReason.empty()) MyGUI::Text("Emission Status", runtime->instance.rejectedReason);
}


void Engine::ParticleSystemInspectorDrawer::OnSyncDraftFromWorld(ECSWorld& world,
	const Entity& entity, [[maybe_unused]] const ParticleSystemComponent& component) {

	if (materialPreview_) {
		materialPreview_ = false;
		return;
	}
	timeSourceDraft_ = GetParticleSystemTimeSource(world, entity);
	const auto settings = GetParticleSystemSettings(world, entity);
	settingsEditor_.GetDraft() = settings ? *settings : MakeDefaultParticleSystemSettings();
}

void Engine::ParticleSystemInspectorDrawer::SerializeDraft([[maybe_unused]] ECSWorld& world,
	[[maybe_unused]] const Entity& entity, const ParticleSystemComponent& component, nlohmann::json& out) const {

	to_json(out, component);
	out["settings"] = ToJson(settingsEditor_.GetDraft());
	out["timeSource"] = timeSourceDraft_;
}

void Engine::ParticleSystemInspectorDrawer::ApplyPreview(ECSWorld& world,
	const Entity& entity, const ParticleSystemComponent& component) {

	// 現在のWorldが持つ設定ハンドルを保つ
	if (materialPreview_) {
		SetParticleSystemMaterialOverrides(world, entity, settingsEditor_.GetDraft().materialOverrides);
		return;
	}
	auto& destination = world.GetComponent<ParticleSystemComponent>(entity);
	const auto handle = destination.settings;
	destination = component;
	destination.settings = handle;
	SetParticleSystemSettings(world, entity, settingsEditor_.GetDraft());
	SetParticleSystemTimeSource(world, entity, timeSourceDraft_);
	world.MarkComponentModified<ParticleSystemComponent>(entity);
}
