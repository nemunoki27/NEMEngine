#include "RaytracingSceneBuilder.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/Components/Physics/ClothComponent.h>
#include "RaytracingSceneGeometryUtility.h"
#include <Engine/Core/World/Components/Rendering/HexTilingComponent.h>
#include <Engine/Core/World/Components/Rendering/MaterialPaintComponent.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Primitive/PrimitiveBatchResources.h>
#include <Engine/Core/Rendering/Materials/MaterialRenderPolicy.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Materials/MaterialResolver.h>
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
#include <cstring>
#include <memory>
#include <span>
#include <unordered_set>
#include <variant>

//============================================================================
//	RaytracingSceneBuilder internal
//============================================================================
using namespace Engine::RaytracingSceneGeometryUtility;

void Engine::RaytracingSceneBuilder::BuildPrimitiveInstances(
	std::span<const CollectedPrimitiveInstance> scenePrimitives, SceneBuildWork& work) {

	for (const CollectedPrimitiveInstance& src : scenePrimitives) {

		const PrimitiveRendererComponent& renderer = *src.renderer;
		AssetID materialID = work.materialResolver.ResolveORDefault(
			work.assetDatabase, src.material, DefaultMaterialSlot::Primitive);
		const MaterialAsset* material = work.assetLibrary.LoadMaterial(materialID);
		if (!material) {
			continue;
		}
		const PipelineVariantDesc* pipelineVariant =
			ResolveSurfacePipelineVariant(
				work.assetLibrary, *material, src.surfaceMode, work.runtimeFeatures);
		// 半透明パスがない場合は既定Materialへ戻す
		if (!pipelineVariant &&
			src.surfaceMode == MaterialSurfaceMode::Transparent) {

			materialID = work.materialResolver.ResolveORDefault(
				work.assetDatabase, AssetID{}, DefaultMaterialSlot::Primitive);
			material = work.assetLibrary.LoadMaterial(materialID);
			pipelineVariant = material ?
				ResolveSurfacePipelineVariant(
					work.assetLibrary, *material, src.surfaceMode, work.runtimeFeatures) :
				nullptr;
		}
		if (!material || !pipelineVariant) {
			continue;
		}
		// 反射で参照するCamera出力を保持する
		CollectRenderTextureParameters(material->parameters, work.assetDatabase, work.scene.renderTextureInputs);
		if (src.materialInstance) {
			CollectRenderTextureParameters(*src.materialInstance, work.assetDatabase, work.scene.renderTextureInputs);
		}
		++work.blasGeometryCount;

		PrimitiveGeometry* geometry = work.primitiveGeometryManager->Resolve(work.graphicsCore, renderer, src.world, src.entity);
		if (!geometry) {
			continue;
		}
		// 新規BLASの構築後にTLASも再構築
		const bool wasBuilt = geometry->blas.IsBuilt();
		const bool refit = wasBuilt && !geometry->blasBuilt;
		if (const auto* cloth = FindClothGeometry(renderer, src.world, src.entity)) {
			work.staticScene = false;
			Algorithm::HashCombine(work.geometryContentHash, cloth->revision);
		}
		if (!work.primitiveGeometryManager->EnsureBLAS(work.device, work.commandList, *geometry)) {
			continue;
		}
		if (!wasBuilt) {
			FrameProfiler::GetInstance().AddBLASBuild(1);
			work.requireTLASRebuild = true;
		} else if (refit) {
			FrameProfiler::GetInstance().AddBLASRefit(1);
			work.blasContentsChanged = true;
		} else {

			FrameProfiler::GetInstance().AddBLASSkip(1);
		}

		const uint32_t subMeshDataIndex = static_cast<uint32_t>(work.scene.result.sceneSubMeshScratch_.size());

		MeshSubMeshShaderData subMeshData = work.scene.materialResolver.BuildSubMeshData(
			work.graphicsCore, work.assetDatabase, *material,
			src.materialInstance, src.uvMatrix);
		const MaterialParameterValue* alphaClip = src.materialInstance ? src.materialInstance->Find(MaterialParameterIDs::AlphaClip) : nullptr;
		if (!alphaClip) alphaClip = material->parameters.Find(MaterialParameterIDs::AlphaClip);
		const float threshold = alphaClip && std::holds_alternative<float>(alphaClip->value) ? std::get<float>(alphaClip->value) : 0.5f;
		if (src.world) subMeshData.hexTiling = ResolveHexTiling(*src.world, src.entity);
		subMeshData._materialPad = (static_cast<uint32_t>(src.surfaceMode) << 16u) |
			static_cast<uint32_t>(std::clamp(threshold, 0.0f, 1.0f) * 65535.0f);
		subMeshData.renderGroupIndex = static_cast<uint32_t>(material->renderState.overridesRenderer ?
			material->renderState.blendMode : renderer.blendMode);
		subMeshData.useRasterHitMaterial = !FindPass(*material, MaterialPassKind::RayTracing) &&
			!MaterialRenderPolicy::IsStandardSurface(*material) && src.surfaceMode != MaterialSurfaceMode::Transparent;

		if (renderer.type == PrimitiveType::Ring || renderer.type == PrimitiveType::Cylinder) {

			PrimitiveInstanceData instance{};
			ApplyPrimitiveShapeToInstance(renderer, instance);
			const bool isRing = renderer.type == PrimitiveType::Ring;
			const size_t size = isRing ? sizeof(Vector4) :
				offsetof(PrimitiveInstanceData, flags) - offsetof(PrimitiveInstanceData, shapeParams0);
			static_assert(offsetof(PrimitiveInstanceData, flags) - offsetof(PrimitiveInstanceData, shapeParams0) == 80);
			auto& words = work.scene.result.materialParameterWords_;
			const size_t offset = (words.size() + 3u) & ~size_t(3u);
			words.resize(offset + size / sizeof(uint32_t));
			std::memcpy(words.data() + offset,
				reinterpret_cast<const std::byte*>(&instance) + offsetof(PrimitiveInstanceData, shapeParams0), size);
			subMeshData.primitiveShape = isRing ? 1u : 2u;
			subMeshData.primitiveShapeOffset = static_cast<uint32_t>(offset * sizeof(uint32_t));
		}
		work.scene.result.sceneSubMeshScratch_.emplace_back(subMeshData);

		RaytracingInstanceShaderData instanceShaderData{};
		instanceShaderData.vertexDescriptorIndex = geometry->GetVertexDescriptorIndex();
		instanceShaderData.indexDescriptorIndex = geometry->indexSRV.srvIndex;
		instanceShaderData.vertexOffset = 0;
		// 閉じた不透明な発光箱は受光点を向く面だけを積分できる
		instanceShaderData._pad = renderer.type == PrimitiveType::Cube && MaterialRenderPolicy::IsOpaqueGeometry(material, src.surfaceMode) ? 1u : 0u;
		instanceShaderData.entityIndex = src.entity.index;
		instanceShaderData.entityGeneration = src.entity.generation;
		instanceShaderData.geometryDataOffset =
			static_cast<uint32_t>(work.scene.result.sceneGeometryScratch_.size());
		instanceShaderData.renderFlags = ToRaytracingRenderFlags(
			renderer.renderFlags, renderer.renderingLayerMask);
		const uint32_t shaderInstanceIndex = static_cast<uint32_t>(work.scene.result.sceneInstanceScratch_.size());
		if (src.world && src.world->TryGetComponent<MaterialPaintComponent>(src.entity)) instanceShaderData.renderFlags |= 1u << 7;
		work.scene.result.sceneInstanceScratch_.emplace_back(instanceShaderData);

		const uint32_t pickRecordIndex =
			static_cast<uint32_t>(work.scene.result.scenePickRecords_.size());
		MeshSubMeshPickRecord pickRecord{};
		pickRecord.entity = src.entity;
		pickRecord.subMeshIndex = 0;
		work.scene.result.scenePickRecords_.emplace_back(pickRecord);
		work.scene.result.scenePickRecordOffsets_.emplace_back(pickRecordIndex);

		RaytracingGeometryShaderData geometryData{};
		geometryData.subMeshDataIndex = subMeshDataIndex;
		const auto firstWord = static_cast<uint32_t>(work.scene.result.materialParameterWords_.size());
		AppendHitMaterial(work, material, src.materialInstance, geometryData);
		work.scene.cachedMeshMaterials.push_back({
			.key = {src.world, src.entity}, .material = material->guid,
			.geometry = static_cast<uint32_t>(work.scene.result.sceneGeometryScratch_.size()),
			.indexCount = geometry->indexCount, .wordOffset = firstWord,
			.wordCount = static_cast<uint32_t>(work.scene.result.materialParameterWords_.size()) - firstWord,
			.previewRevision = work.assetLibrary.GetMaterialPreviewRevision(material->guid),
			.primitive = true, .cachedOverrides = src.materialInstance ? *src.materialInstance : MaterialParameterSet{}
		});
		geometryData.pickRecordIndex = pickRecordIndex;
		geometryData.boundsSphere = {geometry->boundsCenter.x, geometry->boundsCenter.y,
			geometry->boundsCenter.z, geometry->boundsRadius};
		work.scene.result.sceneGeometryScratch_.emplace_back(geometryData);
		work.scene.result.sceneGeometryBounds_.push_back({geometry->boundsCenter, geometry->boundsRadius,
			shaderInstanceIndex, renderer.receiveDecals && src.surfaceMode != MaterialSurfaceMode::Transparent,
			geometry->clothVertices != nullptr, GetEmissiveTriangleCount(subMeshData, geometry->indexCount)});

		auto& bounds = work.scene.result.sceneGeometryBounds_.back();
		if (bounds.emissiveTriangleCount) bounds.emitterFaceFlags = ResolveEmitterFaceFlags(pipelineVariant->rasterizer, &renderer.renderSettings);
		if (!MaterialRenderPolicy::IsStandardSurface(*material) || renderer.type == PrimitiveType::Ring ||
			renderer.type == PrimitiveType::Cylinder) {
			work.scene.result.probeReceiversCovered_ = false;
		} else if (!bounds.deformed) {
			bounds.probeBoundsGuaranteed = true;
			bounds.probeBounds = geometryData.boundsSphere;
		}

		RaytracingTLASInstance instance{};
		instance.blas = geometry->blas.GetResource();
		instance.instanceID = shaderInstanceIndex;
		instance.hitGroupIndex = instanceShaderData.geometryDataOffset;
		// CastShadow/CastReflectionに応じて影レイと反射レイの当たり判定を分ける
		instance.mask = kRaytracingMaskAlwaysHit;
		if (src.castShadows) {
			instance.mask |= kRaytracingMaskShadowCaster;
		}
		if (HasMeshRenderFlag(renderer.renderFlags, MeshRenderFlags::CastReflection)) {
			instance.mask |= kRaytracingMaskReflectionCaster;
		}
		instance.flags = ToRaytracingCullFlags(pipelineVariant->rasterizer, true);
		// 共有形状でも切り抜きと半透明はInstanceごとに候補判定する
		if (!MaterialRenderPolicy::IsOpaqueGeometry(material, src.surfaceMode)) {
			instance.flags |= D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE;
		}
		instance.worldMatrix = src.worldMatrix;
		work.tlasInstances.emplace_back(instance);
		work.tlasEntityKeys.emplace_back(SceneEntityKey{ .world = src.world, .entity = src.entity, });
	}
}
