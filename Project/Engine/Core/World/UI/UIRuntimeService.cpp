#include "UIRuntimeService.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Components/UI/CanvasComponent.h>
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/World/Components/Transform/HierarchyComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>

// c++
#include <algorithm>
#include <cmath>

//============================================================================
//	UIRuntimeService internal
//============================================================================
namespace {

	uint64_t MakeEntityKey(Engine::Entity entity) {

		return (static_cast<uint64_t>(entity.generation) << 32) | entity.index;
	}

	bool IsActiveEntity(Engine::ECSWorld& world, Engine::Entity entity) {

		const auto* sceneObject = world.TryGetComponent<Engine::SceneObjectComponent>(entity);
		return !sceneObject || sceneObject->activeInHierarchy;
	}

	// アフィン行列が逆変換可能か判定する
	bool IsInvertibleAffine(const Engine::Matrix4x4& matrix) {

		const float determinant =
			matrix.m[0][0] * (matrix.m[1][1] * matrix.m[2][2] - matrix.m[1][2] * matrix.m[2][1]) -
			matrix.m[0][1] * (matrix.m[1][0] * matrix.m[2][2] - matrix.m[1][2] * matrix.m[2][0]) +
			matrix.m[0][2] * (matrix.m[1][0] * matrix.m[2][1] - matrix.m[1][1] * matrix.m[2][0]);
		return std::isfinite(determinant) && std::abs(determinant) > 0.000001f;
	}

	Engine::Matrix4x4 BuildCanvasMatrix(const Engine::CanvasComponent& canvas, const Engine::Vector2& viewportSize) {

		float scale = (std::max)(canvas.scaleFactor, 0.0001f);
		Engine::Vector2 offset{};
		if (canvas.scaleMode == Engine::CanvasScaleMode::ScaleWithScreenSize) {

			const float referenceWidth = (std::max)(canvas.referenceResolution.x, 1.0f);
			const float referenceHeight = (std::max)(canvas.referenceResolution.y, 1.0f);
			const float widthScale = (std::max)(viewportSize.x, 1.0f) / referenceWidth;
			const float heightScale = (std::max)(viewportSize.y, 1.0f) / referenceHeight;
			const float match = std::clamp(canvas.matchWidthOrHeight, 0.0f, 1.0f);
			const float resolutionScale = std::pow(2.0f,
				std::lerp(std::log2(widthScale), std::log2(heightScale), match));
			scale *= resolutionScale;

			const Engine::Vector2 contentSize = canvas.referenceResolution * scale;
			offset = (viewportSize - contentSize) * 0.5f;
		}

		const Engine::Matrix4x4 scaleMatrix = Engine::Matrix4x4::MakeScaleMatrix(
			Engine::Vector3(scale, scale, 1.0f));
		const Engine::Matrix4x4 translateMatrix = Engine::Matrix4x4::MakeTranslateMatrix(
			Engine::Vector3(offset.x, offset.y, 0.0f));
		return scaleMatrix * translateMatrix;
	}
}

//============================================================================
//	UIRuntimeService classMethods
//============================================================================
void Engine::UIRuntimeService::Build(ECSWorld& world, const Vector2& viewportSize) {

	WorldState& state = worlds_[&world];
	if (!state.lifetime || !state.lifetime->IsAlive()) {
		state = {};
		state.lifetime = world.GetLifetime();
	}
	state.viewportSize = viewportSize;
	if (state.emptyWorldRevision == world.GetDataRevision()) return;

	// 列挙順が同じ間はCanvasのソート結果を再利用する
	bool hasCanvas = false;
	bool layoutChanged = false;
	size_t canvasCount = 0;
	world.ForEach<CanvasComponent>([&](Entity entity, const CanvasComponent& canvas) {
		hasCanvas = true;
		if (!canvas.enabled || !IsActiveEntity(world, entity)) return;

		const CanvasLayout layout{ entity, canvas.sortingLayer, canvas.order, BuildCanvasMatrix(canvas, viewportSize) };
		if (state.canvases.size() == canvasCount) {
			state.canvases.emplace_back(layout);
			layoutChanged = true;
		} else if (state.canvases[canvasCount] != layout) {
			state.canvases[canvasCount] = layout;
			layoutChanged = true;
		}
		++canvasCount;
	});
	state.emptyWorldRevision = hasCanvas ? 0 : world.GetDataRevision();
	if (canvasCount != state.canvases.size()) {
		state.canvases.resize(canvasCount);
		layoutChanged = true;
	}
	if (layoutChanged) {
		state.sortedCanvases = state.canvases;
		std::sort(state.sortedCanvases.begin(), state.sortedCanvases.end(), [](const CanvasLayout& a, const CanvasLayout& b) {
			if (a.layer != b.layer) return a.layer < b.layer;
			if (a.order != b.order) return a.order < b.order;
			return a.entity.index < b.entity.index;
		});
	}

	size_t index = 0;
	bool structureChanged = false;
	state.pending.clear();
	for (const CanvasLayout& canvas : state.sortedCanvases) {
		auto visit = [&](auto&& self, Entity entity) -> Entity {
			const auto* hierarchy = world.TryGetComponent<HierarchyComponent>(entity);
			const Entity next = hierarchy ? hierarchy->nextSibling : Entity::Null();
			if (!IsActiveEntity(world, entity) ||
				(entity != canvas.entity && world.HasComponent<CanvasComponent>(entity))) return next;

			if (index == state.elements.size()) {
				state.elements.emplace_back();
				state.worldMatrices.emplace_back();
			}
			auto& element = state.elements[index];
			auto& worldMatrix = state.worldMatrices[index];
			const auto* transform = world.TryGetComponent<TransformComponent>(entity);
			const bool different = element.entity != entity || element.canvas != canvas.entity;
			if (different) {
				if (world.IsAlive(element.entity)) world.MarkRenderDataModified(element.entity);
				world.MarkRenderDataModified(entity);
				structureChanged = true;
			}
			if (different || layoutChanged || !transform || transform->worldMatrix != worldMatrix) {
				const Matrix4x4 screenMatrix = transform ? transform->worldMatrix * canvas.matrix : canvas.matrix;
				if (!different && (element.screenMatrix != screenMatrix ||
					element.canvasSortingLayer != canvas.layer || element.canvasOrder != canvas.order)) {
					state.pending.push_back({ entity, element.canvasSortingLayer, element.canvasOrder });
				}
				worldMatrix = transform ? transform->worldMatrix : Matrix4x4::Identity();
				element = { entity, canvas.entity, screenMatrix, canvas.layer, canvas.order, static_cast<uint32_t>(index) };
			}
			++index;

			Entity child = hierarchy ? hierarchy->firstChild : Entity::Null();
			while (world.IsAlive(child)) child = self(self, child);
			return next;
		};
		visit(visit, canvas.entity);
	}

	if (index != state.elements.size()) {
		for (size_t i = index; i < state.elements.size(); ++i) {
			const Entity removed = state.elements[i].entity;
			if (world.IsAlive(removed)) world.MarkRenderDataModified(removed);
		}
		state.elements.resize(index);
		state.worldMatrices.resize(index);
		structureChanged = true;
	}
	if (structureChanged) {
		state.lookup.clear();
		state.lookup.reserve(index);
		for (size_t i = 0; i < index; ++i) state.lookup.emplace(MakeEntityKey(state.elements[i].entity), i);
	}
	// 描画側がまだ読んでいない差分は次の変更まで残す
	if (structureChanged || !state.pending.empty()) {
		++state.changes.revision;
		state.changes.elements.swap(state.pending);
	}
}

void Engine::UIRuntimeService::Clear(ECSWorld& world) {

	// Canvasから外れた描画も通常の座標へ戻す
	if (const WorldState* state = FindWorld(world)) {
		for (const auto& element : state->elements) {
			if (world.IsAlive(element.entity)) { world.MarkRenderDataModified(element.entity); }
		}
	}
	worlds_.erase(&world);
	ClearGameplayInputBlocks();
}

void Engine::UIRuntimeService::SetGameplayInputBlocked(uint32_t playerIndex, bool blocked) {

	if (playerIndex < gameplayInputBlocked_.size()) {
		gameplayInputBlocked_[playerIndex] = blocked;
	}
}

bool Engine::UIRuntimeService::IsGameplayInputBlocked(uint32_t playerIndex) const {

	return playerIndex < gameplayInputBlocked_.size() && gameplayInputBlocked_[playerIndex];
}

void Engine::UIRuntimeService::ClearGameplayInputBlocks() {

	gameplayInputBlocked_.fill(false);
}

bool Engine::UIRuntimeService::TryScreenToLocalPoint(const ECSWorld& world, Entity canvas,
	const Vector2& screenPosition, Vector2& outLocalPosition) const {

	const UIElementRuntime* element = Find(world, canvas);
	if (!element || element->canvas != canvas || !IsInvertibleAffine(element->screenMatrix)) {
		return false;
	}

	const Vector3 localPosition = Vector3::Transform(
		Vector3(screenPosition.x, screenPosition.y, 0.0f),
		Matrix4x4::Inverse(element->screenMatrix));
	if (!std::isfinite(localPosition.x) || !std::isfinite(localPosition.y)) {
		return false;
	}
	outLocalPosition = Vector2(localPosition.x, localPosition.y);
	return true;
}

const Engine::UIRenderChanges* Engine::UIRuntimeService::GetRenderChanges(const ECSWorld& world) const {

	const WorldState* state = FindWorld(world);
	return state ? &state->changes : nullptr;
}

const Engine::UIElementRuntime* Engine::UIRuntimeService::Find(const ECSWorld& world, Entity entity) const {

	const WorldState* state = FindWorld(world);
	if (!state) {
		return nullptr;
	}
	const auto it = state->lookup.find(MakeEntityKey(entity));
	return it != state->lookup.end() ? &state->elements[it->second] : nullptr;
}

const std::vector<Engine::UIElementRuntime>& Engine::UIRuntimeService::GetElements(const ECSWorld& world) const {

	static const std::vector<UIElementRuntime> empty;
	const WorldState* state = FindWorld(world);
	return state ? state->elements : empty;
}

Engine::Vector2 Engine::UIRuntimeService::GetViewportSize(const ECSWorld& world) const {

	const WorldState* state = FindWorld(world);
	return state ? state->viewportSize : Vector2{};
}

const Engine::UIRuntimeService::WorldState* Engine::UIRuntimeService::FindWorld(const ECSWorld& world) const {

	const auto it = worlds_.find(&world);
	return it != worlds_.end() && it->second.lifetime && it->second.lifetime->IsAlive() ? &it->second : nullptr;
}

Engine::UIRuntimeService& Engine::UIRuntimeService::GetInstance() {

	static UIRuntimeService instance;
	return instance;
}
