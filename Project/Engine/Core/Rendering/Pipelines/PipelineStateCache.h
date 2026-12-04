#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingPlatform.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Pipelines/PipelineState.h>
#include <Engine/Core/Assets/RendererRenderSettings.h>

// c++
#include <memory>
#include <span>
#include <unordered_map>
#include <unordered_set>

namespace Engine {

	//============================================================================
	//	PipelineStateCache structure
	//============================================================================
	/// パイプラインステートキャッシュのキー構造体
	struct PipelineCacheKey {

		// パイプラインアセットID
		AssetID pipelineAsset{};
		// Rendererが提供する形状パイプライン
		AssetID geometryPipelineAsset{};
		// 状態パイプラインが参照するシェーダー
		AssetID pipelineShaderAsset{};
		// 形状パイプラインが参照するシェーダー
		AssetID geometryShaderAsset{};
		// Materialが提供する部分シェーダー
		AssetID shaderOverrideAsset{};
		// バリアントの種類
		PipelineVariantKind resolvedKind = PipelineVariantKind::GraphicsVertex;

		// フォーマットのハッシュ値
		uint64_t formatHash = 0;

		// 機能設定から選択されたバリアント
		uint32_t stateVariantIndex = 0;
		uint32_t geometryVariantIndex = 0;
		// 深度テスト+書き込みを強制した派生PSOか、3Dテキストなど次元で深度挙動を変える用途で別エントリにする
		bool depthForcedTestWrite = false;
		// Shadow Map用にCullModeをNONEへ上書きした派生PSOか
		bool twoSidedRasterizer = false;
		bool wireframe = false;
		SelectionCaptureMode selectionCapture = SelectionCaptureMode::None;
		// 静的サンプラー上書きのハッシュ値
		uint64_t samplerHash = 0;
		// 正規化したRendererの個別描画状態
		RendererRenderSettings rendererSettings{};

		// 比較演算子
		bool operator==(const PipelineCacheKey& rhs) const noexcept;
	};

	//============================================================================
	//	PipelineStateCache class
	//	パイプラインステートキャッシュクラス
	//============================================================================
	class PipelineStateCache {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		PipelineStateCache() = default;
		~PipelineStateCache() = default;
		// 再読み込みによる描画内容の失効を通知する
		uint64_t GetContentRevision() const { return contentRevision_; }

		// パイプラインステートの取得または生成
		const PipelineState* GetORCreate(GraphicsPlatform& graphicsPlatform,
			RenderAssetLibrary& assetLibrary, AssetID pipelineAssetID, PipelineVariantKind desiredKind,
			std::span<const DXGI_FORMAT> runtimeRTVFormats, DXGI_FORMAT runtimeDSVFormat);
		// outVariantを渡すと内部で解決したバリアントを受け取れ、呼び出し側の二重解決を避けられる
		const PipelineState* GetORCreate(GraphicsPlatform& graphicsPlatform,
			RenderAssetLibrary& assetLibrary, AssetID pipelineAssetID, PipelineVariantKind desiredKind,
			std::span<const DXGI_FORMAT> runtimeRTVFormats, DXGI_FORMAT runtimeDSVFormat,
			const GraphicsRuntimeFeatures& runtimeFeatures,
			const PipelineVariantDesc** outVariant = nullptr, bool forceDepthTestWrite = false,
			const PipelineStaticSamplerOverrideSet* samplerOverrides = nullptr,
			AssetID shaderOverrideAssetID = {}, bool forceTwoSidedRasterizer = false,
			const RendererRenderSettings* renderSettings = nullptr, bool wireframe = false,
			SelectionCaptureMode selectionCapture = SelectionCaptureMode::None);
		// 状態、形状ステージ、Materialステージを合成して取得する
		const PipelineState* GetORCreateComposed(GraphicsPlatform& graphicsPlatform,
			RenderAssetLibrary& assetLibrary, AssetID pipelineAssetID, AssetID geometryPipelineAssetID,
			AssetID shaderOverrideAssetID, PipelineVariantKind desiredKind,
			std::span<const DXGI_FORMAT> runtimeRTVFormats, DXGI_FORMAT runtimeDSVFormat,
			const GraphicsRuntimeFeatures& runtimeFeatures,
			const PipelineVariantDesc** outVariant = nullptr,
			bool forceTwoSidedRasterizer = false,
			const RendererRenderSettings* renderSettings = nullptr, bool wireframe = false,
			SelectionCaptureMode selectionCapture = SelectionCaptureMode::None);

		// データクリア
		void Clear();
		// 指定パイプラインアセットIDに一致するエントリを削除する
		void InvalidateByPipelineAsset(AssetID pipelineAssetID);
		// 指定シェーダーを使うPSOを退避し、再生成失敗時に旧PSOへ戻せるようにする
		void InvalidateByShaderAsset(AssetID shaderAssetID);

		// 既に構築済みのグラフィックスパイプラインの統合reflectionを引く、未構築ならnullptr
		// エディタのマテリアルインスペクタがPSOを再生成せずパラメータ一覧を得るために使う
		const ShaderReflectionInfo* FindGraphicsReflection(AssetID pipelineAssetID) const;
		// 部分シェーダーを含む構築済みパイプラインのreflectionを引く
		const ShaderReflectionInfo* FindGraphicsReflection(AssetID pipelineAssetID,
			AssetID shaderOverrideAssetID) const;
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- structure ----------------------------------------------------

		// ハッシュ関数の定義
		struct PipelineCacheKeyHash {
			size_t operator()(const PipelineCacheKey& key) const noexcept;
		};

		//--------- variables ----------------------------------------------------

		// 再読み込みで描画内容を失効させる世代
		uint64_t contentRevision_ = 1;
		std::unordered_map<PipelineCacheKey, std::unique_ptr<PipelineState>, PipelineCacheKeyHash> cache_;
		std::unordered_map<PipelineCacheKey, std::unique_ptr<PipelineState>, PipelineCacheKeyHash> fallbackCache_;
		// 入力が更新されるまで失敗したPSOの再生成を抑える
		std::unordered_set<PipelineCacheKey, PipelineCacheKeyHash> failedKeys_;
		// pipelineAsset別の統合reflection、エディタからPSO再生成なしで参照するために保持する
		std::unordered_map<AssetID, ShaderReflectionInfo> graphicsReflectionByPipeline_;

		//--------- functions ----------------------------------------------------

		// フォーマットのハッシュ値を計算する
		uint64_t HashFormats(std::span<const DXGI_FORMAT> rtvFormats, DXGI_FORMAT dsvFormat);
		// 静的サンプラー上書きのハッシュ値を計算する
		uint64_t HashStaticSamplerOverrides(const PipelineStaticSamplerOverrideSet* samplerOverrides);
	};
} // Engine

