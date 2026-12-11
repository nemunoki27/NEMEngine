#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Queues/RenderQueue.h>
#include <Engine/Core/Rendering/Core/RenderingFeatureTypes.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphFrameConstants.h>

// c++
#include <span>
#include <array>

namespace Engine {

	// front
	class GraphicsCore;
	class RenderSceneBatch;
	struct ResolvedRenderView;
	struct SystemContext;
	class AssetDatabase;
	class RenderAssetLibrary;
	class PipelineStateCache;
	class MaterialResolver;
	class RenderBufferRegistry;

	//============================================================================
	//	IRenderBackend structures
	//============================================================================
	// 描画コンテキスト
	class ViewVertexCounter;

	struct RenderDrawContext {

		bool wireframe = false;

		ViewVertexCounter* vertexCounter = nullptr;
		D3D12_GPU_VIRTUAL_ADDRESS occlusionDiagnosticAddress = 0;
		uint32_t occlusionDiagnosticCount = 0;

		GraphicsCore* graphicsCore = nullptr;
		// 実際に描画するビュー
		const ResolvedRenderView* view = nullptr;
		// カリング判定に使用するビューでSceneViewでもGameViewを指す場合がある
		const ResolvedRenderView* cullingView = nullptr;
		// ビルボード計算に使用するビューでSceneViewでもGameViewを指す場合がある
		const ResolvedRenderView* billboardView = nullptr;
		// 補助描画で履歴を参照する元のビュー
		const ResolvedRenderView* historyView = nullptr;
		const SystemContext* systemContext = nullptr;
		const RenderSceneBatch* batch = nullptr;
		// ライトなど、描画パス共通で使うGPUバッファの参照先
		const RenderBufferRegistry* bufferRegistry = nullptr;
		AssetDatabase* assetDatabase = nullptr;
		RenderAssetLibrary* assetLibrary = nullptr;
		PipelineStateCache* pipelineCache = nullptr;
		MaterialResolver* materialResolver = nullptr;

		// この描画で使用するGPU機能でプレビューでは一部機能を落としてVariantを選ぶ
		GraphicsRuntimeFeatures runtimeFeatures{};
		// カリング対象ViewのHi-Zが現在フレーム分まで生成済みか
		bool occlusionDepthPyramidReady = false;
		uint32_t occlusionPhase = 0;
		const Matrix4x4* previousOcclusionViewProjection = nullptr;
		// ツールプレビューではMeshShader/RayQueryを避け、Vertex版のGraphics Variantを優先する
		bool forceVertexMeshVariant = false;
		bool useThumbnailTextures = false;
		SelectionCaptureMode selectionCapture = SelectionCaptureMode::None;
		// 現在の描画先に設定したピクセル単位の矩形
		Vector4 viewport{0.0f, 0.0f, 0.0f, 0.0f};

		// 現在バインド中の描画先フォーマット
		std::array<DXGI_FORMAT, 8> rtvFormats{};
		uint32_t numRTVFormats = 0;
		DXGI_FORMAT dsvFormat = DXGI_FORMAT_UNKNOWN;

		// 描画で使用するMaterialパス
		MaterialPassKind passKind = MaterialPassKind::Draw;
		// 通常描画へ適用するRendererの個別設定
		const RendererRenderSettings* renderSettings = nullptr;
		bool depthOnly = false;
		bool forceTwoSidedRasterizer = false;

		// ScreenSpaceOutline Mask描画でこの描画単位へ渡すStyle IDとSubMesh制限
		// 0なら描画せずMask以外のパスでは未使用
		uint32_t screenSpaceOutlineMaskStyleID = 0;
		int32_t screenSpaceOutlineMaskRestrictSubMeshIndex = -1;
		uint32_t screenSpaceOutlineMaskAlphaSource = 0;
		float screenSpaceOutlineMaskAlphaThreshold = 0.1f;

		std::span<const DXGI_FORMAT> GetRTVFormats() const { return std::span<const DXGI_FORMAT>(rtvFormats.data(), numRTVFormats); }
	};

	//============================================================================
	//	IRenderBackend class
	//	描画インターフェース
	//============================================================================
	class IRenderBackend {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		IRenderBackend() = default;
		virtual ~IRenderBackend() = default;

		// フレーム開始
		virtual void BeginFrame([[maybe_unused]] GraphicsCore& graphicsCore) {}

		// 描画アイテムの描画
		virtual void DrawBatch(const RenderDrawContext& context, std::span<const RenderItem* const> items) = 0;
		// 描画アイテムが同一バッチにまとめられるか
		virtual bool CanBatch(const RenderItem& first, const RenderItem& next, const GraphicsRuntimeFeatures& features) const = 0;

		//--------- accessor -----------------------------------------------------

		// 描画IDを取得
		virtual uint32_t GetID() const = 0;
	};
} // Engine
