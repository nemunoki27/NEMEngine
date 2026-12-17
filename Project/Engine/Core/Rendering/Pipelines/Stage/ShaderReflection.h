#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/DxObject/Common/ComPtr.h>
#include <Engine/Core/Rendering/Materials/MaterialParameter.h>

// c++
#include <string>
#include <string_view>
#include <vector>
#include <cstdint>
// directX
#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>

namespace Engine {

	//============================================================================
	//	ShaderReflection structures
	//============================================================================
	// シェーダ―の種類
	enum class ShaderStage : uint32_t {

		None = 0,
		VS = 1 << 0,
		AS = 1 << 1,
		MS = 1 << 2,
		GS = 1 << 3,
		PS = 1 << 4,
		CS = 1 << 5,
		Lib = 1 << 6,
	};
	ShaderStage operator|(ShaderStage a, ShaderStage b);
	ShaderStage& operator|=(ShaderStage& a, ShaderStage b);
	// シェーダーリソースの種類
	enum class ShaderBindingKind {

		CBV,
		SRV,
		UAV,
		Sampler,
		AccelStruct,
	};
	// シェーダーリソースのバインディング情報
	struct ShaderResourceBinding {

		// リソースの名前
		std::string name;
		// 実行時の安定パラメータID
		MaterialParameterID parameterID{};
		// 標準マテリアル上の意味
		MaterialParameterSemantic semantic = MaterialParameterSemantic::None;
		// リソースの種類
		ShaderBindingKind kind;

		UINT bindPoint = 0;
		// 0はTexture等の非有界配列を表す
		UINT bindCount = 1;
		UINT space = 0;
		ShaderStage stageMask = ShaderStage::None;
		D3D_SHADER_INPUT_TYPE rawType{};
		bool exposed = true;
		bool perInstance = false;
	};
	// シェーダー入力セマンティクスの情報
	struct ShaderInputSemantic {

		// セマンティクスの名前
		std::string semanticName;
		UINT semanticIndex = 0;
		UINT registerIndex = 0;
		BYTE mask = 0;
		D3D_REGISTER_COMPONENT_TYPE componentType{};
	};
	// 定数バッファ内の変数情報
	struct ShaderConstantBufferVariable {

		// 変数名
		std::string name;
		// 実行時の安定パラメータID
		MaterialParameterID parameterID{};
		// 標準マテリアル上の意味
		MaterialParameterSemantic semantic = MaterialParameterSemantic::None;
		// 定数バッファ内の開始位置
		UINT offset = 0;
		// 変数が使用するバイト数
		UINT size = 0;

		D3D_SHADER_VARIABLE_CLASS valueClass{};
		D3D_SHADER_VARIABLE_TYPE valueType{};
		UINT rows = 0;
		UINT columns = 0;
		UINT elements = 0;
		UINT declaredComponentCount = 1;
		UINT declaredByteSize = 4;
		// シェーダーで実際に使われているか、padding除外に使う
		bool used = true;
		// 色として編集するか、シェーダー側メタデータで立てる
		bool isColor = false;
		// Bindless番号をTextureアセットとして編集するか
		bool isTexture = false;
		bool exposed = true;
		bool perInstance = false;
	};
	// 定数バッファの情報
	struct ShaderConstantBufferInfo {

		// 定数バッファ名
		std::string name;
		UINT bindPoint = 0;
		UINT space = 0;
		UINT size = 0;

		// バッファ内の変数一覧
		std::vector<ShaderConstantBufferVariable> variables;
	};
	// StructuredBufferの要素レイアウト
	struct ShaderStructuredBufferInfo {

		std::string name;
		UINT bindPoint = 0;
		UINT space = 0;
		UINT stride = 0;
		std::vector<ShaderConstantBufferVariable> variables;
	};
	// シェーダーのリフレクション情報
	struct ShaderReflectionInfo {

		// シェーダーリソースのバインディング情報
		std::vector<ShaderResourceBinding> resources;
		// シェーダー入力セマンティクスの情報
		std::vector<ShaderInputSemantic> inputs;
		// Material値の詰め込みに使う定数バッファ
		std::vector<ShaderConstantBufferInfo> constantBuffers;
		// StructuredBufferの要素サイズとメンバー情報
		std::vector<ShaderStructuredBufferInfo> structuredBuffers;
		uint64_t requiresFlags = 0;

		// コンピュートシェーダーのスレッドグループサイズ
		UINT threadGroupX = 1;
		UINT threadGroupY = 1;
		UINT threadGroupZ = 1;
		// 最適化で消えた変数もMaterial編集欄では非公開を維持する
		std::vector<MaterialParameterID> hiddenParameters;
	};
	// コンパイルされたシェーダーの情報
	struct CompiledShader {

		// シェーダーの種類
		ShaderStage stage{};
		// シェーダーのエントリーポイント
		std::wstring entry;
		// シェーダーのプロファイル
		std::wstring profile;

		// シェーダーのDXILバイナリ
		ComPtr<IDxcBlob> object;
		// Cook済み製品ではdxcompiler.dllを使わず所有する
		std::vector<uint8_t> bytecode;
		// コンパイル失敗時のDXC診断
		std::string diagnostics;
		// シェーダーのリフレクション情報
		ShaderReflectionInfo reflection;

		// 使用できるバイナリを保持しているか
		bool IsValid() const noexcept;
		// コンパイル結果を優先してバイナリの先頭を取得する
		const void* GetBytecodePointer() const noexcept;
		// コンパイル結果を優先してバイナリのサイズを取得する
		size_t GetBytecodeSize() const noexcept;
	};

	// reflectionから指定名の定数バッファを探す、無ければnullptr
	const ShaderConstantBufferInfo* FindConstantBuffer(const ShaderReflectionInfo& reflection, std::string_view name);
	// reflectionから指定名のStructuredBufferを探す
	const ShaderStructuredBufferInfo* FindStructuredBuffer(const ShaderReflectionInfo& reflection, std::string_view name);
	// 複数エクスポートのリフレクション情報を統合する
	void MergeShaderReflection(ShaderReflectionInfo& target,
		const ShaderReflectionInfo& source);

	// 変数のスカラー成分数を安全側に求める、宣言成分数とサイズから1から4で返す
	uint32_t GetVariableComponentCount(const ShaderConstantBufferVariable& variable);
}
