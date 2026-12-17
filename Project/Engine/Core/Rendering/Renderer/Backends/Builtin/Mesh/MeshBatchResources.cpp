#include "MeshBatchResources.h"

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
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <variant>

//============================================================================
//	MeshBatchResources classMethods
//============================================================================

std::shared_ptr<const std::vector<Engine::MeshSurfaceGeometry::PoseBounds>> Engine::MeshBatchResources::GetSkinnedBounds(const MeshGPUResource& mesh) {

	if (!mesh.probeSurface || !mesh.boneCount || paletteScratch_.size() != size_t(skinnedInstanceCount_) * mesh.boneCount) return {};
	if (skinnedPoseBounds_ && boundsPoseGeneration_ == skinningResultGeneration_) return skinnedPoseBounds_;
	if (!skinnedPoseBounds_ || skinnedPoseBounds_.use_count() != 1) skinnedPoseBounds_ = std::make_shared<std::vector<MeshSurfaceGeometry::PoseBounds>>();
	const size_t subMeshes = mesh.subMeshes.size();
	skinnedPoseBounds_->resize(size_t(skinnedInstanceCount_) * subMeshes);
	for (size_t i = 0; i < skinnedInstanceCount_; ++i) {
		const auto palette = std::span(paletteScratch_).subspan(i * mesh.boneCount, mesh.boneCount);
		for (uint32_t sub = 0; sub < subMeshes; ++sub) {
			(*skinnedPoseBounds_)[i * subMeshes + sub] = mesh.probeSurface->GetSkinnedBounds(sub, palette);
		}
	}
	boundsPoseGeneration_ = skinningResultGeneration_;
	return skinnedPoseBounds_;
}

Engine::MeshBatchResources::~MeshBatchResources() {

	Finalize();
}

void Engine::MeshBatchResources::Init(GraphicsCore& graphicsCore) {

	// すでに初期化されている場合は何もしない
	if (initialized_) {
		return;
	}

	ID3D12Device* device = graphicsCore.GetDXObject().GetDevice();
	SRVDescriptor* srvDescriptor = &graphicsCore.GetSRVDescriptor();
	// Material転送のDeviceとDescriptorを保持
	device_ = device;
	srvDescriptor_ = srvDescriptor;

	// バッファ作成
	viewResources_.Init(graphicsCore.GetDXObject().GetResourceRetirement(), device);
	BufferUploadService* uploadService =
		&graphicsCore.GetBufferUploadService();
	meshData_.Init(device, srvDescriptor, uploadService);
	// カリング後に残すインスタンスを書き込むRWバッファ
	visibleMeshData_.Init(device, srvDescriptor);
	deformedBounds_.Init(device, srvDescriptor);
	subMeshData_.Init(device, srvDescriptor, uploadService);
	// 背面法アウトラインのインスタンス別GPUデータ
	outlineData_.Init(device, srvDescriptor, uploadService);
	DxUtils::CreateUavBufferResource(device, indexedIndirectArgs_,
		sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
	indexedIndirectArgsState_ = D3D12_RESOURCE_STATE_COMMON;

	// 初期値を大きめにして、カメラ移動時の細かい再確保を減らす
	visibleMeshData_.EnsureCapacity(256);
	meshScratch_.reserve(256);
	subMeshScratch_.reserve(256);

	// 初期化完了
	initialized_ = true;
}

void Engine::MeshBatchResources::Finalize() {

	// 描画中の間接引数もGPU完了まで保持する
	if (indexedIndirectArgs_) {
		srvDescriptor_->GetRetirementQueue().Retire(std::move(indexedIndirectArgs_));
	}
	meshData_.Release();
	visibleMeshData_.Release();
	deformedBounds_.Release();
	deformedSource_ = nullptr;
	subMeshData_.Release();
	outlineData_.Release();
	// SkinningのBufferとDescriptorを回収
	skinning_.reset();
	// PassごとのMaterial転送先を解放
	materialBuffers_.Release(srvDescriptor_);
	viewResources_.Release();
	subMeshParamScratch_.clear();
	subMeshParamGenerations_.clear();
	batchIdentity_.Clear();
	parameterGeneration_ = 1;
	depthMaterialHash_ = 0;
	depthParameterGeneration_ = 0;
	hasUnclippedDepth_ = false;
	hasAssignedDepthTexture_ = false;
	displacementMetricMaterial_ = nullptr;
	displacementMetricMaterialHash_ = 0;
	cachedMaxDisplacement_ = 0.0f;
	device_ = nullptr;
	srvDescriptor_ = nullptr;
	meshScratch_.clear();
	subMeshScratch_.clear();
	outlineScratch_.clear();
	paletteScratch_.clear();
	paletteCandidateScratch_.clear();
	skinnedVertexOffsetMap_.clear();
	instanceCount_ = 0;
	skinnedInstanceCount_ = 0;
	skinningDispatched_ = false;
	skinningOutputValid_ = false;
	currentSkinningPoseHash_ = 0;
	dispatchedSkinningPoseHash_ = 0;
	dispatchedSkinningPipelineID_ = 0;
	skinningResultGeneration_ = 0;
	skinnedPoseBounds_.reset();
	boundsPoseGeneration_ = UINT64_MAX;
	skinningDrawEnabled_ = true;
	skinningBufferGeneration_ = 0;
	usesFallbackTexture_ = false;
	indexedIndirectArgsState_ = D3D12_RESOURCE_STATE_COMMON;
	visibleMeshDataState_ = D3D12_RESOURCE_STATE_COMMON;
	initialized_ = false;
}

bool Engine::MeshBatchResources::HasUnclippedDepth(const MaterialAsset& material) {

	const uint64_t materialHash = material.parameters.GetContentHash();
	if (depthMaterialHash_ != materialHash || depthParameterGeneration_ != parameterGeneration_) {
		hasUnclippedDepth_ = !hasAssignedDepthTexture_ && !subMeshParamScratch_.empty() &&
			std::all_of(subMeshParamScratch_.begin(), subMeshParamScratch_.end(), [&](const auto& parameters) {
				MaterialParameterSet scratch;
				return MeshDrawPathCommon::HasUnclippedDepth(material.parameters,
					ResolveRendererParameters(material, parameters, scratch));
			});
		depthMaterialHash_ = materialHash;
		depthParameterGeneration_ = parameterGeneration_;
	}
	return hasUnclippedDepth_;
}

float Engine::MeshBatchResources::ResolveMaxDisplacement(const MaterialAsset* material, const RenderDrawContext& context) {

	if (!material) {
		return 0.0f;
	}

	uint64_t materialHash = material->parameters.GetContentHash();
	Algorithm::HashCombine(materialHash, parameterGeneration_);
	Algorithm::HashCombine(materialHash, BackendDrawCommon::GetMaterialTextureRevision(context));
	Algorithm::HashCombine(materialHash, std::hash<AssetID>{}(RuntimeTextureResolver::GetWritingRenderTexture()));
	if (displacementMetricMaterial_ == material &&
		displacementMetricMaterialHash_ == materialHash) {

		return cachedMaxDisplacement_;
	}

	const auto resolveValue = [&](const MaterialParameterSet& overrides,
		MaterialParameterID id) -> const MaterialParameterValue* {

		if (const MaterialParameterValue* value = overrides.Find(id)) {
			return value;
		}
		return material->parameters.Find(id);
	};
	const auto resolveFloat = [&](const MaterialParameterSet& overrides,
		MaterialParameterID id, float fallback) {

		const MaterialParameterValue* value = resolveValue(overrides, id);
		const float* result = value ? std::get_if<float>(&value->value) : nullptr;
		return result ? *result : fallback;
	};
	const auto resolveOne = [&](const MaterialParameterSet& overrides) {

		const MaterialParameterValue* texture = resolveValue(overrides, MaterialParameterIDs::DisplacementTexture);
		const AssetID* textureID = texture ?
			std::get_if<AssetID>(&texture->value) : nullptr;
		if (!textureID || !*textureID) {
			return 0.0f;
		}

		const float scale = resolveFloat(overrides,
			MaterialParameterIDs::DisplacementScale, 0.0f);
		const float midpoint = resolveFloat(overrides,
			MaterialParameterIDs::DisplacementMidpoint, 0.5f);
		if (std::abs(scale) <= 0.000001f) return 0.0f;
		const auto* source = RuntimeTextureResolver::Resolve(*context.graphicsCore, context.assetDatabase, *textureID, TextureColorSpace::Linear);
		if (!source || !source->resource) return std::numeric_limits<float>::infinity();
		const auto type = DirectX::FormatDataType(source->resource->GetDesc().Format);
		// 浮動小数テクスチャの高さは0～1に限定されない
		if (type != DirectX::FORMAT_TYPE_UNORM && type != DirectX::FORMAT_TYPE_SNORM) return std::numeric_limits<float>::infinity();
		const float minHeight = type == DirectX::FORMAT_TYPE_SNORM ? -1.0f : 0.0f;
		return std::abs(scale) * (std::max)(std::abs(minHeight - midpoint), std::abs(1.0f - midpoint));
	};

	cachedMaxDisplacement_ = 0.0f;
	if (subMeshParamScratch_.empty()) {
		static const MaterialParameterSet kEmptyOverrides{};
		cachedMaxDisplacement_ = resolveOne(kEmptyOverrides);
	} else {

		for (const MaterialParameterSet& overrides : subMeshParamScratch_) {
			cachedMaxDisplacement_ = (std::max)(cachedMaxDisplacement_, resolveOne(overrides));
		}
	}
	displacementMetricMaterial_ = material;
	displacementMetricMaterialHash_ = materialHash;
	return cachedMaxDisplacement_;
}

void Engine::MeshBatchResources::UpdateDrawConstants(const RenderDrawContext& drawContext,
	const MeshGPUResource& gpuMesh, uint32_t subMeshIndex,
	uint32_t subMeshGroupIndex, float maxDisplacement, bool normalConeAllowed, bool useDeformedBounds) {

	viewResources_.UpdateDrawConstants(drawContext, gpuMesh, subMeshIndex, subMeshGroupIndex,
		device_, instanceCount_, outlineMetrics_, maxDisplacement, normalConeAllowed, useDeformedBounds);
}

void Engine::MeshBatchResources::UpdateIndexedIndirectArgsConstants(const MeshIndirectArgsConstants& constants) {

	viewResources_.UpdateIndexedIndirectArgsConstants(constants, device_);
}

void Engine::MeshBatchResources::EnsureIndexedIndirectCapacity(uint32_t bytes) {

	if (indexedIndirectArgs_->GetDesc().Width >= bytes) return;
	ComPtr<ID3D12Resource> buffer;
	DxUtils::CreateUavBufferResource(device_, buffer, bytes);
	srvDescriptor_->GetRetirementQueue().Retire(std::move(indexedIndirectArgs_));
	indexedIndirectArgs_ = std::move(buffer);
	indexedIndirectArgsState_ = D3D12_RESOURCE_STATE_COMMON;
}

void Engine::MeshBatchResources::EnsureSkinningResources(GraphicsCore& graphicsCore) {

	// すでにスキニング用のリソースがある場合は何もしない
	if (skinning_) {
		return;
	}

	ID3D12Device* device = graphicsCore.GetDXObject().GetDevice();
	SRVDescriptor* srvDescriptor = &graphicsCore.GetSRVDescriptor();

	// スキニング用のリソースを作成する
	skinning_ = std::make_unique<MeshSkinningBufferSet>();
	skinning_->Init(device, srvDescriptor);
	paletteScratch_.reserve(256);

	skinning_->skinnedVertexState = D3D12_RESOURCE_STATE_COMMON;
	skinning_->skinnedPackedVertexState = D3D12_RESOURCE_STATE_COMMON;
	skinningOutputValid_ = false;
	++skinningBufferGeneration_;
}

bool Engine::MeshBatchResources::FindSkinnedVertexOffset(
	const ECSWorld* world, Entity entity, uint32_t& outVertexOffset) const {

	MeshEntityLookupKey key{};
	key.world = world;
	key.entity = entity;
	auto it = skinnedVertexOffsetMap_.find(key);
	if (it == skinnedVertexOffsetMap_.end()) {
		return false;
	}
	outVertexOffset = it->second;
	return true;
}

void Engine::MeshBatchResources::UpdateView(const ResolvedRenderView& view,
	const ResolvedRenderView* cullingView, const ResolvedRenderView* historyView) {

	viewResources_.UpdateView(view, cullingView, historyView);
}

void Engine::MeshBatchResources::UploadBatchData(const RenderDrawContext& drawContext,
	const RenderSceneBatch& batch, std::span<const RenderItem* const> items, const MeshGPUResource& gpuMesh) {

	deformedSource_ = nullptr;
	BuildBatchData(drawContext, batch, items, gpuMesh);
	UploadCachedBatchData();
}

void Engine::MeshBatchResources::UploadCachedBatchData() {

	FrameProfiler::ScopedSample total(FrameProfiler::Category::MeshBatchUpload);

	FrameProfiler::ScopedSample transfer(FrameProfiler::Category::MeshBufferTransfer);
	// 現在Frameへ未反映の範囲を転送
	const uint64_t bytes = meshData_.UploadCurrentFrame(meshScratch_) +
		subMeshData_.UploadCurrentFrame(subMeshScratch_) + outlineData_.UploadCurrentFrame(outlineScratch_);
	FrameProfiler::GetInstance().AddMeshTransferBytes(bytes);
}

void Engine::MeshBatchResources::UploadSubMeshMaterialParams(const MaterialAsset* material,
	const MaterialParameterLayout& layout, const RenderDrawContext& drawContext) {

	materialBuffers_.UploadSubMeshMaterialParams(material, layout, drawContext, device_, srvDescriptor_,
		subMeshParamScratch_, subMeshParamGenerations_, parameterGeneration_);
}

//============================================================================
//	MeshBatchResources classMethods
//============================================================================

namespace Engine {

	void MeshBatchResources::MarkSkinningDispatched(uint64_t pipelineID) {

		skinningDispatched_ = true;
		skinningOutputValid_ = true;
		dispatchedSkinningPoseHash_ = currentSkinningPoseHash_;
		dispatchedSkinningPipelineID_ = pipelineID;
		++skinningResultGeneration_;
	}

	bool MeshBatchResources::CanReuseSkinningOutput(uint64_t pipelineID) const {

		return pipelineID != 0 && skinningOutputValid_ &&
			dispatchedSkinningPipelineID_ == pipelineID && dispatchedSkinningPoseHash_ == currentSkinningPoseHash_;
	}

	void MeshBatchResources::UploadSkinningInputs(const MeshGPUResource& gpuMesh) {

		// ポーズが同じでもShader更新時は現在の転送領域を使う
		skinning_->Upload(paletteScratch_, gpuMesh.vertexCount, gpuMesh.boneCount, skinnedInstanceCount_);
	}

	void MeshBatchResources::SetSkinningAvailable(bool available) {

		skinningDispatched_ = available;
		if (!available) skinningOutputValid_ = false;
		if (skinningDrawEnabled_ == available) return;
		skinningDrawEnabled_ = available;
		if (skinnedVertexOffsetMap_.empty()) return;

		// 対象Instanceだけ元の頂点と計算済み頂点を切り替える
		for (const auto& entry : skinnedVertexOffsetMap_) {
			const auto [begin, end] = meshInstanceIndexMap_.equal_range(entry.first);
			for (auto it = begin; it != end; ++it) {
				auto& instance = meshScratch_[it->second];
				if (available) {
					instance.flags |= kMeshInstanceFlagSkinned;
				} else {
					instance.flags &= ~kMeshInstanceFlagSkinned;
				}
				meshData_.MarkDirtyRange(it->second, 1);
			}
		}
		const uint64_t bytes = meshData_.UploadCurrentFrame(meshScratch_);
		FrameProfiler::GetInstance().AddMeshTransferBytes(bytes);
	}

	D3D12_GPU_VIRTUAL_ADDRESS MeshBatchResources::GetSubMeshMaterialParamGPUAddress() const {

		return materialBuffers_.GetGPUAddress();
	}

	D3D12_GPU_DESCRIPTOR_HANDLE MeshBatchResources::GetSubMeshMaterialParamGPUHandle() const {

		return materialBuffers_.GetGPUHandle();
	}
}
