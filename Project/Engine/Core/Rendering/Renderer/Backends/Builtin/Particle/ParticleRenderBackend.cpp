#include "ParticleRenderBackend.h"
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>

//============================================================================
//	include
//============================================================================
#include "ParticleDrawPreparation.h"
#include "ParticleDrawConstants.h"
#include "ParticleRenderDataUtility.h"
#include "ParticleTrailDataBuilder.h"

#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Pipelines/Bind/RootBindingCommandHelper.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/RenderBillboardUtility.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/Particle/ParticleSystemSettings.h>
#include <Engine/Core/Rendering/Particle/Structures/ParticleMaterialCompatibility.h>
#include <Engine/Core/Rendering/Particle/Parametric/ParticleParametricShapeRegistry.h>
#include <Engine/Core/Rendering/Primitive/PrimitiveMeshGenerator.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/World/Components/Rendering/ParticleSystemComponent.h>
#include <Engine/Core/World/Components/Rendering/TrailRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/BeamRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/UVTransformComponent.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/BillboardComponent.h>
#include <Engine/Core/Foundation/Math/Math.h>

// c++
#include <algorithm>
#include <unordered_map>

//============================================================================
//	ParticleRenderBackend internal
//============================================================================
using namespace Engine::ParticleDrawPreparation;

namespace {

	// 形状アニメーションを登録済みの生成経路へ渡す
	const Engine::IParticleParametricShape* ResolveParametricShape(
		const Engine::ParticleRenderSettings& settings) {

		if (!settings.shapeOverLifetime || settings.model) {
			return nullptr;
		}
		return Engine::ParticleParametricShapeRegistry::GetInstance().Find(settings.shape);
	}
}

//============================================================================
//	ParticleRenderBackend classMethods
//============================================================================
Engine::ParticleRenderBackend::~ParticleRenderBackend() {

	geometryManager_.Clear();
	meshResourceManager_.Finalize();
	resourcePool_.Clear();
}

void Engine::ParticleRenderBackend::PreloadMeshes(GraphicsCore& graphicsCore,
	AssetDatabase& assetDatabase, std::span<const AssetID> meshAssets) {

	if (!meshManagerInitialized_) {
		meshResourceManager_.Init(graphicsCore);
		meshManagerInitialized_ = true;
	}
	for (const AssetID& meshAssetID : meshAssets) {
		meshResourceManager_.RequestMesh(assetDatabase, meshAssetID);
	}
	meshResourceManager_.WaitAll();
}

void Engine::ParticleRenderBackend::RequestMeshReload(AssetID meshAssetID) {

	if (!meshManagerInitialized_ || !meshAssetID) {
		return;
	}
	meshResourceManager_.RequestReload(meshAssetID);
}

void Engine::ParticleRenderBackend::BeginFrame(GraphicsCore& graphicsCore) {

	if (!geometryManagerInitialized_) {
		geometryManager_.Init(graphicsCore);
		geometryManagerInitialized_ = true;
	}
	if (!meshManagerInitialized_) {
		meshResourceManager_.Init(graphicsCore);
		meshManagerInitialized_ = true;
	}
	geometryManager_.BeginFrame();
	meshResourceManager_.BeginFrame(graphicsCore);
	resourcePool_.BeginFrame();
	BeginFrameCommon();
	materialCurveCache_.BeginFrame();
	materialCurveUpload_.BeginFrame();
}

void Engine::ParticleRenderBackend::DrawTrails(const RenderDrawContext& context, const RenderItem* item,
	std::span<const RenderItem* const> items,
	const BackendDrawCommon::ResolvedMaterialPass& resolvedPass, ParticleBatchResources& resources,
	const TrailRendererRecord* trail, const BeamRendererRecord* beam) {

	GraphicsCore& graphicsCore = *context.graphicsCore;
	ID3D12Device* device = graphicsCore.GetDXObject().GetDevice();

	// トレイルVSまたはMSとMaterialのPS、描画状態を合成する
	const PipelineVariantKind desiredKind = context.runtimeFeatures.useMeshShader && !context.forceVertexMeshVariant ?
		PipelineVariantKind::GraphicsMesh : PipelineVariantKind::GraphicsVertex;
	const PipelineVariantDesc* variant = nullptr;
	const auto* payload = context.batch->GetPayload<ParticleRenderPayload>(*item);
	const auto* emitter = payload ? ResolveParticleRenderEmitter(*item, *payload) : nullptr;
	const bool is2D = item->cameraDomain == RenderCameraDomain::Orthographic;
	const AssetID geometry = is2D ? BuiltinAssets::Pipelines::ParticleTrail2D : BuiltinAssets::Pipelines::ParticleTrail;
	MaterialPassBinding pass = *resolvedPass.pass;
	const MaterialParameterSet* instance = trail ? &trail->propertyBlock.Resolve(trail->settings.materialInstance) :
		(beam ? &beam->propertyBlock.Resolve(beam->settings.materialInstance) : nullptr);
	if (instance && pass.pipeline == BuiltinAssets::Pipelines::ParticleTrail) pass.pipeline = geometry;
	const PipelineState* pipelineState = BackendDrawCommon::ResolveComposedGraphicsPipeline(
		context, pass, geometry, desiredKind, &variant);
	if (!pipelineState) {
		return;
	}
	const auto resolveTexture = [&context](MaterialParameterSemantic semantic,
		const AssetID& textureAssetID) {
		return BackendDrawCommon::ResolveMaterialTextureIndex(
			context, semantic, textureAssetID);
	};
	const MaterialParameterSet* parameters = &resolvedPass.material->parameters;
	MaterialParameterSet mergedParameters{};
	if (instance && !instance->empty()) {
		mergedParameters = *parameters;
		mergedParameters.MergeFrom(*instance);
		parameters = &mergedParameters;
	}
	const ParticleCustomParameterLayout customLayout = BuildParticleCustomParameterLayout(
		pipelineState->GetGraphicsReflection(), parameters, resolveTexture);
	if (trail) ParticleTrailDataBuilder::Build(*trail, item->blendMode, customLayout, trailDataScratch_);
	else if (beam) {
		const auto* uv = item->world->TryGetComponent<UVTransformComponent>(item->entity);
		ParticleTrailDataBuilder::Build(*beam, item->blendMode, uv ? uv->uvMatrix : Matrix4x4::Identity(), customLayout, trailDataScratch_);
	} else ParticleTrailDataBuilder::Build(context, items, customLayout, trailDataScratch_);
	resources.UploadTrailGeometry(trailDataScratch_);
	if (resources.GetTrailSegmentCount() == 0) {
		return;
	}
	resources.UploadTrailMaterials(trailDataScratch_.materials);
	resources.UploadTrailCustomParameters(trailDataScratch_.customParameters);

	// viewの定数バッファを確保する
	ParticleViewConstants viewConstants{};
	if (const ResolvedCameraView* camera = context.view->FindCamera(item->cameraDomain); camera && camera->valid) {
		viewConstants.viewProjection = camera->matrices.viewProjectionMatrix;
		viewConstants.cameraPosition = camera->cameraPos;
		viewConstants.cameraForward = camera->forward;
		viewConstants.orthographic = camera->projectionMode == ResolvedProjectionMode::Orthographic ? 1.0f : 0.0f;
	}
	const FrameConstantBufferAllocation viewAlloc =
		constantBufferAllocator_.AllocateAndUpload(
			context.graphicsCore->GetDXObject().GetResourceRetirement(),
			device, viewConstants);
	ParticleTrailConstants trailConstants{};
	trailConstants.segmentCount = resources.GetTrailSegmentCount();
	const FrameConstantBufferAllocation trailAlloc =
		constantBufferAllocator_.AllocateAndUpload(context.graphicsCore->GetDXObject().GetResourceRetirement(), device, trailConstants);

	ID3D12GraphicsCommandList6* commandList = BackendDrawCommon::SetupGraphicsPipeline(
		context, *pipelineState, item->blendMode);

	SyncAndBindRegistry(*pipelineState, context, commandList, item->cameraDomain);
	BackendDrawCommon::BindTransparentFog(context, *pipelineState, *item, constantBufferAllocator_, commandList);
	if (perDrawBindCache_.Has(viewCBVSlot_)) {
		RootBindingCommand::SetGraphicsCBV(commandList, perDrawBindCache_.Get(viewCBVSlot_), viewAlloc.gpuAddress);
	}
	if (perDrawBindCache_.Has(trailConstantsCBVSlot_)) {
		RootBindingCommand::SetGraphicsCBV(commandList, perDrawBindCache_.Get(trailConstantsCBVSlot_),
			trailAlloc.gpuAddress);
	}
	if (perDrawBindCache_.Has(trailPointsSRVSlot_)) {
		RootBindingCommand::SetGraphicsSRV(commandList, perDrawBindCache_.Get(trailPointsSRVSlot_),
			resources.GetTrailPointsGPUAddress(), {});
	}
	if (perDrawBindCache_.Has(trailSegmentsSRVSlot_)) {
		RootBindingCommand::SetGraphicsSRV(commandList, perDrawBindCache_.Get(trailSegmentsSRVSlot_),
			resources.GetTrailSegmentsGPUAddress(), {});
	}
	if (perDrawBindCache_.Has(materialsSRVSlot_)) {
		RootBindingCommand::SetGraphicsSRV(commandList, perDrawBindCache_.Get(materialsSRVSlot_),
			resources.GetTrailMaterialsGPUAddress(), {});
	}
	if (perDrawBindCache_.Has(customParametersSRVSlot_) && resources.GetTrailCustomParametersGPUAddress() != 0) {
		RootBindingCommand::SetGraphicsSRV(commandList, perDrawBindCache_.Get(customParametersSRVSlot_),
			resources.GetTrailCustomParametersGPUAddress(), {});
	}
	if (resolvedPass.material) {

		MaterialParameterSet trailInstance{};
		if (emitter) {
			BuildPhaseMaterialInstance(
				emitter->renderSettings.trail.materialSettings,
				trailInstance);
		}
		if (emitter) {
			if (const auto* runtime = TryGetParticleSystemRuntime(std::as_const(*item->world), item->entity)) {
				if (!runtime->materialPropertyBlock.empty()) trailInstance.MergeFrom(runtime->materialPropertyBlock);
			}
		}
		BindMaterial(context, *pipelineState, *resolvedPass.material,
			instance ? instance : (trailInstance.empty() ? nullptr : &trailInstance),
			commandList);
	}

	if (context.vertexCounter) context.vertexCounter->Add(4, resources.GetTrailSegmentCount());
	if (variant && variant->kind == PipelineVariantKind::GraphicsMesh) {

		// 点列から1グループ32セグメントずつGPUでリボンへ展開する
		const uint32_t groupCount =
			(resources.GetTrailSegmentCount() + kParticleTrailMeshGroupSegments - 1) /
			kParticleTrailMeshGroupSegments;
		commandList->DispatchMesh(groupCount, 1, 1);
		return;
	}

	// 非MS環境は1セグメントを1インスタンスとしてVSで展開する
	commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	commandList->DrawInstanced(6, resources.GetTrailSegmentCount(), 0, 0);
}

void Engine::ParticleRenderBackend::DrawBatch(const RenderDrawContext& context,
	std::span<const RenderItem* const> items) {

	GraphicsCore& graphicsCore = *context.graphicsCore;

	const RenderItem* item = items.front();
	const ParticleRenderPayload* payload = context.batch->GetPayload<ParticleRenderPayload>(*item);
	if (payload && payload->source != ParticleRenderSource::Emitter) {

		const ECSWorld& world = *item->world;
		const auto* trail = payload->source == ParticleRenderSource::Trail ? TryGetTrailRenderer(world, item->entity) : nullptr;
		const auto* beam = payload->source == ParticleRenderSource::Beam ? TryGetBeamRenderer(world, item->entity) : nullptr;
		if ((!trail || trail->runtime.points.size() < 2) && (!beam || beam->runtime.points.size() < 2)) return;
		const auto resolvePass = [&](AssetID id, BackendDrawCommon::ResolvedMaterialPass& resolved) {

			const MaterialAsset* material = context.assetLibrary->LoadMaterial(id);
			if (!material) return false;
			const auto* pass = BackendDrawCommon::FindFirstPass(*material,
				{ context.passKind, MaterialPassKind::Transparent, MaterialPassKind::Draw });
			if (!pass || !IsTrailMaterialPass(*material, *pass)) return false;
			resolved = { id, material, pass };
			return true;
		};
		BackendDrawCommon::ResolvedMaterialPass pass{};
		if ((!item->material || !resolvePass(item->material, pass)) &&
			!resolvePass(beam ? BuiltinAssets::Materials::DefaultBeam : BuiltinAssets::Materials::DefaultTrail, pass)) return;
		auto& resources = resourcePool_.Acquire(graphicsCore,
			[](ParticleBatchResources& resource, GraphicsCore& core) { resource.Init(core); });
		DrawTrails(context, item, items, pass, resources, trail, beam);
		return;
	}
	const ParticleEmitterRuntime* group = payload ?
		ResolveParticleRenderEmitter(*item, *payload) : nullptr;
	if (group && group->gpu) {
		DrawGPU(context, *item, *group);
		return;
	}
	if (!group || (group->particles.empty() && group->trails.empty())) {
		return;
	}
	const ParticleRenderSettings& settings = group->renderSettings;

	const bool is2D = settings.space == PrimitiveRenderSpace::Screen2D;
	ParticleBatchResources& resources = resourcePool_.Acquire(graphicsCore,
		[](ParticleBatchResources& resource, GraphicsCore& core) {
			resource.Init(core);
		});

	// 元形状を描画する場合のみフェーズごとのインスタンスデータを構築する
	if ((!settings.trail.enabled || settings.trail.drawSource) && !group->particles.empty()) {

		const size_t phaseCount = (std::max)((std::max)(settings.phaseMaterials.size(),
			settings.phaseMaterialSettings.size()), static_cast<size_t>(1));
		std::vector<BackendDrawCommon::ResolvedMaterialPass> phasePasses(phaseCount);
		std::vector<ParticleCustomParameterLayout> customLayouts(phaseCount);
		const auto resolveTexture = [&context](MaterialParameterSemantic semantic,
			const AssetID& textureAssetID) {
			return BackendDrawCommon::ResolveMaterialTextureIndex(
				context, semantic, textureAssetID);
		};
		for (size_t phaseIndex = 0; phaseIndex < phaseCount; ++phaseIndex) {

			const AssetID phaseMaterial =
				(phaseIndex < settings.phaseMaterials.size() && settings.phaseMaterials[phaseIndex]) ?
				settings.phaseMaterials[phaseIndex] : settings.material;
			if (!ResolveParticlePass(context, phaseMaterial, is2D, phasePasses[phaseIndex])) {
				continue;
			}
			const PipelineState* reflectionPipeline = BackendDrawCommon::ResolveGraphicsPipeline(
				context, *phasePasses[phaseIndex].pass);
			if (reflectionPipeline) {
				customLayouts[phaseIndex] = BuildParticleCustomParameterLayout(
					reflectionPipeline->GetGraphicsReflection(),
					phasePasses[phaseIndex].material ?
						&phasePasses[phaseIndex].material->parameters : nullptr,
					resolveTexture);
			}
		}

		// バッチのインスタンスデータをフェーズごとに集めてアップロードする
		std::vector<ParticleDrawInstanceData> instances;
		std::vector<uint32_t> phaseCounts;
		std::vector<uint8_t> customParameters;
		std::vector<uint32_t> customOffsets;
		CollectParticleInstances(context, items, customLayouts, instances, phaseCounts, customParameters, customOffsets);
		resources.UploadInstances(instances);
		resources.UploadCustomParameters(customParameters);

		// viewの定数バッファを確保する
		ID3D12Device* device = graphicsCore.GetDXObject().GetDevice();
		ParticleViewConstants viewConstants{};
		if (settings.model) {
			if (const auto* mesh = ResolveModelMesh(context, settings.model)) {
				viewConstants.geometryBounds = {mesh->boundsCenter.x, mesh->boundsCenter.y, mesh->boundsCenter.z, mesh->boundsRadius};
			}
		} else if (const auto* geometry = geometryManager_.GetOrCreate(graphicsCore, MakeShapeComponent(settings))) {
			viewConstants.geometryBounds = {geometry->boundsCenter.x, geometry->boundsCenter.y,
				geometry->boundsCenter.z, geometry->boundsRadius};
		}
		viewConstants.geometryMode = settings.shapeOverLifetime && !settings.model ?
			(settings.shape == PrimitiveType::Ring ? 1.0f : settings.shape == PrimitiveType::Cylinder ? 2.0f : 0.0f) : 0.0f;
		if (const ResolvedCameraView* camera = context.view->FindCamera(item->cameraDomain); camera && camera->valid) {
			viewConstants.viewProjection = camera->matrices.viewProjectionMatrix;
			viewConstants.cameraPosition = camera->cameraPos;
			viewConstants.cameraForward = camera->forward;
			viewConstants.orthographic = camera->projectionMode == ResolvedProjectionMode::Orthographic ? 1.0f : 0.0f;
		}
		const FrameConstantBufferAllocation viewAlloc =
			constantBufferAllocator_.AllocateAndUpload(context.graphicsCore->GetDXObject().GetResourceRetirement(), device, viewConstants);

		// フェーズごとにマテリアルを解決して連続範囲を描画する、未設定はエフェクト共通へ落とす
		// 形状アニメはパラメトリックMS、Model粒子はメッシュ、他は共有ジオメトリで描画する
		const IParticleParametricShape* parametric = ResolveParametricShape(settings);
		uint32_t instanceOffset = 0;
		for (size_t phaseIndex = 0; phaseIndex < phaseCounts.size(); ++phaseIndex) {

			const uint32_t instanceCount = phaseCounts[phaseIndex];
			if (instanceCount == 0) {
				continue;
			}
			const BackendDrawCommon::ResolvedMaterialPass& phasePass = phasePasses[phaseIndex];
			if (!phasePass.pass || !phasePass.material) {

				instanceOffset += instanceCount;
				continue;
			}
			MaterialParameterSet phaseInstance{};
			BuildPhaseMaterialInstance(
				GetPhaseMaterialSettings(settings, phaseIndex),
				phaseInstance);
			if (const auto* runtime = TryGetParticleSystemRuntime(std::as_const(*item->world), item->entity)) {
				if (!runtime->materialPropertyBlock.empty()) phaseInstance.MergeFrom(runtime->materialPropertyBlock);
			}
			const MaterialParameterSet* phaseInstancePtr =
				phaseInstance.empty() ? nullptr : &phaseInstance;
			const D3D12_GPU_VIRTUAL_ADDRESS geometryAddress = resources.GetGeometryGPUAddress() +
				static_cast<uint64_t>(instanceOffset) * sizeof(ParticleGeometryData);
			const D3D12_GPU_VIRTUAL_ADDRESS materialsAddress = resources.GetMaterialsGPUAddress() +
				static_cast<uint64_t>(instanceOffset) * sizeof(ParticleMaterialData);
			const D3D12_GPU_VIRTUAL_ADDRESS customParametersAddress =
				customLayouts[phaseIndex].stride == 0 ? 0 :
				resources.GetCustomParametersGPUAddress() + customOffsets[phaseIndex];

			bool drawn = false;
			if (parametric) {
				drawn = DrawParametricShapePath(context, item, *parametric, settings, phasePass,
					phaseInstancePtr, geometryAddress, materialsAddress, customParametersAddress,
					instanceCount, viewAlloc.gpuAddress);
			}
			if (!drawn && settings.model) {
				drawn = DrawModelMeshPath(context, item, settings, phasePass,
					phaseInstancePtr, geometryAddress, materialsAddress, customParametersAddress,
					instanceCount, viewAlloc.gpuAddress);
			}
			if (!drawn) {
				DrawSharedGeometryPath(context, item, settings, phasePass,
					phaseInstancePtr, geometryAddress, materialsAddress, customParametersAddress,
					instanceCount, viewAlloc.gpuAddress);
			}
			instanceOffset += instanceCount;
		}
	}

	// 専用マテリアルがなければ粒子と同じものを使う
	if (settings.trail.enabled) {

		const AssetID trailMaterial = settings.trail.material ? settings.trail.material : settings.material;
		BackendDrawCommon::ResolvedMaterialPass trailPass{};
		if (ResolveParticlePass(context, trailMaterial, is2D, trailPass)) {

			DrawTrails(context, item, items, trailPass, resources);
		}
	}
}

//============================================================================
//	ParticleRenderBackend classMethods
//============================================================================

namespace Engine {

	ParticleRenderBackend::ParticleRenderBackend() {

		shapeConstantsCBVSlot_ = perDrawBindCache_.AddSlot("ParticleShapeConstants", ShaderBindingKind::CBV);
		trailConstantsCBVSlot_ = perDrawBindCache_.AddSlot("ParticleTrailConstants", ShaderBindingKind::CBV);
		verticesSRVSlot_ = perDrawBindCache_.AddSlot("gVertices", ShaderBindingKind::SRV);
		geometrySRVSlot_ = perDrawBindCache_.AddSlot("gParticleGeometry", ShaderBindingKind::SRV);
		materialsSRVSlot_ = perDrawBindCache_.AddSlot("gParticleMaterials", ShaderBindingKind::SRV);
		customParametersSRVSlot_ = perDrawBindCache_.AddSlot("gParticleCustomParameters", ShaderBindingKind::SRV);
		trailPointsSRVSlot_ = perDrawBindCache_.AddSlot("gTrailPoints", ShaderBindingKind::SRV);
		trailSegmentsSRVSlot_ = perDrawBindCache_.AddSlot("gTrailSegments", ShaderBindingKind::SRV);
	}
}
