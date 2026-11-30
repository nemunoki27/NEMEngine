#include "ShaderGraphStageSource.h"

//============================================================================
//	include
//============================================================================

using namespace Engine;
using namespace Engine::ShaderGraphSourceUtility;

namespace Engine::ShaderGraphStageSource {

	// 表面のShaderを生成する
	std::string BuildSurfaceSource(const ShaderGraphAsset& graph, ShaderGraphExpressionCompiler& context) {

		const ShaderGraphNode* output = context.FindNode(graph.outputNode);
		const bool unlit = output && output->kind == ShaderGraphNodeKind::UnlitOutput;
		const bool lit = output && output->kind == ShaderGraphNodeKind::SurfaceOutput && IsShaderGraph3DTarget(graph.target);
		const bool spriteLit = output && output->kind == ShaderGraphNodeKind::SpriteLitOutput && IsShaderGraphSpriteTarget(graph.target);
		if (!lit && !unlit && !spriteLit) {
			context.AddDiagnostic(graph.outputNode, "Surface出力ノードが見つかりません");
			return {};
		}

		// 出力ピンから表面の値を生成する
		const ShaderGraphExpression baseColor =
			context.EmitInput(*output, 0, ShaderGraphValueType::Float4, "float4(1.0f, 1.0f, 1.0f, 1.0f)");
		const ShaderGraphExpression normal = lit ?
			context.EmitInput(*output, 1, ShaderGraphValueType::Float3, "graphInput.worldNormal") :
			spriteLit ? context.EmitInput(*output, 3, ShaderGraphValueType::Float3, "float3(0.0f, 0.0f, 1.0f)") :
			ShaderGraphExpression{ShaderGraphValueType::Float3, "graphInput.worldNormal"};
		const auto spriteMask = spriteLit ? context.EmitInput(*output, 4, ShaderGraphValueType::Float4, "1.0f.xxxx") :
			ShaderGraphExpression{ShaderGraphValueType::Float4, "1.0f.xxxx"};
		const ShaderGraphExpression metallic = lit ?
			context.EmitInput(*output, 2, ShaderGraphValueType::Float, "0.0f") :
			ShaderGraphExpression{ShaderGraphValueType::Float, "0.0f"};
		const ShaderGraphExpression roughness = lit ?
			context.EmitInput(*output, 3, ShaderGraphValueType::Float, "0.5f") :
			ShaderGraphExpression{ShaderGraphValueType::Float, "0.5f"};
		const ShaderGraphExpression ao = lit ?
			context.EmitInput(*output, 4, ShaderGraphValueType::Float, "1.0f") :
			ShaderGraphExpression{ShaderGraphValueType::Float, "1.0f"};
		const ShaderGraphExpression emissive = lit ?
			context.EmitInput(*output, 5, ShaderGraphValueType::Float3, "0.0f.xxx") :
			ShaderGraphExpression{ShaderGraphValueType::Float3, "0.0f.xxx"};
		const ShaderGraphExpression opacity = context.EmitInput(*output, lit ? 6u : 1u, ShaderGraphValueType::Float, "1.0f");
		const ShaderGraphExpression alphaClip = context.EmitInput(*output, lit ? 7u : 2u, ShaderGraphValueType::Float, "0.0f");
		// 透過はOpacityから推定せず専用入力で指定
		const ShaderGraphExpression transmission = lit ? context.EmitInput(*output, 8u, ShaderGraphValueType::Float, "0.0f") :
			ShaderGraphExpression{ShaderGraphValueType::Float, "0.0f"};
		const ShaderGraphExpression transmissionColor = lit ? context.EmitInput(*output, 9u, ShaderGraphValueType::Float3, "1.0f.xxx") :
			ShaderGraphExpression{ShaderGraphValueType::Float3, "1.0f.xxx"};

		const auto refraction = lit ? context.EmitInput(*output, 10u, ShaderGraphValueType::Boolean, "0u") :
			ShaderGraphExpression{ShaderGraphValueType::Boolean, "0u"};

		std::string source = BuildCommonSource(graph, context);
		source += "#ifndef NEM_GENERATED_SHADER_GRAPH_SURFACE\n#define NEM_GENERATED_SHADER_GRAPH_SURFACE\n\n";
		if (unlit) source += "#define NEM_SHADER_GRAPH_UNLIT 1\n";
		if (spriteLit) source += "#define NEM_SHADER_GRAPH_SPRITE_LIT 1\n";
		if (UsesShaderGraphSurfaceBlend(graph)) {
			source += "float4 EncodeShaderGraphBlend(float4 color, uint mode) {\n"
				"\tmode &= 3u;\n"
				"\tif (mode == 1u) color.rgb *= color.a;\n"
				"\telse if (mode == 2u) color.rgb = lerp(1.0f.xxx, color.rgb, color.a);\n"
				"\treturn color;\n"
				"}\n\n";
		}
		source += "ShaderGraphSurface EvaluateShaderGraphSurface(\n"
				  "\tShaderGraphSurfaceInput graphInput,\n"
				  "\tShaderGraphParameters graphParameters) {\n\n"
				  "\tShaderGraphSurface result;\n";
		source += context.GetEvaluationStatements();
		source += "\tresult.baseColor = " + baseColor.code + ";\n";
		source += "\tresult.normal = normalize(" + normal.code + ");\n";
		source += "\tresult.spriteMask = saturate(" + spriteMask.code + ");\n";
		source += "\tresult.metallic = saturate(" + metallic.code + ");\n";
		source += "\tresult.roughness = max(saturate(" + roughness.code + "), 0.04f);\n";
		source += "\tresult.ambientOcclusion = saturate(" + ao.code + ");\n";
		source += "\tresult.emissive = " + emissive.code + ";\n";
		source += "\tresult.opacity = saturate(" + opacity.code + ");\n";
		source += "\tresult.alphaClip = ";
		if (UsesShaderGraphSurfaceBlend(graph))
			source += "(graphParameters.nemSurfaceBlendMode & 4u) == 0u ? 0.0f : ";
		source += "saturate(" + alphaClip.code + ");\n";
		source += "\tresult.transmission = saturate(" + transmission.code + ");\n";
		source += "\tresult.transmissionColor = saturate(" + transmissionColor.code + ");\n";
		source += "\tresult.refraction = (" + refraction.code + " != 0u);\n";
		source += "\treturn result;\n"
				  "}\n\n"
				  "#endif // NEM_GENERATED_SHADER_GRAPH_SURFACE\n";
		return source;
	}

} // Engine::ShaderGraphStageSource
