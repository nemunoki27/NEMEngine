#include "CameraSurfacePass.h"

//============================================================================
//	include
//============================================================================
#include "CameraSurfacePipeline.h"
#include "RenderFeatureResourceUtility.h"
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/RenderTargetRegistry.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/RenderTargetNames.h>
#include <Engine/Core/Foundation/Utility/ScopedValue.h>

// c++
#include <algorithm>

//============================================================================
//	CameraSurfacePass classMethods
//============================================================================
Engine::CameraSurfacePass::CameraSurfacePass(const RenderPipelineDeps& deps, bool ambientOcclusion) :
	ambientOcclusion_(ambientOcclusion), executor_(deps,
		ambientOcclusion ? RenderFeatureAnchor::BeforeLighting : RenderFeatureAnchor::AfterLighting,
		{.sceneColorOutput = !ambientOcclusion, .allowInlineRayTracing = ambientOcclusion, .useConfiguredResolution = true,
			.allowInPlaceReflectionComposite = !ambientOcclusion}) {

}

void Engine::CameraSurfacePass::RetainViews(const std::unordered_set<std::string>& activeViews) {

	// 非表示Cameraの設定と履歴をまとめて回収する
	std::erase_if(states_, [&](const auto& state) { return !activeViews.contains(state.first); });
	executor_.RetainViews(activeViews);
}

void Engine::CameraSurfacePass::Execute(GraphicsCore& graphicsCore,
	const RenderPassPhaseBuckets& passBuckets, SceneExecutionContext& context) {

	if (ambientOcclusion_) {
		context.ambientOcclusion = nullptr;
	}
	if (!context.targetRegistry) return;
	if (ambientOcclusion_) context.targetRegistry->RegisterColor(RenderTargetNames::kAmbientOcclusion, nullptr);
	if (!context.view || !context.view->FindCamera(RenderCameraDomain::Perspective) || context.disableInlineRayTracing) return;
	const auto& controller = graphicsCore.GetDXObject().GetFeatureController();
	const auto& settings = controller.GetPreferences();
	const uint32_t cullingMask = context.view->GetCullingMask(RenderCameraDomain::Perspective);
	const auto& features = controller.GetRuntimeFeatures();
	const bool active = ambientOcclusion_ ? features.useAmbientOcclusion : features.useDispatchRays;
	if (!active || !context.raytracing.tlasResource) return;

	// 設定変更時だけ実行計画を再生成する
	// 投影方式や描画対象が変わった履歴は引き継がない
	const auto* camera = context.view->FindCamera(RenderCameraDomain::Perspective);
	State& state = states_[context.view->GetHistoryKey()];
	// Cameraが除外するInstanceがある場合は候補HitでLayerを調べる
	const bool maskedAO = ambientOcclusion_ && (cullingMask & 0x00ffffffu) == context.raytracing.aoLayers;
	const bool opaqueGeometryAllowed = maskedAO || !ambientOcclusion_ || (context.raytracing.commonLayers & cullingMask) != 0 ||
		std::all_of(context.raytracing.instanceData.begin(), context.raytracing.instanceData.end(),
		[cullingMask](const auto& instance) { return ((instance.renderFlags >> 8u) & cullingMask) != 0; });
	const bool parametersChanged = ambientOcclusion_ ?
		state.settings.ambientOcclusionRadius != settings.ambientOcclusionRadius ||
		state.settings.ambientOcclusionQuality != settings.ambientOcclusionQuality :
		state.settings.reflectionQuality != settings.reflectionQuality ||
		state.settings.reflectionIntensity != settings.reflectionIntensity ||
		state.settings.reflectionMaxDistance != settings.reflectionMaxDistance ||
		state.settings.reflectionParameters != settings.reflectionParameters;
	if (state.generation == 0 || state.maskedAO != maskedAO || state.opaqueGeometryAllowed != opaqueGeometryAllowed || parametersChanged || state.cullingMask != cullingMask ||
		state.projectionMatrix != camera->matrices.unjitteredProjectionMatrix) {

		// 可変設定のコピーは計画を作り直すときだけ行う
		state.cullingMask = cullingMask;
		state.runtime.Rebuild(ambientOcclusion_ ? BuildCameraAmbientOcclusionProfile(settings, opaqueGeometryAllowed, cullingMask, maskedAO) :
			BuildCameraReflectionProfile(settings));
		state.settings = settings;
		state.opaqueGeometryAllowed = opaqueGeometryAllowed;
		state.maskedAO = maskedAO;
		state.projectionMatrix = camera->matrices.unjitteredProjectionMatrix;
		++state.generation;
	}

	// 実行中だけ固定パスの計画を参照する
	const ScopedValue runtime(context.renderPassesRuntime, &state.runtime);
	const ScopedValue generation(context.renderPassesGeneration, state.generation);
	executor_.Execute(graphicsCore, passBuckets, context);
	if (ambientOcclusion_ && executor_.HasExecutionSucceeded()) {
		const auto alias = RenderFeatureResourceUtility::MakeOutputAlias(
			{CameraSurfacePassIDs::AmbientOcclusionFilter, "Color"});
		context.ambientOcclusion = context.targetRegistry->FindColorByName(alias);
		context.targetRegistry->RegisterColor(RenderTargetNames::kAmbientOcclusion, context.ambientOcclusion);
	}
}
