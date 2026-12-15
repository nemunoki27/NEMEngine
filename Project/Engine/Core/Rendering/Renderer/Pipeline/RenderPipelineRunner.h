#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/RenderTargets/RenderColorPrecisionPolicy.h>
#include <Engine/Core/Rendering/Materials/MaterialPaintScene.h>
#include "RenderPreviewResources.h"
#include "RenderPickingState.h"
#include "RenderAssetReloadService.h"
#include "RenderPipelineViewResources.h"
#include "RenderScenePreparation.h"
#include "ParticleMeshSourcePreparation.h"
#include "ParticleCameraDepthPreparation.h"
#include <Engine/Core/Rendering/Renderer/RenderPath/DeferredRenderPath.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/RenderPathResources.h>
#include <Engine/Core/Rendering/Renderer/Queues/RenderQueue.h>
#include <Engine/Core/Rendering/Renderer/Queues/RenderPassItemCollector.h>
#include <Engine/Core/Rendering/Renderer/Views/ViewportRenderService.h>
#include <Engine/Core/Rendering/Renderer/Views/RenderViewTypes.h>
#include <Engine/Core/Rendering/Renderer/Views/RenderFrameTypes.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/RenderTargetRegistry.h>
#include <Engine/Core/Rendering/Renderer/Backends/Registry/RenderBackendRegistry.h>
#include <Engine/Core/Rendering/Renderer/Backends/Registry/RenderExtractorRegistry.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/FrameBatchResourcePool.h>
#include <Engine/Core/Rendering/Renderer/Passes/RenderItemBatchDispatcher.h>
#include <Engine/Core/Rendering/Renderer/Lighting/FrameLightBatch.h>
#include <Engine/Core/Rendering/Renderer/Lighting/AtmosphereEnvironment.h>
#include <Engine/Core/Rendering/Renderer/Lighting/Registry/LightExtractorRegistry.h>
#include <Engine/Core/Rendering/Renderer/Lighting/GPU/ViewLightBufferSet.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Materials/MaterialResolver.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessAssetGenerator.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessDebugInjector.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessExecutor.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessTemporaryTargetPool.h>
#include <Engine/Core/Rendering/PostProcess/Color/ColorPipelineProcessor.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileRuntime.h>
#include <Engine/Core/Rendering/Pipelines/PipelineStateCache.h>
#include <Engine/Core/Rendering/DxObject/Buffers/RenderBufferRegistry.h>
#include <Engine/Core/Rendering/Raytracing/RaytracingSceneBuilder.h>
#include <Engine/Core/Rendering/Renderer/Lighting/GPU/WorldLightIndex.h>
#include <Engine/Core/Rendering/Raytracing/RaytracingPipelineStateCache.h>
#include <Engine/Core/Rendering/Raytracing/RaytracingViewBufferSet.h>
#include <Engine/Core/World/Scene/Serialization/SceneHeader.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/ECS/Systems/Context/SystemContext.h>
#include <Engine/Core/Foundation/Utility/Enum/DimensionType.h>

// c++
#include <memory>
#include <optional>
#include <span>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace Engine {

	// front
	class ECSWorldLifetime;
	struct SceneInstance;
	class MeshRenderBackend;
	class PrimitiveRenderBackend;
	class ParticleRenderBackend;
	//============================================================================
	//	RenderPipelineRunner structures
	//============================================================================
	// レイトレーシング用のシーン実行時情報
	struct RaytracingSceneRuntimeContext {

		ID3D12Resource* tlasResource = nullptr;
		uint32_t instanceCount = 0;
		// レイトレーシング用マテリアルが変化した世代
		uint64_t materialGeneration = 0;
		// BLASとTLASの内容変更を影の再利用へ伝える
		uint64_t geometryGeneration = 0;
		// 非同期テクスチャが全て確定しているか
		bool materialTexturesReady = true;
		bool usesRenderTextureInputs = false;
		std::span<const Matrix4x4> instanceWorldMatrices;
		std::span<const RaytracingGeometryBounds> geometryBounds;
		uint32_t commonLayers = 0;
		uint32_t aoLayers = UINT32_MAX;
		uint64_t probeRevision = 0;
		bool probeReceiversCovered = false;
		std::span<const RaytracingInstanceShaderData> instanceData;
		std::span<const RaytracingHitMaterial> hitMaterials;
		std::function<ID3D12Resource*(GraphicsCore&)> resolveLegacyTLAS;
	};
	// シーンを処理する描画パスの実行に必要なコンテキスト
	class ViewVertexCounter;

	struct SceneExecutionContext {

		ViewVertexCounter* viewVertexCounter = nullptr;
		bool countDrawVertices = false;
		SelectionCaptureMode selectionCapture = SelectionCaptureMode::None;
		DepthTexture2D* renderFeatureOpaqueDepth = nullptr;
		bool sceneColorSnapshotRequired = false;

		// ビューの種類
		RenderViewKind kind = RenderViewKind::Game;
		// 最終表示先に対応する色変換設定
		DisplayOutputSettings displayOutput{};
		// シーンインスタンスの情報
		const SceneInstance* sceneInstance = nullptr;
		const ResolvedRenderView* view = nullptr;
		DepthTexture2D* outputDepth = nullptr;
		// SceneViewのエディター表示で参照するGameView
		const ResolvedRenderView* gameView = nullptr;
		const ResolvedRenderView* cullingView = nullptr;
		// 補助描画の履歴に使う元のCamera
		const ResolvedRenderView* historyView = nullptr;
		// 最終出力へ適用するCameraの画面設定
		ResolvedCameraView postProcessCamera{};
		std::optional<SceneSkyboxInfo> skybox;
		AtmosphereViewData atmosphere{};
		RenderTexture2D* ambientOcclusion = nullptr;
		RenderTexture2D* diffuseGI = nullptr;
		RenderTexture2D* diffuseGICache = nullptr;
		RenderTexture2D* diffuseGIMoments = nullptr;
		uint32_t diffuseGIDebug = 0;
		uint64_t materialPaintRevision = 0;
		MultiRenderTarget* defaultSurface = nullptr;
		// このCameraのトーンマッピング結果をFXAAへ渡す
		MultiRenderTarget* antialiasingSource = nullptr;
		RenderTargetRegistry* targetRegistry = nullptr;
		// 固定RenderPath用の中間レンダーターゲット
		RenderPathResources* resources = nullptr;
		// カリングカメラに対応するHi-Zを持つViewリソース
		RenderPathResources* cullingResources = nullptr;
		bool occlusionDepthPyramidReady = false;
		uint32_t occlusionPhase = 0;
		const Matrix4x4* previousOcclusionViewProjection = nullptr;
		bool particleCameraCaptureRequired = false;
		// ビルボードの計算基準にするビュー
		const ResolvedRenderView* billboardView = nullptr;
		// ツールプレビューなど、1枚のRT内の一部だけへ描く時の描画矩形
		bool useViewportRect = false;
		uint32_t viewportX = 0;
		uint32_t viewportY = 0;
		uint32_t viewportWidth = 0;
		uint32_t viewportHeight = 0;
		// 複数Cameraを合成するときだけ既定サーフェスを最初にクリアする
		bool clearDefaultSurface = true;
		std::optional<Color4> previewClearColor;
		RenderBufferRegistry bufferRegistry{};
		// レイトレーシングの情報
		RaytracingSceneRuntimeContext raytracing{};
		const RaytracingViewConstantsGPU* raytracingViewConstants = nullptr;
		// ツールプレビューなど、TLASを作らない描画ではRayQuery系Variantを選ばない
		bool disableInlineRayTracing = false;
		bool useThumbnailTextures = false;
		// 現在のビューに影強度が0より大きいライトが存在するか
		bool hasShadowCastingLight = false;
		const PerViewLightSet* viewLights = nullptr;
		const LocalLightChanges* localLightChanges = nullptr;
		uint32_t maxWorldCellLights = UINT32_MAX;
		uint64_t lightShadowFilterRevision = 0;
		// SceneViewのデフォルトグリッドを描画する
		bool drawSceneViewDefaultGrid = false;
		bool drawSceneViewSelectionOutline = true;
		bool wireframe = false;
		// SceneViewへ現在の2Dゲームカメラ範囲を描画する
		bool drawSceneView2DCameraBounds = false;
		// 実エディターSceneViewの表示結果にだけSceneComponentOverlayを重ねる
		bool allowSceneComponentOverlay = false;
		// ツールプレビューではVertex版のGraphics Variantを優先する
		bool forceVertexMeshVariant = false;
		// ピッキングなど画面外判定を再利用できない描画ではメッシュカリングを無効化する
		bool disableMeshCulling = false;
		// Shadow Mapでは片面形状も遮蔽物として描く
		bool forceTwoSidedRasterizer = false;
		// ECSワールドとシステムコンテキスト
		ECSWorld* world = nullptr;
		const SystemContext* systemContext = nullptr;
		AssetDatabase* assetDatabase = nullptr;
		RenderAssetLibrary* assetLibrary = nullptr;
		// CameraのRender Passesから構築した実行計画
		const RenderFeatureProfileRuntime* renderPassesRuntime = nullptr;
		uint64_t renderPassesGeneration = 0;

		// ScreenSpaceOutline Mask描画用のper-draw値でScreenSpaceOutlineRendererが
		// Mask描画を呼ぶ直前に設定する、Mask以外のパスでは未使用
		uint32_t screenSpaceOutlineMaskStyleID = 0;
		int32_t screenSpaceOutlineMaskRestrictSubMeshIndex = -1;
		uint32_t screenSpaceOutlineMaskAlphaSource = 0;
		float screenSpaceOutlineMaskAlphaThreshold = 0.1f;
	};

	enum class EntityPreviewKind : uint8_t { Model, Material, ShaderGraph, MaterialThumbnail };

	// エディタツール用のEntityプレビュー描画要求
	struct EntityPreviewRenderRequest {

		ECSWorld* world = nullptr;
		const SystemContext* systemContext = nullptr;
		AssetDatabase* assetDatabase = nullptr;

		const SceneHeader* sceneHeader = nullptr;
		UUID sceneInstanceID{};

		Entity rootEntity = Entity::Null();
		MultiRenderTarget* surface = nullptr;
		ManualRenderCameraState camera{};

		Color4 clearColor = Color4(0.08f, 0.10f, 0.14f, 1.0f);
		// falseなら既存のRT内容を保持したまま描画しProjectPanelのモデルプレビューAtlasで使用する
		bool clearSurface = true;
		bool useViewportRect = false;
		uint32_t viewportX = 0;
		uint32_t viewportY = 0;
		uint32_t viewportWidth = 0;
		uint32_t viewportHeight = 0;
		// プレビュー用RenderTextureにだけ描画するグリッド
		bool drawGrid2D = false;
		bool drawGrid3D = false;
		// RayQueryは無効化したまま、利用可能なら本描画と同じMeshShader経路を使う
		bool forceVertexMeshVariant = false;
		// ProjectPanelの小さいモデル画像だけ縮小Textureを使う
		bool useThumbnailTextures = false;
		EntityPreviewKind kind = EntityPreviewKind::Model;
		AssetID materialPreviewEffect{};
		PaintMaterialSample paintSample{};
	};

	//============================================================================
	//	RenderPipelineRunner class
	//	描画パイプラインの実行を管理するクラス
	//============================================================================
	class RenderPipelineRunner {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		RenderPipelineRunner() = default;
		~RenderPipelineRunner() = default;

		// 初期化
		void Init();

		// フレームの描画要求を受けて実行する
		void Render(GraphicsCore& graphicsCore, const RenderFrameRequest& request);
		// 製品実行前に全描画アセットとGPUリソースを作成する
		void PreloadRuntimeAssets(GraphicsCore& graphicsCore, AssetDatabase& assetDatabase, std::span<const AssetID> assets);

		// 終了処理
		void Finalize();

		// 外部編集されたメッシュをバックエンドで再ロードする、アセットのホットリロードから呼ぶ
		void ReloadMesh(AssetID meshAssetID);

		// 編集されたマテリアルのキャッシュを破棄して実行中に反映する、インスペクタ保存から呼ぶ
		void ReloadMaterial(AssetID materialAssetID);
		// 実行中にシェーダーとパイプラインを再構築する
		void ReloadShader(AssetID shaderAssetID);
		void ReloadPipeline(AssetID pipelineAssetID);
		// 種別と依存関係を解決して描画アセットを再ロードする
		void ReloadAsset(AssetDatabase& assetDatabase, AssetID assetID);
		// Materialの依存ShaderとPipelineを依存先から順に再ロードする
		bool ReloadMaterialDependencies(AssetDatabase& assetDatabase,
			AssetID materialAssetID);

		// 構築済みグラフィックスパイプラインの統合reflectionを引く、未構築ならnullptr
		// マテリアルインスペクタがシェーダーの要求パラメータを自動列挙するために使う
		const ShaderReflectionInfo* FindPipelineGraphicsReflection(AssetID pipelineAssetID) const;

		// マテリアルの構築済みDraw/Transparentパスからグラフィックスreflectionを引く
		const ShaderReflectionInfo* FindMaterialDrawReflection(const MaterialAsset& material) const;
		// マテリアルのRayTracingパスを構築しLibrary reflectionを取得する
		const ShaderReflectionInfo* FindMaterialRayTracingReflection(
			GraphicsCore& graphicsCore, AssetID materialAssetID);
		// マテリアルのComputeパスを構築し編集用Reflectionを取得する
		bool TryGetMaterialComputeReflection(GraphicsCore& graphicsCore,
			AssetID materialAssetID, MaterialPassKind passKind,
			std::vector<ShaderConstantBufferVariable>& outVariables,
			std::vector<ShaderResourceBinding>& outResources,
			std::vector<ShaderResourceBinding>& outSamplers);

		// 描画ビューのサーフェスをバックバッファに描画する
		bool PresentViewToBackBuffer(GraphicsCore& graphicsCore, RenderViewKind kind, AssetID material = {});
		// UI合成画像を指定Windowの色空間へ出力する
		bool PresentTexture(GraphicsCore& graphicsCore, ID3D12GraphicsCommandList* commandList,
			D3D12_GPU_DESCRIPTOR_HANDLE source, const RenderTarget& target,
			const DisplayOutputSettings& output, float sourceWhiteNits);
		// エディタツール専用RenderTextureへ、指定Entityと子階層だけを描画する
		RaytracingPipelineReadiness PrepareRaytracingPreview(GraphicsCore& graphicsCore, const MaterialAsset& material);
		bool RenderEntityPreview(GraphicsCore& graphicsCore, const EntityPreviewRenderRequest& request);
		// プレビューMeshの読込結果を公開し、現在の世代を返す
		uint64_t PreparePreviewMeshes(GraphicsCore& graphicsCore, AssetDatabase& database, std::span<const AssetID> assets);
		// 非同期読込が完了したPreviewのMeshを取得する
		const MeshGPUResource* FindPreviewMesh(AssetID asset) const;

		//--------- accessor -----------------------------------------------------

		ViewportRenderService& GetViewportRenderService() { return *viewportRenderService_.get(); }
		const ViewportRenderService& GetViewportRenderService() const { return *viewportRenderService_.get(); }
		// 描画結果の検証用にView内の色Bufferを貸し出す
		const RenderTexture2D* FindViewColorTexture(RenderViewKind kind, const std::string& name) const;
		// 描画要求したMeshの読込完了を取得する
		bool AreSceneMeshesReady() const;
		RenderAssetLibrary& GetRenderAssetLibrary() { return renderAssetLibrary_; }
		const RenderAssetLibrary& GetRenderAssetLibrary() const { return renderAssetLibrary_; }

		// 種類に応じた描画ビューの情報の取得
		const ResolvedRenderView& GetResolvedView(RenderViewKind kind) const { return (kind == RenderViewKind::Game) ? gameViewState_.view : sceneViewState_.view; }
		// 描画済みの出力画素から2DとGPUピックで使うCameraを選ぶ
		const ResolvedRenderView* FindPickingView(RenderViewKind kind, const Vector2& inputPixel, Vector2& viewPixel) const;

		//今フレームの全ライト
		const FrameLightBatch& GetFrameLightBatch() const { return scenePreparation_.frameLightBatch_; }
		// ルートシーン用のビュー別ライト集合
		const PerViewLightSet& GetResolvedViewLightSet(RenderViewKind kind) const;

		// ピック用のTLASリソースとサブメッシュ情報の取得
		ID3D12Resource* GetGameViewTLASResource() const { return pickingState_.tlasResource_; }
		const std::vector<MeshSubMeshPickRecord>& GetGameViewPickRecords() const { return pickingState_.pickRecords_; }
		const std::vector<uint32_t>& GetGameViewPickRecordOffsets() const { return pickingState_.pickRecordOffsets_; }
		ID3D12Resource* GetSceneViewTLASResource() const { return pickingState_.tlasResource_; }
		const std::vector<MeshSubMeshPickRecord>& GetSceneViewPickRecords() const { return pickingState_.pickRecords_; }
		const std::vector<uint32_t>& GetSceneViewPickRecordOffsets() const { return pickingState_.pickRecordOffsets_; }
		uint64_t GetStaticBLASOriginalBytes() const { return raytracingSceneBuilder_.GetStaticBLASOriginalBytes(); }
		uint64_t GetStaticBLASPublishedBytes() const { return raytracingSceneBuilder_.GetStaticBLASPublishedBytes(); }
		uint64_t GetShadowAnalysisCount() const { return renderPath_.GetShadowAnalysisCount(); }

		// 指定ピクセルを左上に、対象範囲を整数RTへ描画する
		bool RenderMeshPicking(GraphicsCore& graphicsCore,
			RenderViewKind kind, const Vector2& inputPixel,
			MultiRenderTarget& target, std::optional<Dimension> dimensionFilter = std::nullopt, bool region = false);
		bool RenderBrushPicking(GraphicsCore& graphicsCore, MultiRenderTarget& target, bool foliagePlacement,
			std::span<const Entity> surfaces, const Vector2& pixel = {});

		// 指定ビューのGBufferアタッチメントテクスチャを取得する、GBufferデバッグ表示用、未生成はnullptr
		RenderTexture2D* GetViewGBufferTexture(RenderViewKind kind, GBufferAttachment attachment);
		// 表示Cameraの遮蔽結果を参照する
		RenderTexture2D* GetViewAmbientOcclusionTexture(RenderViewKind kind);
		// 指定ビューのSceneMain深度テクスチャを取得する、GBufferデバッグ表示の深度用、未生成はnullptr
		DepthTexture2D* GetViewDepthTexture(RenderViewKind kind);
	private:
		enum class PickingPurpose { Selection, MaterialPaint, Foliage };
		bool RenderFilteredMeshPicking(GraphicsCore& graphicsCore, RenderViewKind kind, const Vector2& inputPixel,
			MultiRenderTarget& target, std::optional<Dimension> dimensionFilter, bool region, PickingPurpose purpose, std::span<const Entity> surfaces = {});
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- structure ----------------------------------------------------

		//--------- variables ----------------------------------------------------

		RenderScenePreparation scenePreparation_{};
		ParticleMeshSourcePreparation particleMeshSources_;
		ParticleCameraDepthPreparation particleCameraDepth_;
		RenderColorPrecisionPolicy colorPrecision_;
		RenderPreviewResources previewResources_{};
		RenderPickingState pickingState_{};

		// ビューポート描画サービス
		std::unique_ptr<ViewportRenderService> viewportRenderService_;
		// 描画ビューごとの状態、ゲーム/シーンで同型
		RenderPipelineViewResources gameViewState_{};
		RenderPipelineViewResources sceneViewState_{};
		// Camera別に描画資源と履歴Textureを所有する
		std::unordered_map<std::string, std::unique_ptr<RenderPipelineViewResources>> cameraStates_{};
		std::shared_ptr<const ECSWorldLifetime> cameraWorldLifetime_{};
		uint64_t historyWorldRevision_ = 0;
		UUID historySceneInstance_{};
		// Game Viewへ順番に合成するCameraごとのView
		std::vector<ResolvedRenderView> gameCameraViews_{};

		// 固定RenderPath
		DeferredRenderPath renderPath_{};

		// レイトレーシングのパイプライン
		RaytracingPipelineStateCache raytracingPipelineStateCache_{};
		// レイトレシーンの構築でBillboardはゲームビューにのみ合わせるため1つでよい
		RaytracingSceneBuilder raytracingSceneBuilder_{};
		WorldLightIndex worldLightIndex_{};
		RayTracingExecutor rayTracingExecutor_{};

		// 描画アイテム抽出器のレジストリ
		RenderExtractorRegistry extractorRegistry_{};
		// 描画アイテムの描画を行うレジストリ
		RenderBackendRegistry backendRegistry_{};
		// ライト抽出器のレジストリ
		LightExtractorRegistry lightExtractorRegistry_{};

		// 描画アセット
		MaterialPaintScene materialPaint_;
		MaterialPaintScene previewPaint_;
		RenderAssetLibrary renderAssetLibrary_;
		PipelineStateCache pipelineStateCache_;
		MaterialResolver materialResolver_;

		// 描画アイテムのバッチングと描画の実行
		RenderItemBatchDispatcher batchDispatcher_{};
		// ComputeShader版PostProcess
		PostProcessExecutor postProcessExecutor_{};
		ColorPipelineProcessor colorPipelineProcessor_{};
		PostProcessTemporaryTargetPool postProcessTargetPool_{};
		PostProcessDebugInjector postProcessDebugInjector_{};
		PostProcessAssetGenerator postProcessAssetGenerator_{};

		RenderAssetReloadService assetReloadService_{ renderAssetLibrary_, pipelineStateCache_,
			raytracingPipelineStateCache_, postProcessExecutor_, rayTracingExecutor_ };

		// ワールド切り替え時の静的バッチキャッシュ破棄用
		ECSWorld* lastRenderedWorld_ = nullptr;

		// 型付きMeshバックエンドのキャッシュで毎フレームのdynamic_castを避ける
		MeshRenderBackend* meshBackend_ = nullptr;
		PrimitiveRenderBackend* primitiveBackend_ = nullptr;
		ParticleRenderBackend* particleBackend_ = nullptr;

		//--------- functions ----------------------------------------------------

		// 現在深度と前回Camera出力を粒子のGPU更新へ渡す
		ParticleGPUFrameInputs PrepareParticleFrameInputs(GraphicsCore& graphics,
			const RenderFrameRequest& request, const SceneInstance* scene);

		// 描画Cameraの資源を取得する
		RenderPipelineViewResources& GetCameraState(const ResolvedRenderView& view);
		// Panelから参照するCameraの資源を検索する
		RenderPipelineViewResources& FindCameraState(RenderViewKind kind);
		const RenderPipelineViewResources& FindCameraState(RenderViewKind kind) const;
		// 描画ビューのサーフェスを要求に応じて同期する
		void SyncRequestedSurfaces(GraphicsCore& graphicsCore, const RenderFrameRequest& request);
		// 描画ビューの情報を要求に応じて確定させる
		void ResolveViews(const RenderFrameRequest& request);

		// ShaderGraphと描画パスから参照するGBufferを登録する
		static void RegisterSceneMaterialInputs(SceneExecutionContext& context);
		static void RegisterSceneTLAS(SceneExecutionContext& context);
		bool DrawPreviewEffect(GraphicsCore& graphicsCore, SceneExecutionContext& context, AssetID material);
		// ビューの情報に応じたコンテキストを構築
		SceneExecutionContext BuildViewExecutionContext(GraphicsCore& graphicsCore,
			const RenderFrameRequest& request, const SceneInstance* sceneInstance,
			RenderViewKind kind, const ResolvedRenderView& view);
	};
} // Engine
