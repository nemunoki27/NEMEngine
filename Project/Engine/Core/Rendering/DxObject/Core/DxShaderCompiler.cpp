#include "DxShaderCompiler.h"

using namespace Engine;

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Diagnostics/Assert.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Rendering/DxObject/Core/DxShaderReflectionParser.h>
#include "ShaderSourceIncludeHandler.h"
#include "DxShaderCache.h"
#include <Engine/Core/Foundation/Build/BuildConfig.h>
#include <Engine/Core/Foundation/Serialization/ContentHash.h>
#include <Engine/Core/Foundation/Time/StartupProfiler.h>

// c++
#include <algorithm>
#include <filesystem>
#include <vector>

//============================================================================
//	DxShaderCompiler classMethods
//============================================================================
namespace {

	// D3D_SHADER_INPUT_TYPEからShaderBindingKindへの変換
	static ShaderBindingKind ToShaderBindingKind(D3D_SHADER_INPUT_TYPE type) {

		switch (type) {
			//============================================================================
			//	定数バッファ
			//============================================================================
		case D3D_SIT_CBUFFER:
			return ShaderBindingKind::CBV;
			//============================================================================
			//	SRV
			//============================================================================
		case D3D_SIT_TEXTURE:
		case D3D_SIT_TBUFFER:
		case D3D_SIT_STRUCTURED:
		case D3D_SIT_BYTEADDRESS:
			return ShaderBindingKind::SRV;
			//============================================================================
			//	UAV
			//============================================================================
		case D3D_SIT_UAV_RWTYPED:
		case D3D_SIT_UAV_RWSTRUCTURED:
		case D3D_SIT_UAV_RWBYTEADDRESS:
		case D3D_SIT_UAV_APPEND_STRUCTURED:
		case D3D_SIT_UAV_CONSUME_STRUCTURED:
		case D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER:
			return ShaderBindingKind::UAV;
			//============================================================================
			//	サンプラー
			//============================================================================
		case D3D_SIT_SAMPLER:
			return ShaderBindingKind::Sampler;
			//============================================================================
			//	サンプラー
			//============================================================================
		case D3D_SIT_RTACCELERATIONSTRUCTURE:
			return ShaderBindingKind::AccelStruct;
		}
		// 未対応
		Assert::Call(false, "未対応のD3D_SHADER_INPUT_TYPEです");
		// デフォルトはCBVとする
		return ShaderBindingKind::CBV;
	}

	UINT GetDeclaredComponentCount(const D3D12_SHADER_TYPE_DESC& typeDesc) {

		UINT count = 1;
		switch (typeDesc.Class) {
		case D3D_SVC_VECTOR:
			count = (std::max)(1u, typeDesc.Columns);
			break;
		case D3D_SVC_MATRIX_ROWS:
		case D3D_SVC_MATRIX_COLUMNS:
			count = (std::max)(1u, typeDesc.Rows) * (std::max)(1u, typeDesc.Columns);
			break;
		case D3D_SVC_SCALAR:
		default:
			count = 1;
			break;
		}

		if (typeDesc.Elements > 0) {
			count *= typeDesc.Elements;
		}
		return (std::max)(1u, count);
	}

	UINT GetDeclaredScalarByteSize(D3D_SHADER_VARIABLE_TYPE type) {

		switch (type) {
		case D3D_SVT_BOOL:
		case D3D_SVT_INT:
		case D3D_SVT_UINT:
		case D3D_SVT_FLOAT:
			return 4;
		default:
			return 4;
		}
	}
	// シェーダーリフレクション情報のパース
	ShaderReflectionInfo ParseShaderReflection(ShaderStage stage, ID3D12ShaderReflection* reflection) {

		ShaderReflectionInfo out{};

		D3D12_SHADER_DESC shaderDesc{};
		reflection->GetDesc(&shaderDesc);
		// シェーダーリソースのバインディング情報を取得
		for (UINT i = 0; i < shaderDesc.BoundResources; ++i) {

			D3D12_SHADER_INPUT_BIND_DESC bindDesc{};
			reflection->GetResourceBindingDesc(i, &bindDesc);
			ShaderResourceBinding binding{};
			binding.name = bindDesc.Name ? bindDesc.Name : "";
			binding.parameterID = MaterialParameterID::FromName(binding.name);
			binding.semantic = ResolveMaterialParameterSemantic(binding.name);
			binding.kind = ToShaderBindingKind(bindDesc.Type);
			binding.bindPoint = bindDesc.BindPoint;
			binding.bindCount = bindDesc.BindCount;
			binding.space = bindDesc.Space;
			binding.stageMask = stage;
			binding.rawType = bindDesc.Type;

			// 取得したバインディング情報をリストに追加
			out.resources.emplace_back(std::move(binding));
		}
		// 定数バッファの内部変数を取得する
		// RootSignatureの生成には不要だが、PostProcessのMaterial Parametersを
		// HLSL側のオフセットへ詰めるために保持しておく
		for (UINT i = 0; i < shaderDesc.ConstantBuffers; ++i) {

			ID3D12ShaderReflectionConstantBuffer* constantBuffer = reflection->GetConstantBufferByIndex(i);
			if (!constantBuffer) {
				continue;
			}

			D3D12_SHADER_BUFFER_DESC bufferDesc{};
			if (FAILED(constantBuffer->GetDesc(&bufferDesc))) {
				continue;
			}

			ShaderConstantBufferInfo bufferInfo{};
			bufferInfo.name = bufferDesc.Name ? bufferDesc.Name : "";
			bufferInfo.size = bufferDesc.Size;

			const bool isStructuredBuffer = bufferDesc.Type == D3D_CT_RESOURCE_BIND_INFO;
			// BoundResources側の情報と名前で突き合わせ、register番号も保持する
			for (const ShaderResourceBinding& resource : out.resources) {
				const ShaderBindingKind expectedKind = isStructuredBuffer ?
					ShaderBindingKind::SRV : ShaderBindingKind::CBV;
				if (resource.kind == expectedKind && resource.name == bufferInfo.name) {
					bufferInfo.bindPoint = resource.bindPoint;
					bufferInfo.space = resource.space;
					break;
				}
			}

			bufferInfo.variables.reserve(bufferDesc.Variables);
			for (UINT variableIndex = 0; variableIndex < bufferDesc.Variables; ++variableIndex) {

				ID3D12ShaderReflectionVariable* variable = constantBuffer->GetVariableByIndex(variableIndex);
				if (!variable) {
					continue;
				}

				D3D12_SHADER_VARIABLE_DESC variableDesc{};
				if (FAILED(variable->GetDesc(&variableDesc))) {
					continue;
				}

				ID3D12ShaderReflectionType* type = variable->GetType();
				D3D12_SHADER_TYPE_DESC typeDesc{};
				const bool hasType = type && SUCCEEDED(type->GetDesc(&typeDesc));

				// StructuredBufferの要素structは1変数として現れるため、メンバを展開してフラットなレイアウトにする
				if (hasType && typeDesc.Class == D3D_SVC_STRUCT && typeDesc.Members > 0) {

					for (UINT memberIndex = 0; memberIndex < typeDesc.Members; ++memberIndex) {

						ID3D12ShaderReflectionType* memberType = type->GetMemberTypeByIndex(memberIndex);
						const char* memberName = type->GetMemberTypeName(memberIndex);
						if (!memberType || !memberName) {
							continue;
						}
						D3D12_SHADER_TYPE_DESC memberDesc{};
						if (FAILED(memberType->GetDesc(&memberDesc))) {
							continue;
						}

						ShaderConstantBufferVariable memberInfo{};
						memberInfo.name = memberName;
						memberInfo.parameterID = MaterialParameterID::FromName(memberInfo.name);
						memberInfo.semantic = ResolveMaterialParameterSemantic(memberInfo.name);
						// memberDesc.Offsetは要素struct内での相対オフセットなので変数先頭と合算する
						memberInfo.offset = variableDesc.StartOffset + memberDesc.Offset;
						memberInfo.valueClass = memberDesc.Class;
						memberInfo.valueType = memberDesc.Type;
						memberInfo.rows = memberDesc.Rows;
						memberInfo.columns = memberDesc.Columns;
						memberInfo.elements = memberDesc.Elements;
						memberInfo.declaredComponentCount = GetDeclaredComponentCount(memberDesc);
						memberInfo.declaredByteSize =
							memberInfo.declaredComponentCount * GetDeclaredScalarByteSize(memberDesc.Type);
						// TYPE_DESCはSizeを持たないため宣言バイト数で代用する
						memberInfo.size = memberInfo.declaredByteSize;
						bufferInfo.variables.emplace_back(std::move(memberInfo));
					}
					continue;
				}

				ShaderConstantBufferVariable variableInfo{};
				variableInfo.name = variableDesc.Name ? variableDesc.Name : "";
				variableInfo.parameterID = MaterialParameterID::FromName(variableInfo.name);
				variableInfo.semantic = ResolveMaterialParameterSemantic(variableInfo.name);
				variableInfo.offset = variableDesc.StartOffset;
				variableInfo.size = variableDesc.Size;
				// 未使用変数はpaddingとみなして編集対象から外す
				variableInfo.used = (variableDesc.uFlags & D3D_SVF_USED) != 0;

				if (hasType) {

					variableInfo.valueClass = typeDesc.Class;
					variableInfo.valueType = typeDesc.Type;
					variableInfo.rows = typeDesc.Rows;
					variableInfo.columns = typeDesc.Columns;
					variableInfo.elements = typeDesc.Elements;
					variableInfo.declaredComponentCount = GetDeclaredComponentCount(typeDesc);
					variableInfo.declaredByteSize =
						variableInfo.declaredComponentCount * GetDeclaredScalarByteSize(typeDesc.Type);
				}
				if (!variableInfo.name.empty()) {
					bufferInfo.variables.emplace_back(std::move(variableInfo));
				}
			}
			if (!bufferInfo.name.empty()) {
				if (isStructuredBuffer) {

					ShaderStructuredBufferInfo structuredInfo{};
					structuredInfo.name = std::move(bufferInfo.name);
					structuredInfo.bindPoint = bufferInfo.bindPoint;
					structuredInfo.space = bufferInfo.space;
					structuredInfo.stride = bufferInfo.size;
					structuredInfo.variables = std::move(bufferInfo.variables);
					out.structuredBuffers.emplace_back(std::move(structuredInfo));
				} else {
					out.constantBuffers.emplace_back(std::move(bufferInfo));
				}
			}
		}

		// コンピュートシェーダーの場合、スレッドグループサイズを取得する
		if (Algorithm::HasFlag<ShaderStage>(stage, ShaderStage::CS)) {

			reflection->GetThreadGroupSize(&out.threadGroupX, &out.threadGroupY, &out.threadGroupZ);
		}
		// 頂点シェーダー
		if (Algorithm::HasFlag<ShaderStage>(stage, ShaderStage::VS)) {
			for (UINT i = 0; i < shaderDesc.InputParameters; ++i) {

				D3D12_SIGNATURE_PARAMETER_DESC parameterDesc{};
				reflection->GetInputParameterDesc(i, &parameterDesc);
				ShaderInputSemantic input{};
				input.semanticName = parameterDesc.SemanticName ? parameterDesc.SemanticName : "";
				input.semanticIndex = parameterDesc.SemanticIndex;
				input.registerIndex = parameterDesc.Register;
				input.mask = parameterDesc.Mask;
				input.componentType = parameterDesc.ComponentType;

				// 取得した入力セマンティクスの情報をリストに追加
				out.inputs.emplace_back(std::move(input));
			}
		}
		out.requiresFlags = reflection->GetRequiresFlags();
		return out;
	}
}

DxShaderCompiler::~DxShaderCompiler() {

	includeHandler_.Reset();
	dxcCompiler_.Reset();
	dxcUtils_.Reset();
	if (dxcompilerModule_) {
		FreeLibrary(dxcompilerModule_);
		dxcompilerModule_ = nullptr;
	}
}

void DxShaderCompiler::Init() {

	dxcUtils_ = nullptr;
	dxcCompiler_ = nullptr;
	includeHandler_ = nullptr;

	dxcompilerModule_ = LoadLibraryW(L"dxcompiler.dll");
	Assert::Call(dxcompilerModule_ != nullptr, "dxcompiler.dllを読み込めませんでした");
	if (!dxcompilerModule_) {
		return;
	}
	using DxcCreateInstanceFunction =
		HRESULT(WINAPI*)(REFCLSID, REFIID, LPVOID*);
	const auto createInstance = reinterpret_cast<DxcCreateInstanceFunction>(
		GetProcAddress(dxcompilerModule_, "DxcCreateInstance"));
	Assert::Call(createInstance != nullptr, "DxcCreateInstanceが見つかりません");
	if (!createInstance) {
		return;
	}

	HRESULT hr = createInstance(CLSID_DxcUtils, IID_PPV_ARGS(&dxcUtils_));
	Assert::Call(SUCCEEDED(hr), "DXC Utilityの作成に失敗しました");
	hr = createInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&dxcCompiler_));
	Assert::Call(SUCCEEDED(hr), "DXC Compilerの作成に失敗しました");

	hr = dxcUtils_->CreateDefaultIncludeHandler(&includeHandler_);
	Assert::Call(SUCCEEDED(hr), "DXC Include Handlerの作成に失敗しました");
}

CompiledShader DxShaderCompiler::CompileShader(const std::wstring& filePath,
	const wchar_t* profile, const wchar_t* entry, ShaderStage stage, const wchar_t* libraryExports) {

	// 初期設定
	CompiledShader out{};
	out.stage = stage;
	out.entry = entry;
	out.profile = profile;
	// Cookでは取り込んだ入力以外のソースを使用しない
	if (!sourceRoot_.empty() && !IsShaderSourceWithinRoot(filePath, sourceRoot_)) {
		Logger::Output(LogType::Engine, spdlog::level::err, "[ShaderCompileError] Cook入力外のソースです: {}",
			Algorithm::ConvertString(filePath));
		return out;
	}

	const std::string filePathStr = Algorithm::ConvertString(filePath);
	const std::string entryStr = Algorithm::ConvertString(std::wstring(entry));
	const std::string profileStr = Algorithm::ConvertString(std::wstring(profile));

	ComPtr<IDxcBlobEncoding> source;
	const auto sourcePath = Algorithm::ToFileSystemPath(filePath);
	HRESULT hr = dxcUtils_->LoadFile(sourcePath.c_str(), nullptr, &source);
	if (FAILED(hr)) {
		Logger::Output(LogType::Engine,
			"[ShaderCompileError]\nPath: {}\nEntry: {}\nTarget: {}\n内容: HLSLファイルの読み込みに失敗しました",
			filePathStr, entryStr, profileStr);
		return out;
	}
	// 読み込んだファイルの内容を設定する
	DxcBuffer srcBuf{};
	srcBuf.Ptr = source->GetBufferPointer();
	srcBuf.Size = source->GetBufferSize();
	// UTF8の文字コード
	srcBuf.Encoding = DXC_CP_UTF8;

	std::vector<std::wstring> includePaths{};
	includePaths.reserve(3);
	includePaths.emplace_back(std::filesystem::path(filePath).parent_path().wstring());
	includePaths.emplace_back(RuntimePaths::GetEngineAssetPath("Rendering").wstring());
	includePaths.emplace_back((RuntimePaths::GetGameRoot() / "GameAssets/Shaders").wstring());

	std::vector<LPCWSTR> args{filePath.c_str(),
		libraryExports ? L"-exports" : L"-E", libraryExports ? libraryExports : entry,
		L"-T", profile};
	if (!libraryExports) {
		// GPUへ渡すDXILにはソースとデバッグ情報を埋め込まない
		args.insert(args.end(), {L"-Zi", L"-Qstrip_debug"});
	}
	args.insert(args.end(), {
		L"-Zpr",
#if defined(_DEBUG)
		L"-Od",
#else
		L"-O3",
#endif
	});
	const std::wstring profileName(profile);
	if (profileName.ends_with(L"_6_0")) {
		args.emplace_back(L"-D");
		args.emplace_back(L"NEM_DESCRIPTOR_TABLE_COMPAT=1");
	}
	for (const std::wstring& includePath : includePaths) {
		args.emplace_back(L"-I");
		args.emplace_back(includePath.c_str());
	}

	// コンパイル実行
	const bool cacheEnabled = BuildConfig::kEditorEnabled && sourceRoot_.empty();
	static const std::string compilerHash = [this] {
		std::wstring path(32768, L'\0');
		const auto size = GetModuleFileNameW(dxcompilerModule_, path.data(), static_cast<DWORD>(path.size()));
		if (!size || size == path.size()) return std::string{};
		path.resize(size);
		return ContentHash::FileSHA256(path);
	}();
	DxShaderCache cache(cacheEnabled ? RuntimePaths::GetLibraryPath("ShaderCache") : std::filesystem::path{},
		compilerHash, args, stage, srcBuf);
	if (cache.Load(dxcUtils_.Get(), out)) {
		Logger::Output(LogType::Engine, "[ShaderCache] hit entry={} profile={} path={}", entryStr, profileStr, filePathStr);
		return out;
	}
	if (cacheEnabled) Logger::Output(LogType::Engine, "[ShaderCache] compile entry={} profile={} path={}", entryStr, profileStr, filePathStr);
	ComPtr<IDxcResult> result;
	ComPtr<IDxcIncludeHandler> restrictedHandler = CreateShaderSourceIncludeHandler(includeHandler_.Get(), sourceRoot_,
		cacheEnabled ? &cache.dependencies : nullptr);
	hr = StartupProfiler::Measure(StartupProfiler::Stage::DXC, [&] {
		return dxcCompiler_->Compile(&srcBuf, args.data(), static_cast<UINT32>(args.size()),
			restrictedHandler.Get(), IID_PPV_ARGS(&result));
	});
	if (FAILED(hr)) {
		Logger::Output(LogType::Engine,
			"[ShaderCompileError]\nPath: {}\nEntry: {}\nTarget: {}\n内容: DXCの呼び出しに失敗しました",
			filePathStr, entryStr, profileStr);
		return out;
	}
	HRESULT status = S_OK;
	result->GetStatus(&status);
	// コンパイルエラーの内容を取得
	ComPtr<IDxcBlobUtf8> errors;
	result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
	if (errors && errors->GetStringLength() > 0) {

		const char* msg = reinterpret_cast<const char*>(errors->GetBufferPointer());
		out.diagnostics.assign(msg, errors->GetStringLength());
		if (FAILED(status)) {

			Logger::Output(LogType::Engine,
				"[ShaderCompileError]\nPath: {}\nEntry: {}\nTarget: {}\n内容:\n{}",
				filePathStr, entryStr, profileStr, msg);
			return out;
		}
	}
	if (FAILED(status)) {
		Logger::Output(LogType::Engine,
			"[ShaderCompileError]\nPath: {}\nEntry: {}\nTarget: {}\n内容: Shaderのコンパイル結果が失敗です",
			filePathStr, entryStr, profileStr);
		return out;
	}
	// コンパイルされたシェーダーオブジェクトを取得
	hr = result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&out.object), nullptr);
	if (FAILED(hr)) {
		Logger::Output(LogType::Engine,
			"[ShaderCompileError]\nPath: {}\nEntry: {}\nTarget: {}\n内容: DXIL Objectの取得に失敗しました",
			filePathStr, entryStr, profileStr);
		return out;
	}

	// シェーダーリフレクション情報を取得
	ComPtr<IDxcBlob> reflectionBlob;
	if (result->HasOutput(DXC_OUT_REFLECTION)) {

		// リフレクション情報を取得
		hr = result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflectionBlob), nullptr);
		if (FAILED(hr)) {
			Logger::Output(LogType::Engine,
				"[ShaderCompileError] Reflection Blobの取得に失敗しました: {}", filePathStr);
			return out;
		}
		// リフレクション情報をパースするためのバッファを作成
		DxcBuffer reflectionBuffer{};
		reflectionBuffer.Ptr = reflectionBlob->GetBufferPointer();
		reflectionBuffer.Size = reflectionBlob->GetBufferSize();
		reflectionBuffer.Encoding = 0;
		if (!ParseDxShaderReflection(dxcUtils_.Get(), reflectionBuffer,
			stage, out.reflection)) {

			Logger::Output(LogType::Engine,
				"[ShaderCompileError] Shader Reflectionの解析に失敗しました: {}", filePathStr);
			return out;
		}
	}
	cache.Store(out, reflectionBlob.Get());
	return out;
}
