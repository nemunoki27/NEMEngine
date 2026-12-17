#include "MeshBatchResources.h"
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/DxObject/Common/DxUtils.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/BackendDrawCommon.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/RenderBillboardUtility.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshDrawPathCommon.h>
#include <Engine/Core/Rendering/Textures/RuntimeTextureResolver.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterBufferBuilder.h>
#include <Engine/Core/Rendering/DxObject/Descriptors/DxShaderResourceView.h>
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshResourceTypes.h>
#include <Engine/Core/Rendering/Meshes/Utility/MeshNormalMatrixUtility.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/InvertedHullOutlineComponent.h>
#include <Engine/Core/World/Components/Animation/SkinnedAnimationComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/Foundation/Diagnostics/Assert.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>

// c++
#include <cmath>
#include <bit>
#include <unordered_map>
#include <utility>
#include <variant>

//============================================================================
//	MeshBatchResources classMethods
//============================================================================
bool Engine::MeshBatchResources::MatchesBatch(const RenderSceneBatch& batch,
	std::span<const RenderItem* const> items, const MeshGPUResource& gpuMesh) const {

	// CPU側の構成と更新世代を照合
	return batchIdentity_.Matches(batch, items, gpuMesh);
}

bool Engine::MeshBatchResources::RefreshSkinningPose(const RenderSceneBatch& batch,
	std::span<const RenderItem* const> items, const MeshGPUResource& gpuMesh) {

	if (!gpuMesh.isSkinned || !skinning_) return false;
	uint64_t poseHash = 1469598103934665603ull;
	Algorithm::HashCombine(poseHash, gpuMesh.reloadGeneration);
	uint32_t skinnedCount = 0;
	for (const RenderItem* item : items) {
		if (!item || !batch.GetPayload<MeshRenderPayload>(*item) || !item->world) continue;
		const ECSWorld& world = *item->world;
		const auto* runtime = TryGetSkinnedAnimationRuntime(world, item->entity);
		if (!runtime || !runtime->initialized || runtime->palette.size() != gpuMesh.boneCount) continue;
		uint32_t vertexOffset = 0;
		if (!FindSkinnedVertexOffset(item->world, item->entity, vertexOffset) ||
			vertexOffset != skinnedCount * gpuMesh.vertexCount) return false;
		Algorithm::HashCombine(poseHash, static_cast<uint64_t>(item->entity.index));
		Algorithm::HashCombine(poseHash, static_cast<uint64_t>(item->entity.generation));
		Algorithm::HashCombine(poseHash, runtime->poseGeneration);
		++skinnedCount;
	}
	if (skinnedCount != skinnedInstanceCount_) return false;
	Algorithm::HashCombine(poseHash, skinnedCount);
	if (poseHash == currentSkinningPoseHash_) return true;
	// 新しいポーズだけを公開し、前の頂点結果を失効させる
	paletteCandidateScratch_.clear();
	paletteCandidateScratch_.reserve(paletteScratch_.size());
	for (const RenderItem* item : items) {
		if (!item || !batch.GetPayload<MeshRenderPayload>(*item) || !item->world) continue;
		const ECSWorld& world = *item->world;
		const auto* runtime = TryGetSkinnedAnimationRuntime(world, item->entity);
		if (!runtime || !runtime->initialized || runtime->palette.size() != gpuMesh.boneCount) continue;
		paletteCandidateScratch_.insert(paletteCandidateScratch_.end(),
			runtime->palette.begin(), runtime->palette.end());
	}
	paletteScratch_.swap(paletteCandidateScratch_);
	currentSkinningPoseHash_ = poseHash;
	skinningDispatched_ = false;
	return true;
}

uint32_t Engine::MeshBatchResources::RefreshMaterialParameters() {

	FrameProfiler::ScopedSample total(FrameProfiler::Category::MeshBatchUpload);
	FrameProfiler::ScopedSample build(FrameProfiler::Category::MeshMaterialBuild);

	uint32_t changed = 0;
	for (size_t i = 0; i < batchIdentity_.cachedInstances_.size(); ++i) {
		auto& cached = batchIdentity_.cachedInstances_[i];
		if (!cached.world || !cached.worldLifetime->IsAlive() || !cached.world->IsAlive(cached.entity)) {
			continue;
		}
		const uint64_t revision = cached.world->GetMeshMaterialRevision(cached.entity);
		if (revision == cached.materialParameterRevision) {
			continue;
		}
		const auto* renderer = cached.world->TryGetComponent<MeshRendererComponent>(cached.entity);
		const auto subMeshes = GetMeshSubMeshes(*cached.world, cached.entity);
		const auto& instance = meshScratch_[i];
		for (uint32_t local = 0; local < instance.subMeshCount; ++local) {
			const uint32_t source = cached.subMeshIndex == kAllMeshSubMeshes ? local : cached.subMeshIndex;
			const auto* authoring = source < subMeshes.size() ? &subMeshes[source] : nullptr;
			if (!authoring && !renderer) continue;
			const uint32_t destination = instance.subMeshDataOffset + local;
			auto& previous = subMeshParamScratch_[destination];
			auto values = authoring ? ResolveMeshMaterialParameters(renderer, *authoring) : ResolveMeshMaterialParameters(renderer, {});
			// 表面方式から決まるクリップしきい値だけを保持する
			const bool fixedClip = authoring && (!renderer || !renderer->HasSharedMaterial()) &&
				((!authoring->material && (!renderer || !renderer->material)) || authoring->surfaceMode != MaterialSurfaceMode::Auto);
			if (const auto* clip = fixedClip ? previous.Find(MaterialParameterIDs::AlphaClip) : nullptr) {
				values.Set(MaterialParameterIDs::AlphaClip,
					MaterialParameterNames::AlphaClip, MaterialParameterSemantic::AlphaClip, *clip);
			}
			if (previous.GetContentHash() == values.GetContentHash()) continue;
			previous = std::move(values);
			subMeshParamGenerations_[destination] = ++parameterGeneration_;
		}
		cached.materialParameterRevision = revision;
		++changed;
	}
	if (changed) {
		FrameProfiler::GetInstance().AddMeshUpdate(0, 0, 1, 0, changed);
	}
	return changed;
}

bool Engine::MeshBatchResources::RefreshFoliageBend(MeshInstanceData& instance, const RenderItem& item) {

	if (!item.world || instance.foliageInvHeight == 0.0f) return false;
	const ECSWorld& world = *item.world;
	const FoliageBendState* bend = nullptr;
	if (item.foliageInstance == UINT32_MAX) {
		if (const auto* motion = world.TryGetComponent<FoliageMotionComponent>(item.entity)) bend = &motion->bend;
	} else if (const auto* renderer = world.TryGetComponent<FoliageRendererComponent>(item.entity)) {
		if (item.foliageInstance < renderer->bends.size()) bend = &renderer->bends[item.foliageInstance];
	}
	const Vector4 wind = bend ? Vector4(bend->wind.x, bend->wind.y, bend->wind.z,
		bend->wind == Vector3{} ? 0.0f : bend->time) : Vector4{};
	const Vector4 contact = bend ? Vector4(bend->contact.x, bend->contact.y, bend->contact.z, 0.0f) : Vector4{};
	if (instance.foliageWind == wind && instance.foliageContact.x == contact.x &&
		instance.foliageContact.y == contact.y && instance.foliageContact.z == contact.z) return false;
	instance.previousFoliageWind = instance.foliageWind;
	instance.previousFoliageContact = instance.foliageContact;
	instance.foliageWind = wind;
	instance.foliageContact = contact;
	instance.foliageContact.w = std::bit_cast<float>(static_cast<uint32_t>(GraphicsFrameState::GetFrameSerial()));
	return true;
}

void Engine::MeshBatchResources::RefreshBatchTransforms(std::span<const RenderItem* const> items) {

	FrameProfiler::ScopedSample total(FrameProfiler::Category::MeshBatchUpload);
	FrameProfiler::ScopedSample build(FrameProfiler::Category::MeshBatchBuild);

	uint32_t changed = 0;
	for (size_t i = 0; i < items.size(); ++i) {
		auto& instance = meshScratch_[i];
		const auto& item = *items[i];
		if (instance.worldMatrix == item.worldMatrix) {
			if (RefreshFoliageBend(instance, item)) {
				meshData_.MarkDirtyRange(static_cast<uint32_t>(i), 1);
				++changed;
			}
			continue;
		}
		RefreshFoliageBend(instance, item);
		instance.worldMatrix = item.worldMatrix;
		instance.previousWorldMatrix = item.previousWorldMatrix;
		instance.motionFrameSerial = item.motionFrameSerial;
		const auto normal = BuildSafeMeshNormalMatrix(instance.worldMatrix);
		if (instance.foliageInvHeight > 0.0f) {
			if (instance.flags & kMeshInstanceFlagSingularFoliage) --singularFoliageInstances_;
			instance.flags &= ~kMeshInstanceFlagSingularFoliage;
			if (normal.usedFallback) {
				instance.flags |= kMeshInstanceFlagSingularFoliage;
				++singularFoliageInstances_;
			}
		}
		instance.normalMatrix = normal.matrix;
		instance.orientationSign = normal.orientationSign;
		meshData_.MarkDirtyRange(static_cast<uint32_t>(i), 1);
		++changed;
	}
	if (changed) {
		FrameProfiler::GetInstance().AddMeshUpdate(0, 1, 0, 0, changed);
	}
}
