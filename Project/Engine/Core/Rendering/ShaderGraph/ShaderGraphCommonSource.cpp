#include "ShaderGraphStageSource.h"

//============================================================================
//	include
//============================================================================
#include "ShaderGraphGenericSource.h"
#include "ShaderGraphRuntimeInputSource.h"

using namespace Engine;
using namespace Engine::ShaderGraphSourceUtility;

namespace Engine::ShaderGraphStageSource {

	std::string BuildCommonSource(const ShaderGraphAsset& graph, ShaderGraphExpressionCompiler& context,
		bool bindlessTextures, bool declareSceneResources) {

		// 各描画経路で使う表面入力を宣言する
		std::string source = "#ifndef NEM_GENERATED_SHADER_GRAPH_COMMON\n"
							 "#define NEM_GENERATED_SHADER_GRAPH_COMMON\n\n"
							 "#include \"Builtin/Common/descriptorHeapCompatibility.hlsli\"\n"
							 "#include \"Builtin/Common/sceneViewDepth.hlsli\"\n\n"
							 "#ifdef NEM_SHADER_GRAPH_EXPLICIT_LOD\n"
							 "#define NEM_SAMPLE_GRAPH_TEXTURE(texture, sampler, uv) texture.SampleLevel(sampler, uv, 0.0f)\n"
							 "#else\n"
							 "#define NEM_SAMPLE_GRAPH_TEXTURE(texture, sampler, uv) texture.Sample(sampler, uv)\n"
							 "#endif\n\n";
		if (declareSceneResources) {
			source += "Texture2D<float4> gShaderGraphSceneColor : register(t0, space4);\n"
				  "Texture2D<float> gShaderGraphSceneDepth : register(t1, space4);\n"
				  "Texture2D<float4> gShaderGraphSceneNormal : register(t2, space4);\n"
				  "Texture2D<float4> gShaderGraphScenePosition : register(t3, space4);\n"
				  "Texture2D<float4> gShaderGraphSceneMaterial : register(t4, space4);\n"
				  "Texture2D<float4> gShaderGraphSceneEmissive : register(t5, space4);\n"
				  "Texture2D<uint> gShaderGraphSceneFlags : register(t6, space4);\n\n";
		}
		source += BuildTimeConstantsDeclaration();
		source += context.BuildSamplerDeclarations();
		source += BuildGenericTypes();
		source += context.BuildParameterStructure();
		source += BuildSurfaceInputDeclaration();
		source += "float3 ShaderGraphDecodeSceneNormal(float3 encoded) {\n"
			"\tfloat3 normal = encoded * 2.0f - 1.0f;\n"
			"\tfloat lengthSquared = dot(normal, normal);\n"
			"\treturn lengthSquared > 1e-8f ? normal * rsqrt(lengthSquared) : float3(0.0f, 1.0f, 0.0f);\n}\n";
		source += "float2 ShaderGraphSceneUVToTexture(float2 uv, float4 viewport, uint2 textureSize) {\n"
			"\tfloat2 local = saturate(uv * float2(1, -1) + float2(0, 1));\n"
			"#if defined(NEM_SHADER_GRAPH_NODE_PREVIEW)\n"
			"\treturn local;\n"
			"#else\n"
			"\tfloat2 pixel = clamp(local * viewport.zw, 0.5f.xx, max(viewport.zw - 0.5f, 0.5f.xx));\n"
			"\treturn (viewport.xy + pixel) / float2(max(textureSize, 1u.xx));\n"
			"#endif\n}\n"
			"#define NEM_SHADER_GRAPH_SCENE_UV(type) \\\n"
			"float2 ShaderGraphSceneUV(Texture2D<type> texture, float2 uv, float4 viewport) { \\\n"
			"\tuint2 size; \\\n"
			"\ttexture.GetDimensions(size.x, size.y); \\\n"
			"\treturn ShaderGraphSceneUVToTexture(uv, viewport, size); \\\n"
			"}\n"
			"NEM_SHADER_GRAPH_SCENE_UV(float4)\n"
			"NEM_SHADER_GRAPH_SCENE_UV(float)\n"
			"NEM_SHADER_GRAPH_SCENE_UV(uint)\n"
			"#undef NEM_SHADER_GRAPH_SCENE_UV\n"
			"float ShaderGraphSceneDepth(float depth, float4 projection, uint mode) {\n"
			"\tif (mode == 1u) return depth;\n"
			"\tdepth = SceneDepthToForward(depth);\n"
			"\tfloat nearPlane = projection.y;\n"
			"\tfloat farPlane = projection.z;\n"
			"\tfloat eyeDepth = projection.x != 0.0f ? lerp(nearPlane, farPlane, depth) :\n"
			"\t\tnearPlane * farPlane / max(lerp(farPlane, nearPlane, depth), 1e-6f);\n"
			"\treturn mode == 2u ? eyeDepth : eyeDepth / max(farPlane, 1e-6f);\n}\n"
			"uint ShaderGraphLoadSceneFlags(float2 uv) {\n"
			"\tuint width, height;\n"
			"\tgShaderGraphSceneFlags.GetDimensions(width, height);\n"
			"\tif (width == 0u || height == 0u) return 0u;\n"
			"\tuint2 dimensions = uint2(width, height);\n"
			"\tuint2 pixel = min((uint2)(saturate(uv) * float2(dimensions)), dimensions - 1u);\n"
			"\treturn gShaderGraphSceneFlags.Load(int3(pixel, 0));\n}\n";
		source += "struct ShaderGraphSurface {\n\n"
				  "\tfloat4 baseColor;\n"
				  "\tfloat3 normal;\n"
				  "\tfloat4 spriteMask;\n"
				  "\tfloat metallic;\n"
				  "\tfloat roughness;\n"
				  "\tfloat ambientOcclusion;\n"
				  "\tfloat3 emissive;\n"
				  "\tfloat opacity;\n"
				  "\tfloat alphaClip;\n"
				  "\tfloat transmission;\n"
				  "\tfloat3 transmissionColor;\n"
				  "\tbool refraction;\n"
				  "};\n\n";
		const bool particleTarget = !bindlessTextures &&
			(graph.target == ShaderGraphTarget::Particle || graph.target == ShaderGraphTarget::Trail);
		// 画面座標はピクセル単位で4x4のしきい値を繰り返す
		source += "float ShaderGraphDitherThreshold(float2 pixelPosition) {\n\n"
				  "\tstatic const float thresholds[16] = {\n"
				  "\t\t1.0f, 9.0f, 3.0f, 11.0f,\n"
				  "\t\t13.0f, 5.0f, 15.0f, 7.0f,\n"
				  "\t\t4.0f, 12.0f, 2.0f, 10.0f,\n"
				  "\t\t16.0f, 8.0f, 14.0f, 6.0f\n"
				  "\t};\n"
				  "\tuint2 cell = uint2(floor(frac(pixelPosition / 4.0f) * 4.0f));\n"
				  "\treturn thresholds[cell.x * 4u + cell.y] / 17.0f;\n"
				  "}\n\n";
		// Particleは個別Textureを固定の入力へ配置する
		if (particleTarget) {
			uint32_t textureRegister = 1;
			for (const ShaderGraphParameter& parameter : graph.parameters) {
				if (parameter.type != ShaderGraphValueType::Texture2D) {
					continue;
				}
				source +=
					"Texture2D<float4> " +
					MakeIdentifier(parameter.referenceName.empty() ? parameter.name : parameter.referenceName, parameter.id) +
					" : register(t" + std::to_string(textureRegister++) + ", space2);\n";
			}
			source +=
				"\nfloat4 SampleGraphTexture(uint textureIndex, float2 uv, SamplerState sampler, float4 fallbackValue) {\n\n";
			uint32_t textureIndex = 0;
			for (const ShaderGraphParameter& parameter : graph.parameters) {
				if (parameter.type != ShaderGraphValueType::Texture2D) {
					continue;
				}
				source +=
					"\tif (textureIndex == " + std::to_string(textureIndex++) + "u) return " +
					"NEM_SAMPLE_GRAPH_TEXTURE(" + MakeIdentifier(parameter.referenceName.empty() ? parameter.name : parameter.referenceName, parameter.id) +
					", sampler, uv);\n";
			}
			source += "\treturn fallbackValue;\n}\n\n";
		} else {
			source +=
				"float4 SampleGraphTexture(uint textureIndex, float2 uv, SamplerState sampler, float4 fallbackValue) {\n\n"
				"\tif (textureIndex == 0xFFFFFFFFu) {\n"
				"\t\treturn fallbackValue;\n"
				"\t}\n"
				"\tTexture2D<float4> texture = NEM_TEXTURE2D(textureIndex);\n"
				"\treturn NEM_SAMPLE_GRAPH_TEXTURE(texture, sampler, uv);\n"
				"}\n\n";
		}
		if (SupportsHexTiling(graph)) {
			source += R"hlsl(
#define NEM_SHADER_GRAPH_HEX_TILING 1
#include "Builtin/Common/hexTiling.hlsli"
float4 SampleGraphHexTexture(uint index, HexTilingData hex, SamplerState sampler, float4 fallback, bool normalMap) {
	if (index == 0xffffffffu) return fallback;
	Texture2D<float4> texture = NEM_TEXTURE2D(index);
#ifdef NEM_SHADER_GRAPH_EXPLICIT_LOD
	return SampleHexLevel(texture, sampler, hex, 0.0f, normalMap);
#else
	return SampleHexGrad(texture, sampler, hex, ddx(hex.uv), ddy(hex.uv), normalMap);
#endif
}
float4 SampleGraphHexTextureLOD(uint index, HexTilingData hex, SamplerState sampler, float lod, float4 fallback, bool normalMap) {
	if (index == 0xffffffffu) return fallback;
	Texture2D<float4> texture = NEM_TEXTURE2D(index);
	return SampleHexLevel(texture, sampler, hex, lod, normalMap);
}
)hlsl";
		}
		source += BuildGenericFunctions(graph, bindlessTextures);
		source += context.BuildCustomFunctionDeclarations();
		source += "#endif // NEM_GENERATED_SHADER_GRAPH_COMMON\n\n";
		return source;
	}
} // Engine::ShaderGraphStageSource
