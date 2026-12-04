#include "RenderFeatureSelectionSession.h"

//============================================================================
//	include
//============================================================================
#include "RenderFeatureResourceUtility.h"
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Utility/ScopedValue.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessBindingNames.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessExecutor.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessTemporaryTargetPool.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileRuntime.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPassExecutionHelper.h>
#include <Engine/Core/Rendering/Renderer/Queues/RenderPassItemCollector.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/RenderPathResources.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/RenderTargetNames.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/RenderTargetRegistry.h>

using namespace Engine::RenderFeatureResourceUtility;

namespace {

	std::string MakeSelectionOutputAlias(Engine::UUID groupID) {

		return "RenderFeatureSelection_" + std::to_string(groupID.value);
	}

	bool HasSelectionItems(const Engine::RenderPassPhaseBuckets& buckets,
		const Engine::RenderFeatureSelectionSettings& selection) {

		for (const auto phase : { Engine::RenderPhase::Opaque, Engine::RenderPhase::Transparent, Engine::RenderPhase::PostProcessUI }) {
			if ((selection.phaseMask & Engine::MakeRenderFeaturePhaseMask(phase)) == 0u) continue;
			for (const auto* item : buckets.Get(phase).items) {
				if (item && Engine::MatchesRenderFeatureSelection(*item, selection)) return true;
			}
		}
		return false;
	}
}

bool Engine::RenderFeatureSelectionSession::Begin(GraphicsCore& graphicsCore, SceneExecutionContext& context,
	const RenderPipelineDeps& deps, const RenderFeatureProfileRuntime& runtime, const RenderPassPhaseBuckets& passBuckets,
	const RenderFeatureHierarchyItem* selectionGroup) {

	const auto& selection = selectionGroup->selection;
	skippedSelection = nullptr;
	selectionTarget = nullptr;
	selectionAlias.clear();
	if (!runtime.IsSelectionEnabled(*selectionGroup, context.kind) || !HasSelectionItems(passBuckets, selection)) {
		skippedSelection = selectionGroup;
		return true;
	}

	const bool masked = selection.mode == RenderFeatureSelectionMode::MaskedSceneColor;
	auto& source = *context.resources->GetSceneFinal();
	PostProcessTemporaryTargetDesc desc{};
	desc.name = MakeSelectionOutputAlias(selectionGroup->id);
	desc.format = source.GetColorTexture(0)->GetFormat();
	selectionTarget = deps.postProcessTargetPool->Acquire(graphicsCore, *context.targetRegistry, desc, source);
	if (!selectionTarget || !selectionTarget->GetColorTexture(0)) {
		Logger::Output(LogType::Engine, spdlog::level::err, "[レンダー機能] 選択描画先を作成できません グループ={}",
			selectionGroup->name);
		return false;
	}
	selectionAlias = desc.name;
	if (masked && (selection.phaseMask & MakeRenderFeaturePhaseMask(RenderPhase::Opaque)) != 0u) {
		if (!CaptureOpaque(graphicsCore, context, deps, selection)) return false;
	} else {
		auto& commands = *graphicsCore.GetDXObject().GetDxCommand();
		selectionTarget->TransitionForRender(commands);
		selectionTarget->Clear(commands, {.clearColor = true, .clearColorValue = Color4::Black(0.0f)});
	}

	const uint32_t availablePhases = masked ? GetRenderFeatureSelectionPhaseMask(selection.mode, selection.anchor) : selection.phaseMask;
	for (const auto phase : { RenderPhase::Transparent, RenderPhase::PostProcessUI }) {
		if ((availablePhases & MakeRenderFeaturePhaseMask(phase)) != 0u) {
			CapturePhase(graphicsCore, context, deps, runtime, passBuckets, selection, phase);
		}
	}
	selectionTarget->TransitionForShaderRead(*graphicsCore.GetDXObject().GetDxCommand());
	return true;
}

bool Engine::RenderFeatureSelectionSession::CaptureOpaque(GraphicsCore& graphicsCore, SceneExecutionContext& context,
	const RenderPipelineDeps& deps, const RenderFeatureSelectionSettings& selection) const {

	const char* source = RenderFeatureAnchor::AfterTransparent <= selection.anchor && context.resources->GetSceneColorOpaque() ?
		RenderTargetNames::kSceneColorOpaque : RenderTargetNames::kSceneColorFinal;
	PostProcessExecutionDesc desc{};
	desc.material = BuiltinAssets::Materials::PostProcessMaskComposite;
	desc.source.colors = {source};
	desc.dest.colors = {selectionAlias};
	desc.extraSources[PostProcessBindingNames::kEffectColor] = source;
	desc.extraSources[PostProcessBindingNames::kSelectionMask] = source;
	desc.extraSources[PostProcessBindingNames::kSourceFlags] = RenderTargetNames::kSceneFlagsMain;
	constexpr uint32_t kCaptureOpaque = 3u;
	desc.parameterOverrides.Set(MaterialParameterNames::SelectionMode, {.value = kCaptureOpaque});
	desc.parameterOverrides.Set(MaterialParameterNames::RenderingLayerMask, {.value = selection.renderingLayerMask});
	desc.parameterOverrides.Set("opaqueRendererMask", {.value = selection.rendererMask});
	return deps.postProcessExecutor->Execute(graphicsCore, {}, context, *deps.assetLibrary, *deps.pipelineCache, desc);
}

void Engine::RenderFeatureSelectionSession::CapturePhase(GraphicsCore& graphicsCore, SceneExecutionContext& context,
	const RenderPipelineDeps& deps, const RenderFeatureProfileRuntime& runtime, const RenderPassPhaseBuckets& passBuckets,
	const RenderFeatureSelectionSettings& selection, RenderPhase phase) {

	const auto& items = passBuckets.Get(phase).items;
	if (items.empty()) return;
	const bool isolated = selection.mode == RenderFeatureSelectionMode::IsolatedLayer;
	const bool transparent = phase == RenderPhase::Transparent;
	DepthTexture2D* depth = nullptr;
	if (transparent) {
		auto* source = context.renderFeatureOpaqueDepth ? context.renderFeatureOpaqueDepth : context.resources->GetSceneMain()->GetDepthTexture();
		if (source) depth = context.resources->GetRenderFeatureSelectionDepth().Copy(graphicsCore, *source, true);
		if (source && !depth) return;
	}
	ScopedValue countVertices(context.countDrawVertices, isolated);
	ScopedValue capture(context.selectionCapture, SelectionCaptureMode::Selected);
	phaseItems.clear();
	const auto flush = [&]() {
		RenderPassExecutionHelper::Execute(graphicsCore, context, phaseItems, deps,
			RenderPassSurfaceBinding{ selectionTarget, depth }, transparent ? MaterialPassKind::Transparent : MaterialPassKind::Draw);
		phaseItems.clear();
	};
	for (const auto* item : items) {
		if (!item) continue;
		const bool selected = MatchesRenderFeatureSelection(*item, selection);
		if (isolated ? !selected : runtime.IsItemIsolated(*item, context.kind)) continue;
		const auto mode = selected ? SelectionCaptureMode::Selected : SelectionCaptureMode::Occluder;
		if (mode != context.selectionCapture) {
			flush();
			context.selectionCapture = mode;
		}
		phaseItems.emplace_back(item);
	}
	flush();
}

bool Engine::RenderFeatureSelectionSession::Composite(GraphicsCore& graphicsCore, SceneExecutionContext& context,
	const RenderPipelineDeps& deps, const RenderFeatureHierarchyItem* selectionGroup, const std::string& sceneColorAlias,
	const std::string& executionPrimaryAlias, const RenderFeatureOutputReference& primaryReference,
	const std::string& passName, bool fallback) {

	PostProcessExecutionDesc desc{};
	desc.material = BuiltinAssets::Materials::PostProcessMaskComposite;
	desc.source.colors = {sceneColorAlias};
	desc.dest.colors = {MakeOutputAlias(primaryReference)};
	desc.extraSources[PostProcessBindingNames::kEffectColor] = executionPrimaryAlias;
	desc.extraSources[PostProcessBindingNames::kSelectionMask] = selectionAlias;
	desc.extraSources[PostProcessBindingNames::kSourceFlags] = RenderTargetNames::kSceneFlagsMain;
	const auto& selection = selectionGroup->selection;
	const auto mode = fallback ? RenderFeatureCompositeMode::Auto : selection.compositeMode;
	desc.parameterOverrides.Set(MaterialParameterNames::SelectionMode, {.value = static_cast<uint32_t>(selection.mode)});
	desc.parameterOverrides.Set(MaterialParameterNames::CompositeMode, {.value = static_cast<uint32_t>(mode)});
	if (selection.anchor == RenderFeatureAnchor::AfterToneMap && context.useViewportRect) {
		const float width = static_cast<float>(context.defaultSurface->GetWidth());
		const float height = static_cast<float>(context.defaultSurface->GetHeight());
		desc.parameterOverrides.Set("selectionViewport", {.value = Vector4(
			context.viewportX / width, context.viewportY / height, context.viewportWidth / width, context.viewportHeight / height)});
	}
	if (!deps.postProcessExecutor->Execute(graphicsCore, {}, context, *deps.assetLibrary, *deps.pipelineCache, desc)) {
		Logger::Output(LogType::Engine, spdlog::level::err, "[レンダー機能] 選択描画の合成に失敗しました パス={}", passName);
		return false;
	}
	return true;
}
