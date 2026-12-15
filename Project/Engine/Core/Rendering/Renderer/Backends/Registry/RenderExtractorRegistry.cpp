#include "RenderExtractorRegistry.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/Rendering/Renderer/Queues/RenderQueue.h>

//============================================================================
//	RenderExtractorRegistry classMethods
//============================================================================
void Engine::RenderExtractorRegistry::BuildBatch(ECSWorld& world, RenderSceneBatch& batch) {

	const uint64_t renderRevision = world.GetRenderDataRevision();
	const uint64_t transformRevision = world.GetRenderTransformRevision();
	contentRevisions_.clear();
	for (const auto& extractor : items_) {
		contentRevisions_.emplace_back(extractor->GetContentRevision());
	}
	if (batch.MatchesExtractors(GetRevision()) && batch.MatchesExtractorContents(contentRevisions_) &&
		batch.MatchesStructure(&world, renderRevision) && batch.RefreshUI(world)) {
		batch.SetMaterialSource(world.GetMeshMaterialRevision());

		if (batch.MatchesTransforms(transformRevision)) {
			return;
		}

		changedEntities_.clear();
		const bool completeChanges =
			world.CollectRenderTransformChanges(
				batch.GetSourceTransformRevision(),
				changedEntities_);
		if (completeChanges ? batch.CanRefreshTransforms(changedEntities_) : batch.CanRefreshTransforms()) {
			if (completeChanges) batch.RefreshTransforms(world, changedEntities_);
			else batch.RefreshAllTransforms();
			batch.SetTransformSource(transformRevision, completeChanges);
			return;
		}
	}

	// 全ての抽出器を呼び出して描画アイテムを抽出する
	batch.BeginExtraction(world);
	// 描画Entity数の上限をもとにフレーム中の再確保を抑える
	batch.Reserve(world.GetRecordCount(), world.GetRecordCount() * 128u);
	for (auto& extractor : items_) {

		extractor->Extract(world, batch);
	}
	// 描画アイテムをソートする
	// Entity索引はSetSourceで一度だけ構築する
	batch.Sort(false);
	batch.SetSource(&world, renderRevision, transformRevision, GetRevision(), contentRevisions_);
	batch.SetMaterialSource(world.GetMeshMaterialRevision());
}
