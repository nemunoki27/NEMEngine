#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/RenderPath/IRenderPass.h>
#include <Engine/Core/Rendering/Renderer/Passes/RenderItemBatchDispatcher.h>
#include <Engine/Core/Rendering/Renderer/Backends/Registry/RenderBackendRegistry.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Pipelines/PipelineStateCache.h>
#include <Engine/Core/Rendering/Materials/MaterialResolver.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessAssetGenerator.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessDebugInjector.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessExecutor.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessTemporaryTargetPool.h>
#include <Engine/Core/Rendering/Raytracing/RaytracingPipelineStateCache.h>
#include <Engine/Core/Rendering/Raytracing/RayTracingExecutor.h>

// c++
#include <memory>
#include <vector>

namespace Engine {

	class DepthPrepass;
	// front
	class GraphicsCore;
	struct SceneExecutionContext;
	struct RenderPassPhaseBuckets;
	class RenderSceneBatch;
	class ColorPipelineProcessor;
	class ShadowSceneStampCache;

	//============================================================================
	//	RenderPipelineDeps structure
	//	DeferredRenderPath、RenderPass実装が使うパイプライン依存
	//============================================================================
	struct RenderPipelineDeps {
		std::shared_ptr<ShadowSceneStampCache> shadowStamps;

		RenderSceneBatch* renderBatch = nullptr;
		RenderBackendRegistry* backendRegistry = nullptr;
		RenderAssetLibrary* assetLibrary = nullptr;
		PipelineStateCache* pipelineCache = nullptr;
		MaterialResolver* materialResolver = nullptr;
		RaytracingPipelineStateCache* raytracingPipelineCache = nullptr;
		RayTracingExecutor* rayTracingExecutor = nullptr;
		PostProcessExecutor* postProcessExecutor = nullptr;
		PostProcessTemporaryTargetPool* postProcessTargetPool = nullptr;
		PostProcessDebugInjector* postProcessDebugInjector = nullptr;
		PostProcessAssetGenerator* postProcessAssetGenerator = nullptr;
		ColorPipelineProcessor* colorPipelineProcessor = nullptr;
		const RenderItemBatchDispatcher* dispatcher = nullptr;
	};

	//============================================================================
	//	DeferredRenderPath class
	//	固定描画順のディファードRenderPathを管理・実行するクラス
	//	不透明はGBuffer+LightingPass、半透明はforwardで描く
	//============================================================================
	class DeferredRenderPath {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		DeferredRenderPath() = default;
		~DeferredRenderPath() = default;

		// コピー禁止
		DeferredRenderPath(const DeferredRenderPath&) = delete;
		DeferredRenderPath& operator=(const DeferredRenderPath&) = delete;

		// パスの初期化でdepsはRenderPipelineRunnerが所有するメンバーへのポインタを渡す
		void Initialize(const RenderPipelineDeps& deps, bool materialPreview = false);
		void RetainViews(const std::unordered_set<std::string>& activeViews);
		uint64_t GetShadowAnalysisCount() const;
		// 終了処理
		void Finalize();

		// 1ビュー分の固定描画順を実行する
		void Execute(GraphicsCore& graphicsCore, const RenderPassPhaseBuckets& passBuckets,
			SceneExecutionContext& context);
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		void ExecuteWireframe(GraphicsCore& graphicsCore, const RenderPassPhaseBuckets& passBuckets,
			SceneExecutionContext& context);

		//--------- variables ----------------------------------------------------

		DepthPrepass* depthPrepass_ = nullptr;
		RenderPipelineDeps deps_{};
		std::vector<std::unique_ptr<IRenderPass>> passes_{};
	};
} // Engine

