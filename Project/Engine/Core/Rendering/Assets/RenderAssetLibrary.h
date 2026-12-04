#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Assets/ShaderAsset.h>
#include <Engine/Core/Rendering/Assets/RenderPipelineAsset.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/Assets/MSDFFontAsset.h>
#include <Engine/Core/Rendering/Assets/RenderTextureAsset.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderPassesAsset.h>

// c++
#include <unordered_map>
#include <unordered_set>
#include <filesystem>
#include <memory>
#include <cctype>

namespace Engine {

	struct FontSourceSnapshot;
	struct ShaderGraphAsset;
	struct ShaderGraphArtifact;

	//============================================================================
	//	RenderAssetLibrary class
	//	描画系アセットをロード、キャッシュするクラス
	//============================================================================
	class RenderAssetLibrary {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		RenderAssetLibrary() = default;
		~RenderAssetLibrary() = default;

		// 初期化
		void Init(AssetDatabase* database);

		// データクリア
		void Clear();

		// アセットIDからデータをロード
		const ShaderAsset* LoadShader(AssetID assetID);
		const RenderPipelineAsset* LoadPipeline(AssetID assetID);
		const MaterialAsset* LoadMaterial(AssetID assetID);
		// 保存済みの定義から編集を始める
		const MaterialAsset* LoadStoredMaterial(AssetID assetID);
		const MaterialAsset* LoadImportedMeshMaterial(AssetID model, uint32_t slot);
		// Shaderのパスと既定値を編集中のマテリアルに解決する
		bool ApplyMaterialShader(MaterialAsset& asset);
		bool ChangeMaterialShader(MaterialAsset& asset, AssetID shader);
		static void ApplyMaterialDefinition(MaterialAsset& asset, const MaterialAsset& definition);
		const MSDFFontAsset* LoadFont(AssetID assetID);
		// FontとAtlasの固定した読込世代を取得する
		std::shared_ptr<const FontSourceSnapshot> LoadFontSource(AssetID assetID);
		const RenderTextureAsset* LoadRenderTexture(AssetID assetID);
		const RenderPassesAsset* LoadRenderPasses(AssetID assetID);
		// 生成済みGraphを参照するMaterial間で共有する
		void RegisterCompiledShaderGraph(AssetID id, const ShaderGraphAsset& graph, ShaderGraphArtifact artifact);
		// Library内の派生Shaderを実行時キャッシュへ登録
		void RegisterDerivedShader(ShaderAsset shader);
		void RegisterDerivedPipeline(RenderPipelineAsset pipeline);
		// プレビュー用の派生Materialを実行時キャッシュへ登録
		void RegisterDerivedMaterial(MaterialAsset material);
		// Inspectorの編集値を描画へ一時的に適用する
		void SetMaterialEditPreview(const void* owner, const MaterialAsset& draft);
		void ClearMaterialEditPreview(const void* owner, AssetID assetID);
		// Scriptの共有Asset変更は元ファイルへ保存しない
		void SetRuntimeMaterial(MaterialAsset material);
		AssetID InstantiateMaterial(const MaterialAsset& source);
		bool IsMaterialInstance(AssetID assetID) const { return runtimeMaterialInstances_.contains(assetID); }
		void SetRuntimeRenderTexture(RenderTextureAsset texture);
		const MaterialAsset* GetRuntimeMaterialBaseline(AssetID assetID) const;
		void ResetRuntimeAssets();
		// Render Passesの未保存プレビューを登録する
		void RegisterPreviewRenderPasses(RenderPassesAsset extension);
		// 編集用プレビューを解除してファイル内容へ戻す
		void DiscardPreviewRenderPasses(AssetID assetID);

		// マテリアルのキャッシュを破棄して次回ロードでファイルから読み直させる、実行中の編集反映に使う
		void InvalidateMaterial(AssetID assetID);
		// シェーダーとパイプラインのアセットキャッシュを破棄する
		void InvalidateShader(AssetID assetID) { shaderCache_.erase(assetID); }
		void InvalidatePipeline(AssetID assetID);
		// 次回の読込を予約し、失敗時は旧Fontを保持する
		void InvalidateFont(AssetID assetID);
		// パーティクルエフェクトのキャッシュを破棄する、実行中の編集反映に使う
		void InvalidateRenderTexture(AssetID assetID) { renderTextureCache_.erase(assetID); }
		void InvalidateRenderPasses(AssetID assetID);

		//--------- accessor -----------------------------------------------------

		AssetDatabase* GetDatabase() const { return database_; }
		// 終了とClearを跨いだFont描画の借用を区別する
		const std::shared_ptr<const uint64_t>& GetFontCacheIdentity() const { return fontCacheIdentity_; }
		// 別Libraryと同じ更新番号でも内容を混同しない
		const std::shared_ptr<const uint64_t>& GetMaterialRevision() const { return materialRevision_; }
		std::weak_ptr<const uint8_t> GetMaterialEditLifetime() const { return materialEditLifetime_; }
		uint64_t GetMaterialPreviewRevision() const { return materialPreviewRevision_; }
		uint64_t GetMaterialPreviewRevision(AssetID assetID) const;
		uint64_t GetMaterialPreviewStateRevision(AssetID assetID) const;
		uint64_t GetMaterialPreviewShadowRevision() const { return materialPreviewShadowRevision_; }
		uint64_t GetRenderPassesRevision() const { return renderPassesRevision_; }
		uint64_t GetRenderPassesRevision(AssetID assetID) const;
		bool HasPreviewRenderPasses(AssetID assetID) const { return renderPassesPreviews_.contains(assetID); }

	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- variables ----------------------------------------------------

		struct CachedShaderGraph;
		struct MaterialEditPreview {
			const void* owner;
			MaterialAsset draft;
		};
		struct MaterialPreviewRevisions {
			uint64_t values = 0;
			uint64_t state = 0;
		};

		AssetDatabase* database_ = nullptr;
		// フォントレイアウトキャッシュの世代判定に使うリビジョン
		uint64_t nextFontContentRevision_ = 1;
		uint64_t renderPassesRevision_ = 1;
		uint64_t renderPassesResetRevision_ = 1;
		std::unordered_map<AssetID, uint64_t> renderPassesAssetRevisions_{};
		std::shared_ptr<const uint64_t> materialRevision_ = std::make_shared<const uint64_t>(1);
		std::shared_ptr<const uint64_t> fontCacheIdentity_ = std::make_shared<const uint64_t>(1);

		// アセットIDからデータへのマップ
		std::unordered_map<AssetID, ShaderAsset> shaderCache_;
		std::unordered_map<AssetID, RenderPipelineAsset> pipelineCache_;
		std::unordered_map<AssetID, MaterialAsset> materialCache_;
		std::unordered_map<AssetID, uint64_t> importedMaterialRevisions_;
		std::unordered_map<AssetID, std::shared_ptr<CachedShaderGraph>> shaderGraphCache_;
		std::unordered_map<AssetID, MaterialAsset> materialVariantSources_;
		std::unordered_map<AssetID, MaterialEditPreview> materialEditPreviews_;
		std::unordered_map<AssetID, MaterialAsset> composedMaterialPreviews_;
		std::unordered_map<AssetID, MaterialPreviewRevisions> materialPreviewRevisions_;
		std::shared_ptr<const uint8_t> materialEditLifetime_ = std::make_shared<const uint8_t>(0);
		uint64_t materialPreviewRevision_ = 0;
		uint64_t materialPreviewShadowRevision_ = 0;
		std::unordered_map<AssetID, std::unordered_set<AssetID>> materialVariantChildren_;
		std::unordered_set<AssetID> loadingMaterials_;
		std::unordered_map<AssetID, std::shared_ptr<const FontSourceSnapshot>> fontCache_;
		std::unordered_set<AssetID> invalidatedFonts_;
		std::unordered_map<AssetID, RenderTextureAsset> renderTextureCache_;
		std::unordered_map<AssetID, RenderPassesAsset> renderPassesCache_;
		std::unordered_map<AssetID, RenderPassesAsset> renderPassesPreviews_;
		std::unordered_map<AssetID, MaterialAsset> runtimeMaterialBaselines_;
		std::unordered_set<AssetID> runtimeMaterialInstances_;
		std::unordered_map<AssetID, RenderTextureAsset> runtimeRenderTextureBaselines_;

		//--------- functions ----------------------------------------------------

		// IDからJSONアセットを読み込みキャッシュへ格納する
		template <typename T> const T* LoadCachedAsset(std::unordered_map<AssetID, T>& cache, AssetID assetID);
		// 読み込んだアセットの実行時参照を解決する
		template <typename T> void ResolveRuntimeReferences(T&) {}
		// シェーダーソース参照を実体パスへ解決する
		void ResolveRuntimeReferences(ShaderAsset& asset);
		// Shader Graph参照を派生Shaderへ解決する
		void ResolveRuntimeReferences(MaterialAsset& asset);
		void InvalidateMaterialVariants(AssetID parent);
		void ForgetMaterialParent(AssetID id);
		// 対象と継承先のプレビューだけを更新する
		void InvalidateComposedMaterialPreviews(AssetID assetID, bool stateChanged, bool shadowChanged = false);
	};
} // namespace Engine
