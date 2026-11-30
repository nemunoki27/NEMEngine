#include "ManagedScriptRuntime.h"

//============================================================================
//	include
//============================================================================
#include "ManagedScriptUtility.h"
#include <Engine/Core/World/ECS/Systems/Context/SystemContext.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Components/Audio/AudioSourceComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>
#include <Engine/Core/World/Components/Animation/SkinnedAnimationComponent.h>
#include <Engine/Core/Rendering/Meshes/Animation/SkinnedMeshAnimationManager.h>

namespace Engine {

	namespace {

		// 対象AudioSourceと所有Worldを同時に解決する
		bool ResolveAudioSource(
			ManagedNativeEntity entity, ECSWorld*& outWorld,
			Entity& outEntity) {

			outWorld = ResolveWorld(entity);
			outEntity = ResolveEntity(entity);
			return outWorld && outWorld->IsAlive(outEntity) &&
				outWorld->HasComponent<AudioSourceComponent>(outEntity);
		}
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
		const MeshRendererComponent* renderer = world->IsAlive(resolved) ?
			world->TryGetComponent<MeshRendererComponent>(resolved) : nullptr;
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
