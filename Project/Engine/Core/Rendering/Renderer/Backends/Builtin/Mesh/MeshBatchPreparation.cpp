#include "MeshRenderBackend.h"
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>
#include <Engine/Core/Rendering/Materials/MaterialPaintPreview.h>

#include <algorithm>
#include <optional>
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>
#include <Engine/Core/Rendering/Foliage/FoliageAsset.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RuntimeRenderPreloader.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/RenderPathResources.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Rendering/DxObject/Core/DxCommand.h>
#include <Engine/Core/Rendering/Pipelines/PipelineState.h>
#include <Engine/Core/Rendering/Pipelines/PipelineStateCache.h>
#include <Engine/Core/Rendering/Pipelines/Bind/RootBindingCommandHelper.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/DxObject/Common/DxUtils.h>
#include <Engine/Core/Rendering/Materials/MaterialResolver.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLayout.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/BackendDrawCommon.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/RenderBillboardUtility.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/Draw/VertexMeshDrawPath.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/Draw/MeshShaderDrawPath.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshDrawPathCommon.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/ECS/Systems/Context/SystemContext.h>
#include <Engine/Core/World/Components/Animation/SkinnedAnimationComponent.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Foundation/Diagnostics/Assert.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>

// c++
#include <cmath>
#include <cstdint>
#include <unordered_set>

void Engine::MeshRenderBackend::RequestProceduralMeshes(GraphicsCore& graphicsCore, RenderSceneBatch& batch,
	std::span<const AssetID> meshes, bool keepDisplayedShape) {

	if (std::ranges::none_of(meshes, IsProceduralMeshID)) return;
	EnsureInitialized(graphicsCore);
	std::unordered_set<AssetID> requested;
	bool geometryChanged = false;
	for (auto& item : batch.GetMutableItems()) {
		if (item.backendID != RenderBackendID::Mesh) continue;
		auto* payload = batch.GetMutablePayload<MeshRenderPayload>(item);
		if (!payload || !item.world || !item.world->IsAlive(item.entity)) continue;
		const AssetID desired = payload->requestedProceduralMesh ? payload->requestedProceduralMesh : payload->mesh;
		if (!IsProceduralMeshID(desired) || std::ranges::find(meshes, desired) == meshes.end()) continue;
		const auto* filter = std::as_const(*item.world).TryGetComponent<MeshFilterComponent>(item.entity);
		if (!filter || !filter->procedural) continue;

		if (!keepDisplayedShape) {
			if (requested.insert(desired).second) meshResourceManager_.RequestProceduralMesh(desired, filter->shape);
			continue;
		}
		const AssetID drawable = ResolveProceduralMesh(item, desired, filter->shape);
		if (drawable != payload->mesh) {
			payload->mesh = drawable;
			payload->requestedProceduralMesh = drawable == desired ? AssetID{} : desired;
			item.batchKey = MeshDrawPathCommon::BuildMeshBatchKey(*payload, *item.world, item.entity);
			geometryChanged = true;
		}
	}
	if (geometryChanged) batch.RefreshGeometrySource();
}

Engine::AssetID Engine::MeshRenderBackend::ResolveProceduralMesh(const RenderItem& item, AssetID desired,
	const PrimitiveMeshShape& shape) {

	auto& state = proceduralMeshes_[{item.world, item.entity}];
	state.lastUsedFrame = frameIndex_;
	if (meshResourceManager_.Find(desired)) {
		state.displayed = desired;
		state.pending = {};
		return desired;
	}

	// 連続入力中は準備が済んだ形状を反映し、次の要求には最新値だけを使う
	if (!state.pending || !meshResourceManager_.IsRequestPending(state.pending)) {
		if (state.pending && meshResourceManager_.Find(state.pending)) state.displayed = state.pending;
		meshResourceManager_.RequestProceduralMesh(desired, shape);
		state.pending = desired;
	}
	return state.displayed && meshResourceManager_.Find(state.displayed) ? state.displayed : desired;
}

//============================================================================
//	MeshRenderBackend classMethods
//============================================================================
namespace {

	bool ResolveMeshPass(const Engine::RenderDrawContext& context,
		Engine::AssetID requestedMaterialID,
		Engine::MaterialSurfaceMode surfaceMode,
		Engine::BackendDrawCommon::ResolvedMaterialPass& outResolved) {

		// 背面法アウトラインの3パスは、元マテリアルと切り離してMeshOutlineデフォルトマテリアルから解決する
		// コンポーネントを追加するだけで任意の既存マテリアルへアウトラインを適用できるようにする
		if (context.passKind == Engine::MaterialPassKind::Outline ||
			context.passKind == Engine::MaterialPassKind::OutlineStencilWrite ||
			context.passKind == Engine::MaterialPassKind::OutlineStencilTest) {

			return Engine::BackendDrawCommon::ResolveMaterialPass(
				context,
				Engine::AssetID{},
				Engine::DefaultMaterialSlot::MeshOutline,
				{ context.passKind },
				outResolved);
		}
		if (context.passKind == Engine::MaterialPassKind::ScreenSpaceOutlineMask ||
			context.passKind == Engine::MaterialPassKind::ScreenSpaceOutlineCoverageMask) {

			const Engine::AssetID materialID = Engine::BuiltinAssets::Materials::ScreenSpaceOutlineMask;
			const Engine::MaterialAsset* material = context.assetLibrary->LoadMaterial(materialID);
			if (!material) {
				return false;
			}
			const Engine::MaterialPassBinding* pass = Engine::FindPass(*material, context.passKind);
			if (!pass) {
				return false;
			}
			outResolved.materialID = materialID;
			outResolved.material = material;
			outResolved.pass = pass;
			return true;
		}
		// 通常描画
		if (context.passKind == Engine::MaterialPassKind::Draw) {
			if (surfaceMode == Engine::MaterialSurfaceMode::Masked &&
				Engine::BackendDrawCommon::ResolveMaterialPass(
					context, requestedMaterialID,
					Engine::DefaultMaterialSlot::Mesh,
					{ Engine::MaterialPassKind::Masked }, outResolved)) {
				return true;
			}
			if (Engine::BackendDrawCommon::ResolveMaterialPass(context, requestedMaterialID,
				Engine::DefaultMaterialSlot::Mesh, { Engine::MaterialPassKind::Draw }, outResolved)) {
				return true;
			}
		} else if (context.passKind == Engine::MaterialPassKind::Transparent) {

			if (Engine::BackendDrawCommon::ResolveMaterialPass(context, requestedMaterialID,
				Engine::DefaultMaterialSlot::Mesh, { Engine::MaterialPassKind::Transparent }, outResolved)) {
				return true;
			}
			return Engine::BackendDrawCommon::ResolveMaterialPass(context, Engine::AssetID{},
				Engine::DefaultMaterialSlot::Mesh, { Engine::MaterialPassKind::Transparent }, outResolved);
		} else {
			// Draw以外のパスは、そのパス種別をそのまま探す
			if (Engine::BackendDrawCommon::ResolveMaterialPass(context, requestedMaterialID,
				Engine::DefaultMaterialSlot::Mesh, { context.passKind }, outResolved)) {
				return true;
			}
			if (context.passKind == Engine::MaterialPassKind::EditorPicking) {
				return Engine::BackendDrawCommon::ResolveMaterialPass(context, Engine::BuiltinAssets::Materials::DefaultMesh,
					Engine::DefaultMaterialSlot::Mesh, { context.passKind }, outResolved);
			}
		}
		return false;
	}
}

void Engine::RuntimeRenderPreloader::PrepareHiddenMeshPipelines(GraphicsCore& graphicsCore, const SceneExecutionContext& scene,
	RenderAssetLibrary& assets, PipelineStateCache& pipelines, MaterialResolver& resolver) {

	RenderDrawContext draw{};
	draw.graphicsCore = &graphicsCore;
	draw.assetDatabase = scene.assetDatabase;
	draw.assetLibrary = &assets;
	draw.pipelineCache = &pipelines;
	draw.materialResolver = &resolver;
	draw.runtimeFeatures = graphicsCore.GetDXObject().GetFeatureController().GetRuntimeFeatures();
	draw.dsvFormat = scene.resources->GetSceneMain()->GetDepthTexture()->GetDSVFormat();
	auto prepare = [&](MeshSubMeshRenderState state) {
		const auto id = resolver.ResolveORDefault(*draw.assetDatabase, state.material, DefaultMaterialSlot::Mesh);
		const auto* material = assets.LoadMaterial(id);
		if (!material) return;
		if (material->renderState.overridesRenderer) state.surfaceMode = material->renderState.surfaceMode;
		const bool transparent = state.surfaceMode == MaterialSurfaceMode::Transparent;
		draw.passKind = transparent ? MaterialPassKind::Transparent : MaterialPassKind::Draw;
		BackendDrawCommon::ResolvedMaterialPass pass;
		if (!ResolveMeshPass(draw, id, state.surfaceMode, pass)) return;
		auto* target = transparent ? scene.resources->GetSceneFinal() : scene.resources->GetSceneMain();
		draw.numRTVFormats = target->GetColorCount();
		for (uint32_t i = 0; i < draw.numRTVFormats; ++i) draw.rtvFormats[i] = target->GetColorTexture(i)->GetFormat();
		BackendDrawCommon::ResolveGraphicsPipeline(draw, *pass.pass, nullptr);
	};
	scene.world->ForEach<MeshRendererComponent>([&](Entity entity, const MeshRendererComponent& renderer) {
		const auto* object = scene.world->TryGetComponent<SceneObjectComponent>(entity);
		const bool hidden = !renderer.visible || (object && !object->activeInHierarchy);
		draw.renderSettings = &renderer.renderSettings;
		const auto subMeshes = GetMeshSubMeshes(std::as_const(*scene.world), entity);
		const auto* profile = MeshDrawPathCommon::FindFoliageProfile(scene.assetDatabase, *scene.world, entity);
		if (subMeshes.empty() && hidden) {
			const AssetID material = renderer.HasSharedMaterial() ? renderer.sharedMaterial :
				(renderer.material || !profile ? renderer.material : profile->material);
			prepare({material, renderer.queue == RenderPhase::Transparent ?
				MaterialSurfaceMode::Transparent : MaterialSurfaceMode::Opaque});
		}
		for (const auto& subMesh : subMeshes) {
			if (hidden || !subMesh.visible) prepare(MeshDrawPathCommon::ResolveSubMeshRenderState(renderer, subMesh, profile));
		}
		if (hidden && scene.world->HasComponent<SkinnedAnimationComponent>(entity)) {
			pipelines.GetORCreate(graphicsCore.GetDXObject(), assets, BuiltinAssets::Pipelines::Skinning,
				PipelineVariantKind::Compute, {}, DXGI_FORMAT_UNKNOWN);
		}
	});
}

bool Engine::MeshRenderBackend::PrepareBatchResources(const RenderDrawContext& context,
	std::span<const RenderItem* const> items, MeshPreparedBatch& outPrepared) {

	if (items.empty()) {
		return false;
	}

	GraphicsCore& graphicsCore = *context.graphicsCore;
	const RenderItem* firstItem = items.front();
	if (!firstItem) {
		return false;
	}

	// 描画に使用するデータを取得
	outPrepared = {};
	outPrepared.items = items;
	outPrepared.batchMesh = MeshDrawPathCommon::ResolveBatchMesh(*context.batch, items);
	const MeshRenderPayload* firstPayload =
		context.batch->GetPayload<MeshRenderPayload>(*firstItem);
	if (!firstPayload) {
		return false;
	}
	outPrepared.subMeshIndex = firstPayload->subMeshIndex;
	outPrepared.subMeshGroupIndex = firstPayload->subMeshGroupIndex;
	// バッチに使用するメッシュがない場合は描画できない
	if (!outPrepared.batchMesh) {
		return false;
	}

	// 既存GPUリソースを取得
	outPrepared.gpuMesh = meshResourceManager_.Find(outPrepared.batchMesh);
	// 未ロードなら読み込み要求して、GPUリソースが利用可能になるまで待つ
	if (!outPrepared.gpuMesh) {

		meshResourceManager_.RequestMesh(*context.assetDatabase, outPrepared.batchMesh);
		outPrepared.gpuMesh = meshResourceManager_.Find(outPrepared.batchMesh);
		if (!outPrepared.gpuMesh) {
			return false;
		}
	}
	if (outPrepared.subMeshIndex != kAllMeshSubMeshes &&
		outPrepared.gpuMesh->subMeshes.size() <= outPrepared.subMeshIndex) {
		return false;
	}

	MeshBatchResources* resources = nullptr;
	bool containsBillboard = false;
	for (const RenderItem* item : outPrepared.items) {
		if (item && RenderBillboard::HasBillboard(*item)) {
			containsBillboard = true;
			break;
		}
	}

	// キャッシュを使用するか
	bool useSkinningCache = outPrepared.gpuMesh->isSkinned && !containsBillboard;
	if (useSkinningCache) {

		// スキニング結果はポーズ世代が変わるまでフレームを跨いで再利用する
		SkinnedBatchCacheKey key{};
		key.world = outPrepared.items.front()->world;
		key.worldLifetime = key.world ? key.world->GetLifetime() : nullptr;
		key.mesh = outPrepared.batchMesh;
		key.hash = BuildBatchHash(outPrepared.items);
		auto it = skinnedBatchCache_.find(key);
		if (it != skinnedBatchCache_.end()) {

			resources = it->second.resources.get();
			resources->UpdateView(*context.view, context.cullingView, context.historyView);
			if (resources->UsesFallbackTexture() ||
				!resources->MatchesBatch(*context.batch, outPrepared.items, *outPrepared.gpuMesh) ||
				!resources->RefreshSkinningPose(*context.batch, outPrepared.items, *outPrepared.gpuMesh)) {

				resources->UploadBatchData(context, *context.batch,
					outPrepared.items, *outPrepared.gpuMesh);
			} else {
				resources->RefreshMaterialParameters();
				if ((resources->ContainsFoliage() && it->second.lastUsedFrame != frameIndex_) || it->second.transformRevision != context.batch->GetSourceTransformRevision()) {
					resources->RefreshBatchTransforms(outPrepared.items);
				}
				resources->UploadCachedBatchData();
			}
			it->second.transformRevision = context.batch->GetSourceTransformRevision();
			it->second.lastUsedFrame = frameIndex_;
		} else {

			SkinnedBatchCacheEntry entry{};
			entry.resources = std::make_unique<MeshBatchResources>();
			entry.resources->Init(graphicsCore);
			entry.resources->UpdateView(*context.view, context.cullingView, context.historyView);
			entry.resources->UploadBatchData(context, *context.batch,
				outPrepared.items, *outPrepared.gpuMesh);
			entry.lastUsedFrame = frameIndex_;
			entry.transformRevision = context.batch->GetSourceTransformRevision();
			resources = entry.resources.get();
			skinnedBatchCache_.emplace(key, std::move(entry));
		}
	} else if (containsBillboard) {

		// BillboardはビューごとにworldMatrixが変わるため、静的/スキニングキャッシュを使い回さない
		MeshBatchResources& acquired = resourcePool_.Acquire(graphicsCore,
			[](MeshBatchResources& resource, GraphicsCore& core) {
				resource.Init(core);
			});
		acquired.UpdateView(*context.view, context.cullingView, context.historyView);
		acquired.UploadBatchData(context, *context.batch, outPrepared.items, *outPrepared.gpuMesh);
		resources = &acquired;
	} else {

		// 静的メッシュはバッチ内容が同じならGPUアップロード済みデータを使い回す
		StaticBatchCacheKey key{};
		key.world = outPrepared.items.front()->world;
		key.mesh = outPrepared.batchMesh;
		key.hash = BuildStaticBatchHash(
			outPrepared.items, *outPrepared.gpuMesh);

		auto it = staticBatchCache_.find(key);
		if (it != staticBatchCache_.end()) {

			resources = it->second.resources.get();
			// SceneView/GameViewで行列が変わるため、キャッシュ済みでもView定数だけ更新する
			resources->UpdateView(*context.view, context.cullingView, context.historyView);
			const uint64_t renderRevision =
				context.batch->GetSourceRenderRevision();
			const uint64_t transformRevision =
				context.batch->GetSourceTransformRevision();
			if (!resources->MatchesBatch(*context.batch, outPrepared.items, *outPrepared.gpuMesh)) {
				resources->UploadBatchData(context, *context.batch, outPrepared.items, *outPrepared.gpuMesh);
				it->second.persistent = !resources->UsesFallbackTexture();
			} else {
				FrameProfiler::GetInstance().AddMeshUpdate(0, 0, 0, 1, 0);
				resources->RefreshMaterialParameters();
				if ((resources->ContainsFoliage() && it->second.lastUsedFrame != frameIndex_) || it->second.renderRevision != renderRevision || it->second.transformRevision != transformRevision) {
					resources->RefreshBatchTransforms(outPrepared.items);
				}
				resources->UploadCachedBatchData();
			}
			it->second.renderRevision = renderRevision;
			it->second.transformRevision = transformRevision;
			it->second.lastUsedFrame = frameIndex_;
		} else {

			StaticBatchCacheEntry entry{};
			entry.resources = std::make_unique<MeshBatchResources>();
			entry.resources->Init(graphicsCore);
			entry.resources->UpdateView(*context.view, context.cullingView, context.historyView);
			entry.resources->UploadBatchData(context, *context.batch, outPrepared.items, *outPrepared.gpuMesh);
			entry.lastUsedFrame = frameIndex_;
			entry.renderRevision =
				context.batch->GetSourceRenderRevision();
			entry.transformRevision =
				context.batch->GetSourceTransformRevision();
			// ErrorTexture使用中のバッチは、本テクスチャ読込後に作り直せるよう永続化しない
			entry.persistent = !entry.resources->UsesFallbackTexture();

			resources = entry.resources.get();
			staticBatchCache_.emplace(key, std::move(entry));
		}
	}

	// インスタンス数を設定
	outPrepared.instanceCount = resources->GetInstanceCount();
	if (outPrepared.instanceCount == 0) {
		return false;
	}
	outPrepared.resources = resources;

	return true;
}

bool Engine::MeshRenderBackend::PrepareBatch(const RenderDrawContext& context,
	std::span<const RenderItem* const> items, MeshPreparedBatch& outPrepared) {

	// 描画に必要なリソースを準備する
	if (!PrepareBatchResources(context, items, outPrepared)) {
		return false;
	}

	// マテリアルパスの解決
	BackendDrawCommon::ResolvedMaterialPass resolvedPass{};
	if (!ResolveMeshPass(context, outPrepared.items.front()->material,
		outPrepared.items.front()->surfaceMode, resolvedPass)) {
		return false;
	}

	const auto* front = outPrepared.items.front();
	bool forceVertex = false;
	if (IsProceduralMeshID(outPrepared.batchMesh)) {
		// ペイントの面番号を生成時のインデックス順に保つ
		forceVertex = std::ranges::any_of(outPrepared.items, [](const RenderItem* item) {
			return item->world && (item->world->HasComponent<MaterialPaintComponent>(item->entity) ||
				HasMaterialPaintPreview(*item->world, item->entity));
		});
		outPrepared.preservePrimitiveOrder = forceVertex;
		SkinnedVertexSource clothSource{};
		if (ResolveClothVertices(*context.graphicsCore, front->world, front->entity, *outPrepared.gpuMesh, clothSource)) {
			outPrepared.clothVertices = clothSource.resource;
			outPrepared.clothVertexDescriptor = clothSource.srvIndex;
			outPrepared.clothRevision = clothSource.poseGeneration;
			forceVertex = true;
		}
	}
	std::optional<RenderDrawContext> vertexContext;
	if (forceVertex && !context.forceVertexMeshVariant) {
		vertexContext = context;
		vertexContext->forceVertexMeshVariant = true;
	}

	// パイプライン取得と同時に解決済みバリアントを受け取り、パイプラインアセットの再ロードとバリアント再解決を避ける
	outPrepared.pipelineState = BackendDrawCommon::ResolveGraphicsPipeline(
		vertexContext ? *vertexContext : context, *resolvedPass.pass, &outPrepared.variant);
	if (!outPrepared.pipelineState) {
		return false;
	}
	// 標準PBRでAlphaClipが必ず通る場合だけ位置専用の既存深度パスを使う
	if (!outPrepared.clothVertices && context.passKind == MaterialPassKind::ZPrepass &&
		outPrepared.items.front()->surfaceMode == MaterialSurfaceMode::Opaque &&
		resolvedPass.materialID == BuiltinAssets::Materials::DefaultMesh &&
		resolvedPass.pass->pipeline == BuiltinAssets::Pipelines::DefaultMeshPBRDepth &&
		!resolvedPass.pass->shaderOverride && !resolvedPass.material->shaderGraph &&
		!resolvedPass.material->renderState.overridesRenderer &&
		outPrepared.resources->HasUnclippedDepth(*resolvedPass.material)) {
		MaterialPassBinding depthPass = *resolvedPass.pass;
		depthPass.pipeline = BuiltinAssets::Pipelines::DefaultMeshZPrepass;
		const PipelineVariantDesc* depthVariant = nullptr;
		const PipelineState* depthPipeline = BackendDrawCommon::ResolveGraphicsPipeline(context, depthPass, &depthVariant);
		// 描画状態を編集したPipelineや生成失敗は元の経路を維持する
		if (depthPipeline && depthVariant && outPrepared.variant &&
			MeshDrawPathCommon::CanUsePositionOnlyDepthPipeline(*outPrepared.variant, *depthVariant)) {
			outPrepared.pipelineState = depthPipeline;
			outPrepared.variant = depthVariant;
		}
	}
	// MaterialParameters cbufferへ詰めるため解決済みマテリアルを保持する
	outPrepared.material = resolvedPass.material;
	if (context.passKind == MaterialPassKind::Outline ||
		context.passKind == MaterialPassKind::OutlineStencilWrite ||
		context.passKind == MaterialPassKind::OutlineStencilTest ||
		context.passKind == MaterialPassKind::ScreenSpaceOutlineMask ||
		context.passKind == MaterialPassKind::ScreenSpaceOutlineCoverageMask) {

		// 専用パスでも元マテリアルの頂点変位を引き継ぎ、輪郭と本体を一致させる
		const MaterialAsset* sourceMaterial =
			context.assetLibrary->LoadMaterial(
				outPrepared.items.front()->material);
		if (sourceMaterial) {
			outPrepared.material = sourceMaterial;
		}
	}
	const auto pipeline = resolvedPass.pass->pipeline;
	const bool builtinGeometry = pipeline == BuiltinAssets::Pipelines::DefaultMesh || pipeline == BuiltinAssets::Pipelines::DefaultMeshMasked ||
		pipeline == BuiltinAssets::Pipelines::DefaultMeshTransparent || pipeline == BuiltinAssets::Pipelines::DefaultMeshPBRDepth ||
		pipeline == BuiltinAssets::Pipelines::DefaultMeshZPrepass;
	outPrepared.boundsKnown = !outPrepared.resources->HasUnboundedFoliageBend() &&
		(outPrepared.material->graphPreservesMeshPosition || (builtinGeometry && !resolvedPass.pass->shaderOverride && !outPrepared.material->shaderGraph));
	outPrepared.maxDisplacement = outPrepared.resources->ResolveMaxDisplacement(outPrepared.material, context);
	if (!std::isfinite(outPrepared.maxDisplacement)) {
		outPrepared.boundsKnown = false;
		outPrepared.maxDisplacement = 0.0f;
	}

	const auto* firstPayload = context.batch->GetPayload<MeshRenderPayload>(*front);
	if (firstPayload->foliageLayer != UINT32_MAX && outPrepared.boundsKnown && !outPrepared.gpuMesh->isSkinned &&
		!outPrepared.resources->HasFoliageLocalTransform() && context.runtimeFeatures.useFrustumCulling &&
		context.cullingView && context.cullingView->valid && context.assetDatabase && front->world) {
		const auto* camera = context.cullingView->FindCamera(RenderCameraDomain::Perspective);
		const auto* foliage = std::as_const(*front->world).TryGetComponent<FoliageRendererComponent>(front->entity);
		const auto* profile = foliageAssets_.Find(*context.assetDatabase, front->foliageProfile);
		if (camera && profile && foliage && firstPayload->foliageLayer < foliage->layers.size()) {
			const auto& mesh = *outPrepared.gpuMesh;
			const float extent = mesh.maxHeight - mesh.minHeight;
			const float wind = std::abs(profile->windStrength) * extent;
			const float contact = foliage->layers[firstPayload->foliageLayer].maxContactOffset;
			const float radius = firstPayload->chunkRadius + firstPayload->maxScale * (mesh.boundsRadius + mesh.boundsCenter.Length() + outPrepared.maxDisplacement) +
				(wind + contact) / (std::max)(profile->stiffness, 0.01f) + std::abs(profile->flutterStrength) * extent;
			const auto& v = camera->matrices.viewProjectionMatrix.m;
			const auto& center = firstPayload->chunkCenter;
			for (int axis = 0; axis < 3; ++axis) {
				for (int side : {-1, 1}) {
					const float w = axis == 2 && side == 1 ? 0.0f : 1.0f;
					const Vector3 normal(v[0][3] * w + side * v[0][axis], v[1][3] * w + side * v[1][axis],
						v[2][3] * w + side * v[2][axis]);
					const float distance = Vector3::Dot(normal, center) + v[3][3] * w + side * v[3][axis];
					if (distance < -radius * normal.Length()) return false;
				}
			}
		}
	}

	// 両面描画やShader差替えに元の背面判定を流用しない
	outPrepared.normalConeAllowed = outPrepared.variant->rasterizer.CullMode == D3D12_CULL_MODE_BACK &&
		!outPrepared.variant->rasterizer.FrontCounterClockwise && !resolvedPass.pass->shaderOverride;
	return true;
}
