#include "CanvasComponent.h"

//============================================================================
//	include
//============================================================================
#include "CanvasComponentSerialization.h"
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/ECS/World/PendingStorageCleanup.h>

// c++
#include <type_traits>
#include <vector>

namespace {

	// 追加待ちのCanvasも同じ初期値でBufferを編集する
	template<typename T>
	Engine::DynamicBuffer<T> ResolveCanvasBuffer(Engine::ECSWorld& world, const Engine::Entity& entity) {

		auto buffer = world.TryGetBufferForBinding<T>(entity);
		if (buffer.IsValid() || !Engine::StagePendingAttachment<Engine::CanvasComponent, T>(world, entity)) {
			return buffer;
		}
		buffer = world.TryGetBufferForBinding<T>(entity);
		if constexpr (std::is_same_v<T, Engine::CanvasInputBinding>) {
			buffer.Assign(Engine::CanvasComponentSerialization::GetDefaultInputBindings());
		} else {
			buffer.Resize(9);
		}
		return buffer;
	}

	// 予約中は構造を変更せずBufferの値だけを更新する
	template<typename T>
	void SetCanvasBuffer(Engine::ECSWorld& world, const Engine::Entity& entity, std::span<const T> values) {

		if (auto buffer = ResolveCanvasBuffer<T>(world, entity); buffer.IsValid()) {
			buffer.Assign(values);
			world.MarkComponentModified<T>(entity);
		} else {
			world.SetBuffer<T>(entity, values);
		}
	}
}

//============================================================================
//	CanvasComponent classMethods
//============================================================================
void Engine::CanvasComponent::OnAdded(ECSWorld& world, const Entity& entity, [[maybe_unused]] CanvasComponent& component) {

	// 入力割当と選択状態の保存先を用意する
	const bool hasBindings = world.TryGetBufferForBinding<CanvasInputBinding>(entity).IsValid();
	DynamicBuffer<CanvasInputBinding> bindings = world.AddBuffer<CanvasInputBinding>(entity);
	if (!hasBindings) {
		bindings.Assign(CanvasComponentSerialization::GetDefaultInputBindings());
	}

	DynamicBuffer<CanvasNavigationCell> cells = world.AddBuffer<CanvasNavigationCell>(entity);
	if (cells.IsEmpty()) {
		cells.Resize(9);
	}
	if (!world.HasComponent<CanvasRuntimeComponent>(entity)) {
		world.AddComponent<CanvasRuntimeComponent>(entity);
	}
}

void Engine::CanvasComponent::OnRemoved(ECSWorld& world, const Entity& entity) {

	// Canvasに付随するBufferと実行状態を取り除く
	if (world.HasBuffer<CanvasInputBinding>(entity)) {
		world.RemoveBuffer<CanvasInputBinding>(entity);
	}
	if (world.HasBuffer<CanvasNavigationCell>(entity)) {
		world.RemoveBuffer<CanvasNavigationCell>(entity);
	}
	if (world.HasComponent<CanvasRuntimeComponent>(entity)) {
		world.RemoveComponent<CanvasRuntimeComponent>(entity);
	}
}

void Engine::CanvasComponent::InitializeStorage(
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, [[maybe_unused]] CanvasComponent& component) {
}

void Engine::CanvasComponent::ReleaseStorage(
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, [[maybe_unused]] CanvasComponent& component) {
}

std::span<Engine::CanvasInputBinding> Engine::GetCanvasInputBindings(ECSWorld& world, const Entity& entity) {

	// 編集可能な入力割当を借用する
	return ResolveCanvasBuffer<CanvasInputBinding>(world, entity).GetSpan();
}

std::span<const Engine::CanvasInputBinding> Engine::GetCanvasInputBindings(const ECSWorld& world, const Entity& entity) {

	// 保存用の入力割当を読み取りだけで借用する
	return world.TryGetBufferForBinding<CanvasInputBinding>(entity).GetSpan();
}

void Engine::SetCanvasInputBindings(ECSWorld& world, const Entity& entity, std::span<const CanvasInputBinding> bindings) {

	// 同じ入力設定を参照した置換も保護する
	SetCanvasBuffer<CanvasInputBinding>(world, entity, bindings);
}

std::span<Engine::CanvasNavigationCell> Engine::GetCanvasNavigationCells(ECSWorld& world, const Entity& entity) {

	// 編集可能な選択遷移セルを借用する
	return ResolveCanvasBuffer<CanvasNavigationCell>(world, entity).GetSpan();
}

std::span<const Engine::CanvasNavigationCell> Engine::GetCanvasNavigationCells(const ECSWorld& world, const Entity& entity) {

	// 保存用の選択遷移セルを読み取りだけで借用する
	return world.TryGetBufferForBinding<CanvasNavigationCell>(entity).GetSpan();
}

void Engine::SetCanvasNavigationCells(ECSWorld& world, const Entity& entity, std::span<const UUID> cells) {

	// 参照IDを格納形式へ変換してから確定する
	std::vector<CanvasNavigationCell> converted;
	converted.reserve(cells.size());
	for (UUID cell : cells) {
		converted.push_back(CanvasNavigationCell{cell});
	}
	SetCanvasBuffer<CanvasNavigationCell>(world, entity, converted);
}
