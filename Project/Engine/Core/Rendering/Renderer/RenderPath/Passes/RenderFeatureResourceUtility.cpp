#include "RenderFeatureResourceUtility.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>
#include <Engine/Core/Rendering/PostProcess/Bloom/BloomSettings.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessBindingNames.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessExecutor.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessDebugInjector.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessTemporaryTargetPool.h>
#include <Engine/Core/Rendering/Raytracing/RayTracingExecutor.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureRuntimeOverrides.h>
#include <Engine/Core/Rendering/Raytracing/RaytracingPipelineStateCache.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileRuntime.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileService.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPassExecutionHelper.h>
#include <Engine/Core/Rendering/Renderer/Queues/RenderPassItemCollector.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/RenderPathResources.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/MultiRenderTargetCopyUtility.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/RenderTargetNames.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/RenderTargetRegistry.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphBindingNames.h>
#include <Engine/Core/Rendering/Materials/MaterialRenderPolicy.h>
#include <Engine/Core/Rendering/Materials/MaterialResolver.h>
#include <Engine/Core/World/Components/Rendering/InvertedHullOutlineComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

// c++
#include <algorithm>
#include <string_view>

namespace Engine::RenderFeatureResourceUtility {

	bool CanBypassBloomSetup(const RenderFeaturePlanNode& node) {

		return !node.selectionGroup || (node.selectionBegin && node.selectionEnd && !node.source.pass &&
			node.selectionGroup->selection.mode == RenderFeatureSelectionMode::MaskedSceneColor);
	}

	static bool IsInactiveBloom(const RenderFeaturePlanNode& node) {

		if (!node.pass || node.pass->type != RenderFeaturePassType::Bloom || !CanBypassBloomSetup(node)) return false;
		const auto* runtime = RenderFeatureRuntimeOverrides::GetInstance().Find(node.pass->id);
		return ReadBloomSettings(node.pass->parameterOverrides, runtime ? &runtime->parameters : nullptr).intensity == 0.0f;
	}

	bool RequiresSelectionDepth(const SceneExecutionContext& context) {

		const auto* runtime = context.renderPassesRuntime;
		if (!runtime || runtime->GetProfile().passes.empty()) return false;
		for (const auto anchor : { RenderFeatureAnchor::AfterTransparent, RenderFeatureAnchor::AfterPostProcessUI,
			RenderFeatureAnchor::BeforeBlit, RenderFeatureAnchor::AfterToneMap }) {
			const auto plan = runtime->GetPlan(anchor, context.kind);
			for (const auto& node : plan->nodes) {
				if (!node.selectionBegin || !node.selectionGroup || !runtime->IsSelectionEnabled(*node.selectionGroup, context.kind)) continue;
				if (IsInactiveBloom(node)) continue;
				const auto& selection = node.selectionGroup->selection;
				if (selection.mode == RenderFeatureSelectionMode::MaskedSceneColor ||
					(selection.phaseMask & MakeRenderFeaturePhaseMask(RenderPhase::Transparent)) != 0u) return true;
			}
		}
		return false;
	}

	static bool IsSimpleOverlay(const RenderItem& item, const SceneExecutionContext& context,
		const RenderPipelineDeps& deps, const RenderItem*& previous) {

		if (previous && previous->backendID == item.backendID && previous->cameraDomain == item.cameraDomain &&
			previous->material == item.material) return true;

		if (!deps.assetLibrary || !deps.materialResolver || !context.assetDatabase) return false;
		DefaultMaterialSlot slot;
		if (item.backendID == RenderBackendID::Sprite) slot = DefaultMaterialSlot::Sprite;
		else if (item.backendID == RenderBackendID::Text) slot = DefaultMaterialSlot::Text;
		else if (item.backendID == RenderBackendID::Primitive && item.cameraDomain != RenderCameraDomain::Perspective)
			slot = DefaultMaterialSlot::Primitive2D;
		else return false;

		const auto id = deps.materialResolver->ResolveORDefault(*context.assetDatabase, item.material, slot);
		const auto* material = deps.assetLibrary->LoadMaterial(id);
		if (!material) return false;
		if (material->shaderGraph) {
			if (!material->graphSkipsSceneColor) return false;
			previous = &item;
			return true;
		}
		if (material->passes.empty()) return false;
		for (const auto& pass : material->passes) {
			using namespace BuiltinAssets::Pipelines;
			if (pass.shaderOverride || (pass.pipeline != DefaultSprite && pass.pipeline != DefaultText &&
				pass.pipeline != DefaultPrimitive2D && pass.pipeline != SpriteOutlineMask && pass.pipeline != Primitive2DOutlineMask))
				return false;
		}
		previous = &item;
		return true;
	}

	bool RequiresSceneColorSnapshot(const SceneExecutionContext& context,
		const RenderPassPhaseBuckets& passBuckets, const RenderPipelineDeps& deps) {

		if (context.particleCameraCaptureRequired) return true;
		const RenderItem* previousOverlay = nullptr;
		for (const auto phase : {RenderPhase::PostProcessUI, RenderPhase::ScreenUI}) {
			for (const auto* item : passBuckets.Get(phase).items) {
				if (item && !IsSimpleOverlay(*item, context, deps, previousOverlay)) return true;
			}
		}
		if (deps.postProcessDebugInjector && deps.postProcessDebugInjector->IsEnabled()) return true;
		for (const auto* item : passBuckets.Get(RenderPhase::Transparent).items) {
			if (!item || IsSimpleOverlay(*item, context, deps, previousOverlay)) continue;
			if ((item->backendID != RenderBackendID::Mesh && item->backendID != RenderBackendID::Primitive) ||
				(item->backendID == RenderBackendID::Primitive && item->cameraDomain != RenderCameraDomain::Perspective) ||
				!deps.assetLibrary || !deps.materialResolver || !context.assetDatabase) return true;
			const auto materialID = deps.materialResolver->ResolveORDefault(*context.assetDatabase, item->material,
				item->backendID == RenderBackendID::Mesh ? DefaultMaterialSlot::Mesh : DefaultMaterialSlot::Primitive);
			const auto* material = deps.assetLibrary->LoadMaterial(materialID);
			if (!material || (!material->graphSkipsSceneColor && !MaterialRenderPolicy::IsStandardSurface(*material))) return true;
		}
		const auto* runtime = context.renderPassesRuntime;
		if (!runtime || runtime->GetProfile().passes.empty()) return false;
		for (const auto anchor : {RenderFeatureAnchor::AfterTransparent, RenderFeatureAnchor::AfterPostProcessUI,
			RenderFeatureAnchor::BeforeBlit, RenderFeatureAnchor::AfterToneMap}) {
			const auto plan = runtime->GetPlan(anchor, context.kind);
			for (const auto& node : plan->nodes) {
				if (!node.pass || !RenderFeatureRuntimeOverrides::GetInstance().IsEnabled(node.pass->id, node.pass->enabled)) continue;
				if (IsInactiveBloom(node)) continue;
				// 独自Shaderの暗黙入力は保持する
				if (node.pass->type != RenderFeaturePassType::Bloom) return true;
				if (node.selectionGroup && node.selectionGroup->selection.mode == RenderFeatureSelectionMode::MaskedSceneColor &&
					(node.selectionGroup->selection.phaseMask & MakeRenderFeaturePhaseMask(RenderPhase::Opaque)) != 0u) return true;
			}
		}
		return false;
	}

	bool RequiresSceneInputResources(const SceneExecutionContext& context,
		const RenderPassPhaseBuckets& passBuckets, const RenderPipelineDeps& deps, bool needsColorSnapshot) {

		if (needsColorSnapshot) return true;
		const RenderItem* previousOverlay = nullptr;
		if (context.renderPassesRuntime) {
			for (const auto anchor : {RenderFeatureAnchor::BeforeLighting, RenderFeatureAnchor::AfterLighting,
				RenderFeatureAnchor::BeforeTransparent}) {
				if (!context.renderPassesRuntime->GetPlan(anchor, context.kind)->nodes.empty()) return true;
			}
		}
		for (const auto& bucket : passBuckets.buckets) {
			for (const auto* item : bucket.items) {
				if (!item || IsSimpleOverlay(*item, context, deps, previousOverlay)) continue;
				if ((item->backendID != RenderBackendID::Mesh && item->backendID != RenderBackendID::Primitive) ||
					(item->backendID == RenderBackendID::Primitive && item->cameraDomain != RenderCameraDomain::Perspective) ||
					!deps.assetLibrary || !deps.materialResolver || !context.assetDatabase) return true;
				// OutlineはSurfaceとは別の既定Materialを使うため暗黙入力を残す
				if (item->world && item->world->IsAlive(item->entity) &&
					item->world->HasComponent<InvertedHullOutlineComponent>(item->entity)) return true;
				const auto materialID = deps.materialResolver->ResolveORDefault(*context.assetDatabase, item->material,
					item->backendID == RenderBackendID::Mesh ? DefaultMaterialSlot::Mesh : DefaultMaterialSlot::Primitive);
				const auto* material = deps.assetLibrary->LoadMaterial(materialID);
				if (!material || !MaterialRenderPolicy::IsStandardSurface(*material)) return true;
				for (const auto& pass : material->passes) {
					if (pass.shaderOverride) return true;
					if (pass.passKind == MaterialPassKind::Draw || pass.passKind == MaterialPassKind::Masked ||
						pass.passKind == MaterialPassKind::ZPrepass || pass.passKind == MaterialPassKind::Transparent) continue;
					if (pass.passKind == MaterialPassKind::EditorPicking &&
						(pass.pipeline == BuiltinAssets::Pipelines::DefaultMeshEditorPicking ||
							pass.pipeline == BuiltinAssets::Pipelines::DefaultPrimitiveEditorPicking)) continue;
					return true;
				}
			}
		}
		return false;
	}

	void PrepareSceneInputs(GraphicsCore& graphicsCore, SceneExecutionContext& context,
		const RenderPassPhaseBuckets& passBuckets, const RenderPipelineDeps& deps) {

		if (!context.resources) return;
		context.sceneColorSnapshotRequired = RequiresSceneColorSnapshot(context, passBuckets, deps);
		const bool sceneInputs = RequiresSceneInputResources(context, passBuckets, deps, context.sceneColorSnapshotRequired);
		if (sceneInputs) context.resources->PrepareSceneColorOpaque(graphicsCore);
		if (auto* opaque = sceneInputs ? context.resources->GetSceneColorOpaque() : nullptr) {
			if (context.targetRegistry) context.targetRegistry->Register("SceneColorOpaque", opaque,
				{RenderTargetNames::kSceneColorOpaque}, std::nullopt);
			if (auto* texture = opaque->GetColorTexture(0)) {
				context.bufferRegistry.Register({.alias = ShaderGraphBindingNames::kSceneColor,
					.resource = texture->GetResource(), .srvGPUHandle = texture->GetSRVGPUHandle()});
			}
		}
		if (!context.cullingResources || !context.cullingResources->IsValid()) return;
		const bool useOcclusion = graphicsCore.GetDXObject().GetFeatureController().ShouldUseOcclusionCulling();
		if (useOcclusion && !context.disableMeshCulling && !context.useViewportRect &&
			!passBuckets.Get(RenderPhase::Opaque).IsEmpty() && context.cullingResources == context.resources &&
			context.view->FindCamera(RenderCameraDomain::Perspective)) {
			const auto frame = GraphicsFrameState::GetFrameSerial();
			context.resources->BeginOcclusionFrame(graphicsCore, frame);
			const auto& previous = context.resources->GetPreviousDepthPyramid();
			const auto* camera = context.cullingView ? context.cullingView->FindCamera(RenderCameraDomain::Perspective) : nullptr;
			if (frame && camera && previous.IsValid() && previous.IsBuiltForFrame(frame - 1) &&
				previous.GetProjection() == camera->matrices.unjitteredProjectionMatrix) {
				context.previousOcclusionViewProjection = &previous.GetViewProjection();
				context.bufferRegistry.Register({.alias = "gPreviousOcclusionDepthPyramid", .resource = previous.GetResource(),
					.srvGPUHandle = previous.GetSRVGPUHandle(), .elementCount = previous.GetMipCount()});
			}
		} else if (sceneInputs || (context.cullingResources != context.resources && useOcclusion)) {
			context.cullingResources->PrepareDepthPyramid(graphicsCore);
		}
		const auto& pyramid = context.cullingResources->GetDepthPyramid();
		if (pyramid.IsValid()) {
			context.bufferRegistry.Register({.alias = std::string(DepthPyramidTexture::kBindingName),
				.resource = pyramid.GetResource(), .srvGPUHandle = pyramid.GetSRVGPUHandle(),
				.elementCount = pyramid.GetMipCount()});
		}
	}

	constexpr std::string_view kDefaultOutputName = "Color";

	std::string MakeStateKey(const Engine::ResolvedRenderView& view,
		Engine::UUID passID, std::string_view output) {

		return view.GetHistoryKey() + "|" +
			std::to_string(passID.value) + "_" + std::string(output);
	}

	DXGI_FORMAT ToDXGIFormat(
		Engine::RenderFeatureTextureFormat format,
		DXGI_FORMAT inheritedFormat) {

		switch (format) {
		case Engine::RenderFeatureTextureFormat::Inherit:
			return inheritedFormat;
		case Engine::RenderFeatureTextureFormat::R8_UNORM:
			return DXGI_FORMAT_R8_UNORM;
		case Engine::RenderFeatureTextureFormat::R16_FLOAT:
			return DXGI_FORMAT_R16_FLOAT;
		case Engine::RenderFeatureTextureFormat::RG16_FLOAT:
			return DXGI_FORMAT_R16G16_FLOAT;
		case Engine::RenderFeatureTextureFormat::RGBA16_FLOAT:
			return DXGI_FORMAT_R16G16B16A16_FLOAT;
		case Engine::RenderFeatureTextureFormat::R32_FLOAT:
			return DXGI_FORMAT_R32_FLOAT;
		case Engine::RenderFeatureTextureFormat::RG32_FLOAT:
			return DXGI_FORMAT_R32G32_FLOAT;
		case Engine::RenderFeatureTextureFormat::RGBA32_FLOAT:
			return DXGI_FORMAT_R32G32B32A32_FLOAT;
		}
		return inheritedFormat;
	}

	std::string MakeOutputAlias(
		const Engine::RenderFeatureOutputReference& reference) {

		if (!reference.pass) {
			return Engine::RenderTargetNames::kSceneColorFinal;
		}
		return "RenderFeature_" + std::to_string(reference.pass.value) +
			"_" + (reference.output.empty() ?
				std::string(kDefaultOutputName) : reference.output);
	}

	Engine::RenderFeatureOutputSettings GetPrimaryOutput(
		const Engine::RenderFeaturePassSettings& pass) {

		if (!pass.outputs.empty()) {
			return pass.outputs.front();
		}
		return Engine::RenderFeatureOutputSettings{};
	}

	Engine::MultiRenderTarget* ResolveOutputTarget(
		Engine::RenderTargetRegistry& registry,
		const Engine::RenderFeatureOutputReference& reference) {

		return registry.Find(MakeOutputAlias(reference));
	}

	void ApplyDefaultSceneInputs(
		std::unordered_map<std::string, std::string>& inputs) {

		const auto setDefault = [&](std::string_view resource,
			std::string_view target) {

			inputs.try_emplace(std::string(resource), std::string(target));
		};
		setDefault(Engine::PostProcessBindingNames::kSourceDepth,
			Engine::RenderTargetNames::kSceneDepth);
		setDefault(Engine::PostProcessBindingNames::kSourceAlbedo,
			Engine::RenderTargetNames::kSceneColorMain);
		setDefault("gSourceNormal",
			Engine::RenderTargetNames::kSceneNormalMain);
		setDefault("gSourcePosition",
			Engine::RenderTargetNames::kScenePositionMain);
		setDefault("gSourceEmissive", Engine::RenderTargetNames::kSceneEmissiveMain);
		setDefault("gSourceMaterial",
			Engine::RenderTargetNames::kSceneMaterialMain);
		setDefault(Engine::PostProcessBindingNames::kSourceFlags,
			Engine::RenderTargetNames::kSceneFlagsMain);
		setDefault(Engine::PostProcessBindingNames::kSourceMotion,
			Engine::RenderTargetNames::kSceneMotionMain);
		setDefault(Engine::ShaderGraphBindingNames::kSceneColor,
			Engine::RenderTargetNames::kSceneColorOpaque);
		setDefault(Engine::ShaderGraphBindingNames::kSceneDepth,
			Engine::RenderTargetNames::kSceneDepth);
		setDefault(Engine::ShaderGraphBindingNames::kSceneNormal,
			Engine::RenderTargetNames::kSceneNormalMain);
		setDefault(Engine::ShaderGraphBindingNames::kScenePosition,
			Engine::RenderTargetNames::kScenePositionMain);
		setDefault(Engine::ShaderGraphBindingNames::kSceneMaterial,
			Engine::RenderTargetNames::kSceneMaterialMain);
		setDefault(Engine::ShaderGraphBindingNames::kSceneEmissive,
			Engine::RenderTargetNames::kSceneEmissiveMain);
		setDefault(Engine::ShaderGraphBindingNames::kSceneFlags,
			Engine::RenderTargetNames::kSceneFlagsMain);
	}

	void ClearOutputTargets(Engine::GraphicsCore& graphicsCore,
		const std::unordered_map<std::string,
			Engine::MultiRenderTarget*>& outputTargets) {

		for (const auto& [name, target] : outputTargets) {
			if (!target || !target->GetColorTexture(0)) {
				continue;
			}
			target->TransitionForRender(
				*graphicsCore.GetDXObject().GetDxCommand());
			target->Clear(*graphicsCore.GetDXObject().GetDxCommand(),
				Engine::MultiRenderTargetClearDesc{
					.clearColor = true,
					.clearColorValue = Engine::Color4::Black(),
				});
		}
	}

	bool CanCopyColor(const Engine::MultiRenderTarget* source,
		const Engine::MultiRenderTarget* destination) {

		if (!source || !destination || !source->GetColorTexture(0) ||
			!destination->GetColorTexture(0)) {
			return false;
		}
		return source->GetWidth() == destination->GetWidth() &&
			source->GetHeight() == destination->GetHeight() &&
			source->GetColorTexture(0)->GetFormat() ==
			destination->GetColorTexture(0)->GetFormat();
	}
	bool CopySceneOutput(Engine::GraphicsCore& graphicsCore, Engine::SceneExecutionContext& context,
		const Engine::RenderPipelineDeps& deps, const Engine::RenderFeatureOutputReference& output,
		Engine::MultiRenderTarget* source, Engine::MultiRenderTarget* destination, const std::string& destinationAlias) {

		const auto copyColor = [&](MultiRenderTarget* input) {
			if (destination == context.defaultSurface && context.useViewportRect) {
				return MultiRenderTargetCopy::CopyColor0Region(graphicsCore, input, destination,
					context.viewportX, context.viewportY, context.viewportWidth, context.viewportHeight);
			}
			return MultiRenderTargetCopy::CopyColor0Resource(graphicsCore, input, destination);
		};
		if (CanCopyColor(source, destination)) {
			return copyColor(source);
		}
		// αを保持して最終出力の解像度と形式へ変換
		const auto sourceAlias = MakeOutputAlias(output);
		Engine::PostProcessTemporaryTargetDesc targetDescription{};
		targetDescription.name = "RenderFeatureSceneCopy_" + destinationAlias;
		targetDescription.format = destination->GetColorTexture(0)->GetFormat();
		auto* temporary =
			deps.postProcessTargetPool->Acquire(graphicsCore, *context.targetRegistry, targetDescription, *destination);
		if (!temporary || !temporary->GetColorTexture(0)) {
			return false;
		}
		Engine::PostProcessExecutionDesc copy{};
		copy.material = Engine::BuiltinAssets::Materials::PostProcessMaskComposite;
		copy.passKind = Engine::MaterialPassKind::PostProcess;
		copy.source.colors = {sourceAlias};
		copy.dest.colors = {targetDescription.name};
		copy.extraSources[Engine::PostProcessBindingNames::kEffectColor] = sourceAlias;
		copy.extraSources[Engine::PostProcessBindingNames::kSelectionMask] = sourceAlias;
		copy.extraSources[Engine::PostProcessBindingNames::kSourceFlags] = Engine::RenderTargetNames::kSceneFlagsMain;
		Engine::MaterialParameterValue mode{};
		mode.value = 4u;
		copy.parameterOverrides.Set(Engine::MaterialParameterIDs::CompositeMode, Engine::MaterialParameterNames::CompositeMode,
			Engine::MaterialParameterSemantic::None, mode);
		if (!deps.postProcessExecutor->Execute(
				graphicsCore, Engine::RenderFrameRequest{}, context, *deps.assetLibrary, *deps.pipelineCache, copy)) {
			return false;
		}
		// UAVを持たないViewにも変換済みカラーを転送
		return copyColor(temporary);
	}

}
