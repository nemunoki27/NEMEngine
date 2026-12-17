#include "PrimitiveRenderBackend.h"
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Rendering/DxObject/Core/DxCommand.h>
#include <Engine/Core/Rendering/Pipelines/Bind/RootBindingCommandHelper.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/BackendDrawCommon.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/RenderBillboardUtility.h>
#include <Engine/Core/Rendering/Assets/RenderPipelineAsset.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/Primitive/PrimitiveMeshGenerator.h>
#include <Engine/Core/Rendering/Renderer/Outline/ScreenSpaceOutlineGPUTypes.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/HexTilingComponent.h>
#include <Engine/Core/World/Components/Rendering/MaterialPaintComponent.h>
#include <Engine/Core/Foundation/Math/Matrix4x4.h>

// c++
#include <algorithm>
#include <cstddef>

//============================================================================
//	PrimitiveRenderBackend internal
//============================================================================
namespace {

	// ピクセル側でライティング適用を切り替えるインスタンスフラグ
	constexpr uint32_t kInstanceFlagLighting = 1u << 1;
	constexpr uint32_t kInstanceFlagReceiveShadow = 1u << 2;
	constexpr uint32_t kInstanceFlagReceiveIBL = 1u << 3;
	constexpr uint32_t kInstanceFlagReceiveReflection = 1u << 4;
	constexpr uint32_t kInstanceFlagFlipScreenV = 1u << 5;

	// renderFlagsのうちピクセル側で参照するものをインスタンスフラグへ写す
	uint32_t ToInstanceFlags(
		Engine::MeshRenderFlags renderFlags,
		uint32_t renderingLayerMask) {

		uint32_t flags = 0;
		if (Engine::HasMeshRenderFlag(renderFlags, Engine::MeshRenderFlags::Lighting)) {
			flags |= kInstanceFlagLighting;
		}
		if (Engine::HasMeshRenderFlag(renderFlags, Engine::MeshRenderFlags::ReceiveShadow)) {
			flags |= kInstanceFlagReceiveShadow;
		}
		if (Engine::HasMeshRenderFlag(renderFlags, Engine::MeshRenderFlags::ReceiveIBL)) {
			flags |= kInstanceFlagReceiveIBL;
		}
		if (Engine::HasMeshRenderFlag(renderFlags, Engine::MeshRenderFlags::ReceiveReflection)) {
			flags |= kInstanceFlagReceiveReflection;
		}
		flags |=
			(renderingLayerMask &
				Engine::kRenderingLayerMaskBits) << 8;
		return flags;
	}

	// 描画で渡す定数バッファ
	struct PrimitiveViewConstants {

		Engine::Matrix4x4 viewProjection = Engine::Matrix4x4::Identity();
		Engine::Matrix4x4 unjitteredViewProjection = Engine::Matrix4x4::Identity();
		Engine::Matrix4x4 previousViewProjection = Engine::Matrix4x4::Identity();
		Engine::Vector3 cameraPosition = Engine::Vector3::AnyInit(0.0f);
		uint32_t frameSerial = 0;
		float materialPadding = 0.0f;
		uint32_t unassignedMaterialTextureMask = 0;
		uint32_t useInstanceColor = 0;
		float _viewPad = 0.0f;
		Engine::Vector4 geometryBounds{};
		Engine::Vector4 planarUVBounds{};
	};
	static_assert(offsetof(PrimitiveViewConstants, unassignedMaterialTextureMask) == 212);
	static_assert(sizeof(PrimitiveViewConstants) == 256);
	// MeshShader経路でインデックス数を渡す定数バッファ
	struct PrimitiveMeshConstants {

		uint32_t indexCount = 0;
		uint32_t triangleOffset = 0;
		uint32_t instanceOffset = 0;
		uint32_t pad = 0;
	};

	// MeshShaderの1グループが担当する三角形数
	constexpr uint32_t kMeshGroupTriangles = 32;
	constexpr uint32_t kMaxMeshDispatchGroups =
		D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION;

	bool ResolvePrimitivePass(const Engine::RenderDrawContext& context, Engine::AssetID requestedMaterial,
		bool is2D, Engine::BackendDrawCommon::ResolvedMaterialPass& outResolved) {

		// アウトラインマスクは次元ごとの専用マテリアルから解決する
		if (context.passKind == Engine::MaterialPassKind::ScreenSpaceOutlineMask ||
			context.passKind == Engine::MaterialPassKind::ScreenSpaceOutlineCoverageMask) {
			if (const Engine::MaterialAsset* source =
				context.assetLibrary->LoadMaterial(requestedMaterial)) {

				if (const Engine::MaterialPassBinding* pass =
					Engine::FindPass(*source, context.passKind,
						is2D ? Engine::MaterialPassTarget::Primitive2D : Engine::MaterialPassTarget::Any)) {

					outResolved.materialID = requestedMaterial;
					outResolved.material = source;
					outResolved.pass = pass;
					return true;
				}
			}

			const Engine::AssetID materialID = is2D ?
				Engine::BuiltinAssets::Materials::Primitive2DOutlineMask :
				Engine::BuiltinAssets::Materials::PrimitiveOutlineMask;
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

		// ピッキングは見た目用マテリアルに依存せず、Entity IDを出すBuiltinパスへ固定する
		if (context.passKind == Engine::MaterialPassKind::EditorPicking) {

			const Engine::AssetID materialID =
				is2D ? Engine::BuiltinAssets::Materials::DefaultPrimitive2D : Engine::BuiltinAssets::Materials::DefaultPrimitive;
			const Engine::MaterialAsset* material =
				context.assetLibrary->LoadMaterial(materialID);
			if (!material) {
				return false;
			}
			const Engine::MaterialPassBinding* pass =
				Engine::FindPass(*material,
					Engine::MaterialPassKind::EditorPicking);
			if (!pass) {
				return false;
			}
			outResolved.materialID = materialID;
			outResolved.material = material;
			outResolved.pass = pass;
			return true;
		}
		// 2D描画は正射投影の前方描画専用マテリアルから解決する
		if (is2D) {
			return Engine::BackendDrawCommon::ResolveMaterialPass(context, requestedMaterial,
				Engine::DefaultMaterialSlot::Primitive2D,
				{ Engine::MaterialPassKind::Draw }, outResolved);
		}
		if (context.passKind == Engine::MaterialPassKind::Transparent) {
			if (Engine::BackendDrawCommon::ResolveMaterialPass(context, requestedMaterial,
				Engine::DefaultMaterialSlot::Primitive, { Engine::MaterialPassKind::Transparent }, outResolved)) {
				return true;
			}
			return Engine::BackendDrawCommon::ResolveMaterialPass(context, Engine::AssetID{},
				Engine::DefaultMaterialSlot::Primitive, { Engine::MaterialPassKind::Transparent }, outResolved);
		}
		return Engine::BackendDrawCommon::ResolveMaterialPass(context, requestedMaterial,
			Engine::DefaultMaterialSlot::Primitive, { Engine::MaterialPassKind::Draw }, outResolved);
	}
}

//============================================================================
//	PrimitiveRenderBackend classMethods
//============================================================================
Engine::PrimitiveRenderBackend::~PrimitiveRenderBackend() {

	geometryManager_.Clear();
	resourcePool_.Clear();
}

void Engine::PrimitiveRenderBackend::BeginFrame(GraphicsCore& graphicsCore) {

	if (!geometryManagerInitialized_) {
		geometryManager_.Init(graphicsCore);
		geometryManagerInitialized_ = true;
	}
	geometryManager_.BeginFrame();
	resourcePool_.BeginFrame();
	BeginFrameCommon();
	light2DBindings_.BeginFrame();
}

void Engine::PrimitiveRenderBackend::CollectInstances(const RenderDrawContext& context,
	std::span<const RenderItem* const> items, std::vector<PrimitiveInstanceData>& outInstances,
	const MaterialParameterSet* defaults) const {

	outInstances.clear();
	outInstances.reserve(items.size());
	for (const RenderItem* item : items) {

		const PrimitiveRenderPayload* payload = context.batch->GetPayload<PrimitiveRenderPayload>(*item);
		if (!payload) {
			continue;
		}
		PrimitiveInstanceData instance{};
		// BillboardComponentがあればカメラへ向けたワールド行列に差し替える、影や反射でも常にメインカメラを向く
		const ResolvedRenderView* billboardView = context.billboardView ? context.billboardView : context.view;
		instance.worldMatrix = billboardView ?
			RenderBillboard::ResolveWorldMatrix(*item, *billboardView) : item->worldMatrix;
		instance.previousWorldMatrix = billboardView ?
			instance.worldMatrix : item->previousWorldMatrix;
		instance.motionFrameSerial = billboardView ? 0u : item->motionFrameSerial;
		instance.entityIndex = item->entity.index;
		instance.entityGeneration = item->entity.generation;
		instance.uvMatrix = payload->uvMatrix;
		if (item->world) {
			instance.hexTiling = ResolveHexTiling(*item->world, item->entity);
		}
		if (payload->renderer) {
			MeshRenderFlags renderFlags =
				payload->renderer->renderFlags;
			SetMeshRenderFlag(renderFlags,
				MeshRenderFlags::ReceiveShadow,
				item->receiveShadows);
			instance.flags = ToInstanceFlags(
				renderFlags,
				payload->renderer->renderingLayerMask);
		}
		if (payload->renderer && payload->renderer->receiveDecals && !IsPrimitiveScreen2D(*payload->renderer)) {
			instance.flags |= 1u << 6;
		}
		if (payload->renderer && IsPrimitiveScreen2D(*payload->renderer)) {
			instance.shine = ResolveShineHighlight(context, *item);
		}
		if (payload->renderer) ApplyPrimitiveShapeToInstance(*payload->renderer, instance);
		if (defaults && payload->materialInstance) {
			// 2DではCylinderの上面色を使わないので同じ領域に描画色を格納する
			instance.topColor = ResolveRendererBaseColor(*defaults, *payload->materialInstance);
		}
		if (payload->renderer && payload->renderer->type == PrimitiveType::Plane &&
			IsPrimitiveScreen2D(*payload->renderer)) {

			instance.flags |= kInstanceFlagFlipScreenV;
		}
		if (item->world && item->world->TryGetComponent<MaterialPaintComponent>(item->entity)) instance.flags |= 1u << 7;
		outInstances.emplace_back(instance);
	}
}

bool Engine::PrimitiveRenderBackend::CanBatch(const RenderItem& first, const RenderItem& next,
	const GraphicsRuntimeFeatures& features) const {

	return first.world == next.world && first.sceneInstanceID == next.sceneInstanceID &&
		first.renderingLayerMask == next.renderingLayerMask && BuiltinRenderBackendBase::CanBatch(first, next, features);
}

void Engine::PrimitiveRenderBackend::DrawBatch(const RenderDrawContext& context,
	std::span<const RenderItem* const> items) {

	GraphicsCore& graphicsCore = *context.graphicsCore;
	ID3D12Device* device = graphicsCore.GetDXObject().GetDevice();

	const RenderItem* item = items.front();
	const PrimitiveRenderPayload* payload = context.batch->GetPayload<PrimitiveRenderPayload>(*item);
	if (!payload || !payload->renderer) {
		return;
	}

	// マテリアルパスとパイプラインを解決する、解決バリアントでVS経路かMS経路かを分ける
	const bool is2D = IsPrimitiveScreen2D(*payload->renderer);
	BackendDrawCommon::ResolvedMaterialPass resolvedPass{};
	if (!ResolvePrimitivePass(context, item->material, is2D, resolvedPass)) {
		return;
	}
	const bool isOutlineMask =
		context.passKind == MaterialPassKind::ScreenSpaceOutlineMask ||
		context.passKind == MaterialPassKind::ScreenSpaceOutlineCoverageMask;
	const MaterialAsset* bindingMaterial = resolvedPass.material;
	BackendDrawCommon::ResolvedMaterialPass sourcePass{};
	if (is2D && (isOutlineMask || context.passKind == MaterialPassKind::EditorPicking)) {
		if (!BackendDrawCommon::ResolveMaterialPass(
			context, item->material, DefaultMaterialSlot::Primitive2D,
			{ MaterialPassKind::Draw }, sourcePass)) {
			return;
		}
		bindingMaterial = sourcePass.material;
	}
	const PipelineVariantDesc* variant = nullptr;
	const PipelineState* pipelineState = BackendDrawCommon::ResolveGraphicsPipeline(context, *resolvedPass.pass, &variant);
	if (!pipelineState) {
		return;
	}
	const auto* values = payload->materialInstance;
	const bool useInstanceColor = is2D && bindingMaterial &&
		BackendDrawCommon::SupportsInstanceColor(*pipelineState, items.size(), values);
	if (is2D && !useInstanceColor && BackendDrawCommon::DrawSplitMaterialBatch<PrimitiveRenderPayload>(context, items,
		[&](auto batch) { DrawBatch(context, batch); })) return;
	MaterialParameterSet scratch;
	const auto* parameters = BackendDrawCommon::ResolveBatchParameters(bindingMaterial, values, useInstanceColor, scratch);
	const bool useMeshShader = variant && variant->kind == PipelineVariantKind::GraphicsMesh;

	// 正規化した形状キーから共有ジオメトリを取得する
	const PrimitiveGeometry* geometry = geometryManager_.Resolve(graphicsCore, *payload->renderer, item->world, item->entity);
	if (!geometry || geometry->indexCount == 0 || !geometry->GetVertexResource()) {
		return;
	}

	// バッチのインスタンスデータを集めてアップロードする
	CollectInstances(context, items, instanceScratch_, useInstanceColor ? &bindingMaterial->parameters : nullptr);
	PrimitiveBatchResources& resources = resourcePool_.Acquire(graphicsCore,
		[](PrimitiveBatchResources& resource, GraphicsCore& core) {
			resource.Init(core);
		});
	resources.UploadInstances(instanceScratch_);
	if (resources.GetInstanceCount() == 0) {
		return;
	}

	// viewの定数バッファを確保する
	PrimitiveViewConstants viewConstants{};
	viewConstants.useInstanceColor = useInstanceColor ? 1u : 0u;
	viewConstants.planarUVBounds = geometry->planarUVBounds;
	viewConstants.geometryBounds = {geometry->boundsCenter.x, geometry->boundsCenter.y,
		geometry->boundsCenter.z, geometry->boundsRadius};
	// Border色が混ざるSamplerでは白の定数へ置き換えない
	if (bindingMaterial && variant) {
		const auto sampler = std::find_if(variant->staticSamplers.begin(), variant->staticSamplers.end(), [](const auto& value) {
			return value.ShaderRegister == 0 && value.RegisterSpace == 0;
		});
		if (sampler != variant->staticSamplers.end() &&
			sampler->AddressU != D3D12_TEXTURE_ADDRESS_MODE_BORDER &&
			sampler->AddressV != D3D12_TEXTURE_ADDRESS_MODE_BORDER &&
			sampler->AddressW != D3D12_TEXTURE_ADDRESS_MODE_BORDER) {
			viewConstants.unassignedMaterialTextureMask = MaterialParameterBinder::GetUnassignedTextureMask(
				materialParamBinder_.ResolveTextures(*pipelineState, *bindingMaterial, parameters));
		}
	}
	if (const ResolvedCameraView* camera = context.view->FindCamera(item->cameraDomain); camera && camera->valid) {
		viewConstants.viewProjection = camera->matrices.viewProjectionMatrix;
		viewConstants.unjitteredViewProjection = camera->matrices.unjitteredViewProjectionMatrix;
		// Cameraごとに前frameの行列を保持する
		const uint64_t frameSerial = GraphicsFrameState::GetFrameSerial();
		viewConstants.previousViewProjection = cameraHistory_.Update(
			context.historyView ? *context.historyView : *context.view, item->cameraDomain, frameSerial);
		viewConstants.frameSerial = static_cast<uint32_t>(frameSerial);
		viewConstants.cameraPosition = camera->cameraPos;
	}
	const FrameConstantBufferAllocation viewAlloc =
		constantBufferAllocator_.AllocateAndUpload(context.graphicsCore->GetDXObject().GetResourceRetirement(), device, viewConstants);

	// パイプラインを設定する
	ID3D12GraphicsCommandList6* commandList = BackendDrawCommon::SetupGraphicsPipeline(
		context, *pipelineState, item->blendMode);

	// ルートパラメータをバインドする
	SyncAndBindRegistry(*pipelineState, context, commandList, item->cameraDomain);
	if (perDrawBindCache_.Has(light2DCBVSlot_)) {
		const auto address = light2DBindings_.GetAddress(context, *item, constantBufferAllocator_);
		if (address) RootBindingCommand::SetGraphicsCBV(commandList, perDrawBindCache_.Get(light2DCBVSlot_), address);
	}
	BackendDrawCommon::BindTransparentFog(context, *pipelineState, *item, constantBufferAllocator_, commandList);
	if (perDrawBindCache_.Has(viewCBVSlot_)) {
		RootBindingCommand::SetGraphicsCBV(
			commandList, perDrawBindCache_.Get(viewCBVSlot_), viewAlloc.gpuAddress);
	}
	if (perDrawBindCache_.Has(verticesSRVSlot_)) {
		RootBindingCommand::SetGraphicsSRV(commandList, perDrawBindCache_.Get(verticesSRVSlot_),
			geometry->GetVertexResource()->GetGPUVirtualAddress(), {});
	}
	if (perDrawBindCache_.Has(instancesSRVSlot_)) {
		RootBindingCommand::SetGraphicsSRV(commandList, perDrawBindCache_.Get(instancesSRVSlot_),
			resources.GetInstancesGPUAddress(), {});
	}
	// reflection駆動のマテリアルパラメータとテクスチャ、宣言しないBuiltinは無回帰
	if (bindingMaterial) {
		BindMaterial(context, *pipelineState, *bindingMaterial, parameters, commandList);
	}
	// 選択アウトラインのマスク描画ではStyle IDを渡す、通常描画は宣言が無いので無回帰
	if (perDrawBindCache_.Has(outlineMaskCBVSlot_)) {

		ScreenSpaceOutlineMaskConstants maskConstants{};
		maskConstants.styleID = context.screenSpaceOutlineMaskStyleID;
		maskConstants.restrictSubMeshIndex = context.screenSpaceOutlineMaskRestrictSubMeshIndex;
		maskConstants.alphaSource = context.screenSpaceOutlineMaskAlphaSource;
		maskConstants.alphaThreshold = context.screenSpaceOutlineMaskAlphaThreshold;
		const FrameConstantBufferAllocation maskAlloc =
			constantBufferAllocator_.AllocateAndUpload(context.graphicsCore->GetDXObject().GetResourceRetirement(), device, maskConstants);
		RootBindingCommand::SetGraphicsCBV(
			commandList, perDrawBindCache_.Get(outlineMaskCBVSlot_),
			maskAlloc.gpuAddress);
	}

	if (useMeshShader) {

		// MeshShader経路へインデックスSRVを渡す
		if (perDrawBindCache_.Has(indicesSRVSlot_)) {
			RootBindingCommand::SetGraphicsSRV(commandList, perDrawBindCache_.Get(indicesSRVSlot_),
				geometry->indexSRV.buffer->GetResource()->GetGPUVirtualAddress(), {});
		}
		const uint32_t triangleCount = geometry->indexCount / 3;
		const uint32_t maxTriangles = kMaxMeshDispatchGroups * kMeshGroupTriangles;
		for (uint32_t triangleOffset = 0; triangleOffset < triangleCount; triangleOffset += maxTriangles) {

			const uint32_t dispatchTriangles = std::min(maxTriangles, triangleCount - triangleOffset);
			const uint32_t groupCount =
				(dispatchTriangles + kMeshGroupTriangles - 1) / kMeshGroupTriangles;
			for (uint32_t instanceOffset = 0; instanceOffset < resources.GetInstanceCount();
				instanceOffset += kMaxMeshDispatchGroups) {

				// DispatchMeshの各軸上限内へ分割する
				PrimitiveMeshConstants meshConstants{};
				meshConstants.indexCount = geometry->indexCount;
				meshConstants.triangleOffset = triangleOffset;
				meshConstants.instanceOffset = instanceOffset;
				const FrameConstantBufferAllocation meshAlloc =
					constantBufferAllocator_.AllocateAndUpload(
						context.graphicsCore->GetDXObject().GetResourceRetirement(), device, meshConstants);
				if (perDrawBindCache_.Has(meshConstantsCBVSlot_)) {
					RootBindingCommand::SetGraphicsCBV(
						commandList, perDrawBindCache_.Get(meshConstantsCBVSlot_), meshAlloc.gpuAddress);
				}
				const uint32_t instanceCount =
					std::min(kMaxMeshDispatchGroups, resources.GetInstanceCount() - instanceOffset);
				commandList->DispatchMesh(groupCount, instanceCount, 1);
			}
		}
	} else {

		// VS経路、共有インデックスバッファでインスタンシング描画する
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		const D3D12_INDEX_BUFFER_VIEW indexBufferView = geometry->indexBuffer.GetIndexBufferView();
		commandList->IASetIndexBuffer(&indexBufferView);
		commandList->DrawIndexedInstanced(geometry->indexCount, resources.GetInstanceCount(), 0, 0, 0);
	}
	if (context.vertexCounter) context.vertexCounter->Add(geometry->vertexCount, resources.GetInstanceCount());
}

//============================================================================
//	PrimitiveRenderBackend classMethods
//============================================================================

namespace Engine {

	PrimitiveRenderBackend::PrimitiveRenderBackend() {

		meshConstantsCBVSlot_ = perDrawBindCache_.AddSlot("PrimitiveMeshConstants", ShaderBindingKind::CBV);
		verticesSRVSlot_ = perDrawBindCache_.AddSlot("gVertices", ShaderBindingKind::SRV);
		instancesSRVSlot_ = perDrawBindCache_.AddSlot("gInstances", ShaderBindingKind::SRV);
		indicesSRVSlot_ = perDrawBindCache_.AddSlot("gIndices", ShaderBindingKind::SRV);
		// 選択アウトラインのマスク描画で使うStyle ID
		light2DCBVSlot_ = perDrawBindCache_.AddSlot("SpriteLightConstants", ShaderBindingKind::CBV);
		outlineMaskCBVSlot_ = perDrawBindCache_.AddSlotByRegister(ShaderBindingKind::CBV,
			kScreenSpaceOutlineMaskCBVRegister, kScreenSpaceOutlineMaskCBVSpace);
	}
}
