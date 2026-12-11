#include "GPUOcclusionDiagnostics.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/DxObject/Common/DxUtils.h>
#include <d3dx12.h>
#include <algorithm>
#include <cstring>

using namespace Engine;

void GPUOcclusionDiagnostics::Configure(bool enabled, RenderViewKind view, uint32_t pass) {
	if (enabled_ == enabled && view_ == view && pass_ == pass) return;
	enabled_ = enabled;
	view_ = view;
	pass_ = pass;
	frozen_ = false;
	++generation_;
	snapshot_ = {};
}

void GPUOcclusionDiagnostics::SetFrozen(bool frozen) {
	if (frozen_ == frozen) return;
	frozen_ = frozen;
	if (!frozen) ++generation_;
}

void GPUOcclusionDiagnostics::BeginFrame() {
	auto& frame = frames_[GraphicsFrameState::GetCurrentIndex()];
	const auto serial = GraphicsFrameState::GetFrameSerial();
	if (frame.serial == serial) return;
	if (enabled_ && frame.captured && (!frame.wrote || frame.resolved) && frame.generation == generation_ &&
		(!frozen_ || snapshot_.serial == UINT64_MAX) && (snapshot_.serial == UINT64_MAX || snapshot_.serial < frame.serial)) {
		Collect(frame);
	}
	frame.serial = serial;
	frame.captured = frame.wrote = frame.resolved = false;
	activeView_ = nullptr;
}

void GPUOcclusionDiagnostics::BeginView(const ResolvedRenderView& view, const ResolvedRenderView* cullingView) {
	activeView_ = nullptr;
	if (!enabled_ || view.kind != view_ || view.targetTexture || !cullingView) return;
	if (worldRevision_ != view.historyWorldRevision) {
		if (worldRevision_ != UINT64_MAX) frozen_ = false;
		worldRevision_ = view.historyWorldRevision;
		++generation_;
		snapshot_ = {};
	}
	if (frozen_ && snapshot_.serial != UINT64_MAX) return;
	auto& frame = frames_[GraphicsFrameState::GetCurrentIndex()];
	const auto* camera = cullingView->FindCamera(RenderCameraDomain::Perspective);
	if (!camera || frame.captured) return;
	frame.viewProjection = camera->matrices.viewProjectionMatrix;
	frame.generation = generation_;
	frame.captured = true;
	activeView_ = &view;
}

D3D12_GPU_VIRTUAL_ADDRESS GPUOcclusionDiagnostics::GetIdleAddress(ID3D12Device* device) {
	if (!idleBuffer_) DxUtils::CreateUavBufferResource(device, idleBuffer_, kHeaderBytes);
	return idleBuffer_->GetGPUVirtualAddress();
}

D3D12_GPU_VIRTUAL_ADDRESS GPUOcclusionDiagnostics::Prepare(ID3D12Device* device, ID3D12GraphicsCommandList* commands,
	const ResolvedRenderView* view, MaterialPassKind pass, uint32_t& count) {
	static constexpr MaterialPassKind kPasses[] = {MaterialPassKind::ZPrepass, MaterialPassKind::Draw,
		MaterialPassKind::Masked, MaterialPassKind::Transparent};
	count = 0;
	if (!activeView_ || activeView_ != view || pass_ >= std::size(kPasses) || kPasses[pass_] != pass) return 0;
	auto& frame = frames_[GraphicsFrameState::GetCurrentIndex()];
	if (!zeroHeader_) {
		DxUtils::CreateUploadBufferResource(device, zeroHeader_, kHeaderBytes);
		void* data = nullptr;
		D3D12_RANGE empty{};
		if (FAILED(zeroHeader_->Map(0, &empty, &data))) {
			zeroHeader_.Reset();
			return 0;
		}
		std::memset(data, 0, kHeaderBytes);
		zeroHeader_->Unmap(0, nullptr);
	}
	if (!frame.wrote) {
		if (!frame.records) {
			DxUtils::CreateUavBufferResource(device, frame.records, kBufferBytes);
			DxUtils::CreateReadbackBufferResource(device, frame.readback, kBufferBytes);
		}
		// COPY_SOURCEからCOMMONへは前回Resolveで明示的に戻している
		auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(frame.records.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
		commands->ResourceBarrier(1, &barrier);
		commands->CopyBufferRegion(frame.records.Get(), 0, zeroHeader_.Get(), 0, kHeaderBytes);
		barrier = CD3DX12_RESOURCE_BARRIER::Transition(frame.records.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		commands->ResourceBarrier(1, &barrier);
		frame.wrote = true;
	}
	count = kBoundsPerState;
	return frame.records->GetGPUVirtualAddress();
}

void GPUOcclusionDiagnostics::Resolve(ID3D12GraphicsCommandList* commands) {
	activeView_ = nullptr;
	auto& frame = frames_[GraphicsFrameState::GetCurrentIndex()];
	if (!frame.wrote || frame.resolved) return;
	frame.resolved = true;
	auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(frame.records.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
	commands->ResourceBarrier(1, &barrier);
	commands->CopyBufferRegion(frame.readback.Get(), 0, frame.records.Get(), 0, kBufferBytes);
	barrier = CD3DX12_RESOURCE_BARRIER::Transition(frame.records.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
	commands->ResourceBarrier(1, &barrier);
}

void GPUOcclusionDiagnostics::Collect(const Frame& frame) {
	Snapshot next;
	next.serial = frame.serial;
	next.viewProjection = frame.viewProjection;
	if (frame.wrote) {
		const D3D12_RANGE range{0, kBufferBytes};
		void* data = nullptr;
		if (FAILED(frame.readback->Map(0, &range, &data))) return;
		auto* header = static_cast<const uint32_t*>(data);
		std::copy_n(header, 4, next.counts.begin());
		std::copy_n(header + 4, 4, next.triangles.begin());
		auto* records = reinterpret_cast<const Bounds*>(header + 8);
		for (size_t i = 0; i < next.counts.size(); ++i) {
			const auto length = (std::min)(kBoundsPerState, next.counts[i]);
			next.bounds[i].resize(length);
			if (length) std::memcpy(next.bounds[i].data(), records + i * kBoundsPerState, length * sizeof(Bounds));
		}
		const D3D12_RANGE empty{};
		frame.readback->Unmap(0, &empty);
	}
	snapshot_ = std::move(next);
}

void GPUOcclusionDiagnostics::ReleaseInactive(uint32_t count) {
	for (size_t i = count; i < frames_.size(); ++i) frames_[i] = {};
}

void GPUOcclusionDiagnostics::Finalize(GraphicsResourceRetirement* retirement) {
	if (retirement) {
		retirement->Retire(zeroHeader_);
		retirement->Retire(idleBuffer_);
		for (auto& frame : frames_) {
			retirement->Retire(frame.records);
			retirement->Retire(frame.readback);
		}
	}
	*this = {};
}
