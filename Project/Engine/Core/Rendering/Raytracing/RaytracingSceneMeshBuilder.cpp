#include "RaytracingSceneBuilder.h"
#include <Engine/Core/Rendering/Meshes/MeshSubMeshAuthoring.h>

//============================================================================
//	include
//============================================================================
#include "RaytracingSceneGeometryUtility.h"
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Rendering/DxObject/Buffers/DxRWStructuredBuffer.h>
#include <Engine/Core/Rendering/Pipelines/Bind/RootBindingCommandHelper.h>
#include <Engine/Core/Rendering/Pipelines/PipelineStateCache.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshBatchTypes.h>
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>
#include <Engine/Core/World/Components/Rendering/HexTilingComponent.h>
#include <Engine/Core/World/Components/Rendering/MaterialPaintComponent.h>
#include <Engine/Core/Rendering/Materials/MaterialRenderPolicy.h>
#include <Engine/Core/Rendering/Materials/MaterialResolver.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Materials/MaterialParameter.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshDrawPathCommon.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshRenderBackend.h>

#include <Engine/Core/Rendering/Meshes/Utility/MeshNormalMatrixUtility.h>
#include <Engine/Core/Rendering/Meshes/Utility/MeshBoundsUtility.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>

// c++
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <span>
#include <variant>

//============================================================================
//	RaytracingSceneBuilder internal
//============================================================================
using namespace Engine::RaytracingSceneGeometryUtility;

namespace {
	constexpr uint32_t kMaxConsecutiveBLASRefits = 240;
}

struct Engine::FoliageVertexBuffer {
	StructuredRWBuffer<MeshVertex> vertices{"gBentVertices"};
	uint64_t lastFrame = UINT64_MAX;
};

bool Engine::RaytracingSceneBuilder::DeformFoliage(const CollectedMeshInstance& src, const MeshGPUResource& mesh,
	SceneBuildWork& work, SkinnedVertexSource& source) {

	const auto* profile = foliageAssets_.Find(work.assetDatabase, src.foliageProfile);
	const auto* motion = std::as_const(*src.world).TryGetComponent<FoliageMotionComponent>(src.entity);
	if (!profile || !motion || mesh.maxHeight <= mesh.minHeight) return false;
	auto& platform = work.graphicsCore.GetDXObject();
	const auto* pipeline = work.pipelines.GetORCreate(platform, work.assetLibrary, BuiltinAssets::Pipelines::FoliageDeform,
		PipelineVariantKind::Compute, {}, DXGI_FORMAT_UNKNOWN);
	if (!pipeline || !pipeline->GetComputePipeline()) return false;
	DynamicBLASKey key{};
	key.world = src.world;
	key.worldLifetime = src.world->GetLifetime();
	key.entity = src.entity;
	key.meshAssetID = src.meshAssetID;
	key.reloadGeneration = mesh.reloadGeneration;
	auto& output = blasCache_.dynamicBlases_[key].foliage;
	if (!output) {
		output = std::make_shared<FoliageVertexBuffer>();
		output->vertices.Init(work.device, &work.graphicsCore.GetSRVDescriptor());
		output->vertices.EnsureCapacity(mesh.vertexCount);
	}
	const auto frame = GraphicsFrameState::GetFrameSerial();
	if (output->lastFrame != frame) {
		MeshInstanceData instance{};
		instance.worldMatrix = src.worldMatrix;
		instance.normalMatrix = BuildSafeMeshNormalMatrix(src.worldMatrix).matrix;
		SetFoliageShape(instance, *profile, mesh);
		const auto& bend = motion->bend;
		instance.foliageWind = Vector4(bend.wind.x, bend.wind.y, bend.wind.z, bend.time);
		instance.foliageContact = Vector4(bend.contact.x, bend.contact.y, bend.contact.z, 0.0f);
		const auto subMeshes = GetMeshSubMeshes(std::as_const(*src.world), src.entity);
		std::vector<MeshSubMeshShaderData> data(mesh.subMeshes.size());
		for (uint32_t i = 0; i < data.size(); ++i) {
			data[i]._materialPad = static_cast<uint32_t>(ResolveFoliageRole(*profile, i));
			if (i < subMeshes.size()) {
				data[i].localMatrix = MeshSubMeshRuntime::BuildRenderLocalMatrix(subMeshes[i]);
				data[i].localNormalMatrix = BuildSafeMeshNormalMatrix(data[i].localMatrix).matrix;
			}
		}
		auto& commands = *platform.GetDxCommand();
		auto& retirement = platform.GetResourceRetirement();
		auto* list = work.commandList;
		list->SetComputeRootSignature(pipeline->GetRootSignature());
		list->SetPipelineState(pipeline->GetComputePipeline());
		const auto srv = [&](const char* name, D3D12_GPU_VIRTUAL_ADDRESS address) {
			RootBindingCommand::SetComputeSRV(list, pipeline->FindBindingByName(name, ShaderBindingKind::SRV), address);
		};
		RootBindingCommand::SetComputeCBV(list, pipeline->FindBindingByName("FoliageDispatch", ShaderBindingKind::CBV),
			foliageUploads_.AllocateAndUpload(retirement, work.device, mesh.vertexCount).gpuAddress);
		srv("gFoliageInstance", foliageUploads_.AllocateAndUpload(retirement, work.device, instance).gpuAddress);
		srv("gRestVertices", mesh.vertexSRV.buffer->GetResource()->GetGPUVirtualAddress());
		srv("gVertexSubMeshes", mesh.vertexSubMeshIndexSRV.buffer->GetResource()->GetGPUVirtualAddress());
		srv("gFoliageMasks", mesh.vertexColorSRV.buffer->GetResource()->GetGPUVirtualAddress());
		srv("gFoliageSubMeshes", foliageUploads_.AllocateAndUploadBytes(retirement, work.device,
			{reinterpret_cast<const uint8_t*>(data.data()), data.size() * sizeof(data.front())}).gpuAddress);
		auto& vertices = output->vertices;
		vertices.Transition(commands, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		RootBindingCommand::SetComputeUAV(list, pipeline->FindBindingByName("gBentVertices", ShaderBindingKind::UAV),
			vertices.GetGPUAddress(), vertices.GetUAVGPUHandle());
		list->Dispatch((mesh.vertexCount + 63) / 64, 1, 1);
		vertices.Transition(commands, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		output->lastFrame = frame;
	}
	source.resource = output->vertices.GetResource();
	source.gpuAddress = output->vertices.GetGPUAddress();
	source.srvIndex = output->vertices.GetSRVIndex();
	source.poseGeneration = frame;
	source.bufferGeneration = mesh.reloadGeneration;
	return true;
}

void Engine::RaytracingSceneBuilder::BuildMeshInstances(
	std::span<const CollectedMeshInstance> sceneMeshes, SceneBuildWork& work) {

	for (const CollectedMeshInstance& src : sceneMeshes) {

		// メッシュリソースを取得
		const MeshGPUResource* meshResource = work.meshBackend->FindMeshResource(src.meshAssetID);
		if (!meshResource) {
			continue;
		}
		if (!meshResource->vertexSRV.buffer || !meshResource->indexSRV.buffer) {
			continue;
		}
		if (meshResource->subMeshes.empty()) {
			continue;
		}
		// TLASが参照する頂点とIndexの所有を保持する
		work.scene.buildingMeshOwnerships.push_back(meshResource->ownership);
		const auto* profile = src.foliageProfile ? foliageAssets_.Find(work.assetDatabase, src.foliageProfile) : nullptr;
		std::span<const SubMeshMaterial> subMeshes = !src.placed && src.world ?
			GetMeshSubMeshes(std::as_const(*src.world), src.entity) : std::span<const SubMeshMaterial>{};
		if (subMeshes.empty() && (src.placed || profile)) {
			subMeshes = MeshSubMeshAuthoring::GetImportedMaterials(work.assetDatabase, *meshResource);
		}
		uint32_t visibleSubMeshCount = 0;
		for (uint32_t index = 0; index < static_cast<uint32_t>(meshResource->subMeshes.size()); ++index) {

			if (subMeshes.size() <= index || subMeshes[index].visible) {
				++visibleSubMeshCount;
			}
		}
		if (visibleSubMeshCount == 0) {
			continue;
		}
		work.staticScene = work.staticScene && !meshResource->isSkinned;
		work.blasGeometryCount += visibleSubMeshCount;
		uint64_t geometryTransformHash = meshResource->subMeshes.size();
		uint64_t geometryLayoutHash = visibleSubMeshCount;
		const Matrix4x4 identity = Matrix4x4::Identity();
		bool hasCustomGeometryTransforms = visibleSubMeshCount != meshResource->subMeshes.size();
		StaticInstanceBLASKey staticInstanceKey{};
		StaticInstanceBLASEntry* staticInstanceEntry = nullptr;
		bool usesInstanceBLAS = false;

		SkinnedVertexSource skinnedSource{};

		// Skinning済みの頂点を取得
		bool hasSkinnedSource = meshResource->isSkinned && work.meshBackend->FindSkinnedVertexSource(
															   src.world, src.entity, src.meshAssetID, skinnedSource);

		if (!hasSkinnedSource && work.meshBackend->ResolveClothVertices(work.graphicsCore, src.world, src.entity,
		*meshResource, skinnedSource)) {
		hasSkinnedSource = true;
		work.staticScene = false;
	}

	// ホットリロードで世代が変わったら、このメッシュの旧世代BLASを破棄してから作り直す
		if (src.deformFoliage && !meshResource->isSkinned) {
			work.staticScene = false;
			hasSkinnedSource = DeformFoliage(src, *meshResource, work, skinnedSource);
		}
		const uint32_t reloadGeneration = meshResource->reloadGeneration;
		auto generationIt = blasCache_.meshBLASGeneration_.find(src.meshAssetID);
		if (generationIt != blasCache_.meshBLASGeneration_.end() && generationIt->second != reloadGeneration) {

			std::erase_if(blasCache_.blases_, [&](const auto& pair) {
				return pair.first.meshAssetID == src.meshAssetID && pair.first.reloadGeneration != reloadGeneration;
			});
			std::erase_if(blasCache_.dynamicBlases_, [&](const auto& pair) {
				return pair.first.meshAssetID == src.meshAssetID && pair.first.reloadGeneration != reloadGeneration;
			});
			std::erase_if(blasCache_.staticInstanceBLASes_, [&](const auto& pair) {
				return pair.first.meshAssetID == src.meshAssetID && pair.first.reloadGeneration != reloadGeneration;
			});
		}
		blasCache_.meshBLASGeneration_[src.meshAssetID] = reloadGeneration;

		// 1メッシュの全サブメッシュを1つのBLASへまとめる
		std::vector<RaytracingBLASGeometryInput> geometries{};
		geometries.reserve(visibleSubMeshCount);

		const uint32_t geometryDataOffset = static_cast<uint32_t>(work.scene.result.sceneGeometryScratch_.size());
		const uint32_t pickRecordOffset = static_cast<uint32_t>(work.scene.result.scenePickRecords_.size());

		const uint32_t vertexDescriptorIndex = hasSkinnedSource ? skinnedSource.srvIndex : meshResource->vertexSRV.srvIndex;
		const uint32_t vertexOffset = hasSkinnedSource ? skinnedSource.vertexOffset : 0;
		const D3D12_GPU_VIRTUAL_ADDRESS vertexAddress =
			hasSkinnedSource
				? skinnedSource.gpuAddress + sizeof(MeshVertex) * static_cast<uint64_t>(skinnedSource.vertexOffset) +
					  offsetof(MeshVertex, position)
				: meshResource->vertexSRV.buffer->GetResource()->GetGPUVirtualAddress() + offsetof(MeshVertex, position);
		const D3D12_GPU_VIRTUAL_ADDRESS indexAddress = meshResource->indexBuffer.GetResource()->GetGPUVirtualAddress();
		const uint32_t indexSize = meshResource->indexBuffer.GetIndexSizeInBytes();

		for (uint32_t subMeshIndex = 0; subMeshIndex < static_cast<uint32_t>(meshResource->subMeshes.size()); ++subMeshIndex) {

			if (subMeshIndex < subMeshes.size() && !subMeshes[subMeshIndex].visible) {
				continue;
			}

			const SubMeshDesc& importedSubMesh = meshResource->subMeshes[subMeshIndex];
			const bool hasMesh = subMeshIndex < subMeshes.size();
			const Matrix4x4 localMatrix =
				hasMesh ? MeshSubMeshRuntime::BuildRenderLocalMatrix(subMeshes[subMeshIndex]) : identity;
			Algorithm::HashCombine(geometryTransformHash, subMeshIndex);
			if (localMatrix != identity) {
				hasCustomGeometryTransforms = true;
				for (const auto& row : localMatrix.m) {
					for (float value : row) Algorithm::HashCombine(geometryTransformHash, std::bit_cast<uint32_t>(value));
				}
			}

			RaytracingBLASGeometryInput geometry{};
			geometry.vertexAddress = vertexAddress;
			geometry.vertexStride = sizeof(MeshVertex);
			geometry.vertexCount = meshResource->vertexCount;
			geometry.indexAddress = indexAddress + static_cast<uint64_t>(indexSize) * importedSubMesh.indexOffset;
			geometry.indexCount = importedSubMesh.indexCount;
			geometry.indexFormat = meshResource->indexBuffer.GetFormat();
			geometry.localMatrix = localMatrix;
			geometries.emplace_back(geometry);

			const uint32_t subMeshDataIndex = static_cast<uint32_t>(work.scene.result.sceneSubMeshScratch_.size());

			MeshSubMeshRenderState renderState{};
			if (profile) renderState.material = ResolveFoliageMaterial(*profile, subMeshIndex);
			if (src.placed && hasMesh) renderState.surfaceMode = subMeshes[subMeshIndex].sourceSurfaceMode;
			if (src.renderer) {
				if (src.renderer->HasSharedMaterial()) renderState.material = src.renderer->sharedMaterial;
				else if (src.renderer->material) renderState.material = src.renderer->material;
				renderState.surfaceMode = src.renderer->queue == RenderPhase::Transparent ?
					MaterialSurfaceMode::Transparent : MaterialSurfaceMode::Opaque;
				if (hasMesh) renderState = MeshDrawPathCommon::ResolveSubMeshRenderState(*src.renderer, subMeshes[subMeshIndex], profile);
			}
			const auto* material = work.assetLibrary.LoadMaterial(work.materialResolver.ResolveORDefault(
				work.assetDatabase, renderState.material, DefaultMaterialSlot::Mesh));
			// 独自頂点シェーダーの変位にはCPU上で保証できる境界がない
			if (!material || !MaterialRenderPolicy::IsStandardSurface(*material)) work.scene.result.probeReceiversCovered_ = false;
			if (material && material->renderState.overridesRenderer) {
				renderState.surfaceMode = material->renderState.surfaceMode;
			}
			// 描画と同じMaterial既定値とサブメッシュ上書きを使用する
			MaterialParameterSet filtered;
			const bool usesSharedMaterial = src.renderer && src.renderer->HasSharedMaterial();
			if (hasMesh) filtered = ResolveMeshMaterialParameters(src.renderer, subMeshes[subMeshIndex]);
			else if (usesSharedMaterial) filtered = src.renderer->propertyBlock;
			const auto* overrides = hasMesh || usesSharedMaterial ? &filtered : nullptr;
			const bool usesFoliageMaterial = hasMesh && MeshDrawPathCommon::UsesFoliageMaterial(profile, src.renderer, subMeshes[subMeshIndex]);
			if (usesFoliageMaterial) {
				if (src.renderer) {
					const auto imported = MeshSubMeshAuthoring::GetImportedMaterials(work.assetDatabase, *meshResource);
					filtered = MeshDrawPathCommon::ResolveFoliageOverrides(subMeshes[subMeshIndex],
						subMeshIndex < imported.size() ? &imported[subMeshIndex] : nullptr);
				}
				overrides = &filtered;
			}
			const auto uvMatrix = hasMesh ? MeshSubMeshRuntime::BuildUVMatrix(subMeshes[subMeshIndex]) : Matrix4x4::Identity();
			MeshSubMeshShaderData subMeshData{};
			if (material) {
				CollectRenderTextureParameters(material->parameters, work.assetDatabase, work.scene.renderTextureInputs);
				subMeshData = work.scene.materialResolver.BuildSubMeshData(work.graphicsCore, work.assetDatabase,
					*material, overrides, uvMatrix);
			}
			if (overrides) CollectRenderTextureParameters(*overrides, work.assetDatabase, work.scene.renderTextureInputs);
			if (src.world) subMeshData.hexTiling = ResolveHexTiling(*src.world, src.entity, static_cast<int32_t>(subMeshIndex));
			subMeshData.localMatrix = localMatrix;
			const MeshNormalMatrixResult localNormal = BuildSafeMeshNormalMatrix(localMatrix);
			subMeshData.localNormalMatrix = localNormal.matrix;
			subMeshData.localOrientationSign = localNormal.orientationSign;
			if (hasMesh) subMeshData.sourcePivot = subMeshes[subMeshIndex].sourcePivot;
			subMeshData.renderGroupIndex = static_cast<uint32_t>(material && material->renderState.overridesRenderer ?
				material->renderState.blendMode : (src.renderer ? src.renderer->blendMode : BlendMode::Normal));
			subMeshData.useRasterHitMaterial = material && !FindPass(*material, MaterialPassKind::RayTracing) &&
				!MaterialRenderPolicy::IsStandardSurface(*material) && renderState.surfaceMode != MaterialSurfaceMode::Transparent;
			float alphaCutoff = hasMesh && !usesSharedMaterial ? subMeshes[subMeshIndex].alphaCutoff : 0.5f;
			if ((usesFoliageMaterial || usesSharedMaterial) && material && !renderState.surfaceModeOverridden) {
				const auto* cutoff = overrides->Find(MaterialParameterIDs::AlphaClip);
				if (!cutoff) cutoff = material->parameters.Find(MaterialParameterIDs::AlphaClip);
				if (cutoff && std::holds_alternative<float>(cutoff->value)) alphaCutoff = std::get<float>(cutoff->value);
			}
			subMeshData._materialPad = (static_cast<uint32_t>(renderState.surfaceMode) << 16u) |
				static_cast<uint32_t>(std::clamp(alphaCutoff, 0.0f, 1.0f) * 65535.0f);
			// 確実に不透明な標準MaterialだけをHWで確定する
			geometries.back().flags = MaterialRenderPolicy::IsOpaqueGeometry(material, renderState.surfaceMode) ?
				D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
			Algorithm::HashCombine(geometryLayoutHash, static_cast<uint32_t>(geometries.back().flags));
			// サブメッシュデータを追加
			work.scene.result.sceneSubMeshScratch_.emplace_back(subMeshData);

			// メッシュピック用のサブメッシュ情報を追加
			MeshSubMeshPickRecord pickRecord{};
			pickRecord.entity = src.entity;
			pickRecord.subMeshIndex = subMeshIndex;
			if (hasMesh) {

				pickRecord.subMeshStableID = subMeshes[subMeshIndex].stableID;
			}
			work.scene.result.scenePickRecords_.emplace_back(pickRecord);

			RaytracingGeometryShaderData geometryData{};
			geometryData.subMeshDataIndex = subMeshDataIndex;
			const auto firstWord = static_cast<uint32_t>(work.scene.result.materialParameterWords_.size());
			AppendHitMaterial(work, material, overrides, geometryData);
			if (src.world && material) {
				work.scene.cachedMeshMaterials.push_back({
					.key = {src.world, src.entity}, .material = material->guid,
					.slot = subMeshIndex, .geometry = static_cast<uint32_t>(work.scene.result.sceneGeometryScratch_.size()),
					.indexCount = importedSubMesh.indexCount, .wordOffset = firstWord,
					.wordCount = static_cast<uint32_t>(work.scene.result.materialParameterWords_.size()) - firstWord,
					.revision = src.world->GetMeshMaterialRevision(src.entity),
					.previewRevision = work.assetLibrary.GetMaterialPreviewRevision(material->guid),
					.hasFoliageOverrides = usesFoliageMaterial,
					.cachedOverrides = usesFoliageMaterial && overrides ? *overrides : MaterialParameterSet{}
				});
			}
			geometryData.indexOffset = importedSubMesh.indexOffset;
			geometryData.pickRecordIndex = static_cast<uint32_t>(work.scene.result.scenePickRecords_.size() - 1);
			RaytracingGeometryBounds bounds;
			bounds.center = importedSubMesh.boundsCenter;
			bounds.radius = importedSubMesh.boundsRadius;
			if (skinnedSource.clothBounds.w >= 0.0f) {
				const auto& cloth = skinnedSource.clothBounds;
				bounds.center = {cloth.x, cloth.y, cloth.z};
				bounds.radius = cloth.w;
			}
			MeshBoundsUtility::TransformSphere(localMatrix, bounds.center, bounds.radius);
			geometryData.boundsSphere = {bounds.center.x, bounds.center.y, bounds.center.z, bounds.radius};
			work.scene.result.sceneGeometryScratch_.emplace_back(geometryData);
			bounds.emissiveTriangleCount = GetEmissiveTriangleCount(subMeshData, importedSubMesh.indexCount);
			if (bounds.emissiveTriangleCount && material) {
				const auto* variant = ResolveSurfacePipelineVariant(work.assetLibrary, *material, renderState.surfaceMode, work.runtimeFeatures, true);
				if (variant) bounds.emitterFaceFlags = ResolveEmitterFaceFlags(variant->rasterizer, src.renderer ? &src.renderer->renderSettings : nullptr);
			}
			bounds.deformed = hasSkinnedSource;
			if (!hasSkinnedSource) {
				bounds.probeBounds = geometryData.boundsSphere;
				bounds.probeSurface = meshResource->probeSurface;
				bounds.probeSubMesh = subMeshIndex;
				bounds.probeLocalMatrix = localMatrix;
				bounds.probeBoundsGuaranteed = true;
			} else if (skinnedSource.bounds && skinnedSource.boundsOffset + subMeshIndex < skinnedSource.bounds->size()) {
				const auto& pose = (*skinnedSource.bounds)[skinnedSource.boundsOffset + subMeshIndex];
				if (pose.sphere.w >= 0.0f) {
					Vector3 center{pose.sphere.x, pose.sphere.y, pose.sphere.z};
					bounds.probeHalfExtent = MeshBoundsUtility::TransformHalfExtent(localMatrix, center, pose.halfExtent);
					center = Vector3::Transform(center, localMatrix);
					const auto& half = bounds.probeHalfExtent;
					const float radius = std::nextafter(std::hypot(half.x, half.y, half.z), std::numeric_limits<float>::infinity());
					bounds.probeBounds = {center.x, center.y, center.z, radius};
					bounds.probeBoundsGuaranteed = std::isfinite(radius) && std::isfinite(center.x) &&
						std::isfinite(center.y) && std::isfinite(center.z);
				}
			}
			bounds.instanceIndex = static_cast<uint32_t>(work.scene.result.sceneInstanceScratch_.size());
			bounds.receiveDecals = src.renderer && src.renderer->receiveDecals && !meshResource->isSkinned &&
				renderState.surfaceMode != MaterialSurfaceMode::Transparent;
			work.scene.result.sceneGeometryBounds_.push_back(bounds);
		}

		Algorithm::HashCombine(geometryLayoutHash, geometryTransformHash);
		if (!meshResource->isSkinned && hasCustomGeometryTransforms) {

			staticInstanceKey.world = src.world;
			staticInstanceKey.worldLifetime = src.world ? src.world->GetLifetime() : nullptr;
			staticInstanceKey.entity = src.entity;
			staticInstanceKey.meshAssetID = src.meshAssetID;
			staticInstanceKey.reloadGeneration = meshResource->reloadGeneration;
			StaticInstanceBLASEntry& entry = blasCache_.staticInstanceBLASes_[staticInstanceKey];
			entry.lastUsedFrame = GraphicsFrameState::GetFrameSerial();
			if (!entry.layoutInitialized) {
				entry.geometryLayoutHash = geometryTransformHash;
				entry.layoutInitialized = true;
			} else if (entry.geometryLayoutHash != geometryTransformHash) {
				entry.dedicated = true;
			}
			staticInstanceEntry = &entry;
			usesInstanceBLAS = entry.dedicated;
		}
		Algorithm::HashCombine(work.geometryContentHash, std::hash<AssetID>{}(src.meshAssetID));
		Algorithm::HashCombine(work.geometryContentHash, reloadGeneration);
		Algorithm::HashCombine(work.geometryContentHash, geometryLayoutHash);
		Algorithm::HashCombine(work.geometryContentHash, vertexAddress);
		if (hasSkinnedSource) {
			Algorithm::HashCombine(work.geometryContentHash, skinnedSource.poseGeneration);
			Algorithm::HashCombine(work.geometryContentHash, skinnedSource.bufferGeneration);
		}
		RaytracingBLASInput input{};
		input.geometries = geometries;
		input.allowUpdate = hasSkinnedSource;
		input.submission = work.graphicsCore.GetDXObject().GetDxCommand()->GetSubmissionTicket();

		ID3D12Resource* blasResource = nullptr;
		if (hasSkinnedSource) {

			DynamicBLASKey key{};
			key.world = src.world;
			key.worldLifetime = src.world ? src.world->GetLifetime() : nullptr;
			key.entity = src.entity;
			key.meshAssetID = src.meshAssetID;
			key.reloadGeneration = reloadGeneration;

			DynamicBLASEntry& entry = blasCache_.dynamicBlases_[key];
			entry.lastUsedFrame = GraphicsFrameState::GetFrameSerial();
			if (!entry.blas.IsBuilt()) {

				entry.blas.SetRetirementQueue(work.graphicsCore.GetDXObject().GetResourceRetirement());
				entry.blas.Build(work.device, work.commandList, input);
				FrameProfiler::GetInstance().AddBLASBuild(static_cast<uint32_t>(geometries.size()));
				work.requireTLASRebuild = true;
				entry.consecutiveRefitCount = 0;
			} else if (entry.poseGeneration != skinnedSource.poseGeneration ||
					   entry.bufferGeneration != skinnedSource.bufferGeneration ||
					   entry.geometryLayoutHash != geometryLayoutHash || entry.vertexAddress != vertexAddress) {

				if (kMaxConsecutiveBLASRefits <= entry.consecutiveRefitCount + 1) {

					entry.blas.Rebuild(work.commandList, input);
					entry.consecutiveRefitCount = 0;
					FrameProfiler::GetInstance().AddBLASBuild(static_cast<uint32_t>(geometries.size()));
				} else {

					entry.blas.Update(work.commandList, input);
					++entry.consecutiveRefitCount;
					FrameProfiler::GetInstance().AddBLASRefit(static_cast<uint32_t>(geometries.size()));
				}
				work.blasContentsChanged = true;
			} else {

				FrameProfiler::GetInstance().AddBLASSkip(static_cast<uint32_t>(geometries.size()));
			}
			entry.poseGeneration = skinnedSource.poseGeneration;
			entry.bufferGeneration = skinnedSource.bufferGeneration;
			entry.geometryLayoutHash = geometryLayoutHash;
			entry.vertexAddress = vertexAddress;
			blasResource = entry.blas.GetResource();
		} else if (usesInstanceBLAS) {

			StaticInstanceBLASEntry& entry = *staticInstanceEntry;
			RaytracingBLASInput instanceInput = input;
			instanceInput.allowUpdate = true;

			BottomLevelAccelerationStructure& blas = entry.blas;
			const bool geometryChanged = entry.publishedGeometryLayoutHash != geometryLayoutHash;
			if (!blas.IsBuilt()) {

				blas.SetRetirementQueue(work.graphicsCore.GetDXObject().GetResourceRetirement());
				blas.Build(work.device, work.commandList, instanceInput);
				FrameProfiler::GetInstance().AddBLASBuild(static_cast<uint32_t>(geometries.size()));
				work.requireTLASRebuild = true;
			} else if (geometryChanged) {

				blas.Update(work.commandList, instanceInput);
				work.blasContentsChanged = true;
				FrameProfiler::GetInstance().AddBLASRefit(static_cast<uint32_t>(geometries.size()));
			} else {

				FrameProfiler::GetInstance().AddBLASSkip(static_cast<uint32_t>(geometries.size()));
			}
			entry.publishedGeometryLayoutHash = geometryLayoutHash;
			blasResource = blas.GetResource();
			entry.geometryLayoutHash = geometryTransformHash;
		} else {

			BLASKey key{};
			key.meshAssetID = src.meshAssetID;
			key.reloadGeneration = reloadGeneration;
			key.geometryLayoutHash = geometryLayoutHash;
			blasCache_.sharedBLASFrames_[key] = GraphicsFrameState::GetFrameSerial();
			work.scene.publishedBLASKeys.push_back(key);

			BottomLevelAccelerationStructure& blas = blasCache_.blases_[key];
			if (!blas.IsBuilt()) {

				blas.SetRetirementQueue(work.graphicsCore.GetDXObject().GetResourceRetirement());
				blas.Build(work.device, work.commandList, input);
				FrameProfiler::GetInstance().AddBLASBuild(static_cast<uint32_t>(geometries.size()));
				work.requireTLASRebuild = true;
			} else {

				FrameProfiler::GetInstance().AddBLASSkip(static_cast<uint32_t>(geometries.size()));
			}
			blasResource = blas.GetResource();
		}
		if (!blasResource) {
			continue;
		}

		RaytracingInstanceShaderData instanceShaderData{};
		instanceShaderData.vertexDescriptorIndex = vertexDescriptorIndex;
		instanceShaderData.indexDescriptorIndex = meshResource->indexSRV.srvIndex;
		instanceShaderData.vertexOffset = vertexOffset;
		instanceShaderData.geometryDataOffset = geometryDataOffset;
		instanceShaderData.entityIndex = src.entity.index;
		instanceShaderData.entityGeneration = src.entity.generation;
		const MeshRenderFlags renderFlags = src.renderer ? src.renderer->renderFlags : MeshRenderFlags::Default;
		const uint32_t renderingLayerMask = src.renderer ? src.renderer->renderingLayerMask : kRenderingLayerMaskBits;
		instanceShaderData.renderFlags = ToRaytracingRenderFlags(renderFlags, renderingLayerMask);
		const uint32_t shaderInstanceIndex = static_cast<uint32_t>(work.scene.result.sceneInstanceScratch_.size());
		if (src.world && src.world->TryGetComponent<MaterialPaintComponent>(src.entity)) instanceShaderData.renderFlags |= 1u << 7;
		work.scene.result.sceneInstanceScratch_.emplace_back(instanceShaderData);
		work.scene.result.scenePickRecordOffsets_.emplace_back(pickRecordOffset);

		RaytracingTLASInstance instance{};
		instance.blas = blasResource;
		instance.instanceID = shaderInstanceIndex;
		instance.hitGroupIndex = geometryDataOffset;
		instance.mask = kRaytracingMaskAlwaysHit;
		if (src.renderer) {
			if (src.castShadows) {
				instance.mask |= kRaytracingMaskShadowCaster;
			}
			if (HasMeshRenderFlag(src.renderer->renderFlags, MeshRenderFlags::CastReflection)) {
				instance.mask |= kRaytracingMaskReflectionCaster;
			}
		} else {

			instance.mask |= kRaytracingMaskShadowCaster | kRaytracingMaskReflectionCaster;
		}
		instance.flags = D3D12_RAYTRACING_INSTANCE_FLAG_NONE;
		instance.worldMatrix = src.worldMatrix;
		work.tlasInstances.emplace_back(instance);
		work.tlasEntityKeys.emplace_back(SceneEntityKey{ .world = src.world, .entity = src.entity, });
		if (!meshResource->isSkinned && hasCustomGeometryTransforms) {

			CachedMeshInstance instanceRecord{};
			instanceRecord.meshAssetID = src.meshAssetID;
			instanceRecord.world = src.world;
			instanceRecord.entity = src.entity;
			instanceRecord.reloadGeneration = reloadGeneration;
			instanceRecord.tracksInstanceLayout = true;
			work.meshInstances.emplace_back(instanceRecord);
		}
	}
}
