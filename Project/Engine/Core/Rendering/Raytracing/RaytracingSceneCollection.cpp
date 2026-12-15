#include "RaytracingSceneBuilder.h"
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Backends/Common/RenderBillboardUtility.h>
#include <Engine/Core/World/Scene/Runtime/SceneInstanceManager.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

// c++
#include <unordered_set>

//============================================================================
//	RaytracingSceneBuilder classMethods
//============================================================================
void Engine::RaytracingSceneBuilder::CollectSceneMeshInstances(const RenderSceneBatch& renderBatch, AssetDatabase& database,
	const SceneInstance& scene, const ResolvedRenderView* view, std::vector<CollectedMeshInstance>& outInstances) {

	outInstances.clear();
	std::unordered_set<SceneEntityKey, SceneEntityKeyHash> collectedEntities{};

	// 通常描画と同じ範囲のメッシュを収集する
	const auto scenes = (view ? view->scenes : SceneVisibility{}).ForScene(scene.instanceID);
	for (const RenderItem& item : renderBatch.GetItems()) {

		// メッシュ以外を除外する
		if (item.backendID != RenderBackendID::Mesh) {
			continue;
		}
		if (!scenes.Contains(item.sceneInstanceID)) {
			continue;
		}
		const MeshRenderPayload* payload = renderBatch.GetPayload<MeshRenderPayload>(item);
		if (!payload || !payload->mesh) {
			continue;
		}
		const SceneEntityKey entityKey{
			.world = item.world,
			.entity = item.entity,
		};
		const bool placed = item.foliageInstance != UINT32_MAX;
		if (placed) {
			if (payload->subMeshGroupIndex != UINT32_MAX && payload->subMeshGroupIndex != 0) continue;
			const auto* profile = foliageAssets_.Find(database, item.foliageProfile);
			if (!profile || profile->kind == FoliageKind::Grass) continue;
		} else if (!collectedEntities.emplace(entityKey).second) {
			continue;
		}

		// 収集したメッシュインスタンスの情報を追加する
		CollectedMeshInstance instance{};
		instance.meshAssetID = payload->mesh;
		instance.placed = placed;
		instance.foliageProfile = item.foliageProfile;
		instance.entity = item.entity;
		instance.world = item.world;
		instance.worldMatrix = item.worldMatrix;
		if (view) {
			instance.worldMatrix = RenderBillboard::ResolveWorldMatrix(item, *view);
		}
		instance.renderer = nullptr;
		instance.castShadows = item.castShadows;
		instance.viewDependent = RenderBillboard::HasBillboard(item);
		if (!placed && item.world && item.world->IsAlive(item.entity)) {
			const auto* motion = item.world->TryGetComponent<FoliageMotionComponent>(item.entity);
			instance.deformFoliage = motion && motion->enabled && motion->deformRaytracing && item.foliageProfile;
			if (item.world->HasComponent<MeshRendererComponent>(item.entity)) {

				instance.renderer = &item.world->GetComponent<MeshRendererComponent>(item.entity);
			}
		}
		outInstances.emplace_back(instance);
	}
}

void Engine::RaytracingSceneBuilder::CollectScenePrimitiveInstances(const RenderSceneBatch& renderBatch,
	const SceneInstance& scene, const ResolvedRenderView* view, std::vector<CollectedPrimitiveInstance>& outInstances) {

	outInstances.clear();

	const auto scenes = (view ? view->scenes : SceneVisibility{}).ForScene(scene.instanceID);
	for (const RenderItem& item : renderBatch.GetItems()) {

		if (item.backendID != RenderBackendID::Primitive) {
			continue;
		}
		if (!scenes.Contains(item.sceneInstanceID)) {
			continue;
		}
		if (!item.world || !item.world->IsAlive(item.entity)) {
			continue;
		}
		if (!item.world->HasComponent<PrimitiveRendererComponent>(item.entity)) {
			continue;
		}

		const PrimitiveRenderPayload* payload =
			renderBatch.GetPayload<PrimitiveRenderPayload>(item);
		if (!payload || !payload->renderer) {
			continue;
		}
		const PrimitiveRendererComponent& renderer = *payload->renderer;

		// 画面座標のPrimitiveを影と反射から除外
		if (IsPrimitiveScreen2D(renderer)) {
			continue;
		}

		CollectedPrimitiveInstance instance{};
		instance.entity = item.entity;
		instance.world = item.world;
		instance.worldMatrix = item.worldMatrix;
		if (view) {
			instance.worldMatrix = RenderBillboard::ResolveWorldMatrix(item, *view);
		}
		instance.renderer = &renderer;
		instance.materialInstance = payload->materialInstance;
		instance.material = item.material;
		instance.surfaceMode = item.surfaceMode;
		instance.uvMatrix = payload->uvMatrix;
		instance.castShadows = item.castShadows;
		instance.viewDependent = RenderBillboard::HasBillboard(item);
		outInstances.emplace_back(instance);
	}
}
