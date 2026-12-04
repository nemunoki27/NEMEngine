#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Assets/ShaderAsset.h>
#include <Engine/Core/Rendering/Assets/RenderPipelineAsset.h>

// c++
#include <filesystem>
#include <string>
#include <string_view>

namespace Engine {

	//============================================================================
	//	ShaderCook structures
	//============================================================================
	struct ShaderCookRequest {

		AssetID shader{};
		ShaderStage stage = ShaderStage::None;
		std::string entry = "main";
		std::string profile;
	};

	struct ShaderCookResult {

		size_t shaderCount = 0;
		size_t stageCount = 0;
		uintmax_t bytecodeSize = 0;
	};

	//============================================================================
	//	ShaderCook class
	//	製品向けDXILとReflectionの生成と読み込みを管理する
	//============================================================================
	struct DecalGraphProgram;
	class ShaderCook {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		ShaderCook() = delete;
		~ShaderCook() = delete;

		// GameBuild manifestに含まれるShader AssetをCookする
		static bool Cook(const std::filesystem::path& manifestPath,
			const std::filesystem::path& outputRoot,
			ShaderCookResult& outResult, std::string& outError);
		// 製品出力かどうか
		static bool IsCookedProduct();
		// Cookに含まれるAssetの種別を取得する
		static bool TryGetAssetType(AssetID assetID, AssetType& outType);
		// Cook済みShader Assetメタデータを取得する
		static bool LoadShaderAsset(AssetID shaderID,
			ShaderAsset& outAsset);
		// Shader Graphから派生したPipelineを取得する
		static bool LoadPipelineAsset(AssetID pipelineID,
			RenderPipelineAsset& outAsset);
		static std::shared_ptr<const DecalGraphProgram> LoadPaintGraph(AssetID shaderID);
		static bool LoadGraphMaterial(AssetID graphID, MaterialAsset& outMaterial);
		static AssetID FindGraphMaterial(std::string_view sourcePath);
		// Cook済みDXILとReflectionを取得する
		static bool Load(const ShaderCookRequest& request,
			CompiledShader& outShader);
	};
} // Engine
