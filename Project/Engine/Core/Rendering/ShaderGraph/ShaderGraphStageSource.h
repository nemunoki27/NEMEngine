#pragma once

//============================================================================
//	include
//============================================================================
#include "ShaderGraphExpressionCompiler.h"

namespace Engine::ShaderGraphStageSource {

	// 各描画経路の共通宣言を生成する
	std::string BuildCommonSource(const ShaderGraphAsset& graph, ShaderGraphExpressionCompiler& context,
		bool bindlessTextures = false, bool declareSceneResources = true);
	// NodeID順にSamplerの配置を決める
	void BuildSamplerBindings(const ShaderGraphAsset& graph, ShaderGraphCompileOutput& output);
	// 公開値の識別子と既定値を対応付ける
	void BuildParameterBindings(const ShaderGraphAsset& graph, ShaderGraphCompileOutput& output);
	// 表面のShaderを生成する
	std::string BuildSurfaceSource(const ShaderGraphAsset& graph, ShaderGraphExpressionCompiler& context);
	// Mesh描画のShaderを生成する
	std::string BuildMeshPixelSource(std::string_view surfaceIncludeFile, bool transparent);
	// Mesh描画のShaderを生成する
	std::string BuildMeshAuxiliaryPixelSource(std::string_view surfaceIncludeFile, bool picking);
	// Mesh描画のShaderを生成する
	std::string BuildMeshVertexSource(
		const ShaderGraphAsset& graph, std::string_view surfaceIncludeFile, ShaderGraphExpressionCompiler& context);
	// Mesh描画のShaderを生成する
	std::string BuildMeshShaderSource(
		const ShaderGraphAsset& graph, std::string_view surfaceIncludeFile, ShaderGraphExpressionCompiler& context);
	// 形状の頂点のShaderを生成する
	std::string BuildPrimitiveVertexSource(
		const ShaderGraphAsset& graph, std::string_view surfaceIncludeFile, ShaderGraphExpressionCompiler& context);
	// 形状の頂点のShaderを生成する
	std::string BuildPrimitiveMeshShaderSource(
		const ShaderGraphAsset& graph, std::string_view surfaceIncludeFile, ShaderGraphExpressionCompiler& context);
	// 形状の頂点のShaderを生成する
	std::string BuildPrimitive2DVertexSource(
		const ShaderGraphAsset& graph, std::string_view surfaceIncludeFile, ShaderGraphExpressionCompiler& context);
	// Spriteの頂点のShaderを生成する
	std::string BuildSpriteVertexSource(
		const ShaderGraphAsset& graph, std::string_view surfaceIncludeFile, ShaderGraphExpressionCompiler& context);
	// 色と輪郭のShaderを生成する
	std::string BuildPrimitivePixelSource(
		std::string_view surfaceIncludeFile, const ShaderGraphExpressionCompiler& context, bool transparent);
	// 色と輪郭のShaderを生成する
	std::string BuildUnlitPixelSource(
		ShaderGraphTarget target, std::string_view surfaceIncludeFile, const ShaderGraphExpressionCompiler& context);
	// 色と輪郭のShaderを生成する
	std::string BuildGPUParticlePixelSource(const ShaderGraphAsset& graph, std::string_view surfaceIncludeFile);
	std::string BuildParticlePixelSource(const ShaderGraphAsset& graph, std::string_view surfaceIncludeFile);
	// 色と輪郭のShaderを生成する
	std::string BuildUnlitOutlinePixelSource(
		ShaderGraphTarget target, std::string_view surfaceIncludeFile, const ShaderGraphExpressionCompiler& context);
	// 色と輪郭のShaderを生成する
	std::string BuildPixelSource(const ShaderGraphAsset& graph, std::string_view surfaceIncludeFile,
		const ShaderGraphExpressionCompiler& context, bool transparent);
	// RayTracingのShaderを生成する
	std::string BuildRayTracingSource(std::string_view surfaceIncludeFile);
	// 画面効果のShaderを生成する
	std::string BuildPostProcessSource(const ShaderGraphAsset& graph, ShaderGraphExpressionCompiler& context);
} // Engine::ShaderGraphStageSource
