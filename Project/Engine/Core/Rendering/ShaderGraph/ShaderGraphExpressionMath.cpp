#include "ShaderGraphExpressionCompiler.h"

//============================================================================
//	include
//============================================================================

// c++
#include <array>
#include <utility>

using namespace Engine;
using namespace Engine::ShaderGraphSourceUtility;

// 数値演算の式を作る
ShaderGraphExpression ShaderGraphExpressionCompiler::EmitMathNode(const ShaderGraphNode& node) {

	switch (node.kind) {
	case ShaderGraphNodeKind::Add:
	case ShaderGraphNodeKind::Subtract:
	case ShaderGraphNodeKind::Multiply:
	case ShaderGraphNodeKind::Divide:
		return EmitBinary(node,
			node.kind == ShaderGraphNodeKind::Add
				? "+"
				: (node.kind == ShaderGraphNodeKind::Subtract ? "-"
															  : (node.kind == ShaderGraphNodeKind::Multiply ? "*" : "/")));
	case ShaderGraphNodeKind::Power: {
		ShaderGraphExpression a = EmitDynamicInput(node, 0, "0.0f");
		ShaderGraphExpression b = EmitDynamicInput(node, 1, "1.0f");
		if (!IsNumeric(a.type) || !IsNumeric(b.type)) {
			AddDiagnostic(node.id, "Powerノードには数値を接続してください");
			return {};
		}
		const ShaderGraphValueType resultType = ResolveDynamicVectorType(std::array{a, b});
		a = ConvertExpression(std::move(a), resultType);
		b = ConvertExpression(std::move(b), resultType);
		return ShaderGraphExpression{
			resultType,
			"pow(" + a.code + ", " + b.code + ")",
		};
	}
	case ShaderGraphNodeKind::Cross: {
		const auto a = EmitInput(node, 0, ShaderGraphValueType::Float3, "0.0f.xxx");
		const auto b = EmitInput(node, 1, ShaderGraphValueType::Float3, "float3(0.0f, 1.0f, 0.0f)");
		return {ShaderGraphValueType::Float3, "cross(" + a.code + ", " + b.code + ")"};
	}
	case ShaderGraphNodeKind::Minimum:
	case ShaderGraphNodeKind::Maximum:
	case ShaderGraphNodeKind::Dot:
	case ShaderGraphNodeKind::Distance:
	case ShaderGraphNodeKind::Reflect: {
		ShaderGraphExpression a = EmitDynamicInput(node, 0, "0.0f");
		ShaderGraphExpression b = EmitDynamicInput(node, 1, "0.0f");
		if (!IsNumeric(a.type) || !IsNumeric(b.type)) {
			AddDiagnostic(node.id, "ベクトル演算ノードには数値を接続してください");
			return {};
		}
		const ShaderGraphValueType resultType = ResolveDynamicVectorType(std::array{a, b});
		a = ConvertExpression(std::move(a), resultType);
		b = ConvertExpression(std::move(b), resultType);
		if (node.kind == ShaderGraphNodeKind::Dot || node.kind == ShaderGraphNodeKind::Distance) {
			return ShaderGraphExpression{
				ShaderGraphValueType::Float,
				std::string(node.kind == ShaderGraphNodeKind::Dot ? "dot(" : "distance(") + a.code + ", " + b.code + ")",
			};
		}
		const char* functionName =
			node.kind == ShaderGraphNodeKind::Minimum ? "min" : (node.kind == ShaderGraphNodeKind::Maximum ? "max" : "reflect");
		return {resultType, std::string(functionName) + "(" + a.code + ", " + b.code + ")"};
	}
	case ShaderGraphNodeKind::Lerp: {
		const auto values = EmitNumericInputs(node, 3);
		if (values.empty()) return {};
		return {values[0].type, "lerp(" + values[0].code + ", " + values[1].code + ", " + values[2].code + ")"};
	}
	case ShaderGraphNodeKind::OneMinus:
	case ShaderGraphNodeKind::Saturate:
	case ShaderGraphNodeKind::Sine:
	case ShaderGraphNodeKind::Cosine:
	case ShaderGraphNodeKind::Absolute:
	case ShaderGraphNodeKind::Floor:
	case ShaderGraphNodeKind::Fraction:
	case ShaderGraphNodeKind::SquareRoot:
	case ShaderGraphNodeKind::Negate:
	case ShaderGraphNodeKind::Normalize:
	case ShaderGraphNodeKind::Length: {
		ShaderGraphExpression input = EmitDynamicInput(node, 0, "0.0f");
		if (!IsNumeric(input.type)) {
			AddDiagnostic(node.id, "単項演算ノードには数値を接続してください");
			return {};
		}
		if (node.kind == ShaderGraphNodeKind::Length) { return {ShaderGraphValueType::Float, "length(" + input.code + ")"}; }
		const char* functionName =
			node.kind == ShaderGraphNodeKind::Saturate
				? "saturate"
				: (node.kind == ShaderGraphNodeKind::Sine
						  ? "sin"
						  : (node.kind == ShaderGraphNodeKind::Cosine
									? "cos"
									: (node.kind == ShaderGraphNodeKind::Absolute
											  ? "abs"
											  : (node.kind == ShaderGraphNodeKind::Floor
														? "floor"
														: (node.kind == ShaderGraphNodeKind::Fraction
																  ? "frac"
																  : (node.kind == ShaderGraphNodeKind::SquareRoot
																			? "sqrt"
																			: (node.kind == ShaderGraphNodeKind::Normalize
																					  ? "normalize"
																					  : nullptr)))))));
		return ShaderGraphExpression{
			input.type,
			node.kind == ShaderGraphNodeKind::OneMinus
				? "(1.0f - (" + input.code + "))"
				: (node.kind == ShaderGraphNodeKind::Negate ? "-(" + input.code + ")"
															: std::string(functionName) + "(" + input.code + ")"),
		};
	}
	case ShaderGraphNodeKind::Clamp:
	case ShaderGraphNodeKind::Smoothstep: {
		const auto values = EmitNumericInputs(node, 3);
		if (values.empty()) return {};
		const char* function = node.kind == ShaderGraphNodeKind::Clamp ? "clamp" : "smoothstep";
		return {values[0].type, std::string(function) + "(" + values[0].code + ", " + values[1].code + ", " + values[2].code + ")"};
	}
	case ShaderGraphNodeKind::Step: {
		ShaderGraphExpression edge = EmitDynamicInput(node, 0, "0.5f");
		ShaderGraphExpression input = EmitDynamicInput(node, 1, "0.0f");
		const ShaderGraphValueType resultType = ResolveDynamicVectorType(std::array{edge, input});
		if (resultType == ShaderGraphValueType::Invalid) return {};
		edge = ConvertExpression(std::move(edge), resultType);
		input = ConvertExpression(std::move(input), resultType);
		return {resultType, "step(" + edge.code + ", " + input.code + ")"};
	}
	case ShaderGraphNodeKind::Branch: {
		ShaderGraphExpression predicate = EmitDynamicInput(node, 0, "0.0f");
		ShaderGraphExpression trueValue = EmitDynamicInput(node, 1, "0.0f");
		ShaderGraphExpression falseValue = EmitDynamicInput(node, 2, "0.0f");
		const ShaderGraphValueType resultType = ResolveDynamicVectorType(std::array{trueValue, falseValue});
		if (resultType == ShaderGraphValueType::Invalid) return {};
		trueValue = ConvertExpression(std::move(trueValue), resultType);
		falseValue = ConvertExpression(std::move(falseValue), resultType);
		return {resultType, "((" + predicate.code + ") != 0 ? " + trueValue.code + " : " + falseValue.code + ")"};
	}
	case ShaderGraphNodeKind::Remap: {
		ShaderGraphExpression input = EmitDynamicInput(node, 0, "0.0f");
		if (!IsNumeric(input.type)) {
			AddDiagnostic(node.id, "Remapノードには数値を接続してください");
			return {};
		}
		const ShaderGraphExpression inputRange = EmitInput(node, 1, ShaderGraphValueType::Float2, "float2(-1.0f, 1.0f)");
		const ShaderGraphExpression outputRange = EmitInput(node, 2, ShaderGraphValueType::Float2, "float2(0.0f, 1.0f)");
		const std::string normalized = "((" + input.code + " - (" + inputRange.code + ").x) / ((" + inputRange.code +
									   ").y - (" + inputRange.code + ").x))";
		return ShaderGraphExpression{
			input.type,
			"((" + outputRange.code + ").x + " + normalized + " * ((" + outputRange.code + ").y - (" + outputRange.code +
				").x))",
		};
	}
	default:
		return {};
	}
}
