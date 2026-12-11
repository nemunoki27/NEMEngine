#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Pipelines/Bind/PipelineBindingCache.h>
#include <Engine/Core/Rendering/DxObject/Buffers/FrameConstantBufferAllocator.h>
#include <Engine/Core/Assets/AssetTypes.h>

namespace Engine {

	struct RenderDrawContext;
	struct MeshPreparedBatch;
	//============================================================================
	//	MeshSkinningDispatcher class
	//	Skinningに必要な資源を接続して命令を発行する
	//============================================================================
	class MeshSkinningDispatcher {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		MeshSkinningDispatcher();
		// SkinningのGPU命令を発行して状態を更新する
		bool Dispatch(const RenderDrawContext& context, const MeshPreparedBatch& prepared);
		// 現在の変形頂点からインスタンス別のクラスタ境界を作る
		bool UpdateDeformedBounds(const RenderDrawContext& context, const MeshPreparedBatch& prepared);
	private:
		//========================================================================
		//	private Methods
		//========================================================================

		PipelineBindingCache skinningBindCache_{};
		PipelineBindingCache::SlotID skinConstCBVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID inputVtxSRVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID vtxInflSRVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID skinPaletteSRVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID skinnedVtxUAVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID skinnedPkdVtxUAVSlot_ = PipelineBindingCache::kInvalidSlot;

		AssetID skinningPipeline_{};
		PipelineBindingCache boundsBindings_{};
		PipelineBindingCache::SlotID boundsConstants_, boundsDraws_, boundsIndices_, boundsInstances_, boundsVertices_, boundsStatic_, boundsOutput_;
		FrameConstantBufferAllocator boundsAllocator_{};
		uint64_t boundsFrame_ = UINT64_MAX;
	};
}
