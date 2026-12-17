#include "ViewLightBufferSet.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Textures/BuiltinTextureLibrary.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>

// c++
#include <algorithm>
#include <cmath>
#include <execution>
#include <thread>

//============================================================================
//	ViewLightBufferSet classMethods
//============================================================================

void Engine::ViewLightBufferSet::Init(GraphicsCore& graphicsCore) {

	// すでに初期化されている場合は何もしない
	if (initialized_) {
		return;
	}

	ID3D12Device* device = graphicsCore.GetDXObject().GetDevice();
	SRVDescriptor* srvDescriptor = &graphicsCore.GetSRVDescriptor();

	builtinTextures_ = &graphicsCore.GetBuiltinTextureLibrary();
	// 資源を解放したスロットへ旧データの転送済み状態を残さない
	frameRegistration_.Bind(graphicsCore.GetDXObject().GetResourceRetirement().GetFrameResources(), this,
		[](void* owner, uint32_t) {
			auto* buffers = static_cast<ViewLightBufferSet*>(owner);
			buffers->uploadedSerials_.fill(0);
			buffers->uploadedClusters_.fill(0);
		});

	// 全Viewで同じ面光源テーブルを参照する
	rectLTCMatrixIndex_ = graphicsCore.GetBuiltinTextureLibrary().GetRectLTCMatrix()->srvIndex;
	rectLTCAmplitudeIndex_ = graphicsCore.GetBuiltinTextureLibrary().GetRectLTCAmplitude()->srvIndex;

	// バッファを初期化
	lightCounts_.Init(graphicsCore.GetDXObject().GetResourceRetirement(), device);
	directionalLights_.Init(device, srvDescriptor);
	pointLights_.Init(device, srvDescriptor);
	rectLights_.Init(device, srvDescriptor);
	spotLights_.Init(device, srvDescriptor);
	clusterConstants_.Init(graphicsCore.GetDXObject().GetResourceRetirement(), device);
	clusterHeaders_.Init(device, srvDescriptor);
	clusterLightIndices_.Init(device, srvDescriptor);
	shadowFilters_.Init(device, srvDescriptor);

	// 要素数を最低限確保
	directionalLights_.EnsureCapacity(1);
	pointLights_.EnsureCapacity(1);
	rectLights_.EnsureCapacity(1);
	spotLights_.EnsureCapacity(1);
	clusterHeaders_.EnsureCapacity(1);
	clusterLightIndices_.EnsureCapacity(1);
	shadowFilters_.EnsureCapacity(1);
	data_.directionalScratch_.reserve(1);
	data_.pointScratch_.reserve(1);
	data_.rectScratch_.reserve(1);
	data_.spotScratch_.reserve(1);

	// 初期化完了
	initialized_ = true;
}

void Engine::ViewLightBufferSet::Release() {

	frameRegistration_.Reset();

	// 定数と構造化Bufferをまとめて返す
	lightCounts_.Release();
	clusterConstants_.Release();
	directionalLights_.Release();
	pointLights_.Release();
	rectLights_.Release();
	spotLights_.Release();
	clusterHeaders_.Release();
	clusterLightIndices_.Release();
	shadowFilters_.Release();
	shadowFilterData_.clear();
	shadowFilterScratch_.clear();
	shadowFilterRevision_ = 0;
	data_.Reset();
	uploadedClusters_.fill(0);
	builtinTextures_ = nullptr;
	uploadedSerials_.fill(0);

	initialized_ = false;
}

void Engine::ViewLightBufferSet::Upload(const PerViewLightSet& lightSet, const RaytracingSceneBuilder* scene) {

	data_.Update(lightSet);
	UpdateShadowFilters(lightSet, scene);
	UploadCachedBuffers();
}

void Engine::ViewLightBufferSet::UploadCachedBuffers() {

	// 再読込で変わったDescriptorを古い転送世代へ残さない
	const uint32_t matrixIndex = builtinTextures_->GetRectLTCMatrix()->srvIndex;
	const uint32_t amplitudeIndex = builtinTextures_->GetRectLTCAmplitude()->srvIndex;
	if (rectLTCMatrixIndex_ != matrixIndex || rectLTCAmplitudeIndex_ != amplitudeIndex) {
		rectLTCMatrixIndex_ = matrixIndex;
		rectLTCAmplitudeIndex_ = amplitudeIndex;
		uploadedSerials_.fill(0);
	}
	const uint32_t frameIndex =
		GraphicsFrameState::GetCurrentIndex();
	if (uploadedSerials_[frameIndex] == data_.dataSerial_) {
		// 同一フレームで再転送しても先のViewの参照を上書きしない
		directionalLights_.RetainCurrentForFrame();
		pointLights_.RetainCurrentForFrame();
		rectLights_.RetainCurrentForFrame();
		spotLights_.RetainCurrentForFrame();
		shadowFilters_.RetainCurrentForFrame();
		clusterHeaders_.RetainCurrentForFrame();
		clusterLightIndices_.RetainCurrentForFrame();
		return;
	}

	LightCountsGPU counts = data_.lightCountsScratch_;
	counts.rectLTCMatrixIndex = rectLTCMatrixIndex_;
	counts.rectLTCAmplitudeIndex = rectLTCAmplitudeIndex_;
	lightCounts_.Upload(counts);
	directionalLights_.Upload(data_.directionalScratch_);
	auto& pending = data_.pending_[frameIndex];
	auto upload = [&](auto& buffer, const auto& values, const auto& range) {
		if (!uploadedSerials_[frameIndex]) buffer.Upload(values);
		else buffer.UploadChanges(values, range.first, range.end);
	};
	upload(pointLights_, data_.pointScratch_, pending.point);
	upload(rectLights_, data_.rectScratch_, pending.rect);
	upload(spotLights_, data_.spotScratch_, pending.spot);
	if (uploadedClusters_[frameIndex] != data_.clusterSerial_) {
		clusterConstants_.Upload(data_.clusterConstantsScratch_);
		if (uploadedClusters_[frameIndex] == 0) {
			clusterHeaders_.Upload(data_.clusterHeaderScratch_);
			clusterLightIndices_.Upload(data_.clusterLightIndexScratch_);
		} else {
			clusterHeaders_.UploadChanges(data_.clusterHeaderScratch_, pending.firstHeader, data_.clusterHeaderScratch_.size());
			clusterLightIndices_.UploadChanges(data_.clusterLightIndexScratch_, pending.firstIndex, data_.clusterLightIndexScratch_.size());
		}
		uploadedClusters_[frameIndex] = data_.clusterSerial_;
	} else {
		clusterHeaders_.RetainCurrentForFrame();
		clusterLightIndices_.RetainCurrentForFrame();
	}
	pending = {};
	shadowFilters_.Upload(shadowFilterData_);
	uploadedSerials_[frameIndex] = data_.dataSerial_;
}

void Engine::ViewLightBufferSet::RegisterTo(RenderBufferRegistry& registry) const {

	registry.Register({ .alias = "gLightShadowFilters", .resource = nullptr, .gpuAddress = shadowFilters_.GetGPUAddress(),
		.srvGPUHandle = shadowFilters_.GetGPUHandle(), .uavGPUHandle = {},
		.elementCount = static_cast<uint32_t>(shadowFilterData_.size()), .stride = sizeof(uint32_t) });

	// ライト数: CBV
	registry.Register({ .alias = "LightCounts",.resource = nullptr,.gpuAddress = lightCounts_.GetGPUAddress(),
		.srvGPUHandle = {},.uavGPUHandle = {},.elementCount = 1,.stride = sizeof(LightCountsGPU) });
	registry.Register({ .alias = "gLightCounts",.resource = nullptr,.gpuAddress = lightCounts_.GetGPUAddress(),
		.srvGPUHandle = {},.uavGPUHandle = {},.elementCount = 1,.stride = sizeof(LightCountsGPU) });

	// 平行光源: SRV
	registry.Register({ .alias = "DirectionalLights",.resource = nullptr,.gpuAddress = directionalLights_.GetGPUAddress(),
		.srvGPUHandle = directionalLights_.GetGPUHandle(),.uavGPUHandle = {},.elementCount = 0,.stride = sizeof(DirectionalLightGPU) });
	registry.Register({ .alias = "gDirectionalLights",.resource = nullptr,.gpuAddress = directionalLights_.GetGPUAddress(),
		.srvGPUHandle = directionalLights_.GetGPUHandle(),.uavGPUHandle = {},.elementCount = 0,.stride = sizeof(DirectionalLightGPU) });

	// 点光源: SRV
	registry.Register({ .alias = "PointLights",.resource = nullptr,.gpuAddress = pointLights_.GetGPUAddress(),
		.srvGPUHandle = pointLights_.GetGPUHandle(),.uavGPUHandle = {},.elementCount = 0,.stride = sizeof(PointLightGPU) });
	registry.Register({ .alias = "gPointLights",.resource = nullptr,.gpuAddress = pointLights_.GetGPUAddress(),
		.srvGPUHandle = pointLights_.GetGPUHandle(),.uavGPUHandle = {},.elementCount = 0,.stride = sizeof(PointLightGPU) });

	// 矩形面光源: SRV
	registry.Register({ .alias = "RectLights",.resource = nullptr,.gpuAddress = rectLights_.GetGPUAddress(),
		.srvGPUHandle = rectLights_.GetGPUHandle(),.uavGPUHandle = {},.elementCount = 0,.stride = sizeof(RectLightGPU) });
	registry.Register({ .alias = "gRectLights",.resource = nullptr,.gpuAddress = rectLights_.GetGPUAddress(),
		.srvGPUHandle = rectLights_.GetGPUHandle(),.uavGPUHandle = {},.elementCount = 0,.stride = sizeof(RectLightGPU) });

	// スポットライト: SRV
	registry.Register({ .alias = "SpotLights",.resource = nullptr,.gpuAddress = spotLights_.GetGPUAddress(),
		.srvGPUHandle = spotLights_.GetGPUHandle(),.uavGPUHandle = {},.elementCount = 0,.stride = sizeof(SpotLightGPU) });
	registry.Register({ .alias = "gSpotLights",.resource = nullptr,.gpuAddress = spotLights_.GetGPUAddress(),
		.srvGPUHandle = spotLights_.GetGPUHandle(),.uavGPUHandle = {},.elementCount = 0,.stride = sizeof(SpotLightGPU) });

	// クラスター分割とライト索引
	registry.Register({ .alias = "LightClusterConstants",.resource = nullptr,.gpuAddress = clusterConstants_.GetGPUAddress(),
		.srvGPUHandle = {},.uavGPUHandle = {},.elementCount = 1,.stride = sizeof(LightClusterConstantsGPU) });
	registry.Register({ .alias = "gLightClusterHeaders",.resource = nullptr,.gpuAddress = clusterHeaders_.GetGPUAddress(),
		.srvGPUHandle = clusterHeaders_.GetGPUHandle(),.uavGPUHandle = {},.elementCount = 0,.stride = sizeof(LightClusterHeaderGPU) });
	registry.Register({ .alias = "gLightClusterIndices",.resource = nullptr,.gpuAddress = clusterLightIndices_.GetGPUAddress(),
		.srvGPUHandle = clusterLightIndices_.GetGPUHandle(),.uavGPUHandle = {},.elementCount = 0,.stride = sizeof(uint32_t) });
}
