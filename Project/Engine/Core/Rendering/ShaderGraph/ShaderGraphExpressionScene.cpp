#include "ShaderGraphExpressionCompiler.h"

//============================================================================
//	include
//============================================================================
#include "ShaderGraphBindingNames.h"

// c++
#include <utility>

using namespace Engine;
using namespace Engine::ShaderGraphSourceUtility;

// 描画結果とRayの参照式を作る
ShaderGraphExpression ShaderGraphExpressionCompiler::EmitSceneNode(const ShaderGraphNode& node, uint32_t outputSlot) {

	const auto sampleUV = [&](std::string_view texture) {
		const auto uv = EmitInput(node, 0, ShaderGraphValueType::Float2, "ShaderGraphScreenPosition(graphInput, 0u).xy");
		return "ShaderGraphSceneUV(" + std::string(texture) + ", " + uv.code + ", graphInput.viewport)";
	};
	switch (node.kind) {
	case ShaderGraphNodeKind::SceneColor:
	case ShaderGraphNodeKind::SceneMaterial:
	case ShaderGraphNodeKind::SceneEmissive: {
		// 対象の3種類から参照するTextureを決める
		const char* textureName = ShaderGraphBindingNames::kSceneColor;
		if (node.kind == ShaderGraphNodeKind::SceneMaterial) {
			textureName = ShaderGraphBindingNames::kSceneMaterial;
		} else if (node.kind == ShaderGraphNodeKind::SceneEmissive) {
			textureName = ShaderGraphBindingNames::kSceneEmissive;
		} else if (graph_.domain == ShaderGraphDomain::PostProcess) {
			textureName = "gSourceColor";
		}
		const std::string sample = std::string(textureName) + ".SampleLevel(gSampler, " + sampleUV(textureName) + ", 0.0f)";
		if (node.kind == ShaderGraphNodeKind::SceneColor) return {ShaderGraphValueType::Float3, "(" + sample + ").rgb"};
		switch (outputSlot) {
		case 0:
			return {ShaderGraphValueType::Float4, sample};
		case 1:
			return {ShaderGraphValueType::Float3, "(" + sample + ").rgb"};
		case 2:
			return {ShaderGraphValueType::Float, "(" + sample + ").r"};
		case 3:
			return {ShaderGraphValueType::Float, "(" + sample + ").g"};
		case 4:
			return {ShaderGraphValueType::Float, "(" + sample + ").b"};
		case 5:
			return {ShaderGraphValueType::Float, "(" + sample + ").a"};
		default:
			AddDiagnostic(node.id, "Scene Textureの出力ピンが不正です");
			return {};
		}
	}
	case ShaderGraphNodeKind::SceneDepth:
	case ShaderGraphNodeKind::SceneFlags: {
		if (outputSlot != 0) {
			AddDiagnostic(node.id, "Scene Textureの出力ピンが不正です");
			return {};
		}
		if (node.kind == ShaderGraphNodeKind::SceneFlags) {
			return {
				ShaderGraphValueType::Float,
				"(float)ShaderGraphLoadSceneFlags(" + sampleUV(ShaderGraphBindingNames::kSceneFlags) + ")",
			};
		}
		return {
			ShaderGraphValueType::Float,
			"ShaderGraphSceneDepth(" + std::string(ShaderGraphBindingNames::kSceneDepth) + ".SampleLevel(gSampler, " +
				sampleUV(ShaderGraphBindingNames::kSceneDepth) + ", 0.0f), graphInput.cameraProjection, " +
				std::to_string(static_cast<uint32_t>(node.settings.sceneDepth)) + "u)"
		};
	}
	case ShaderGraphNodeKind::SceneNormal:
	case ShaderGraphNodeKind::ScenePosition: {
		if (outputSlot != 0) {
			AddDiagnostic(node.id, "Scene Textureの出力ピンが不正です");
			return {};
		}
		const char* textureName = node.kind == ShaderGraphNodeKind::SceneNormal ? ShaderGraphBindingNames::kSceneNormal
																				: ShaderGraphBindingNames::kScenePosition;
		const std::string sample = std::string(textureName) + ".SampleLevel(gSampler, " + sampleUV(textureName) + ", 0.0f).xyz";
		return {
			ShaderGraphValueType::Float3,
			node.kind == ShaderGraphNodeKind::SceneNormal ? "ShaderGraphDecodeSceneNormal(" + sample + ")" : sample,
		};
	}
	default:
		return {};
	}
}
