#include "ShaderGraphCompileFixture.h"
#include "ShaderGraphCompileCases.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphCompiler.h>
#include <Engine/Core/Rendering/DxObject/Core/DxShaderCompiler.h>
#include <Engine/Core/Rendering/Pipelines/Stage/RootSignaturePlanning.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>

// c++
#include <algorithm>

using namespace Engine;

namespace {

	bool CheckHeatDistortionReflection(const std::filesystem::path& graphShader) {

		const auto builtin = RuntimePaths::GetEngineAssetPath("Rendering/Builtin/Raytracing/reflection.RT.hlsl");
		DxShaderCompiler compiler;
		compiler.Init();
		const auto rayGen = compiler.CompileShader(builtin.wstring(), L"lib_6_6", L"ReflectionRayGen", ShaderStage::Lib);
		const auto miss = compiler.CompileShader(builtin.wstring(), L"lib_6_6", L"ReflectionMiss", ShaderStage::Lib);
		const auto closest = compiler.CompileShader(builtin.wstring(), L"lib_6_6", L"ReflectionClosestHit", ShaderStage::Lib);
		const auto anyHit = compiler.CompileShader(builtin.wstring(), L"lib_6_6", L"ReflectionAnyHit", ShaderStage::Lib);
		const auto graphClosest = compiler.CompileShader(graphShader.wstring(), L"lib_6_6", L"ReflectionClosestHit", ShaderStage::Lib);
		const auto graphAnyHit = compiler.CompileShader(graphShader.wstring(), L"lib_6_6", L"ReflectionAnyHit", ShaderStage::Lib);
		const std::vector<const CompiledShader*> shaders{&rayGen, &miss, &closest, &anyHit, &graphClosest, &graphAnyHit};
		if (!std::ranges::all_of(shaders, [](const auto* shader) { return shader->IsValid(); })) return false;
		std::vector<D3D12_STATIC_SAMPLER_DESC> samplers(2);
		samplers[1].ShaderRegister = 1;
		return RootSignaturePlanning::Build(PipelineType::Raytracing, shaders, samplers).IsValid();
	}

	// 画面座標を歪ませる透明Graphを生成してコンパイルする
	bool TestHeatDistortionGraph(const NEMTests::ShaderGraphCompileFixture& fixture) {

		auto graph = CreateDefaultSurfaceShaderGraph("HeatDistortion", ShaderGraphTarget::Mesh, ShaderGraphLightingModel::Unlit);
		graph.surfaceMode = ShaderGraphSurfaceMode::Transparent;
		std::erase_if(graph.links, [&](const ShaderGraphLink& link) {
			return link.inputNode == graph.outputNode && link.inputSlot == 0;
		});

		const auto addNode = [&](ShaderGraphNodeKind kind) {
			return graph.nodes.emplace_back(ShaderGraphNode{ .id = Engine::UUID::New(), .kind = kind }).id;
		};
		const auto connect = [&](Engine::UUID source, Engine::UUID target, uint32_t slot) {
			graph.links.emplace_back(ShaderGraphLink{
				.id = Engine::UUID::New(), .outputNode = source, .inputNode = target, .inputSlot = slot,
			});
		};
		const Engine::UUID screen = addNode(ShaderGraphNodeKind::ScreenPosition);
		const Engine::UUID noise = addNode(ShaderGraphNodeKind::SimpleNoise);
		const Engine::UUID strength = addNode(ShaderGraphNodeKind::Constant);
		graph.nodes.back().valueType = ShaderGraphValueType::Float;
		graph.nodes.back().value.value = 0.02f;
		const Engine::UUID offset = addNode(ShaderGraphNodeKind::Multiply);
		const Engine::UUID uv = addNode(ShaderGraphNodeKind::Add);
		const Engine::UUID scene = addNode(ShaderGraphNodeKind::SceneColor);
		connect(noise, offset, 0);
		connect(strength, offset, 1);
		connect(screen, uv, 0);
		connect(offset, uv, 1);
		connect(uv, scene, 0);
		connect(scene, graph.outputNode, 0);

		const auto output = ShaderGraphCompiler::Compile(graph, "surface.hlsli");
		return output.Succeeded() &&
			output.surfaceHLSL.find("ShaderGraphSceneUV") != std::string::npos &&
			output.surfaceHLSL.find("ShaderGraphScreenPosition(graphInput, 0u)") != std::string::npos &&
			fixture.WriteGeneratedGraph(graph, "HeatDistortion") &&
			fixture.CompileRasterShaders("HeatDistortion") &&
			CheckHeatDistortionReflection(fixture.GetGeneratedRoot() / "HeatDistortion/rayTracing.RT.hlsl");
	}
}

namespace NEMTests {

	// 既定Graphと各実行領域の生成を確認する
	bool TestShaderGraphDefaultDomains(const ShaderGraphCompileFixture& fixture, const Engine::ShaderGraphAsset& graph) {

		const Engine::ShaderGraphCompileOutput output = Engine::ShaderGraphCompiler::Compile(graph, "NEMTest.surface.hlsli");
		if (!output.Succeeded() || output.parameters.size() != graph.parameters.size() + 1 || output.parameters.back().exposed || !graph.parameters.empty() ||
			graph.nodes.size() != 8 || output.surfaceHLSL.find("EvaluateShaderGraphSurface") == std::string::npos ||
			output.surfaceHLSL.find("ShaderGraphTimeConstants") == std::string::npos ||
			output.opaquePixelHLSL.find("EncodeGBuffer") == std::string::npos ||
			output.transparentPixelHLSL.find("EvaluateMeshSurfaceLighting") == std::string::npos ||
			output.rayTracingHLSL.find("ReflectionAnyHit") == std::string::npos ||
			output.rayTracingHLSL.find("ReflectionClosestHit") == std::string::npos) {

			return false;
		}

		Engine::ShaderGraphAsset groupedGraph = graph;
		const Engine::UUID groupID = Engine::UUID::New();
		groupedGraph.groups.emplace_back(Engine::ShaderGraphGroup{
			.id = groupID,
			.name = "NoiseA",
			.position = Engine::Vector2(32.0f, 64.0f),
			.size = Engine::Vector2(320.0f, 180.0f),
		});
		groupedGraph.nodes.front().groupID = groupID;
		Engine::ShaderGraphAsset restoredGroup{};
		if (!Engine::FromJson(Engine::ToJson(groupedGraph), restoredGroup) || restoredGroup.groups.size() != 1 ||
			restoredGroup.nodes.front().groupID != groupID) {

			return false;
		}
		if (!fixture.WriteGeneratedGraph(graph, "Mesh")) {
			return false;
		}

		// Runtime KeywordはMaterial値、Static Keywordは保存時の定数へ変換する
		Engine::ShaderGraphAsset keywordGraph = Engine::CreateDefaultSurfaceShaderGraph("NEMKeywordTest");
		std::erase_if(keywordGraph.links, [&](const Engine::ShaderGraphLink& link) {
			return link.inputNode == keywordGraph.outputNode && link.inputSlot == 2;
		});
		const Engine::UUID keywordID = Engine::UUID::New();
		const Engine::UUID keywordNodeID = Engine::UUID::New();
		keywordGraph.keywords.emplace_back(Engine::ShaderGraphKeyword{
			.id = keywordID,
			.name = "Runtime Feature",
			.referenceName = "RUNTIME_FEATURE",
			.defaultIndex = 1,
			.runtimeToggle = true,
		});
		keywordGraph.nodes.emplace_back(Engine::ShaderGraphNode{
			.id = keywordNodeID,
			.kind = Engine::ShaderGraphNodeKind::Keyword,
			.keywordID = keywordID,
		});
		keywordGraph.links.emplace_back(Engine::ShaderGraphLink{
			.id = Engine::UUID::New(),
			.outputNode = keywordNodeID,
			.inputNode = keywordGraph.outputNode,
			.inputSlot = 2,
		});
		const Engine::ShaderGraphCompileOutput runtimeKeywordOutput =
			Engine::ShaderGraphCompiler::Compile(keywordGraph, "NEMKeywordTest.surface.hlsli");
		const std::string runtimeKeywordName =
			runtimeKeywordOutput.parameters.empty() ? std::string{} : runtimeKeywordOutput.parameters.front().shaderName;
		if (!runtimeKeywordOutput.Succeeded() || runtimeKeywordOutput.parameters.size() != 2 ||
			runtimeKeywordOutput.surfaceHLSL.find("uint " + runtimeKeywordName + ";") == std::string::npos ||
			runtimeKeywordOutput.surfaceHLSL.find("graphParameters." + runtimeKeywordName) == std::string::npos) {
			return false;
		}
		if (!fixture.WriteGeneratedGraph(keywordGraph, "RuntimeKeyword")) {
			return false;
		}
		keywordGraph.keywords.front().runtimeToggle = false;
		const Engine::ShaderGraphCompileOutput staticKeywordOutput =
			Engine::ShaderGraphCompiler::Compile(keywordGraph, "NEMKeywordTest.surface.hlsli");
		if (!staticKeywordOutput.Succeeded() || staticKeywordOutput.parameters.size() != 1 || staticKeywordOutput.parameters.back().exposed ||
			staticKeywordOutput.surfaceHLSL.find("uint " + runtimeKeywordName + ";") != std::string::npos ||
			staticKeywordOutput.surfaceHLSL.find("1u") == std::string::npos) {
			return false;
		}

		const Engine::ShaderGraphAsset postProcessGraph = Engine::CreateDefaultPostProcessShaderGraph("NEMPostProcess");
		const Engine::ShaderGraphCompileOutput postProcessOutput =
			Engine::ShaderGraphCompiler::Compile(postProcessGraph, "NEMPostProcess.generated.hlsli");
		Engine::ShaderGraphAsset restoredPostProcess{};
		if (!postProcessOutput.Succeeded() ||
			postProcessOutput.computeHLSL.find("[numthreads(8, 8, 1)]") == std::string::npos ||
			postProcessOutput.computeHLSL.find("gSourceColor.SampleLevel") == std::string::npos ||
			!Engine::FromJson(Engine::ToJson(postProcessGraph), restoredPostProcess) ||
			restoredPostProcess.domain != Engine::ShaderGraphDomain::PostProcess) {
			return false;
		}

		for (const auto target : {Engine::ShaderGraphTarget::Mesh, Engine::ShaderGraphTarget::Primitive3D}) {
			auto unlit = Engine::CreateDefaultSurfaceShaderGraph("Unlit", target, Engine::ShaderGraphLightingModel::Unlit);
			unlit.surfaceMode = Engine::ShaderGraphSurfaceMode::Transparent;
			const auto unlitOutput = Engine::ShaderGraphCompiler::Compile(unlit, "unlit.hlsli");
			if (!unlitOutput.Succeeded() || unlitOutput.surfaceHLSL.find("#define NEM_SHADER_GRAPH_UNLIT") == std::string::npos ||
				unlitOutput.transparentPixelHLSL.find("float4(graph.baseColor.rgb, alpha)") == std::string::npos ||
				unlitOutput.rayTracingHLSL.find("payload.color = graph.baseColor.rgb") == std::string::npos ||
				!fixture.WriteGeneratedGraph(unlit, target == Engine::ShaderGraphTarget::Mesh ? "MeshUnlit" : "PrimitiveUnlit")) {
				return false;
			}
		}

		auto removedDomain = Engine::ToJson(postProcessGraph);
		removedDomain["domain"] = "RayTracingEffect";
		if (Engine::FromJson(removedDomain, restoredPostProcess)) return false;

		return TestHeatDistortionGraph(fixture);
	}

} // NEMTests
