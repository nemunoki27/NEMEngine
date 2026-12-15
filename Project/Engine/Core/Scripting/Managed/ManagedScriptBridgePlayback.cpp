#include "ManagedScriptRuntime.h"

//============================================================================
//	include
//============================================================================
#include "ManagedScriptUtility.h"
#include <Engine/Core/Animation/Text/TextCharAnimationSampler.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/World/Components/Animation/SimpleAnimationComponent.h>
#include <Engine/Core/World/Components/Animation/TextCharAnimationComponent.h>
#include <Engine/Core/World/Systems/Animation/TextCharAnimationSystem.h>
#include <Engine/Core/World/ECS/Systems/Context/SystemContext.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Components/Audio/AudioSourceComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>
#include <Engine/Core/World/Components/Animation/SkinnedAnimationComponent.h>
#include <Engine/Core/Rendering/Meshes/Animation/SkinnedMeshAnimationManager.h>

namespace Engine {

	namespace {

		bool ResolveTextSources(ECSWorld& world, const SystemContext* context, TextCharAnimationComponent& component) {

			return !component.legacyClip || (context && context->assetDatabase && context->animationClipManager &&
				ResolveLegacyTextCharClip(world, *context->assetDatabase, *context->animationClipManager, component));
		}

		// 対象AudioSourceと所有Worldを同時に解決する
		bool ResolveAudioSource(
			ManagedNativeEntity entity, ECSWorld*& outWorld,
			Entity& outEntity) {

			outWorld = ResolveWorld(entity);
			outEntity = ResolveEntity(entity);
			return outWorld && outWorld->TryGetComponentForBinding<AudioSourceComponent>(outEntity);
		}
	}

	int32_t ManagedScriptRuntime::GetTextAnimationSourceCallback(ManagedNativeEntity entity, int32_t slot,
		ManagedNativeEntity* target, ManagedAssetGUID* asset) {

		auto* world = ResolveWorld(entity);
		const auto owner = ResolveEntity(entity);
		if (!world || !world->IsAlive(owner) || !target || !asset || slot < 0) return -1;
		auto* component = world->TryGetComponentForBinding<TextCharAnimationComponent>(owner);
		if (!component || static_cast<size_t>(slot) >= component->sourceAssets.size()) return -1;
		*target = MakeNullNativeEntity();
		*asset = {};
		const auto* context = GetCurrentContext();
		if (!ResolveTextSources(*world, context, *component)) return 0;
		if (const auto id = component->sourceAssets[slot]) {
			const auto* meta = context && context->assetDatabase ? context->assetDatabase->Find(id) : nullptr;
			if (!meta) return 0;
			*asset = ToManagedAssetGUID(id);
			if (meta->type == AssetType::Prefab) return 2;
			if (meta->type == AssetType::AnimationClip) return 3;
			return 0;
		}
		const auto id = component->RuntimeSource(slot);
		const auto source = id ? world->FindByUUID(id) : component->SceneSource(slot).Resolve(*world, owner);
		if (!world->IsAlive(source)) return 0;
		*target = MakeNativeEntity(*world, source);
		return 1;
	}

	int32_t ManagedScriptRuntime::SetTextAnimationSourceCallback(ManagedNativeEntity entity, int32_t slot,
		ManagedNativeEntity reference, ManagedAssetGUID assetID) {

		auto* world = ResolveWorld(entity);
		const auto owner = ResolveEntity(entity);
		if (!world || !world->IsAlive(owner) || slot < 0) return 0;
		auto* component = world->TryGetComponentForBinding<TextCharAnimationComponent>(owner);
		if (!component || static_cast<size_t>(slot) >= component->sourceAssets.size()) return 0;
		const auto* context = GetCurrentContext();
		const auto asset = ToAssetID(assetID);
		const auto target = ResolveEntity(reference);
		if (reference.IsValid()) {
			if (asset || ResolveWorld(reference) != world || !world->IsAlive(target)) return 0;
			const auto* animation = world->TryGetComponentForBinding<SimpleAnimationComponent>(target);
			if (!animation || TextCharAnimationSampler::ValidateSimple(slot, animation->settings)) return 0;
		} else if (asset) {
			if (!context || !context->assetDatabase || !context->animationClipManager ||
				TextCharAnimationSampler::ValidateAsset(slot, *world, *context->assetDatabase, *context->animationClipManager, asset)) return 0;
		}
		if (!ResolveTextSources(*world, context, *component)) return 0;
		component->sourceAssets[slot] = asset;
		component->SceneSource(slot) = reference.IsValid() ? SceneEntityReference::FromEntity(*world, target) : SceneEntityReference{};
		component->RuntimeSource(slot) = reference.IsValid() ? world->GetUUID(target) : UUID{};
		world->MarkComponentModified<TextCharAnimationComponent>(owner);
		return 1;
	}

	float ManagedScriptRuntime::GetSkinnedAnimationDurationCallback(ManagedNativeEntity entity, const char* clipName) {

		if (!clipName) {
			return 0.0f;
		}
		const SystemContext* context = GetCurrentContext();
		ECSWorld* world = ResolveWorld(entity);
		if (!context || !context->skinnedAnimationManager || !world) {
			return 0.0f;
		}
		const Entity resolved = ResolveEntity(entity);
		const MeshRendererComponent* renderer = world->TryGetComponentForBinding<MeshRendererComponent>(resolved);
		const AssetID mesh = renderer ? ResolveMeshAsset(*world, resolved, *renderer) : AssetID{};
		if (!mesh || IsProceduralMeshID(mesh)) {
			return 0.0f;
		}
		// 指定Clipの再生時間を取得
		const auto animationSet = context->skinnedAnimationManager->Find(mesh);
		if (!animationSet || !animationSet->valid) {
			return 0.0f;
		}
		const auto it = animationSet->clips.find(clipName);
		return it != animationSet->clips.end() ? it->second.duration : 0.0f;
	}

	void ManagedScriptRuntime::PlaySkinnedAnimationCallback(ManagedNativeEntity entity, const char* clipName) {

		if (!clipName) {
			return;
		}
		ECSWorld* world = ResolveWorld(entity);
		if (!world) {
			return;
		}
		const Entity resolved = ResolveEntity(entity);
		SkinnedAnimationComponent* anim = world->IsAlive(resolved) ?
			world->TryGetComponentForBinding<SkinnedAnimationComponent>(resolved) : nullptr;
		if (!anim) {
			return;
		}
		// クリップの切替を更新システムへ通知
		anim->clip = clipName;
		anim->enabled = true;
		if (SkinnedAnimationRuntimeData* runtime =
			TryGetSkinnedAnimationRuntime(*world, resolved)) {
			// 終了した同じClipは先頭へ戻し、再生中なら時刻を維持する
			if (runtime->currentClip == clipName && runtime->animationFinished) {
				runtime->time = 0.0f;
				runtime->repeatCount = 0;
			}
			runtime->animationFinished = false;
		}
		world->MarkComponentModified<SkinnedAnimationComponent>(resolved);
	}

	int32_t ManagedScriptRuntime::CopySkinnedAnimationCurrentClipCallback(
		ManagedNativeEntity entity, char* buffer, int32_t capacity) {

		ECSWorld* world = ResolveWorld(entity);
		const Entity resolved = ResolveEntity(entity);
		const SkinnedAnimationRuntimeData* runtime =
			world && world->IsAlive(resolved) ?
			TryGetSkinnedAnimationRuntime(*world, resolved) : nullptr;
		return CopyStringToBuffer(
			runtime ? (runtime->timelineControlled ? runtime->timelineClip : runtime->currentClip) : std::string{}, buffer, capacity);
	}

	int32_t ManagedScriptRuntime::GetSkinnedAnimationRuntimeStateCallback(
		ManagedNativeEntity entity,
		ManagedSkinnedAnimationRuntimeState* outState) {

		if (!outState) {
			return 0;
		}
		*outState = {};

		ECSWorld* world = ResolveWorld(entity);
		const Entity resolved = ResolveEntity(entity);
		const SkinnedAnimationRuntimeData* runtime =
			world && world->IsAlive(resolved) ?
			TryGetSkinnedAnimationRuntime(*world, resolved) : nullptr;
		if (!runtime) {
			return 0;
		}

		// C#へ固定長の実行状態をコピー
		outState->currentTime = runtime->timelineControlled ? runtime->timelineTime : runtime->time;
		outState->currentDuration = runtime->timelineControlled ? runtime->timelineDuration : runtime->currentDuration;
		outState->blendTime = runtime->blendTime;
		outState->repeatCount = runtime->repeatCount;
		outState->initialized = runtime->initialized ? 1 : 0;
		outState->finished = (runtime->timelineControlled ? runtime->timelineFinished : runtime->animationFinished) ? 1 : 0;
		outState->inTransition = (runtime->timelineControlled ? runtime->timelineInTransition : runtime->inTransition) ? 1 : 0;
		const auto* component = world->TryGetComponentForBinding<SkinnedAnimationComponent>(resolved);
		outState->playing = (runtime->timelineControlled ? runtime->timelinePlaying :
			(component && component->enabled && !runtime->animationFinished)) ? 1 : 0;
		return 1;
	}

	void ManagedScriptRuntime::AudioPlayCallback(ManagedNativeEntity entity) {

		// 所有Worldを解決して再生を要求
		ECSWorld* world = nullptr;
		Entity resolved = Entity::Null();
		if (ResolveAudioSource(entity, world, resolved)) {
			RequestAudioPlay(*world, resolved);
		}
	}

	void ManagedScriptRuntime::AudioPlayOneShotCallback(
		ManagedNativeEntity entity, ManagedAssetGUID clipID, float volumeScale) {

		ECSWorld* world = nullptr;
		Entity resolved = Entity::Null();
		if (ResolveAudioSource(entity, world, resolved)) {
			RequestAudioPlayOneShot(
				*world, resolved, ToAssetID(clipID), volumeScale);
		}
	}

	void ManagedScriptRuntime::AudioPauseCallback(ManagedNativeEntity entity) {

		// 所有Worldを解決して一時停止を要求
		ECSWorld* world = nullptr;
		Entity resolved = Entity::Null();
		if (ResolveAudioSource(entity, world, resolved)) {
			RequestAudioPause(*world, resolved);
		}
	}

	void ManagedScriptRuntime::AudioUnPauseCallback(ManagedNativeEntity entity) {

		// 所有Worldを解決して一時停止の解除を要求
		ECSWorld* world = nullptr;
		Entity resolved = Entity::Null();
		if (ResolveAudioSource(entity, world, resolved)) {
			RequestAudioUnPause(*world, resolved);
		}
	}

	void ManagedScriptRuntime::AudioStopCallback(ManagedNativeEntity entity) {

		// 所有Worldを解決して停止を要求
		ECSWorld* world = nullptr;
		Entity resolved = Entity::Null();
		if (ResolveAudioSource(entity, world, resolved)) {
			RequestAudioStop(*world, resolved);
		}
	}

	int32_t ManagedScriptRuntime::AudioIsPlayingCallback(ManagedNativeEntity entity) {

		// 対象AudioSourceの実行状態を取得
		ECSWorld* world = nullptr;
		Entity resolved = Entity::Null();
		return ResolveAudioSource(entity, world, resolved) &&
			IsAudioSourcePlaying(*world, resolved) ? 1 : 0;
	}
}
