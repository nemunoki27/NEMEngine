#include "ShaderGraphExpressionCompiler.h"

//============================================================================
//	include
//============================================================================

// c++
#include <array>

using namespace Engine;
using namespace Engine::ShaderGraphSourceUtility;

// 座標変換と成分操作の式を作る
ShaderGraphExpression ShaderGraphExpressionCompiler::EmitCoordinatesNode(const ShaderGraphNode& node, uint32_t outputSlot) {

	switch (node.kind) {
	case ShaderGraphNodeKind::TilingAndOffset: {
		const ShaderGraphExpression uv = EmitInput(node, 0, ShaderGraphValueType::Float2, "graphInput.uv");
		const ShaderGraphExpression tiling = EmitInput(node, 1, ShaderGraphValueType::Float2, "float2(1.0f, 1.0f)");
		const ShaderGraphExpression offset = EmitInput(node, 2, ShaderGraphValueType::Float2, "float2(0.0f, 0.0f)");
		return ShaderGraphExpression{
			ShaderGraphValueType::Float2,
			"((" + uv.code + " * " + tiling.code + ") + " + offset.code + ")",
		};
	}
	case ShaderGraphNodeKind::PolarCoordinates: {
		const ShaderGraphExpression uv = EmitInput(node, 0, ShaderGraphValueType::Float2, "graphInput.uv");
		const ShaderGraphExpression center = EmitInput(node, 1, ShaderGraphValueType::Float2, "float2(0.5f, 0.5f)");
		const ShaderGraphExpression radialScale = EmitInput(node, 2, ShaderGraphValueType::Float, "1.0f");
		const ShaderGraphExpression lengthScale = EmitInput(node, 3, ShaderGraphValueType::Float, "1.0f");
		const std::string delta = "((" + uv.code + ") - (" + center.code + "))";
		return ShaderGraphExpression{
			ShaderGraphValueType::Float2,
			"float2(length(" + delta + ") * 2.0f * " + radialScale.code + ", atan2((" + delta + ").x, (" + delta +
				").y) * (1.0f / 6.28f) * " + lengthScale.code + ")",
		};
	}
	case ShaderGraphNodeKind::Rotate: {
		const ShaderGraphExpression uv = EmitInput(node, 0, ShaderGraphValueType::Float2, "graphInput.uv");
		const ShaderGraphExpression center = EmitInput(node, 1, ShaderGraphValueType::Float2, "float2(0.5f, 0.5f)");
		std::string rotation = EmitInput(node, 2, ShaderGraphValueType::Float, "0.0f").code;
		if (node.settings.degrees) rotation = "radians(" + rotation + ")";
		const std::string delta = "((" + uv.code + ") - (" + center.code + "))";
		return {ShaderGraphValueType::Float2, "(mul(" + delta + ", float2x2(cos(" + rotation + "), -sin(" + rotation +
												  "), sin(" + rotation + "), cos(" + rotation + "))) + " +
												  center.code + ")"};
	}
	case ShaderGraphNodeKind::Fresnel: {
		const ShaderGraphExpression normal = EmitInput(node, 0, ShaderGraphValueType::Float3, "graphInput.worldNormal");
		const ShaderGraphExpression view = EmitInput(node, 1, ShaderGraphValueType::Float3, "graphInput.viewDirection");
		const ShaderGraphExpression power = EmitInput(node, 2, ShaderGraphValueType::Float, "1.0f");
		return {ShaderGraphValueType::Float,
			"pow(1.0f - saturate(dot(normalize(" + normal.code + "), normalize(" + view.code + "))), " + power.code + ")"};
	}
	case ShaderGraphNodeKind::Dither: {
		const ShaderGraphExpression input = EmitDynamicInput(node, 0, "0.0f");
		const ShaderGraphExpression position = EmitInput(node, 1, ShaderGraphValueType::Float4, "ShaderGraphScreenPosition(graphInput, 0u)");
		return {input.type, "(" + input.code + " - ShaderGraphDitherThreshold((" + position.code + ").xy * graphInput.screenSize))"};
	}
	case ShaderGraphNodeKind::SimpleNoise: {
		const ShaderGraphExpression uv = EmitInput(node, 0, ShaderGraphValueType::Float2, "graphInput.uv");
		const ShaderGraphExpression scale = EmitInput(node, 1, ShaderGraphValueType::Float, "500.0f");
		return {ShaderGraphValueType::Float, "ShaderGraphSimpleNoise(" + uv.code + " * " + scale.code +
			(node.settings.legacyNoiseHash ? ", true)" : ", false)")};
	}
	case ShaderGraphNodeKind::Voronoi: {
		const ShaderGraphExpression uv = EmitInput(node, 0, ShaderGraphValueType::Float2, "graphInput.uv");
		const ShaderGraphExpression angle = EmitInput(node, 1, ShaderGraphValueType::Float, "2.0f");
		const ShaderGraphExpression density = EmitInput(node, 2, ShaderGraphValueType::Float, "5.0f");
		const std::string value = "ShaderGraphVoronoi(" + uv.code + " * " + density.code + ", " + angle.code +
			(node.settings.legacyNoiseHash ? ", true)" : ", false)");
		return outputSlot == 0 ? ShaderGraphExpression{ShaderGraphValueType::Float, "(" + value + ").x"}
							   : ShaderGraphExpression{ShaderGraphValueType::Float, "(" + value + ").y"};
	}
	case ShaderGraphNodeKind::Split: {
		const ShaderGraphExpression input = EmitDynamicInput(node, 0, "0.0f");
		static constexpr std::array components{
			'x',
			'y',
			'z',
			'w',
		};
		if (components.size() <= outputSlot) {
			AddDiagnostic(node.id, "Splitの出力ピンが不正です");
			return {};
		}
		if (ComponentCount(input.type) <= outputSlot) return {ShaderGraphValueType::Float, "0.0f"};
		if (ComponentCount(input.type) == 1) return ConvertExpression(input, ShaderGraphValueType::Float);
		return ShaderGraphExpression{
			ShaderGraphValueType::Float,
			"(" + input.code + ")." + std::string(1, components[outputSlot]),
		};
	}
	case ShaderGraphNodeKind::Combine: {
		const ShaderGraphExpression r = EmitInput(node, 0, ShaderGraphValueType::Float, "0.0f");
		const ShaderGraphExpression g = EmitInput(node, 1, ShaderGraphValueType::Float, "0.0f");
		const ShaderGraphExpression b = EmitInput(node, 2, ShaderGraphValueType::Float, "0.0f");
		const ShaderGraphExpression a = EmitInput(node, 3, ShaderGraphValueType::Float, "0.0f");
		if (outputSlot == 0) {
			return ShaderGraphExpression{
				ShaderGraphValueType::Float4,
				"float4(" + r.code + ", " + g.code + ", " + b.code + ", " + a.code + ")",
			};
		}
		if (outputSlot == 1) {
			return ShaderGraphExpression{
				ShaderGraphValueType::Float3,
				"float3(" + r.code + ", " + g.code + ", " + b.code + ")",
			};
		}
		if (outputSlot == 2) {
			return ShaderGraphExpression{
				ShaderGraphValueType::Float2,
				"float2(" + r.code + ", " + g.code + ")",
			};
		}
		AddDiagnostic(node.id, "Combineの出力ピンが不正です");
		return {};
	}
	default:
		return {};
	}
}
