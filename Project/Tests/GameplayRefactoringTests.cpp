#include "GameplayRefactoringTests.h"
#include <Engine/Core/World/Components/Animation/AnimationClipPlayerComponent.h>
#include "AnimationPlaybackTests.h"
#include "TestRunner.h"
#include "InputConfigurationTests.h"
#include "AnimationSnapshotTests.h"
#include "SkeletonAnimationTests.h"
#include "AnimationClipPreviewTests.h"
#include "ParticleSystemRuntimeTests.h"
#include "AudioDecoderTests.h"
#include "RuntimePreloadTests.h"
#include "ShaderCookInputTests.h"
#include "ShaderCookDependencyTests.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Animation/Evaluation/AnimationTrackSampling.h>
#include <Engine/Core/Animation/Evaluation/AnimationValueOperations.h>
#include <Engine/Core/Platform/Input/InputViewMapping.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Text/TextLayoutBuilder.h>
#include <Engine/Core/World/Systems/Animation/AnimationEventCollection.h>
#include <Engine/Editor/Commands/Components/SetSerializedComponentCommand.h>
#include <Engine/Editor/Core/EditorContext.h>
#include <Engine/Editor/Commands/Core/EditorCommandExecution.h>
#include <Engine/Editor/Core/EditorSceneDirtyState.h>
#include <Engine/Editor/Core/EditorState.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Core/World/Scene/Runtime/SceneInstanceManager.h>
#include <Engine/Core/World/Systems/Animation/AnimationPlaybackTime.h>
#include <Engine/Core/World/Systems/Effect/ParticleModuleExecution.h>
#include <Engine/Core/Rendering/Particle/Module/Builtin/ParticleShapeOverLifetimeModule.h>
#include <Engine/Core/Rendering/Particle/Structures/ParticleFloatAnimationSettings.h>
#include <Engine/Core/Foundation/Utility/Random/RandomGenerator.h>
#include <Engine/Core/World/Components/Rendering/ParticleSystemComponent.h>

// c++
#include <array>
#include <cmath>
#include <iostream>
#include <type_traits>

static_assert(std::is_nothrow_move_constructible_v<Engine::AnimationClipPlayerComponent>);

namespace {

	using namespace Engine;

	bool TestParticleRandomSequence() {

		std::mt19937 first(417u);
		std::mt19937 second(417u);
		std::mt19937 unrelated(31u);
		for (int i = 0; i < 100; ++i) {
			float expected = 0.0f;
			{
				RandomGeneratorScope scope(first);
				expected = RandomGenerator::Generate(-2.0f, 3.0f);
			}
			RandomGeneratorScope scope(second);
			{
				// 別Effectの乱数消費を挟んでも再現性を維持する
				RandomGeneratorScope otherScope(unrelated);
				RandomGenerator::Generate(0, 100);
				RandomGenerator::Generate(0.0f, 1.0f);
			}
			if (RandomGenerator::Generate(-2.0f, 3.0f) != expected) {
				return false;
			}
		}
		ParticleSystemComponent component{};
		component.useAutoRandomSeed = false;
		component.randomSeed = 0xffffffffu;
		nlohmann::json saved = component;
		const auto restored = saved.get<ParticleSystemComponent>();
		return !restored.useAutoRandomSeed && restored.randomSeed == component.randomSeed && first == second;
	}

	//============================================================================
	//	RecordingParticleModule class
	//	Module呼出しと対象粒子の順序を記録する
	//============================================================================
	class RecordingParticleModule : public IParticleModule {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		RecordingParticleModule(std::vector<int>& calls, int tag) : calls_(calls), tag_(tag) {}

		void FromJson([[maybe_unused]] const nlohmann::json& params) override {}
		nlohmann::json ToJson() const override { return nlohmann::json::object(); }
		void OnSpawn(Particle& particle) override { calls_.push_back(tag_ * 10 + static_cast<int>(particle.id)); }
		void OnSpawnBatch(std::span<Particle> particles) override {
			calls_.push_back(tag_ * 10 + static_cast<int>(particles.size()));
		}

	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- variables ----------------------------------------------------

		std::vector<int>& calls_;
		int tag_;
	};

	bool TestParticleSettingsPublication() {

		ParticleShapeOverLifetimeModule module;
		module.FromJson(nlohmann::json::object());
		auto settings = module.GetSettings();
		auto& radius = settings.parameters.at(ParticleShapeAnimation::kRingOuterRadius);
		radius.mode = ParticleMaterialParameterMode::Constant;
		radius.constant.x = 9.0f;
		module.SetSettings(settings);
		// 呼出側の設定破棄後も確定した値と評価用参照を維持する
		settings.parameters.clear();
		Particle particle{};
		module.OnSpawn(particle);
		if (particle.shapeData.params0.x != 9.0f) {
			return false;
		}
		ParticleShapeOverLifetimeModule restored;
		restored.FromJson(module.ToJson());
		restored.OnSpawn(particle);
		if (particle.shapeData.params0.x != 9.0f || restored.ToJson() != module.ToJson()) {
			return false;
		}

		ParticleFloatAnimationSettings animation;
		animation.start = 3.0f;
		animation.end = 7.0f;
		animation.easingType = EasingType::Linear;
		ParticleFloatAnimation::ReadAnimationSettings({{"end", 11.0f}}, animation);
		if (animation.start != 3.0f || ParticleFloatAnimation::EvaluateAnimation(animation, 0.5f) != 7.0f) {
			return false;
		}
		const auto saved = ParticleFloatAnimation::WriteAnimationSettings(animation);
		ParticleFloatAnimation::ReadAnimationSettings(nlohmann::json::array(), animation);
		if (saved != ParticleFloatAnimation::WriteAnimationSettings(animation)) {
			return false;
		}
		ParticleFloatAnimationSettings roundTrip;
		ParticleFloatAnimation::ReadAnimationSettings(saved, roundTrip);
		return saved == ParticleFloatAnimation::WriteAnimationSettings(roundTrip);
	}

	bool TestParticleExecution() {

		std::vector<int> calls;
		RecordingParticleModule first(calls, 1), second(calls, 2), batch(calls, 3), last(calls, 4);
		ParticlePhaseDefinition phase;
		phase.spawnExecution = {
			{ParticleModuleExecutionMode::PerParticle, {&first, &second}},
			{ParticleModuleExecutionMode::Batch, {&batch}},
			{ParticleModuleExecutionMode::PerParticle, {&last}},
		};
		std::array<Particle, 2> particles{};
		particles[0].id = 1;
		particles[1].id = 2;
		ParticleModuleExecution::ExecuteSpawnModules(particles, phase);
		if (calls != std::vector<int>{11, 21, 12, 22, 32, 41, 42}) {
			return false;
		}

		std::vector<ParticlePhaseDefinition> phases(2);
		phases[0].lifeEndMode = ParticleLifeEndMode::Advance;
		phases[1].lifeEndMode = ParticleLifeEndMode::Clamp;
		Particle particle{};
		particle.age = 5.0f;
		particle.pos = Vector3(2.0f, 3.0f, 4.0f);
		if (!ParticleModuleExecution::AdvancePhaseOnLifeEnd(particle, phases) || particle.phaseIndex != 1 ||
			particle.age != 0.0f || particle.pos != Vector3(2.0f, 3.0f, 4.0f)) {
			return false;
		}
		particle.age = 10.0f;
		return ParticleModuleExecution::AdvancePhaseOnLifeEnd(particle, phases) && particle.age == particle.lifetime;
	}

	bool TestAnimationEvaluation() {

		AnimationCurveTrack track;
		track.binding = {"Transform", "localPos", AnimationValueType::Vector3};
		track.channels = MakeDefaultAnimationChannels(AnimationValueType::Vector3);
		track.channels[0].AddKey(0.0f, 1.0f);
		track.channels[0].AddKey(1.0f, 5.0f);
		AnimationPropertyValue value;
		if (!AnimationTrackSampling::EvaluateTrackWithFallback(track, 0.5f, Vector3(7.0f, 8.0f, 9.0f), value) ||
			std::get<Vector3>(value) != Vector3(3.0f, 8.0f, 9.0f)) {
			return false;
		}
		if (!AnimationValueOperations::CombineValue(
				5.0f, 2.0f, AnimationApplyMode::Multiply, QuaternionMultiplyOrder::BaseThenCurve, value) ||
			std::get<float>(value) != 10.0f) {
			return false;
		}

		AnimationClipAsset clip;
		clip.curveTracks.push_back(track);
		clip.events = {{0.0f, "start"}, {0.5f, "middle"}, {1.0f, "end"}};
		const nlohmann::json saved = clip;
		const AnimationClipAsset restored = saved.get<AnimationClipAsset>();
		if (restored.curveTracks.size() != 1 || restored.events.size() != 3 ||
			restored.curveTracks[0].channels[0].Evaluate(0.5f) != 3.0f) {
			return false;
		}

		AnimationClipRuntime runtime;
		runtime.time = 0.75f;
		runtime.eventStartPending = false;
		runtime.phase = AnimationClipPhase::Play;
		std::vector<AnimationEvent> events;
		std::vector<AnimationPlaybackTime::Interval> intervals;
		AnimationPlaybackSettings looping;
		AnimationPlaybackTime::AdvanceLoop(runtime, looping, 1.0f, 0.5f, &intervals);
		AnimationEventCollection::CollectClipEvents(clip, intervals, events);
		if (events.size() != 2 || events[0].name != "end" || events[1].name != "start") {
			return false;
		}

		AnimationPlaybackSettings state;
		state.loopCount = 2;
		runtime = {};
		runtime.playing = true;
		runtime.time = 0.75f;
		AnimationPlaybackTime::AdvanceLoop(runtime, state, 1.0f, 1.5f);
		if (runtime.repeatCount != 2 || !runtime.finished || runtime.playing || runtime.time != 1.0f) {
			return false;
		}
		// 16回を超える境界も時間とEventを欠落させない
		runtime = {};
		intervals.clear();
		events.clear();
		AnimationPlaybackTime::AdvanceLoop(runtime, looping, 1.0f, 32.25f, &intervals);
		AnimationEventCollection::CollectClipEvents(clip, intervals, events);
		if (runtime.repeatCount != 32 || runtime.time != 0.25f || events.size() != 97) {
			return false;
		}
		// Eventのない大量周回は同じ時刻へまとめて進める
		runtime = {};
		AnimationPlaybackTime::AdvanceLoop(runtime, looping, 1.0f, 1000000.25f);
		if (runtime.repeatCount != 1000000 || runtime.time != 0.25f || runtime.normalizedTime != 1000000.25) {
			return false;
		}
		// 折返しの端点は一度だけ配送し、戻りは時刻の逆順にする
		runtime = {};
		intervals.clear();
		events.clear();
		AnimationPlaybackTime::AdvancePingPong(runtime, looping, 1.0f, 2.5f, &intervals);
		AnimationEventCollection::CollectClipEvents(clip, intervals, events);
		if (runtime.repeatCount != 1 || runtime.time != 0.5f || events.size() != 6 || events[3].name != "middle" ||
			events[4].name != "start") {
			return false;
		}
		// 逆再生も終端から通過順に配送する
		runtime = {};
		runtime.time = 1.0f;
		intervals.clear();
		events.clear();
		AnimationPlaybackTime::AdvanceLoop(runtime, looping, 1.0f, -0.5f, &intervals);
		AnimationEventCollection::CollectClipEvents(clip, intervals, events);
		return runtime.time == 0.5f && events.size() == 2 && events[0].name == "end" && events[1].name == "middle";
	}

	bool TestTextLayout() {

		ECSWorld world(ECSWorldKind::Authoring);
		const Entity entity = world.CreateEntity();
		world.AddComponent<TextRendererComponent>(entity);
		auto& renderer = world.GetComponent<TextRendererComponent>(entity);
		renderer.text = "A X\nA";
		renderer.fontSize = 1.0f;
		renderer.charSpacing = 0.0f;
		MSDFFontAsset font;
		font.contentRevision = 1;
		font.atlasWidth = 100;
		font.atlasHeight = 100;
		font.metrics.elementSize = 1.0f;
		font.metrics.lineHeight = 2.0f;
		font.glyphMap[U'A'] = {U'A', 1.0f, MSDFPlaneBounds{0.0f, 1.0f, 1.0f, 0.0f}, MSDFAtlasBounds{0, 10, 10, 0}};
		font.glyphMap[U'?'] = {U'?', 0.5f, MSDFPlaneBounds{0.0f, 1.0f, 0.5f, 0.0f}, MSDFAtlasBounds{10, 10, 15, 0}};
		font.glyphMap[U' '] = {U' ', 0.5f, {}, {}};
		if (!TextLayoutBuilder::NeedsTextLayoutRebuild(world, entity, renderer, font) ||
			!TextLayoutBuilder::RebuildTextLayoutCache(font, world, entity, renderer)) {
			return false;
		}
		const auto glyphs = GetTextLayoutGlyphs(world, entity);
		const auto& layout = world.GetComponent<TextLayoutRuntimeComponent>(entity);
		if (glyphs.size() != 3 || glyphs[1].rectMin != Vector2(1.5f, 0.0f) || glyphs[2].rectMin != Vector2(0.0f, 2.0f) ||
			layout.boundsSize != Vector2(2.0f, 3.0f) ||
			TextLayoutBuilder::NeedsTextLayoutRebuild(world, entity, renderer, font)) {
			return false;
		}
		const std::array transforms{TextCharTransform{.rotation = 25.0f}};
		SetTextCharTransforms(world, entity, transforms);
		const uint64_t renderRevision = world.GetRenderDataRevision();
		const uint64_t dataRevision = world.GetDataRevision();
		if (!SetTextRendererText(world, entity, "A\n") || world.GetDataRevision() == dataRevision ||
			!TextLayoutBuilder::NeedsTextLayoutRebuild(world, entity, renderer, font) ||
			!TextLayoutBuilder::RebuildTextLayoutCache(font, world, entity, renderer) ||
			world.GetRenderDataRevision() != renderRevision || GetTextLayoutGlyphs(world, entity).size() != 1 ||
			GetTextCharTransforms(world, entity).size() != 1 || GetTextCharTransforms(world, entity).front().rotation != 25.0f) return false;
		nlohmann::json before;
		if (!world.SerializeComponentToJson(entity, "TextRenderer", before)) return false;
		auto after = before;
		after["text"] = "AA";
		EditorContext editor;
		editor.activeWorld = &world;
		EditorCommandContext context;
		context.editorContext = &editor;
		SetSerializedComponentCommand command(entity, "TextRenderer", before, after);
		if (!command.Execute(context) || renderer.text != "AA") return false;
		command.Undo(context);
		if (renderer.text != "A\n" || !command.Redo(context) || renderer.text != "AA" ||
			world.GetRenderDataRevision() != renderRevision || GetTextCharTransforms(world, entity).front().rotation != 25.0f ||
			!TextLayoutBuilder::RebuildTextLayoutCache(font, world, entity, renderer) ||
			TextLayoutBuilder::NeedsTextLayoutRebuild(world, entity, renderer, font)) return false;
		++font.contentRevision;
		return TextLayoutBuilder::NeedsTextLayoutRebuild(world, entity, renderer, font);
	}

	bool TestTextEditHistory() {

		ECSWorld world;
		SceneInstanceManager scenes;
		const auto active = scenes.CreateScratchScene({});
		const auto owner = scenes.CreateScratchScene({});
		const auto activeAsset = AssetID::New();
		const auto ownerAsset = AssetID::New();
		scenes.Find(active)->sceneAsset = activeAsset;
		scenes.Find(owner)->sceneAsset = ownerAsset;
		const auto entity = world.CreateEntity();
		world.AddComponent<SceneObjectComponent>(entity).sceneInstanceID = owner;
		auto& text = world.AddComponent<TextRendererComponent>(entity).text;
		text = "A";
		const auto renderRevision = world.GetRenderDataRevision();
		EditorContext editor;
		editor.activeWorld = &world;
		editor.sceneInstances = &scenes;
		editor.activeSceneAsset = activeAsset;
		editor.activeSceneInstanceID = active;
		EditorState state;
		EditorSceneDirtyState dirty;
		const auto editGroup = Engine::UUID::New();
		const auto changeText = [&](std::string_view value, Engine::UUID group) {
			return EditorCommandExecution::Run(editor, state, dirty, [&](EditorCommandContext& context) {
				return state.commandHistory.Execute(std::make_unique<SetSerializedComponentCommand>(entity, text, value, group), context);
			});
		};
		if (!changeText("AB", editGroup) || !dirty.HasDirtyScenes() || !dirty.IsSceneDirty(ownerAsset, owner) ||
			dirty.IsSceneDirty(activeAsset, active) || state.commandHistory.GetUndoCount() != 1) return false;
		const auto savedRevision = dirty.GetSceneDirtyRevision(ownerAsset, owner);
		if (!changeText("AB\n", editGroup) || text != "AB\n" || state.commandHistory.GetUndoCount() != 1 ||
			dirty.GetSceneDirtyRevision(ownerAsset, owner) == savedRevision) return false;
		if (!EditorCommandExecution::Run(editor, state, dirty, [&](EditorCommandContext& context) {
			return state.commandHistory.Undo(context);
		}) || text != "A" || state.commandHistory.GetRedoCount() != 1) return false;
		if (!EditorCommandExecution::Run(editor, state, dirty, [&](EditorCommandContext& context) {
			return state.commandHistory.Redo(context);
		}) || text != "AB\n") return false;
		return changeText("AB", Engine::UUID::New()) && state.commandHistory.GetUndoCount() == 2 &&
			world.GetRenderDataRevision() == renderRevision;
	}

	bool TestInputViewCoordinates() {

		InputViewMapping mapping;
		InputDeviceState state{};
		state.mousePos = Vector2(150.0f, 100.0f);
		state.mouseScreenPos = Vector2(1150.0f, 600.0f);
		const InputViewArea view = InputViewArea::Game;
		mapping.SetViewRect(
			view, Vector2(100.0f, 50.0f), Vector2(200.0f, 100.0f), Vector2(400.0f, 200.0f), InputViewCoordinateSpace::Client);
		if (mapping.GetMousePosInView(view, state) != Vector2(100.0f, 100.0f) ||
			mapping.GetMouseMoveValueInView(view, Vector2(3.0f, -2.0f)) != Vector2(6.0f, -4.0f)) {
			return false;
		}
		mapping.SetViewRect(
			view, Vector2(1100.0f, 550.0f), Vector2(200.0f, 100.0f), Vector2(400.0f, 200.0f), InputViewCoordinateSpace::Screen);
		if (mapping.GetMousePosInView(view, state) != Vector2(100.0f, 100.0f)) {
			return false;
		}
		state.mouseScreenPos.x = 1300.0f;
		return !mapping.IsMouseOnView(view, state) && !mapping.GetMousePosInView(view, state).has_value();
	}
}

bool TestGameplayContracts() {

	using namespace NEMTests;

	if (!NEMTests::TestShaderCookInputs() || !NEMTests::TestShaderCookDependencies()) {
		std::cerr << "Shader Cook input contract failed\n";
		return false;
	}
	if (!NEMTests::TestRuntimePreload()) {
		std::cerr << "Runtime preload contract failed\n";
		return false;
	}

	if (!NEMTests::TestAudioWaveReader()) {
		std::cerr << "Audio WAV contract failed\n";
		return false;
	}
	if (!TestParticleRandomSequence() || !NEMTests::TestParticleSystemRuntime()) {
		std::cerr << "Particle random sequence contract failed\n";
		return false;
	}
	if (!TestParticleSettingsPublication()) {
		std::cerr << "Particle settings publication contract failed\n";
		return false;
	}
	if (!TestParticleExecution()) {
		std::cerr << "Particle execution contract failed\n";
		return false;
	}
	if (!RunTest("TestAnimationPlayback", TestAnimationPlayback) ||
		!RunTest("TestAnimationEvaluation", TestAnimationEvaluation) ||
		!RunTest("TestAnimationSnapshot", TestAnimationSnapshot) ||
		!RunTest("TestSkeletonAnimation", TestSkeletonAnimation) ||
		!RunTest("TestAnimationClipPreview", TestAnimationClipPreview)) {
		std::cerr << "Animation evaluation contract failed\n";
		return false;
	}
	if (!TestTextLayout() || !TestTextEditHistory()) {
		std::cerr << "Text layout contract failed\n";
		return false;
	}
	if (!NEMTests::TestInputConfiguration() || !TestInputViewCoordinates()) {
		std::cerr << "Input view coordinate contract failed\n";
		return false;
	}
	return true;
}
