#include "ManagedScriptRuntime.h"

//============================================================================
//	include
//============================================================================
#include "ManagedScriptUtility.h"
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Systems/Hierarchy/HierarchyUtility.h>
#include <Engine/Core/World/Components/Rendering/ParticleSystemComponent.h>

// c++
#include <algorithm>

namespace Engine {

	namespace {

		// C#から指定される再生操作
		enum class ParticleSystemOperation : int32_t {

			Play,
			Pause,
			Stop,
			Clear,
			PlayOneShot,
		};

		// C#から指定される状態照会
		enum class ParticleSystemStateQuery : int32_t {

			Playing,
			Emitting,
			Paused,
			Stopped,
			Alive,
			ParticleCount,
			RandomSeed,
			StatisticsValid,
			TrailCount,
			DroppedTrailCount,
		};

		// 対象と子孫のParticleへ操作を適用
		template<typename Function>
		void ForEachParticleSystem(ECSWorld& world, const Entity& root,
			bool withChildren, Function&& function) {

			if (!withChildren) {
				if (world.TryGetComponentForBinding<ParticleSystemComponent>(root)) {
					function(root);
				}
				return;
			}

			for (const Entity& entity : HierarchyUtility::CollectLogicalSubtree(world, root, true)) {

				if (world.TryGetComponentForBinding<ParticleSystemComponent>(entity)) {
					function(entity);
				}
			}
		}

		// 再生状態を照会種別に応じて取得
		bool QueryParticleSystemState(const ECSWorld& world,
			const Entity& entity, ParticleSystemStateQuery state) {

			switch (state) {
			case ParticleSystemStateQuery::Playing:
				return IsParticleSystemPlaying(world, entity);
			case ParticleSystemStateQuery::Emitting:
				return IsParticleSystemEmitting(world, entity);
			case ParticleSystemStateQuery::Paused:
				return IsParticleSystemPaused(world, entity);
			case ParticleSystemStateQuery::Stopped:
				return IsParticleSystemStopped(world, entity);
			case ParticleSystemStateQuery::Alive:
				return IsParticleSystemAlive(world, entity);
			case ParticleSystemStateQuery::ParticleCount:
				return 0 < GetParticleSystemParticleCount(world, entity);
			}
			return false;
		}
	}

	void ManagedScriptRuntime::ParticleSystemControlCallback(
		ManagedNativeEntity entity, int32_t operation,
		int32_t stopBehavior, int32_t withChildren) {

		ECSWorld* world = ResolveWorld(entity);
		const Entity root = ResolveEntity(entity);
		if (!world || !world->IsAlive(root) ||
			operation < static_cast<int32_t>(ParticleSystemOperation::Play) ||
			static_cast<int32_t>(ParticleSystemOperation::PlayOneShot) < operation) {
			return;
		}

		const ParticleSystemOperation command =
			static_cast<ParticleSystemOperation>(operation);
		ForEachParticleSystem(*world, root, withChildren != 0,
			[&](const Entity& target) {

				switch (command) {
				case ParticleSystemOperation::Play:
					RequestParticleSystemPlay(*world, target);
					break;
				case ParticleSystemOperation::Pause:
					RequestParticleSystemPause(*world, target);
					break;
				case ParticleSystemOperation::Stop: {

					const ParticleSystemStopBehavior behavior = stopBehavior == 0 ?
						ParticleSystemStopBehavior::StopEmittingAndClear :
						ParticleSystemStopBehavior::StopEmitting;
					RequestParticleSystemStop(*world, target, behavior);
					break;
				}
				case ParticleSystemOperation::Clear:
					RequestParticleSystemClear(*world, target);
					break;
				case ParticleSystemOperation::PlayOneShot:
					RequestParticleSystemRestart(*world, target, true);
					break;
				}
			});
	}

	int32_t ManagedScriptRuntime::ParticleSystemStateCallback(
		ManagedNativeEntity entity, int32_t state, int32_t withChildren) {

		ECSWorld* world = ResolveWorld(entity);
		const Entity root = ResolveEntity(entity);
		if (!world || !world->IsAlive(root) ||
			state < static_cast<int32_t>(ParticleSystemStateQuery::Playing) ||
			static_cast<int32_t>(ParticleSystemStateQuery::DroppedTrailCount) < state) {
			return 0;
		}

		const ParticleSystemStateQuery query =
			static_cast<ParticleSystemStateQuery>(state);
		if (query == ParticleSystemStateQuery::RandomSeed) {
			const auto* component = world->TryGetComponentForBinding<ParticleSystemComponent>(root);
			if (!component) { return 0; }
			// 編集用のSeedを書き換えず実行Instanceの使用値を返す
			const auto* runtime = TryGetParticleSystemRuntime(*world, root);
			const uint32_t seed = component->useAutoRandomSeed && runtime && runtime->instance.randomInitialized ?
				runtime->instance.randomSeed : component->randomSeed;
			return static_cast<int32_t>(seed);
		}
		if (query == ParticleSystemStateQuery::StatisticsValid) {
			return HasParticleSystemStatistics(*world, root) ? 1 : 0;
		}
		if (query == ParticleSystemStateQuery::ParticleCount || query == ParticleSystemStateQuery::TrailCount ||
			query == ParticleSystemStateQuery::DroppedTrailCount) {

			int64_t particleCount = 0;
			ForEachParticleSystem(*world, root, withChildren != 0,
				[&](const Entity& target) {

					if (query == ParticleSystemStateQuery::ParticleCount) particleCount += GetParticleSystemParticleCount(*world, target);
					else if (query == ParticleSystemStateQuery::TrailCount) particleCount += GetParticleSystemTrailCount(*world, target);
					else particleCount += GetParticleSystemDroppedTrailCount(*world, target);
				});
			return static_cast<int32_t>((std::min)(particleCount, int64_t(INT32_MAX)));
		}

		bool matched = false;
		ForEachParticleSystem(*world, root, withChildren != 0,
			[&](const Entity& target) {

				matched |= QueryParticleSystemState(*world, target, query);
			});
		return matched ? 1 : 0;
	}
}
