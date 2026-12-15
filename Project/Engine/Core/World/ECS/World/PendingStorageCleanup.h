#pragma once

//============================================================================
//	include
//============================================================================
#include "ECSWorld.h"
#include "PendingComponent.h"

namespace Engine {

	// 追加取消では外部領域を解放し、公開成功後はComponentへ所有を移す
	template <typename Component, typename Storage, typename Handle>
	void TrackPendingStorage(ECSWorld& world, Entity entity, Handle Component::* member) {

		if (world.HasComponent<Component>(entity)) return;
		const auto typeID = ComponentTypeRegistry::GetInstance().GetID<Component>();
		auto* pending = world.GetCommandBuffer().FindPendingComponent(entity, typeID);
		if (!pending) return;
		const auto lifetime = world.GetLifetime();
		pending->SetExternalCleanup([&world, entity, lifetime, member](void* data) {
			if (!lifetime->IsAlive()) return;
			const auto& value = *static_cast<Component*>(data);
			const auto* published = world.TryGetComponent<Component>(entity);
			if (!published || published->*member != value.*member) {
				world.GetStorage().Get<Storage>().Release(value.*member);
			}
		});
	}

	// 追加通知で本体に取り込む実行状態やBufferを予約する
	template <typename Owner, typename Attachment>
	bool StagePendingAttachment(ECSWorld& world, Entity entity) {

		auto& commands = world.GetCommandBuffer();
		const auto& registry = ComponentTypeRegistry::GetInstance();
		const auto* owner = commands.FindPendingComponent(entity, registry.GetID<Owner>());
		if (!owner) return false;
		const uint32_t typeID = registry.GetID<Attachment>();
		if (!commands.StageAddComponent(world, entity, typeID)) return false;
		auto* pending = commands.FindPendingComponent(entity, typeID);
		if (!pending) return false;
		pending->SetOwnerInstanceID(owner->GetInstanceID());
		return true;
	}

	// 再生要求を受けた時点で追加待ちの実行領域を用意する
	template <typename Owner, typename Runtime, typename Storage>
	Runtime* GetRuntimeForBinding(ECSWorld& world, Entity entity) {

		if (auto* current = world.TryGetComponent<Runtime>(entity)) return current;
		auto* runtime = world.TryGetComponentForBinding<Runtime>(entity);
		if (!runtime) {
			if (!StagePendingAttachment<Owner, Runtime>(world, entity)) return nullptr;
			runtime = world.TryGetComponentForBinding<Runtime>(entity);
		}
		if (runtime && !runtime->handle.IsValid()) {
			TrackPendingStorage<Runtime, Storage>(world, entity, &Runtime::handle);
			Runtime::InitializeStorage(world, entity, *runtime);
		}
		return runtime;
	}
}
