#include "RenderScenePreparation.h"

//============================================================================
//	include
//============================================================================
#include "RenderAssetReloadService.h"
#include "RenderPipelineUtility.h"
#include <Engine/Core/Rendering/Renderer/Views/RenderFrameTypes.h>
#include <Engine/Core/Rendering/Renderer/Backends/Registry/RenderExtractorRegistry.h>
#include <Engine/Core/Rendering/Renderer/Lighting/Registry/LightExtractorRegistry.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshRenderBackend.h>
#include <Engine/Core/World/Scene/Runtime/SceneInstanceManager.h>

using namespace Engine;

void RenderScenePreparation::Extract(ECSWorld& world, RenderExtractorRegistry& extractors,
	LightExtractorRegistry& lightExtractors, RenderAssetReloadService* materialStates) {

	extractors.BuildBatch(world, renderBatch_);
	if (materialStates && materialStates->ApplyMaterialRenderStates(renderBatch_)) {
		renderBatch_.Sort();
	}
	lightExtractors.BuildBatch(world, frameLightBatch_);
}

void RenderScenePreparation::RequestMeshes(GraphicsCore& graphicsCore, AssetDatabase* assetDatabase,
	MeshRenderBackend* meshBackend, const SceneInstance* activeScene, const RenderFrameRequest& request,
	std::span<const ResolvedRenderView> gameViews, const ResolvedRenderView& sceneView) {

	visibleMeshSet_.clear();
	visibleMeshSet_.reserve(renderBatch_.GetItems().size());

	// このフレームに描画するViewからMeshを収集する
	if (meshBackend && activeScene) {
		const RenderViewRequest* gameRequest = request.FindView(RenderViewKind::Game);
		const RenderViewRequest* sceneRequest = request.FindView(RenderViewKind::Scene);
		for (const ResolvedRenderView& gameView : gameViews) {
			if (gameRequest && gameRequest->ShouldRender(gameView)) {
				CollectVisibleMeshAssetsForView(renderBatch_, activeScene->instanceID, gameView, visibleMeshSet_);
			}
		}
		if (sceneRequest && sceneRequest->ShouldRender(sceneView)) {
			CollectVisibleMeshAssetsForView(renderBatch_, activeScene->instanceID, sceneView, visibleMeshSet_);
		}
	}

	visibleMeshes_.clear();
	visibleMeshes_.reserve(visibleMeshSet_.size());
	for (const AssetID& id : visibleMeshSet_) {
		visibleMeshes_.emplace_back(id);
	}
	// GPUに可視なメッシュの情報を要求して、必要なリソースを準備
	if (meshBackend && !visibleMeshes_.empty()) {

		meshBackend->RequestProceduralMeshes(graphicsCore, renderBatch_, visibleMeshes_, true);
		meshBackend->RequestMeshes(graphicsCore, *assetDatabase, visibleMeshes_);
	}

}
