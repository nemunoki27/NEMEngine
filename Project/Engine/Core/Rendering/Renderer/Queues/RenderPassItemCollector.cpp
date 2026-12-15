#include "RenderPassItemCollector.h"
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>
#include <Engine/Core/World/Components/Animation/SkinnedAnimationComponent.h>

// c++
#include <algorithm>
#include <numeric>

namespace {

	// 半透明を描画優先度の後にカメラから遠い順で並べる
	void SortTransparentItems(std::vector<const Engine::RenderItem*>& items,
		const Engine::ResolvedRenderView& view, Engine::RenderPassPhaseBuckets& cache) {

		if (items.size() < 2) return;
		auto& keys = cache.transparentKeys;
		auto& order = cache.transparentOrder;
		bool changed = keys.size() != items.size();
		keys.resize(items.size());
		for (size_t i = 0; i < items.size(); ++i) {
			const auto& item = *items[i];
			float distance = 0.0f;
			if (!item.orderedUI) {
				if (const auto* camera = view.FindCamera(item.cameraDomain)) {
					const auto delta = item.sortPosition - camera->cameraPos;
					distance = Engine::Vector3::Dot(delta, delta);
				}
			}
			const Engine::RenderPassPhaseBuckets::SortKey key{item.sortingLayer, item.sortingOrder, item.orderedUI,
				item.orderedUI ? item.hierarchyOrder : 0u, item.orderedUI ? 0 : item.materialQueue, distance};
			if (!changed && keys[i] == key) continue;
			keys[i] = key;
			changed = true;
		}
		if (changed) {
			order.resize(items.size());
			std::iota(order.begin(), order.end(), size_t{0});
			std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
				const auto& lhs = keys[a];
				const auto& rhs = keys[b];
				if (lhs.layer != rhs.layer) return lhs.layer < rhs.layer;
				if (lhs.order != rhs.order) return lhs.order < rhs.order;
				if (lhs.orderedUI != rhs.orderedUI) return !lhs.orderedUI;
				if (lhs.orderedUI) return lhs.hierarchy < rhs.hierarchy;
				if (lhs.queue != rhs.queue) return lhs.queue < rhs.queue;
				return lhs.distance > rhs.distance;
			});
		}
		auto& sorted = cache.transparentScratch;
		sorted.clear();
		sorted.reserve(items.size());
		for (size_t index : order) sorted.push_back(items[index]);
		items.swap(sorted);
		sorted.clear();
	}
}

//============================================================================
//	RenderPassItemCollector classMethods
//============================================================================
void Engine::RenderPassPhaseBuckets::Clear() {

	for (RenderPassItemList& bucket : buckets) {
		bucket.Clear();
	}
}

Engine::RenderPassItemList& Engine::RenderPassPhaseBuckets::Get(RenderPhase phase) {

	return buckets[Engine::EnumAdapter<Engine::RenderPhase>::GetIndex(phase)];
}

const Engine::RenderPassItemList& Engine::RenderPassPhaseBuckets::Get(RenderPhase phase) const {

	return buckets[Engine::EnumAdapter<Engine::RenderPhase>::GetIndex(phase)];
}

bool Engine::RenderPassItemCollector::IsBrushSurface(const RenderItem& item, const ECSWorld& world,
	std::span<const Entity> surfaces, bool foliagePlacement) {

	if (item.backendID != RenderBackendID::Mesh && item.backendID != RenderBackendID::Primitive) return false;
	if (item.foliageInstance != UINT32_MAX) return false;
	if (!surfaces.empty() && std::ranges::find(surfaces, item.entity) == surfaces.end()) return false;
	if (foliagePlacement) return !world.HasComponent<FoliageMotionComponent>(item.entity);
	return !surfaces.empty() && item.renderPhase == RenderPhase::Opaque && !world.HasComponent<SkinnedAnimationComponent>(item.entity);
}

void Engine::RenderPassItemCollector::CollectForView(const RenderSceneBatch& batch,
	RenderPhase renderPhase, const ResolvedRenderView& view, RenderPassItemList& outList) {

	outList.Clear();
	for (const auto& item : batch.GetItems()) {
		// 描画フェーズとビューに対して可視なアイテムでない場合はスキップ
		if (!IsVisibleToView(item, renderPhase, view)) {
			continue;
		}
		outList.items.emplace_back(&item);
	}
	if (renderPhase == RenderPhase::Transparent) {
		RenderPassPhaseBuckets scratch;
		SortTransparentItems(outList.items, view, scratch);
	}
}

void Engine::RenderPassItemCollector::BuildBucketsForViewAndScene(const RenderSceneBatch& batch,
	const ResolvedRenderView& view, UUID sceneInstanceID, RenderPassPhaseBuckets& outBuckets) {

	outBuckets.Clear();
	if (!view.valid) {
		return;
	}
	const auto scenes = view.scenes.ForScene(sceneInstanceID);
	for (const auto& item : batch.GetItems()) {

		// ビュー可視でなければバケットに入れない
		if (!IsVisibleToView(item, view)) {
			continue;
		}
		// 別の描画先を持つサブシーンを除外する
		if (!scenes.Contains(item.sceneInstanceID)) {
			continue;
		}
		outBuckets.Get(item.renderPhase).items.emplace_back(&item);
	}
	SortTransparentItems(
		outBuckets.Get(RenderPhase::Transparent).items, view, outBuckets);
}

bool Engine::RenderPassItemCollector::IsVisibleToView(const RenderItem& item,
	RenderPhase renderPhase, const ResolvedRenderView& view) {

	// フェーズとCameraの選別を共通判定へ渡す
	return item.renderPhase == renderPhase && IsVisibleToView(item, view);
}

bool Engine::RenderPassItemCollector::IsVisibleToView(const RenderItem& item, const ResolvedRenderView& view) {

	// 全Rendererで出力Cameraのカリングマスクを使う
	return view.valid && (item.visibilityLayerMask & view.GetCullingMask(item.cameraDomain)) != 0;
}
