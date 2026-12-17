#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Assets/RenderPipelineAsset.h>
#include <Engine/Core/Assets/AssetTypes.h>
#include <Engine/Core/Assets/RenderComponentTypes.h>
#include <Engine/Core/Assets/RendererRenderSettings.h>
#include <Engine/Core/Foundation/Math/Math.h>

// c++
#include <memory>
#include <string_view>
#include <variant>

namespace Engine {

	struct DecalGraphProgram;

	//============================================================================
	//	MaterialAsset structures
	//============================================================================
	// マテリアルの種類
	enum class MaterialDomain : uint8_t {

		Surface,
		UI,
		Fullscreen,
		Compute,
		RayTracing,
		Decal,
		Skybox,
	};
	// マテリアルを使用する描画機能
	enum class MaterialUsage : uint8_t {

		Generic,
		Mesh,
		Particle,
		Sprite,
		Text,
		Line,
		Decal,
	};

	// マテリアル内の固定パス種別
	enum class MaterialPassKind : uint8_t {

		Invalid = 0,
		ZPrepass,
		EditorPicking,
		Draw,
		Masked,
		Transparent,
		Outline,
		OutlineStencilWrite,
		OutlineStencilTest,
		ScreenSpaceOutlineMask,
		ScreenSpaceOutlineCoverageMask,
		ScreenSpaceOutlineDilateHorizontal,
		ScreenSpaceOutlineDilateVertical,
		ScreenSpaceOutlineComposite,
		Blit,
		Fullscreen,
		PostProcess,
		RayTracing,
	};

	enum class MaterialPassTarget : uint8_t { Any, Sprite, Primitive2D };

	// マテリアルのパス情報
	struct MaterialPassBinding {

		// パスの種類
		MaterialPassKind passKind = MaterialPassKind::Invalid;
		// 使用されるパイプラインアセット
		AssetID pipeline{};
		// パイプラインのステージを上書きする部分シェーダー
		AssetID shaderOverride{};
		// パイプラインバリアントの種類
		PipelineVariantKind preferredVariant = PipelineVariantKind::GraphicsVertex;
		// 同じ表面でも頂点入力の異なる描画パスを区別する
		MaterialPassTarget target = MaterialPassTarget::Any;
	};

	// マテリアルがRendererの描画順序とブレンドを決定する場合の設定
	struct MaterialRenderState {

		bool overridesRenderer = false;
		int32_t renderQueue = -1;
		MaterialSurfaceMode surfaceMode = MaterialSurfaceMode::Opaque;
		RenderPhase phase = RenderPhase::Opaque;
		BlendMode blendMode = BlendMode::Normal;
		bool castShadows = true;
		bool receiveShadows = true;
		bool alphaClipping = false;
		MaterialDepthWriteMode depthWriteMode = MaterialDepthWriteMode::Auto;
		bool allowSurfaceOverride = false;
		bool surfaceOverride = false;
		RendererRenderSettings raster{};

		bool operator==(const MaterialRenderState&) const = default;
	};

	// マテリアルアセットの情報
	struct MaterialAsset {

		// アセットID
		AssetID guid{};
		// マテリアルの名前
		std::string name;
		// マテリアルの種類
		MaterialDomain domain = MaterialDomain::Surface;
		// マテリアルを使用する描画機能
		MaterialUsage usage = MaterialUsage::Generic;
		// マテリアルを定義するShader
		AssetID shader{};
		// 見た目を生成するShader Graph
		AssetID shaderGraph{};
		// 頂点位置を置き換えない生成済みグラフ
		bool graphPreservesMeshPosition = false;
		// コンパイル時に背景色を参照しないと確認できたグラフ
		bool graphSkipsSceneColor = false;
		// 親のShaderを継承するVariantの参照先
		AssetID parent{};
		// Shader Graphなど見た目と描画状態を一体で扱うMaterialの設定
		MaterialRenderState renderState{};

		// 使用されるパスのリスト
		std::vector<MaterialPassBinding> passes;
		// ID順に保持するマテリアル既定値
		MaterialParameterSet parameters;
		std::shared_ptr<const DecalGraphProgram> decalGraph;
		std::shared_ptr<const DecalGraphProgram> paintGraph;
		// 元Graphの再生成時に保持する公開値
		std::vector<MaterialParameterID> graphOverrides;
		// Cook後もRendererから個別に指定できる値を識別する
		bool usesGraphParameters = false;
		std::vector<MaterialParameterID> perInstanceParameters;
	};

	// json変換
	bool FromJson(const nlohmann::json& data, MaterialAsset& outAsset);
	nlohmann::json ToJson(const MaterialAsset& asset);
	// Shaderの既定キューを含む描画順を解決する
	int32_t ResolveMaterialRenderQueue(const MaterialRenderState& state);
	// 親の描画設定へVariantの値を重ねる
	MaterialAsset ComposeMaterialVariant(const MaterialAsset& parent, const MaterialAsset& variant);

	// 標準PBR描画に必要なPassと既定値を持つMeshマテリアルを生成する
	MaterialAsset CreateDefaultMeshMaterialAsset(std::string_view name);
	// 投影用の標準Materialを生成する
	MaterialAsset CreateDefaultDecalMaterialAsset(std::string_view name);

	// マテリアルアセットからパス情報を検索する
	MaterialPassBinding* FindPass(MaterialAsset& asset, MaterialPassKind passKind);
	const MaterialPassBinding* FindPass(const MaterialAsset& asset, MaterialPassKind passKind);
	const MaterialPassBinding* FindPass(const MaterialAsset& asset, MaterialPassKind passKind, MaterialPassTarget target);
} // Engine
