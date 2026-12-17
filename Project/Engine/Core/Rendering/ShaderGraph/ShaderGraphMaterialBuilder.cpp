#include "ShaderGraphMaterialBuilder.h"
#include "ShaderGraphParameterDefaults.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/BuiltinAssetIDs.h>

// c++
#include <algorithm>

namespace Engine::ShaderGraphMaterialBuilder {

	void ApplySurfaceBlend(MaterialAsset& material) {

		uint32_t mode = 0;
		if (material.renderState.phase == RenderPhase::Transparent) {
			if (material.renderState.blendMode == BlendMode::Premultiplied) mode = 1;
			if (material.renderState.blendMode == BlendMode::Multiply) mode = 2;
		}
		if (material.renderState.alphaClipping) mode |= 4;
		material.parameters.Set(kShaderGraphSurfaceBlendParameter, MaterialParameterValue{.value = mode});
	}

	void ApplyRenderDefaults(const ShaderGraphAsset& graph, MaterialAsset& material) {

		if (graph.domain != ShaderGraphDomain::Surface || graph.target == ShaderGraphTarget::Decal) return;
		auto& state = material.renderState;
		state.overridesRenderer = true;
		state.allowSurfaceOverride = graph.renderState.allowMaterialOverride && UsesShaderGraphSurfaceBlend(graph);
		if (state.allowSurfaceOverride && state.surfaceOverride) {
			if (UsesShaderGraphSurfaceBlend(graph)) ApplySurfaceBlend(material);
			return;
		}
		state.surfaceOverride = false;
		const bool transparent = graph.surfaceMode == ShaderGraphSurfaceMode::Transparent;
		state.surfaceMode = transparent ? MaterialSurfaceMode::Transparent :
			(graph.renderState.alphaClipping ? MaterialSurfaceMode::Masked : MaterialSurfaceMode::Opaque);
		state.phase = transparent ? RenderPhase::Transparent : RenderPhase::Opaque;
		state.blendMode = transparent ? graph.renderState.blendMode : BlendMode::Normal;
		state.castShadows = graph.renderState.castShadows;
		state.receiveShadows = graph.renderState.receiveShadows;
		state.raster = {};
		state.raster.fillMode = static_cast<RendererFillMode>(graph.renderState.fillMode);
		state.raster.cullMode = static_cast<RendererCullMode>(graph.renderState.cullMode);
		state.raster.depthTest = graph.renderState.depthTest;
		state.alphaClipping = graph.renderState.alphaClipping;
		state.depthWriteMode = graph.renderState.depthWriteMode;
		state.raster.depthWrite = ResolveMaterialDepthWrite(state.depthWriteMode, transparent);
		state.raster.depthComparison = static_cast<RendererDepthComparison>(graph.renderState.depthFunc);
		state.raster.stencilEnabled = graph.renderState.stencilEnable;
		if (UsesShaderGraphSurfaceBlend(graph)) ApplySurfaceBlend(material);
	}

	MaterialAsset CreateMaterial(const ShaderGraphAsset& graph, AssetID graphID) {

		// 対象の描画方式から基本Passを作る
		MaterialAsset material{};
		if (graph.domain == ShaderGraphDomain::PostProcess) {
			material.name = graph.name.empty() ? "NewPostProcessMaterial" : graph.name;
			material.domain = MaterialDomain::Compute;
			material.usage = MaterialUsage::Generic;
			material.passes.emplace_back(MaterialPassBinding{
				.passKind = MaterialPassKind::PostProcess,
				.pipeline = BuiltinAssets::Pipelines::PostProcessMaskComposite,
				.preferredVariant = PipelineVariantKind::Compute,
			});
		} else if (graph.target == ShaderGraphTarget::Decal) {
			material.name = graph.name;
			material.domain = MaterialDomain::Decal;
			material.usage = MaterialUsage::Decal;
		} else if (graph.target == ShaderGraphTarget::Mesh) {
			material = CreateDefaultMeshMaterialAsset(graph.name);
		} else {
			material.name = graph.name.empty() ? "NewMaterial" : graph.name;
			material.domain = graph.target == ShaderGraphTarget::Sprite || graph.target == ShaderGraphTarget::Text ||
									  graph.target == ShaderGraphTarget::Primitive2D
								  ? MaterialDomain::UI
								  : MaterialDomain::Surface;
			material.usage =
				graph.target == ShaderGraphTarget::Sprite
					? MaterialUsage::Sprite
					: (graph.target == ShaderGraphTarget::Text
							  ? MaterialUsage::Text
							  : ((graph.target == ShaderGraphTarget::Particle || graph.target == ShaderGraphTarget::Trail)
										? MaterialUsage::Particle
										: MaterialUsage::Generic));

			const auto addPass = [&](MaterialPassKind passKind, AssetID pipeline, PipelineVariantKind variant) {
				material.passes.emplace_back(MaterialPassBinding{
					.passKind = passKind,
					.pipeline = pipeline,
					.preferredVariant = variant,
				});
			};
			switch (graph.target) {
			case ShaderGraphTarget::Primitive3D:
				addPass(MaterialPassKind::Draw, BuiltinAssets::Pipelines::DefaultPrimitive, PipelineVariantKind::GraphicsMesh);
				addPass(MaterialPassKind::Transparent, BuiltinAssets::Pipelines::DefaultPrimitiveTransparent,
					PipelineVariantKind::GraphicsMesh);
				break;
			case ShaderGraphTarget::Sprite:
				addPass(MaterialPassKind::Draw, BuiltinAssets::Pipelines::DefaultSprite, PipelineVariantKind::GraphicsVertex);
				addPass(MaterialPassKind::ScreenSpaceOutlineMask, BuiltinAssets::Pipelines::SpriteOutlineMask,
					PipelineVariantKind::GraphicsVertex);
				addPass(MaterialPassKind::ScreenSpaceOutlineCoverageMask, BuiltinAssets::Pipelines::SpriteOutlineMask,
					PipelineVariantKind::GraphicsVertex);
				break;
			case ShaderGraphTarget::Text:
				addPass(MaterialPassKind::Draw, BuiltinAssets::Pipelines::DefaultText, PipelineVariantKind::GraphicsVertex);
				break;
			case ShaderGraphTarget::Primitive2D:
				addPass(
					MaterialPassKind::Draw, BuiltinAssets::Pipelines::DefaultPrimitive2D, PipelineVariantKind::GraphicsVertex);
				addPass(MaterialPassKind::ScreenSpaceOutlineMask, BuiltinAssets::Pipelines::Primitive2DOutlineMask,
					PipelineVariantKind::GraphicsVertex);
				addPass(MaterialPassKind::ScreenSpaceOutlineCoverageMask, BuiltinAssets::Pipelines::Primitive2DOutlineMask,
					PipelineVariantKind::GraphicsVertex);
				break;
			case ShaderGraphTarget::Particle:
				addPass(MaterialPassKind::Transparent, BuiltinAssets::Pipelines::DefaultParticle,
					PipelineVariantKind::GraphicsVertex);
				break;
			case ShaderGraphTarget::Trail:
				addPass(
					MaterialPassKind::Transparent, BuiltinAssets::Pipelines::ParticleTrail, PipelineVariantKind::GraphicsMesh);
				break;
			case ShaderGraphTarget::Mesh:
				break;
			}
		}

		// Graphの描画設定をMaterialへ引き継ぐ
		material.shaderGraph = graphID;
		material.usesGraphParameters = true;
		material.perInstanceParameters = ShaderGraphParameterDefaults::CollectExposed(graph, true);
		// 外部関数、サブグラフ、屈折入力は背景を使う可能性がある
		material.graphSkipsSceneColor = graph.domain == ShaderGraphDomain::Surface &&
			std::none_of(graph.nodes.begin(), graph.nodes.end(), [](const auto& node) {
				return node.kind == ShaderGraphNodeKind::SceneColor || node.kind == ShaderGraphNodeKind::SceneDepth ||
					node.kind == ShaderGraphNodeKind::CustomFunction || node.kind == ShaderGraphNodeKind::SubGraph;
			}) && std::none_of(graph.links.begin(), graph.links.end(), [&](const auto& link) {
				return link.inputNode == graph.outputNode && link.inputSlot == 10u;
			});
		material.graphPreservesMeshPosition = !graph.vertexOutputNode || std::none_of(graph.links.begin(), graph.links.end(), [&](const auto& link) {
			return link.inputNode == graph.vertexOutputNode && link.inputSlot == 0u;
		});
		if (graph.domain == ShaderGraphDomain::Surface && graph.target != ShaderGraphTarget::Decal) {
			if (IsShaderGraph3DTarget(graph.target) && !FindPass(material, MaterialPassKind::RayTracing)) {

				material.passes.emplace_back(MaterialPassBinding{
					.passKind = MaterialPassKind::RayTracing,
					.pipeline = BuiltinAssets::Pipelines::RaytracingReflection,
					.preferredVariant = PipelineVariantKind::Raytracing,
				});
			}
			ApplyRenderDefaults(graph, material);
		}
		// 公開値の初期設定を基本Materialへ加える
		const auto defaults = ShaderGraphParameterDefaults::Build(graph);
		for (const MaterialParameterRecord& record : defaults.GetRecords()) {
			material.parameters.Set(record.id, record.namedValue.first, record.semantic, record.namedValue.second);
		}
		return material;
	}

	void ApplyToMaterial(const ShaderGraphArtifact& artifact, MaterialAsset& material) {

		material.decalGraph = artifact.compileOutput.decalGraph;
		material.paintGraph = artifact.compileOutput.paintGraph;
		ShaderGraphParameterDefaults::ApplyToMaterial(artifact.compileOutput.defaultParameters,
			artifact.compileOutput.parameters, material.parameters);

		if (material.domain == MaterialDomain::UI && IsShaderGraphSpriteTarget(artifact.target)) {
			std::erase_if(material.passes, [](const MaterialPassBinding& pass) {
				return pass.passKind == MaterialPassKind::Draw || pass.passKind == MaterialPassKind::ScreenSpaceOutlineMask ||
					pass.passKind == MaterialPassKind::ScreenSpaceOutlineCoverageMask;
			});
			artifact.ForEachTarget([&](const ShaderGraphArtifact& target) {
				const auto passTarget = target.target == ShaderGraphTarget::Sprite ? MaterialPassTarget::Sprite : MaterialPassTarget::Primitive2D;
				const auto append = [&](MaterialPassKind kind, AssetID pipeline, AssetID shader) {
					if (pipeline) material.passes.push_back({kind, pipeline, shader, PipelineVariantKind::GraphicsVertex, passTarget});
				};
				append(MaterialPassKind::Draw, target.opaquePipelineID, target.opaqueShaderID);
				append(MaterialPassKind::ScreenSpaceOutlineMask, target.outlinePipelineID, target.outlineShaderID);
				append(MaterialPassKind::ScreenSpaceOutlineCoverageMask, target.outlinePipelineID, target.outlineShaderID);
			});
			return;
		}

		if (MaterialPassBinding* pass = FindPass(material, MaterialPassKind::ZPrepass)) {
			if (artifact.depthPipelineID) {
				pass->pipeline = artifact.depthPipelineID;
			}
			pass->shaderOverride = artifact.depthShaderID;
		}
		if (MaterialPassBinding* pass = FindPass(material, MaterialPassKind::EditorPicking)) {
			if (artifact.pickingPipelineID) {
				pass->pipeline = artifact.pickingPipelineID;
			}
			pass->shaderOverride = artifact.pickingShaderID;
		}
		for (const auto kind : {MaterialPassKind::ScreenSpaceOutlineMask, MaterialPassKind::ScreenSpaceOutlineCoverageMask}) {

			if (MaterialPassBinding* pass = FindPass(material, kind)) {
				if (artifact.outlinePipelineID) {
					pass->pipeline = artifact.outlinePipelineID;
				}
				pass->shaderOverride = artifact.outlineShaderID;
			}
		}
		// 切り抜きも通常描画と同じグラフで評価する
		for (const auto kind : {MaterialPassKind::Draw, MaterialPassKind::Masked}) {
			if (MaterialPassBinding* pass = FindPass(material, kind)) {
				if (artifact.opaquePipelineID) {
					pass->pipeline = artifact.opaquePipelineID;
				}
				pass->shaderOverride = artifact.opaqueShaderID;
			}
		}
		if (MaterialPassBinding* pass = FindPass(material, MaterialPassKind::Transparent)) {
			if (artifact.transparentPipelineID) {
				pass->pipeline = artifact.transparentPipelineID;
			}
			pass->shaderOverride = artifact.transparentShaderID;
		}
		if (MaterialPassBinding* pass = FindPass(material, MaterialPassKind::PostProcess)) {
			if (artifact.computePipelineID) {
				pass->pipeline = artifact.computePipelineID;
			}
			pass->shaderOverride = artifact.computeShaderID;
		}
		if (MaterialPassBinding* pass = FindPass(material, MaterialPassKind::RayTracing)) {
			if (artifact.rayTracingPipelineID) {
				pass->pipeline = artifact.rayTracingPipelineID;
			}
			pass->shaderOverride = artifact.rayTracingShaderID;
		}
	}
}
