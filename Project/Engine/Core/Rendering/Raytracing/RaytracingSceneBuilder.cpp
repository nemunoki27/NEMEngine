#include "RaytracingSceneBuilder.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Textures/TextureUploadService.h>
#include "RaytracingSceneGeometryUtility.h"
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Materials/MaterialResolver.h>
#include <Engine/Core/Rendering/Materials/MaterialRenderPolicy.h>
#include <Engine/Core/Rendering/Materials/MaterialParameter.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/RenderBillboardUtility.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshDrawPathCommon.h>
#include <Engine/Core/World/Scene/Runtime/SceneInstanceManager.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Core/Rendering/Primitive/PrimitiveGeometryManager.h>
#include <Engine/Core/Rendering/Primitive/PrimitiveMeshGenerator.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshRenderBackend.h>

#include <Engine/Core/Rendering/Textures/RuntimeTextureResolver.h>
#include <Engine/Core/Rendering/Meshes/Utility/MeshNormalMatrixUtility.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>

// c++
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <memory>
#include <span>
#include <unordered_set>
#include <variant>

using namespace Engine::RaytracingSceneGeometryUtility;

//============================================================================
//	RaytracingSceneBuilder classMethods
//============================================================================
void Engine::RaytracingSceneBuilder::Init(GraphicsCore& graphicsCore) {

	if (initialized_) return;
	scene_.result.Init(graphicsCore);
	scene_.tlasState.ResetState();
	initialized_ = true;
}

void Engine::RaytracingSceneBuilder::Finalize() {

	if (!initialized_) return;
	SceneState& state = scene_;
	state.result.Release();
	state.materialResolver.Clear();
	state.cachedTLASInstances.clear();
	state.cachedTLASInstanceIndices.clear();
	state.cachedMeshInstances.clear();
	state.cachedMeshMaterials.clear();
	state.publishedBLASKeys.clear();
	state.buildingMeshOwnerships.clear();
	state.publishedMeshOwnerships.clear();
	state.renderTextureInputs.clear();
	state.materialRevision.reset();
	state.sceneMaterialGeneration = 0;
	state.cachedSceneMaterialHash = 0;
	state.textureRevision = 0;
	state.tlasState.ResetState();
	state.legacyTLAS.ResetState();
	state.legacyGeneration = 0;
	state.legacyInstances.clear();
	state.builtThisFrame = false;
	state.builtWorld = nullptr;
	state.builtWorldLifetime.reset();
	state.builtView = nullptr;
	state.builtSceneInstanceID = {};
	state.cachedStaticScene = false;
	state.cachedWorld = nullptr;
	state.cachedWorldLifetime.reset();
	state.cachedExtractorRevision.reset();
	state.cachedSceneInstanceID = {};
	state.cachedRenderRevision = 0;
	state.cachedMeshMaterialRevision = 0;
	state.cachedMaterialPreviewRevision = 0;
	state.cachedTransformRevision = 0;
	state.cachedMeshResourceRevision = 0;
	state.cachedGeometryContentHash = 0;
	state.cachedBLASGeometryCount = 0;
	state.cachedTLASInstanceCount = 0;
	foliageUploads_.Release();
	blasCache_.Clear();
	initialized_ = false;
}

void Engine::RaytracingSceneBuilder::BeginFrame(GraphicsCore& graphicsCore) {

	if (!initialized_) Init(graphicsCore);
	scene_.builtThisFrame = false;
	scene_.builtWorld = nullptr;
	scene_.builtWorldLifetime.reset();
	scene_.builtSceneInstanceID = {};
	foliageUploads_.BeginFrame();
	blasCache_.CollectExpired();
	if (blasCache_.ProcessCompactions(graphicsCore)) {
		// 圧縮後のGPUアドレスでTLASを作り直す
		scene_.cachedStaticScene = false;
	}
}

void Engine::RaytracingSceneBuilder::BuildForScene(GraphicsCore& graphicsCore, AssetDatabase& assetDatabase,
	RenderAssetLibrary& assetLibrary, MaterialResolver& materialResolver, PipelineStateCache& pipelines, MeshRenderBackend* meshBackend,
	PrimitiveGeometryManager* primitiveGeometryManager, const RenderSceneBatch& renderBatch, SceneExecutionContext& context) {

	const auto& featureController = graphicsCore.GetDXObject().GetFeatureController();
	if (!featureController.ShouldBuildRaytracingScene()) {
		return;
	}
	if (!context.sceneInstance) {
		return;
	}

	SceneState& state = scene_;

	// Texture差し替え後は静的Sceneも新しい番号で再構築する
	uint64_t textureRevision = graphicsCore.GetTextureUploadService().GetContentRevision() +
		RuntimeTextureResolver::GetBindingRevision();
	if (state.textureRevision != textureRevision) {
		state.textureRevision = textureRevision;
		if (!state.renderTextureInputs.empty() || !state.materialResolver.AreTextureBindingsCurrent(graphicsCore, assetDatabase)) {
			state.materialResolver.Clear();
			state.cachedStaticScene = false;
			state.builtThisFrame = false;
		}
	}

	// 静的SceneでもCamera出力を読み取り状態へ戻す
	for (const AssetID texture : state.renderTextureInputs) {
		RuntimeTextureResolver::ResolveBindless(graphicsCore, &assetDatabase, texture);
	}

	const uint64_t meshResourceRevision = meshBackend ? meshBackend->GetMeshResourceRevision() : 0;
	// Worldに変更がなくてもMaterialの編集結果を構築し直す
	if (state.materialRevision != assetLibrary.GetMaterialRevision()) {
		state.materialRevision = assetLibrary.GetMaterialRevision();
		state.materialResolver.Clear();
		state.cachedStaticScene = false;
		state.builtThisFrame = false;
	}
	const bool materialPreviewChanged = state.cachedMaterialPreviewRevision != assetLibrary.GetMaterialPreviewRevision();
	if (materialPreviewChanged) state.builtThisFrame = false;
	// 同じ描画条件だけ構築済み結果を共有する
	if (state.builtThisFrame && state.builtWorld == context.world && state.builtWorldLifetime && state.builtWorldLifetime->IsAlive() &&
		state.builtSceneInstanceID == context.sceneInstance->instanceID && state.builtRenderRevision == renderBatch.GetSourceRevision() &&
		state.builtMeshResourceRevision == meshResourceRevision && (state.builtView == context.view || state.cachedStaticScene)) {
		PublishBuiltScene(context, state);
		return;
	}
	auto recordBuiltScene = [&]() {
		state.builtThisFrame = true;
		state.builtWorld = context.world;
		state.builtWorldLifetime = context.world ? context.world->GetLifetime() : nullptr;
		state.builtRenderRevision = renderBatch.GetSourceRevision();
		state.builtMeshResourceRevision = meshResourceRevision;
		state.builtView = context.view;
		state.builtSceneInstanceID = context.sceneInstance->instanceID;
	};
	bool matchesStaticScene = state.cachedStaticScene && !state.materialResolver.HasPendingTextures() &&
		state.cachedWorld == context.world && state.cachedWorldLifetime && state.cachedWorldLifetime->IsAlive() &&
		renderBatch.MatchesExtractors(state.cachedExtractorRevision) &&
		state.cachedSceneInstanceID == context.sceneInstance->instanceID &&
		state.cachedRenderRevision == renderBatch.GetSourceRenderRevision() &&
		state.cachedMeshResourceRevision == meshResourceRevision && state.tlasState.IsBuilt();
	if (matchesStaticScene) {
		for (const auto& key : state.publishedBLASKeys) {
			const auto entry = blasCache_.blases_.find(key);
			if (entry == blasCache_.blases_.end() || !entry->second.IsBuilt()) {
				matchesStaticScene = false;
				break;
			}
		}
	}
	if (matchesStaticScene && primitiveGeometryManager) {

		// 画面外のPrimitiveもTLAS参照中は共有形状を保持
		for (auto it = state.cachedTLASInstanceIndices.begin(); it != state.cachedTLASInstanceIndices.end();) {

			const auto key = it->first;
			it = state.cachedTLASInstanceIndices.equal_range(key).second;
			const auto* renderer = key.world->TryGetComponent<PrimitiveRendererComponent>(key.entity);
			if (!renderer) continue;
			const auto* geometry = primitiveGeometryManager->Resolve(graphicsCore, *renderer, key.world, key.entity);
			if (!geometry || geometry->clothVertices || !geometry->blasBuilt) {
				matchesStaticScene = false;
				break;
			}
		}
	}
	if (matchesStaticScene) {

		const uint64_t currentFrame = GraphicsFrameState::GetFrameSerial();
		for (const CachedMeshInstance& record : state.cachedMeshInstances) {

			if (!record.tracksInstanceLayout) {
				continue;
			}
			StaticInstanceBLASKey key{};
			key.world = record.world;
			key.worldLifetime = record.world->GetLifetime();
			key.entity = record.entity;
			key.meshAssetID = record.meshAssetID;
			key.reloadGeneration = record.reloadGeneration;
			auto entry = blasCache_.staticInstanceBLASes_.find(key);
			if (entry == blasCache_.staticInstanceBLASes_.end() || (entry->second.dedicated && !entry->second.blas.IsBuilt())) {
				matchesStaticScene = false;
				break;
			}
			entry->second.lastUsedFrame = currentFrame;
		}
	}

	if (matchesStaticScene && (materialPreviewChanged || state.cachedMeshMaterialRevision != context.world->GetMeshMaterialRevision())) {
		matchesStaticScene = RefreshMeshMaterials(graphicsCore, assetDatabase, assetLibrary, state,
			context.world->GetMeshMaterialRevision());
	}

	// 静的Sceneの構築結果とTransform差分を再利用する
	auto tryReuseStaticScene = [&]() -> bool {
		if (matchesStaticScene && state.cachedTransformRevision == renderBatch.GetSourceTransformRevision()) {

			state.tlasState.MaintainTraceQuality(graphicsCore, state.cachedTLASInstances);
			state.result.UploadCached();
			FrameProfiler::GetInstance().AddBLASSkip(state.cachedBLASGeometryCount);
			FrameProfiler::GetInstance().SetTLASInstanceCount(state.cachedTLASInstanceCount);
			recordBuiltScene();
			PublishBuiltScene(context, state);
			return true;
		}
		// 描画休止中の配置を現在Frameの差分だけで補完しない
		const uint64_t lastUploadFrame = *std::max_element(state.result.sceneUploadFrameSerials_.begin(),
			state.result.sceneUploadFrameSerials_.end());
		if (matchesStaticScene && lastUploadFrame + 1u >= GraphicsFrameState::GetFrameSerial() &&
			renderBatch.HasCompleteTransformChanges() && !state.cachedTLASInstances.empty()) {

			bool transformChanged = false;
			uint32_t changedInstanceCount = 0;
			for (const RenderTransformChange& change : renderBatch.GetTransformChanges()) {
				SceneEntityKey key{};
				key.world = change.world;
				key.entity = change.entity;
				const auto [begin, end] = state.cachedTLASInstanceIndices.equal_range(key);
				for (auto it = begin; it != end; ++it) {
					RaytracingTLASInstance& instance = state.cachedTLASInstances[it->second];
					if (instance.worldMatrix == change.worldMatrix) {
						continue;
					}
					instance.worldMatrix = change.worldMatrix;
					transformChanged = true;
					++changedInstanceCount;
				}
			}

			if (transformChanged) {
				state.result.instanceMatricesDirty_ = true;
				const bool rebuildForTraceQuality =
					RequiresTLASRebuildForTraceQuality(state.cachedTLASInstances.size(), changedInstanceCount);
				state.tlasState.RefitORRebuild(graphicsCore, state.cachedTLASInstances, rebuildForTraceQuality);
				state.tlasState.RecordInstances(state.cachedTLASInstances);
			} else {
				state.tlasState.MaintainTraceQuality(graphicsCore, state.cachedTLASInstances);
			}

			state.cachedTransformRevision = renderBatch.GetSourceTransformRevision();
			state.result.UploadCached();
			FrameProfiler::GetInstance().AddBLASSkip(state.cachedBLASGeometryCount);
			FrameProfiler::GetInstance().SetTLASInstanceCount(state.cachedTLASInstanceCount);
			recordBuiltScene();
			PublishBuiltScene(context, state);
			return true;
		}
		return false;
	};
	if (tryReuseStaticScene()) {
		return;
	}
	state.cachedStaticScene = false;
	state.cachedMeshMaterials.clear();

	state.result.scenePickRecords_.clear();
	state.result.scenePickRecordOffsets_.clear();

	// シーン内の可視メッシュインスタンスを収集する
	std::vector<CollectedMeshInstance> sceneMeshes;
	if (meshBackend) {
		CollectSceneMeshInstances(renderBatch, assetDatabase, *context.sceneInstance, context.view, sceneMeshes);
	}
	std::vector<CollectedPrimitiveInstance> scenePrimitives;
	if (primitiveGeometryManager) {
		CollectScenePrimitiveInstances(renderBatch, *context.sceneInstance, context.view, scenePrimitives);
	}
	// 必要メッシュを一度だけ要求
	std::unordered_set<AssetID> requiredMeshSet{};
	requiredMeshSet.reserve(sceneMeshes.size());
	for (const CollectedMeshInstance& instance : sceneMeshes) {
		if (instance.meshAssetID) {
			requiredMeshSet.insert(instance.meshAssetID);
		}
	}

	// メッシュリソースを要求
	std::vector<AssetID> requiredMeshes{};
	requiredMeshes.reserve(requiredMeshSet.size());
	for (const AssetID& meshAssetID : requiredMeshSet) {

		requiredMeshes.emplace_back(meshAssetID);
	}
	const bool prepareMaterialHits = state.cachedSceneInstanceID != context.sceneInstance->instanceID &&
		(graphicsCore.GetDXObject().ShouldUseDynamicGI() ||
		 graphicsCore.GetDXObject().ShouldUseDispatchRays());
	if (meshBackend && !requiredMeshes.empty()) {
		if (prepareMaterialHits && !meshBackend->AreMeshesReady(requiredMeshes)) meshBackend->PreloadMeshes(graphicsCore, assetDatabase, requiredMeshes);
		else meshBackend->RequestMeshes(graphicsCore, assetDatabase, requiredMeshes);
	}

	ID3D12Device8* device = graphicsCore.GetDXObject().GetDevice();
	ID3D12GraphicsCommandList6* commandList = graphicsCore.GetDXObject().GetDxCommand()->GetCommandList();

	// データクリア
	state.renderTextureInputs.clear();
	state.result.sceneInstanceScratch_.clear();
	state.result.sceneGeometryScratch_.clear();
	state.result.hitMaterials_.clear();
	state.result.materialParameterWords_.clear();
	state.result.sceneGeometryBounds_.clear();
	state.result.probeReceiversCovered_ = true;
	state.result.sceneSubMeshScratch_.clear();
	state.materialResolver.ResetPending(prepareMaterialHits);

	// BLASの構築とTLASインスタンスの準備
	std::vector<RaytracingTLASInstance> tlasInstances;
	tlasInstances.reserve(sceneMeshes.size() + scenePrimitives.size());
	std::vector<SceneEntityKey> tlasEntityKeys;
	tlasEntityKeys.reserve(sceneMeshes.size() + scenePrimitives.size());
	std::vector<CachedMeshInstance> meshInstances;
	meshInstances.reserve(sceneMeshes.size());

	// BLASの差し替えをTLASの再構築へ反映
	bool requireTLASRebuild = false;
	bool blasContentsChanged = false;
	uint64_t geometryContentHash = 1469598103934665603ull;
	// Billboardの行列はViewごとに作り直す
	bool staticScene = std::none_of(sceneMeshes.begin(), sceneMeshes.end(), [](const auto& item) {
		return item.viewDependent;
	}) && std::none_of(scenePrimitives.begin(), scenePrimitives.end(), [](const auto& item) { return item.viewDependent; });
	uint32_t blasGeometryCount = 0;

	SceneBuildWork work{
		.graphicsCore = graphicsCore,
		.scene = state,
		.runtimeFeatures = featureController.GetRuntimeFeatures(),
		.assetDatabase = assetDatabase,
		.assetLibrary = assetLibrary,
		.materialResolver = materialResolver,
		.pipelines = pipelines,
		.meshBackend = meshBackend,
		.primitiveGeometryManager = primitiveGeometryManager,
		.device = device,
		.commandList = commandList,
		.tlasInstances = tlasInstances,
		.tlasEntityKeys = tlasEntityKeys,
		.meshInstances = meshInstances,
		.requireTLASRebuild = requireTLASRebuild,
		.blasContentsChanged = blasContentsChanged,
		.geometryContentHash = geometryContentHash,
		.staticScene = staticScene,
		.blasGeometryCount = blasGeometryCount,
	};
	state.publishedBLASKeys.clear();
	state.buildingMeshOwnerships.clear();
	BuildMeshInstances(sceneMeshes, work);
	const size_t meshInstanceCount = tlasEntityKeys.size();

	// 形状ごとにBLASを共有してPrimitiveを追加
	BuildPrimitiveInstances(scenePrimitives, work);

	if (state.result.probeReceiversCovered_) {
		const auto split = tlasEntityKeys.begin() + meshInstanceCount;
		const std::unordered_set<SceneEntityKey, SceneEntityKeyHash> meshes(tlasEntityKeys.begin(), split);
		const std::unordered_set<SceneEntityKey, SceneEntityKeyHash> primitives(split, tlasEntityKeys.end());
		const auto scenes = (context.view ? context.view->scenes : SceneVisibility{}).ForScene(context.sceneInstance->instanceID);
		for (const auto& item : renderBatch.GetItems()) {
			if (!scenes.Contains(item.sceneInstanceID)) continue;
			if (item.renderPhase != RenderPhase::Opaque && item.renderPhase != RenderPhase::Transparent) continue;
			const SceneEntityKey key{item.world, item.entity};
			if ((item.backendID != RenderBackendID::Mesh || !meshes.contains(key)) &&
				(item.backendID != RenderBackendID::Primitive || !primitives.contains(key))) {
				state.result.probeReceiversCovered_ = false;
				break;
			}
		}
	}

	// TLASインスタンスがない場合は処理しない
	if (tlasInstances.empty()) {

		// 描画対象がなくなったSceneの所有を解除する
		state.tlasState.ResetState();
		state.buildingMeshOwnerships.clear();
		state.publishedMeshOwnerships.clear();
		state.publishedBLASKeys.clear();
		state.materialResolver.CommitTextures();
		return;
	}
	FrameProfiler::GetInstance().SetTLASInstanceCount(static_cast<uint32_t>(tlasInstances.size()));

	// TLASを共有する別のカメラは同じレイヤーのときだけこのビットを使う
	state.result.aoLayers_ = context.view ? context.view->GetCullingMask(RenderCameraDomain::Perspective) & 0x00ffffffu : UINT32_MAX;
	for (auto& instance : tlasInstances) {
		const auto flags = state.result.sceneInstanceScratch_[instance.instanceID].renderFlags;
		if ((flags >> 8u) & state.result.aoLayers_) instance.mask |= kRaytracingMaskAO;
	}

	// バッファ転送
	state.result.Upload();

	// 共有BLASの内容の変化をTLASへ反映する
	blasContentsChanged |= state.cachedGeometryContentHash != geometryContentHash;
	state.cachedGeometryContentHash = geometryContentHash;

	// BLASの変更に合わせてTLASを構築
	state.tlasState.BuildORUpdate(
		graphicsCore, tlasInstances, state.cachedTLASInstances, state.cachedTLASInstanceCount, requireTLASRebuild, blasContentsChanged);

	// 構築済みにする
	UpdateSceneMaterialGeneration(state);
	recordBuiltScene();
	state.cachedStaticScene = staticScene;
	state.cachedWorld = context.world;
	state.cachedWorldLifetime = context.world ? context.world->GetLifetime() : nullptr;
	state.cachedExtractorRevision = renderBatch.GetExtractorRevision();
	state.cachedSceneInstanceID = context.sceneInstance->instanceID;
	state.cachedRenderRevision = renderBatch.GetSourceRenderRevision();
	state.cachedMeshMaterialRevision = context.world ? context.world->GetMeshMaterialRevision() : 0;
	state.cachedMaterialPreviewRevision = assetLibrary.GetMaterialPreviewRevision();
	state.cachedTransformRevision = renderBatch.GetSourceTransformRevision();
	state.cachedMeshResourceRevision = meshResourceRevision;
	state.cachedBLASGeometryCount = blasGeometryCount;
	state.cachedTLASInstanceCount = static_cast<uint32_t>(tlasInstances.size());
	state.cachedTLASInstances = tlasInstances;
	state.cachedTLASInstanceIndices.clear();
	state.cachedMeshInstances.clear();
	if (staticScene) {
		state.cachedMeshInstances = std::move(meshInstances);
		state.cachedTLASInstanceIndices.reserve(tlasEntityKeys.size());
		for (uint32_t index = 0; index < static_cast<uint32_t>(tlasEntityKeys.size()); ++index) {
			state.cachedTLASInstanceIndices.emplace(tlasEntityKeys[index], index);
		}
	}

	state.shadowInstanceEntities = std::move(tlasEntityKeys);

	// 構築したシーン情報をコンテキストに渡す
	PublishBuiltScene(context, state);
	state.materialResolver.CommitTextures();
	// 新しいTLASの公開まで旧Meshの所有を保持する
	state.publishedMeshOwnerships = std::move(state.buildingMeshOwnerships);
}

void Engine::RaytracingSceneBuilder::AppendHitMaterial(SceneBuildWork& work, const MaterialAsset* material,
	const MaterialParameterSet* overrides, RaytracingGeometryShaderData& geometry) {

	auto& hit = work.scene.result.hitMaterials_.emplace_back();
	if (!material) return;
	const auto* pass = FindPass(*material, MaterialPassKind::RayTracing);
	if (!pass || !pass->pipeline) return;
	hit.pipeline = pass->pipeline;
	hit.shader = pass->shaderOverride;
	if (hit.shader) {
		const auto* shader = work.assetLibrary.LoadShader(hit.shader);
		if (shader) geometry.parameterOffset = work.scene.materialResolver.AppendHitParameters(work.graphicsCore,
			work.assetDatabase, *shader, *material, overrides, work.scene.result.materialParameterWords_);
	}
}

void Engine::RaytracingSceneBuilder::PublishBuiltScene(SceneExecutionContext& context, SceneState& state) {

	// TLASの再利用中も共有BLASを保持する
	for (const auto& key : state.publishedBLASKeys) {
		blasCache_.sharedBLASFrames_[key] = GraphicsFrameState::GetFrameSerial();
	}

	state.result.Publish(context, state.tlasState.GetResource(), state.sceneMaterialGeneration, !state.materialResolver.HasPendingTextures(), state.cachedTLASInstances);
	context.raytracing.geometryGeneration = state.tlasState.GetContentGeneration();
	context.raytracing.usesRenderTextureInputs = !state.renderTextureInputs.empty();
	context.raytracing.resolveLegacyTLAS = [&state](GraphicsCore& graphicsCore) {
		const uint64_t generation = state.tlasState.GetContentGeneration();
		if (state.legacyGeneration != generation || !state.legacyTLAS.IsBuilt()) {
			auto instances = state.cachedTLASInstances;
			for (auto& instance : instances) instance.hitGroupIndex = 0;
			state.legacyTLAS.BuildORUpdate(graphicsCore, instances, state.legacyInstances,
				static_cast<uint32_t>(state.legacyInstances.size()), false, true);
			state.legacyTLAS.RecordInstances(instances);
			state.legacyInstances = std::move(instances);
			state.legacyGeneration = generation;
		}
		return state.legacyTLAS.GetResource();
	};
}
