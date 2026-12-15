#include "RenderQueue.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Backends/Core/IRenderItemExtractor.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/UI/UIRuntimeService.h>

// c++
#include <algorithm>
#include <limits>

#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Core/Runtime/Paths/ConfigPaths.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>

namespace {

	std::vector<Engine::SortingLayerEntry> sortingLayers{ { 0, "Default" } };
	std::unordered_map<int32_t, int32_t> sortingOrders{ { 0, 0 } };
	int32_t nextSortingLayerID = 1;

	void ApplySortingLayers(std::span<const Engine::SortingLayerEntry> layers, int32_t nextID) {

		sortingLayers.assign(layers.begin(), layers.end());
		sortingOrders.clear();
		for (size_t index = 0; index < layers.size(); ++index) {
			sortingOrders.emplace(layers[index].id, static_cast<int32_t>(index));
		}
		nextSortingLayerID = nextID;
	}
}

void Engine::SortingLayers::Load() {

	nlohmann::json data;
	std::vector<SortingLayerEntry> layers;
	int32_t nextID = 1;
	if (JsonFile::TryLoad(RuntimePaths::GetProjectSettingsPath(ConfigPaths::kSortingLayers), data)) {
		try {
			for (const auto& value : data.at("layers")) {
				SortingLayerEntry entry{ value.at("id").get<int32_t>(), value.at("name").get<std::string>() };
				if (entry.id < 0 || entry.id == (std::numeric_limits<int32_t>::max)() || entry.name.empty() ||
					std::ranges::any_of(layers, [&](const SortingLayerEntry& layer) {
						return layer.id == entry.id || layer.name == entry.name;
					})) continue;
				nextID = (std::max)(nextID, entry.id + 1);
				layers.emplace_back(std::move(entry));
			}
			nextID = (std::max)(nextID, data.value("nextID", 1));
		} catch (const nlohmann::json::exception&) {
			layers.clear();
			nextID = 1;
		}
	}
	if (std::ranges::none_of(layers, [](const SortingLayerEntry& entry) { return entry.id == 0; })) {
		layers.insert(layers.begin(), SortingLayerEntry{ 0, "Default" });
	}
	ApplySortingLayers(layers, nextID);
}

bool Engine::SortingLayers::Save(std::span<const SortingLayerEntry> layers) {

	auto values = nlohmann::json::array();
	int32_t nextID = nextSortingLayerID;
	for (const auto& layer : layers) {
		if (layer.id == (std::numeric_limits<int32_t>::max)()) return false;
		values.push_back({ { "id", layer.id }, { "name", layer.name } });
		nextID = (std::max)(nextID, layer.id + 1);
	}
	if (!JsonFile::SaveCanonical(RuntimePaths::GetProjectSettingsPath(ConfigPaths::kSortingLayers),
		{ { "layers", std::move(values) }, { "nextID", nextID } }, 2)) return false;
	ApplySortingLayers(layers, nextID);
	return true;
}

std::span<const Engine::SortingLayerEntry> Engine::SortingLayers::GetEntries() {

	return sortingLayers;
}

int32_t Engine::SortingLayers::GetOrder(int32_t id) {

	const auto found = sortingOrders.find(id);
	return found == sortingOrders.end() ? sortingOrders.at(0) : found->second;
}

int32_t Engine::SortingLayers::GetNextID() {

	return nextSortingLayerID;
}

//============================================================================
//	RenderQueue classMethods
//============================================================================
void Engine::RenderSceneBatch::Add(RenderItem&& item) {

	if (!item.canRefreshTransform) RequireExtractionOnTransform(item.entity);
	item.previousWorldMatrix = item.worldMatrix;
	const uint32_t frameSerial = static_cast<uint32_t>(GraphicsFrameState::GetFrameSerial());
	const auto [begin, end] = transformHistory_.equal_range(BuildEntityKey(item.entity));
	const TransformHistory* previous = nullptr;
	for (auto it = begin; it != end; ++it) {
		const TransformHistory& history = it->second;
		if (history.world != item.world || history.backendID != item.backendID || history.cameraDomain != item.cameraDomain) {
			continue;
		}
		// 同じEntityでも別の行列を持つ描画は対応を推測しない
		if (previous && (previous->worldMatrix != history.worldMatrix ||
			previous->previousWorldMatrix != history.previousWorldMatrix || previous->motionFrameSerial != history.motionFrameSerial)) {
			previous = nullptr;
			break;
		}
		previous = &history;
	}
	if (previous) {
		if (previous->worldMatrix != item.worldMatrix) {
			item.previousWorldMatrix = previous->motionFrameSerial == frameSerial ?
				previous->previousWorldMatrix : previous->worldMatrix;
			item.motionFrameSerial = frameSerial;
		} else {
			item.previousWorldMatrix = previous->previousWorldMatrix;
			item.motionFrameSerial = previous->motionFrameSerial;
		}
	}
	items_.emplace_back(std::move(item));
}

void Engine::RenderSceneBatch::BeginExtraction(const ECSWorld& world) {

	auto history = std::move(transformHistory_);
	history.clear();
	// 終了済みWorldや別Worldの履歴は引き継がない
	if (sourceWorld_ == &world && sourceWorldLifetime_ && sourceWorldLifetime_->IsAlive()) {
		for (const RenderItem& item : items_) {
			if (item.world != &world || !world.IsAlive(item.entity)) { continue; }
			history.emplace(BuildEntityKey(item.entity), TransformHistory{
				item.world, item.backendID, item.cameraDomain, item.worldMatrix, item.previousWorldMatrix, item.motionFrameSerial });
		}
	}
	Clear();
	transformHistory_ = std::move(history);
}

void Engine::RenderSceneBatch::Clear() {

	items_.clear();
	extractionTransforms_.clear();
	extractorContentRevisions_.clear();
	transformHistory_.clear();
	entityItemLookup_.clear();
	transformChanges_.clear();
	payloadArena_.Clear();
	sourceWorld_ = nullptr;
	sourceWorldLifetime_.reset();
	extractorRevision_.reset();
	sourceRenderRevision_ = 0;
	sourceUIRevision_ = 0;
	sourceMaterialRevision_ = 0;
	sourceTransformRevision_ = 0;
	completeTransformChanges_ = false;
}

void Engine::RenderSceneBatch::Reserve(uint32_t itemCount, uint32_t payloadByteCount) {

	if (items_.capacity() < itemCount) {

		items_.reserve(itemCount);
	}
	payloadArena_.Reserve(payloadByteCount);
}

void Engine::RenderSceneBatch::Sort(bool rebuildLookup) {

	auto less = [](const RenderItem& itemA, const RenderItem& itemB) {

		// 描画フェーズ比較
		if (itemA.renderPhase != itemB.renderPhase) {
			return itemA.renderPhase < itemB.renderPhase;
		}
		if (itemA.materialQueue != itemB.materialQueue && itemA.renderPhase == RenderPhase::Opaque) {
			return itemA.materialQueue < itemB.materialQueue;
		}
		// ソートレイヤー比較
		if (itemA.sortingLayer != itemB.sortingLayer) {
			return itemA.sortingLayer < itemB.sortingLayer;
		}
		// ソート順比較
		if (itemA.sortingOrder != itemB.sortingOrder) {
			return itemA.sortingOrder < itemB.sortingOrder;
		}
		// Canvas配下は異なるマテリアルでもヒエラルキーの重なり順を維持する
		if (itemA.orderedUI || itemB.orderedUI) {
			if (itemA.orderedUI != itemB.orderedUI) {
				return !itemA.orderedUI;
			}
			if (itemA.hierarchyOrder != itemB.hierarchyOrder) {
				return itemA.hierarchyOrder < itemB.hierarchyOrder;
			}
		}
		// マテリアル比較
		if (itemA.material != itemB.material) {
			return itemA.material < itemB.material;
		}
		// 描画ID比較
		if (itemA.backendID != itemB.backendID) {
			return itemA.backendID < itemB.backendID;
		}
		// ブレンドモード比較
		if (itemA.blendMode != itemB.blendMode) {
			return itemA.blendMode < itemB.blendMode;
		}
		// バッチキー比較
		if (itemA.batchKey != itemB.batchKey) {
			return itemA.batchKey < itemB.batchKey;
		}

		// 描画順が変わらないならエンティティIDでソートする
		if (itemA.entity.index != itemB.entity.index) {
			return itemA.entity.index < itemB.entity.index;
		}
		return itemA.entity.generation < itemB.entity.generation;
		};
	std::stable_sort(items_.begin(), items_.end(), less);
	if (rebuildLookup) RebuildEntityLookup();
}

void Engine::RenderSceneBatch::RefreshGeometrySource() {

	Sort();
	completeTransformChanges_ = false;
	++contentRevision_;
	if (contentRevision_ == 0) contentRevision_ = 1;
}

void Engine::RenderSceneBatch::SetSource(const ECSWorld* world,
	uint64_t renderRevision, uint64_t transformRevision,
	std::shared_ptr<const RegistryRevision> extractorRevision, std::span<const uint64_t> contentRevisions) {

	sourceWorld_ = world;
	sourceWorldLifetime_ = world ? world->GetLifetime() : nullptr;
	extractorRevision_ = std::move(extractorRevision);
	extractorContentRevisions_.assign(contentRevisions.begin(), contentRevisions.end());
	transformHistory_.clear();
	sourceRenderRevision_ = renderRevision;
	const auto* changes = world ? UIRuntimeService::GetInstance().GetRenderChanges(*world) : nullptr;
	sourceUIRevision_ = changes ? changes->revision : 0;
	sourceTransformRevision_ = transformRevision;
	transformChanges_.clear();
	completeTransformChanges_ = false;
	RebuildEntityLookup();
	++contentRevision_;
	if (contentRevision_ == 0) {
		contentRevision_ = 1;
	}
}

void Engine::RenderSceneBatch::SetMaterialSource(uint64_t revision) {

	if (sourceMaterialRevision_ == revision) { return; }
	sourceMaterialRevision_ = revision;
	++contentRevision_;
	if (contentRevision_ == 0) { contentRevision_ = 1; }
}

void Engine::RenderSceneBatch::SetTransformSource(
	uint64_t transformRevision, bool completeChanges) {

	sourceTransformRevision_ = transformRevision;
	completeTransformChanges_ = completeChanges;
	++contentRevision_;
	if (contentRevision_ == 0) {
		contentRevision_ = 1;
	}
}

void Engine::RenderSceneBatch::RequireExtractionOnTransform(Entity entity) {

	extractionTransforms_.insert(BuildEntityKey(entity));
}

bool Engine::RenderSceneBatch::CanRefreshTransforms(std::span<const Entity> changedEntities) const {

	if (extractionTransforms_.empty()) return true;
	return std::ranges::none_of(changedEntities, [&](Entity entity) {
		return extractionTransforms_.contains(BuildEntityKey(entity));
	});
}

bool Engine::RenderSceneBatch::RefreshUI(ECSWorld& world) {

	const auto& runtime = UIRuntimeService::GetInstance();
	const auto* changes = runtime.GetRenderChanges(world);
	if (!changes) return sourceUIRevision_ == 0;
	if (sourceUIRevision_ == changes->revision) return true;
	if (sourceUIRevision_ + 1 != changes->revision) return false;

	bool sort = false;
	const auto frame = static_cast<uint32_t>(GraphicsFrameState::GetFrameSerial());
	for (const UIElementChange& change : changes->elements) {
		auto [it, end] = entityItemLookup_.equal_range(BuildEntityKey(change.entity));
		if (it == end) continue;
		const UIElementRuntime* element = runtime.Find(world, change.entity);
		if (!element) return false;
		for (; it != end; ++it) {
			RenderItem& item = items_[it->second];
			if (!item.orderedUI || item.world != &world) continue;
			if (change.previousLayer != element->canvasSortingLayer || change.previousOrder != element->canvasOrder) {
				item.sortingLayer = item.sortingLayer - change.previousLayer + element->canvasSortingLayer;
				item.sortingOrder = item.sortingOrder - change.previousOrder + element->canvasOrder;
				sort = true;
			}
			if (item.worldMatrix == element->screenMatrix) continue;
			if (item.motionFrameSerial != frame) item.previousWorldMatrix = item.worldMatrix;
			item.worldMatrix = element->screenMatrix;
			item.motionFrameSerial = frame;
			RefreshSortPosition(item);
		}
	}
	if (sort) Sort();
	sourceUIRevision_ = changes->revision;
	++contentRevision_;
	if (contentRevision_ == 0) contentRevision_ = 1;
	return true;
}

void Engine::RenderSceneBatch::RefreshTransforms(
	ECSWorld& world, std::span<const Entity> changedEntities) {

	transformChanges_.clear();
	for (const Entity entity : changedEntities) {
		if (!world.IsAlive(entity)) {
			continue;
		}

		const auto [begin, end] =
			entityItemLookup_.equal_range(BuildEntityKey(entity));
		if (begin == end) {
			continue;
		}

		const Matrix4x4 worldMatrix =
			RenderItemExtract::GetWorldMatrix(world, entity);
		bool changed = false;
		for (auto it = begin; it != end; ++it) {
			RenderItem& item = items_[it->second];
			if (item.world != &world ||
				item.entity != entity ||
				!item.canRefreshTransform ||
				item.cameraDomain == RenderCameraDomain::Screen ||
				item.worldMatrix == worldMatrix) {
				continue;
			}
			// 同じframeの最初の移動前行列を維持する
			if (item.motionFrameSerial != static_cast<uint32_t>(GraphicsFrameState::GetFrameSerial())) {
				item.previousWorldMatrix = item.worldMatrix;
			}
			item.worldMatrix = worldMatrix;
			RefreshSortPosition(item);
			item.motionFrameSerial = static_cast<uint32_t>(
				GraphicsFrameState::GetFrameSerial());
			changed = true;
		}
		if (changed) {
			transformChanges_.emplace_back(
				RenderTransformChange{
					.world = &world,
					.entity = entity,
					.worldMatrix = worldMatrix,
					.previousWorldMatrix = items_[begin->second].previousWorldMatrix,
					.motionFrameSerial = static_cast<uint32_t>(
						GraphicsFrameState::GetFrameSerial()),
				});
		}
	}
}

void Engine::RenderSceneBatch::RefreshAllTransforms() {

	transformChanges_.clear();
	for (RenderItem& item : items_) {
		if (!item.world || !item.world->IsAlive(item.entity) || !item.canRefreshTransform || item.cameraDomain == RenderCameraDomain::Screen) {
			continue;
		}
		const Matrix4x4 worldMatrix =
			RenderItemExtract::GetWorldMatrix(*item.world, item.entity);
		if (item.worldMatrix == worldMatrix) {
			continue;
		}
		const Matrix4x4 previousWorldMatrix = item.motionFrameSerial == static_cast<uint32_t>(GraphicsFrameState::GetFrameSerial()) ?
			item.previousWorldMatrix : item.worldMatrix;
		item.previousWorldMatrix = previousWorldMatrix;
		item.worldMatrix = worldMatrix;
		RefreshSortPosition(item);
		item.motionFrameSerial = static_cast<uint32_t>(
			GraphicsFrameState::GetFrameSerial());
		transformChanges_.emplace_back(
			RenderTransformChange{
				.world = item.world,
				.entity = item.entity,
				.worldMatrix = worldMatrix,
				.previousWorldMatrix = previousWorldMatrix,
				.motionFrameSerial = item.motionFrameSerial,
			});
	}
}

void Engine::RenderSceneBatch::RefreshSortPosition(RenderItem& item) const {

	item.sortPosition = item.worldMatrix.GetTranslationValue();
	if (item.backendID != RenderBackendID::Mesh || !item.world) {
		return;
	}
	const MeshRenderPayload* payload =
		payloadArena_.Get<MeshRenderPayload>(item.payload);
	if (!payload || payload->subMeshIndex == kAllMeshSubMeshes) {
		return;
	}
	const std::span<const SubMeshMaterial> subMeshes =
		GetMeshSubMeshes(*item.world, item.entity);
	if (subMeshes.size() <= payload->subMeshIndex) {
		return;
	}
	const SubMeshMaterial& subMesh = subMeshes[payload->subMeshIndex];
	const Matrix4x4 subMeshWorld =
		MeshSubMeshRuntime::BuildRenderLocalMatrix(subMesh) *
		item.worldMatrix;
	item.sortPosition = Vector3::Transform(
		subMesh.sourcePivot, subMeshWorld);
}

uint64_t Engine::RenderSceneBatch::BuildEntityKey(
	const Entity& entity) {

	return static_cast<uint64_t>(entity.generation) << 32 |
		static_cast<uint64_t>(entity.index);
}

void Engine::RenderSceneBatch::RebuildEntityLookup() {

	entityItemLookup_.clear();
	entityItemLookup_.reserve(items_.size());
	for (size_t index = 0; index < items_.size(); ++index) {
		entityItemLookup_.emplace(
			BuildEntityKey(items_[index].entity), index);
	}
}

//============================================================================
//	RenderQueue classMethods
//============================================================================

namespace Engine {

	bool RenderSceneBatch::MatchesExtractorContents(std::span<const uint64_t> revisions) const {

		return std::equal(extractorContentRevisions_.begin(), extractorContentRevisions_.end(), revisions.begin(), revisions.end());
	}

	bool RenderSceneBatch::MatchesStructure(const ECSWorld* world, uint64_t renderRevision) const {

		return sourceWorld_ == world && sourceWorldLifetime_ && sourceWorldLifetime_->IsAlive() &&
			sourceRenderRevision_ == renderRevision;
	}
}
