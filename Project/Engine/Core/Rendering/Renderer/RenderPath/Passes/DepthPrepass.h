#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/RenderPath/IRenderPass.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/DeferredRenderPath.h>
#include <Engine/Core/Rendering/Pipelines/Bind/PipelineBindingCache.h>
#include <Engine/Core/Rendering/DxObject/Buffers/FrameConstantBufferAllocator.h>
#include <Engine/Core/Assets/AssetTypes.h>

// c++
#include <array>

namespace Engine {

	//============================================================================
	//	DepthPrepass class
	//	不透明キューの深度プリパスでオーバーDraw削減パス
	//============================================================================
	class DepthPrepass :
		public IRenderPass {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		explicit DepthPrepass(const RenderPipelineDeps& deps);
		~DepthPrepass() override = default;

		void Execute(GraphicsCore& graphicsCore, const RenderPassPhaseBuckets& passBuckets,
			SceneExecutionContext& context) override;

		//--------- accessor -----------------------------------------------------

		bool HasDrawItems() const { return !itemScratch_.empty(); }
		RenderPathPassKind GetKind() const override { return RenderPathPassKind::DepthPrepass; }
		void BuildDepthPyramid(GraphicsCore& graphicsCore, SceneExecutionContext& context);
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- variables ----------------------------------------------------

		const RenderPipelineDeps& deps_;
		std::vector<const RenderItem*> itemScratch_;
		FrameConstantBufferAllocator constantAllocator_{};
		uint64_t constantAllocatorFrameSerial_ = 0;
		AssetID depthPyramidPipeline_{};
		PipelineBindingCache bindCache_{};
		PipelineBindingCache::SlotID constantsCBVSlot_ =
			PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID sourceDepthSRVSlot_ =
			PipelineBindingCache::kInvalidSlot;
		std::array<PipelineBindingCache::SlotID, 4> outputDepthUAVSlots_{};

		//--------- functions ----------------------------------------------------

		// 深度プリパス対象アイテムを収集する
		void CollectItems(const SceneExecutionContext& context, const RenderPassPhaseBuckets& passBuckets);

	};
} // Engine
