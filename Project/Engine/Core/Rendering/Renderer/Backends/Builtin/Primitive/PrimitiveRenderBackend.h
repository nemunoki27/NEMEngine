#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Views/RenderCameraHistory.h>
#include <Engine/Core/Rendering/Renderer/Backends/Core/BuiltinRenderBackendBase.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Primitive/PrimitiveBatchResources.h>
#include <Engine/Core/Rendering/Primitive/PrimitiveGeometryManager.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/FrameBatchResourcePool.h>
#include <Engine/Core/Rendering/Renderer/Lighting/GPU/Light2DDrawBindings.h>
#include <Engine/Core/Rendering/Renderer/Outline/ScreenSpaceOutlineGPUTypes.h>

// c++
#include <array>
#include <vector>

namespace Engine {

	//============================================================================
	//	PrimitiveRenderBackend class
	//	プロシージャル形状を共有ジオメトリでインスタンシング描画する、不透明はGBuffer半透明はフォワード
	//============================================================================
	class PrimitiveRenderBackend :
		public BuiltinRenderBackendBase {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		PrimitiveRenderBackend();
		~PrimitiveRenderBackend() override;

		void BeginFrame(GraphicsCore& graphicsCore) override;

		void DrawBatch(const RenderDrawContext& context, std::span<const RenderItem* const> items) override;
		bool CanBatch(const RenderItem& first, const RenderItem& next, const GraphicsRuntimeFeatures& features) const override;

		//--------- accessor -----------------------------------------------------

		uint32_t GetID() const override { return RenderBackendID::Primitive; }
		// レイトレ側から共有ジオメトリを参照するため公開する
		PrimitiveGeometryManager& GetGeometryManager() { return geometryManager_; }
	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- variables ----------------------------------------------------

		// 形状ハッシュ単位で共有するジオメトリ
		PrimitiveGeometryManager geometryManager_{};
		bool geometryManagerInitialized_ = false;

		FrameBatchResourcePool<PrimitiveBatchResources> resourcePool_;
		std::vector<PrimitiveInstanceData> instanceScratch_;
		RenderCameraHistory cameraHistory_{};

		PipelineBindingCache::SlotID meshConstantsCBVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID verticesSRVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID instancesSRVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID indicesSRVSlot_ = PipelineBindingCache::kInvalidSlot;
		Light2DDrawBindings light2DBindings_;
		PipelineBindingCache::SlotID light2DCBVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID outlineMaskCBVSlot_ = PipelineBindingCache::kInvalidSlot;

		//--------- functions ----------------------------------------------------

		// バッチのインスタンスデータを集める
		void CollectInstances(const RenderDrawContext& context, std::span<const RenderItem* const> items,
			std::vector<PrimitiveInstanceData>& outInstances, const MaterialParameterSet* defaults) const;
	};
} // Engine
