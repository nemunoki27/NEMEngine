#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Pipelines/Stage/ShaderReflection.h>

// c++
#include <filesystem>
#include <utility>
// directX
#include <d3d12shader.h>

namespace Engine {

	//============================================================================
	//	DxShaderCompiler class
	// DXCでHLSLをDXILにコンパイルし、必要なシェーダBlob群を生成する
	//============================================================================
	class DxShaderCompiler {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		DxShaderCompiler() = default;
		~DxShaderCompiler();

		// DXCの初期化(コンパイラインターフェース/インクルードハンドラ等の準備)
		void Init();

		// シェーダーコンパイル
		CompiledShader CompileShader(const std::wstring& filePath,
			const wchar_t* profile, const wchar_t* entry, ShaderStage stage, const wchar_t* libraryExports = nullptr);

		//--------- accessor -----------------------------------------------------

		void SetSourceRoot(std::filesystem::path root) { sourceRoot_ = std::move(root); }
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- variables ----------------------------------------------------

		ComPtr<IDxcUtils> dxcUtils_;
		ComPtr<IDxcCompiler3> dxcCompiler_;
		ComPtr<IDxcIncludeHandler> includeHandler_;
		HMODULE dxcompilerModule_ = nullptr;
		std::filesystem::path sourceRoot_{};
	};
}; // Engine
