#include "RenderFeaturePass.h"

//============================================================================
//	include
//============================================================================
#include "RenderFeatureResourceUtility.h"
#include "CameraReflectionComposite.h"
#include <Engine/Core/Rendering/PostProcess/Bloom/BloomExecutor.h>
#include "RenderFeaturePassTargets.h"
#include "RenderFeatureSelectionSession.h"
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessBindingNames.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphBindingNames.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessExecutor.h>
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

// c++
#include <algorithm>
#include <optional>
#include <string_view>

using namespace Engine::RenderFeatureResourceUtility;

namespace {

	std::string MakeSelectionEffectAlias(Engine::UUID groupID) {

		return "RenderFeatureSelectionEffect_" + std::to_string(groupID.value);
	}


}

//============================================================================
//	RenderFeaturePass classMethods
//============================================================================
Engine::RenderFeaturePass::RenderFeaturePass(const RenderPipelineDeps& deps, RenderFeatureAnchor anchor,
	const RenderFeaturePassOptions& options) : deps_(deps), anchor_(anchor), options_(options), temporalState_(options.worldSpaceHistory) {

}

void Engine::RenderFeaturePass::Execute(
	GraphicsCore& graphicsCore, const RenderPassPhaseBuckets& passBuckets, SceneExecutionContext& context) {

	ExecuteWithSharedOutputs(graphicsCore, passBuckets, context, {}, {});
}

void Engine::RenderFeaturePass::ExecuteWithSharedOutputs(GraphicsCore& graphicsCore, const RenderPassPhaseBuckets& passBuckets,
	SceneExecutionContext& context, UUID passID, std::span<const RenderFeatureSharedOutput> outputs, const RenderFeatureComputeWorkQueue* queue) {

	executionSucceeded_ = false;
	if (!context.resources || !context.targetRegistry || !deps_.assetLibrary || !deps_.pipelineCache ||
		!deps_.postProcessExecutor || !deps_.postProcessTargetPool || !deps_.rayTracingExecutor ||
		!deps_.raytracingPipelineCache) {

		return;
	}

	const bool afterToneMap = anchor_ == RenderFeatureAnchor::AfterToneMap;
	const bool beforeLighting = anchor_ == RenderFeatureAnchor::BeforeLighting;
	const bool writeSceneColor = options_.sceneColorOutput && !beforeLighting;
	const std::string sceneColorAlias = afterToneMap ? "View" :
		beforeLighting ? RenderTargetNames::kSceneColorMain : RenderTargetNames::kSceneColorFinal;
	MultiRenderTarget* sceneFinal = afterToneMap ? context.defaultSurface :
		beforeLighting ? context.resources->GetSceneMain() : context.resources->GetSceneFinal();
	if (!sceneFinal || !sceneFinal->GetColorTexture(0)) {
		return;
	}

	RenderFeatureProfileService& service = RenderFeatureProfileService::GetInstance();
	if (!context.renderPassesRuntime) {
		return;
	}
	const RenderFeatureProfileRuntime& runtime = *context.renderPassesRuntime;
	const auto planOwner = runtime.GetPlan(anchor_, context.kind);
	const RenderFeatureExecutionPlan& plan = *planOwner;
	if (!plan.IsValid()) {
		if (lastDiagnostic_ != plan.diagnostic) {
			Logger::Output(LogType::Engine, spdlog::level::err, "[レンダー機能] {}", plan.diagnostic);
			lastDiagnostic_ = plan.diagnostic;
		}
		return;
	}
	const DXGI_FORMAT sceneFormat = sceneFinal->GetColorTexture(0)->GetFormat();
	auto runtimeFeatures = graphicsCore.GetDXObject().GetFeatureController().GetRuntimeFeatures();
	// 固定反射の解像度はCameraの品質を優先する
	if (options_.useConfiguredResolution) runtimeFeatures.useRaytracingDownsampling = true;
	resolutionScales_.assign(plan.nodes.size(), 1.0f);
	RenderFeatureSelectionSession selection{};
	std::string selectionBaseAlias;
	bool isolatedEffectExecuted = false;
	for (size_t nodeIndex = 0; nodeIndex < plan.nodes.size(); ++nodeIndex) {

		const RenderFeaturePlanNode& node = plan.nodes[nodeIndex];

		if (!node.pass) {
			continue;
		}
		const RenderFeatureHierarchyItem* selectionGroup = node.selectionGroup;
		const bool selectionBegin = node.selectionBegin;
		const bool selectionEnd = node.selectionEnd;
		const RenderFeaturePassSettings& pass = *node.pass;
		const bool sharedPass = !selectionGroup && pass.id == passID && !outputs.empty();
		const auto* runtimeOverride = RenderFeatureRuntimeOverrides::GetInstance().Find(pass.id);
		const bool bloom = pass.type == RenderFeaturePassType::Bloom;
		const auto bloomSettings = bloom ? ReadBloomSettings(
			pass.parameterOverrides, runtimeOverride ? &runtimeOverride->parameters : nullptr) : BloomSettings{};
		const bool bypassBloomSetup = bloom && bloomSettings.intensity == 0.0f && !sharedPass && CanBypassBloomSetup(node);
		if (selectionBegin && !bypassBloomSetup) {
			if (!selection.Begin(graphicsCore, context, deps_, runtime, passBuckets, selectionGroup)) return;
			selectionBaseAlias = node.source.pass ? MakeOutputAlias(node.source) : sceneColorAlias;
			isolatedEffectExecuted = false;
		}
		// 対象がない選択Passも主入力を後段へ渡す
		const bool skipSelection = selectionGroup && selection.skippedSelection == selectionGroup;
		const std::string& profileName = node.profileName;
		auto* commandList = graphicsCore.GetDXObject().GetDxCommand()->GetCommandList();
		std::optional<ScopedGPUProfile> gpuProfile;
		if (!sharedPass && (!queue || queue->pass != pass.id)) gpuProfile.emplace(commandList, profileName, pass.id.value);

		const float dependencyScale = node.sourceNodeIndex < nodeIndex ? resolutionScales_[node.sourceNodeIndex] : 1.0f;
		float adaptiveScale = 1.0f;
		if (pass.adaptiveResolution) {
			adaptiveScale = temporalState_.UpdateResolution(pass, MakeStateKey(*context.view, pass.id), context.view->GetHistoryKey());
		}
		// 依存チェーン全体で同じ動的解像度係数を使い、各出力の基準倍率へ重ねて適用する
		const float outputScale = pass.adaptiveResolution ? adaptiveScale : dependencyScale;
		resolutionScales_[nodeIndex] = outputScale;
		if (bypassBloomSetup) {

			// 出力を作らず主入力を次のPassへ渡す
			auto& registry = *context.targetRegistry;
			auto* source = node.source.pass ? ResolveOutputTarget(registry, node.source) : sceneFinal;
			if (!source || !source->GetColorTexture(0)) {
				Logger::Output(LogType::Engine, spdlog::level::err, "[Bloom] 入力を解決できません パス={}", pass.name);
				return;
			}
			const auto alias = MakeOutputAlias({pass.id, GetPrimaryOutput(pass).name});
			registry.Register(alias, source, {alias}, std::nullopt);
			continue;
		}
		if (options_.allowInPlaceReflectionComposite && nodeIndex + 1 == plan.nodes.size() && !selectionGroup &&
			!node.source.pass && plan.sceneColorOutput.pass == pass.id && plan.sceneColorOutput.output == "Color" &&
			outputScale == 1.0f && TryCompositeCameraReflectionInPlace(graphicsCore, context, deps_, pass,
				runtimeOverride, *sceneFinal, sceneColorAlias)) continue;
		RenderFeaturePassTargets targets{};
		if (!targets.Resolve(graphicsCore, context, *deps_.postProcessTargetPool, temporalState_, pass, *sceneFinal,
				sceneFormat, outputScale, node.raytracingChain, runtimeFeatures, context.renderPassesGeneration)) {
			return;
		}

		MultiRenderTarget* primaryTarget = ResolveOutputTarget(*context.targetRegistry, targets.primaryReference);
		if (sharedPass && targets.outputTargets.size() == outputs.size()) {
			const bool compatible = std::all_of(outputs.begin(), outputs.end(), [&](const auto& output) {
				const auto found = targets.outputTargets.find(output.shaderResource);
				return found != targets.outputTargets.end() && CanCopyColor(output.surface, found->second);
			});
			if (compatible) {
			gpuProfile.emplace(commandList, profileName + " (Shared)", pass.id.value);
				for (const auto& output : outputs) {
					auto* destination = targets.outputTargets.at(output.shaderResource);
					if (!MultiRenderTargetCopy::CopyColor0Resource(graphicsCore, output.surface, destination)) return;
					output.surface->TransitionForShaderRead(*graphicsCore.GetDXObject().GetDxCommand());
					destination->TransitionForShaderRead(*graphicsCore.GetDXObject().GetDxCommand());
				}
				for (const auto& key : targets.writtenHistoryKeys) temporalState_.MarkWritten(key);
				continue;
			}
		}
		if (!gpuProfile && (!queue || queue->pass != pass.id)) gpuProfile.emplace(commandList, profileName, pass.id.value);
		const bool isolated = selectionGroup && !skipSelection &&
			selectionGroup->selection.mode == RenderFeatureSelectionMode::IsolatedLayer;
		const bool masked = selectionGroup && !skipSelection &&
			selectionGroup->selection.mode == RenderFeatureSelectionMode::MaskedSceneColor;
		const bool isolatedSource = selectionBegin && isolated;
		MultiRenderTarget* sourceTarget =
			isolatedSource ? selection.selectionTarget
						   : (node.source.pass ? ResolveOutputTarget(*context.targetRegistry, node.source) : sceneFinal);
		if (!primaryTarget || !sourceTarget) {
			Logger::Output(
				LogType::Engine, spdlog::level::err, "[レンダー機能] グラフリソースを解決できません パス={}", pass.name);
			return;
		}
		const std::string sourceAlias =
			isolatedSource ? selection.selectionAlias : (node.source.pass ? MakeOutputAlias(node.source) : sceneColorAlias);
		const bool rayTracingUnavailable =
			pass.type == RenderFeaturePassType::RayTracing &&
			(!graphicsCore.GetDXObject().ShouldUseDispatchRays() || !context.raytracing.tlasResource);
		const bool rayTracingMaterialsPending =
			pass.type == RenderFeaturePassType::RayTracing && !context.raytracing.materialTexturesReady;
		bool bypassPass = (bloom && bloomSettings.intensity == 0.0f) || skipSelection ||
			(runtimeOverride && runtimeOverride->enabled == false) || rayTracingUnavailable || rayTracingMaterialsPending;
		bool useSelectionComposite = (isolated && selectionEnd) || (masked && !bloom && !bypassPass);
		MultiRenderTarget* executionPrimaryTarget = primaryTarget;
		std::string executionPrimaryAlias = MakeOutputAlias(targets.primaryReference);
		if (useSelectionComposite) {

			PostProcessTemporaryTargetDesc desc{};
			desc.name = MakeSelectionEffectAlias(selectionGroup->id);
			desc.format = sceneFormat;
			executionPrimaryTarget =
				deps_.postProcessTargetPool->Acquire(graphicsCore, *context.targetRegistry, desc, *sceneFinal);
			if (!executionPrimaryTarget || !executionPrimaryTarget->GetColorTexture(0)) {

				Logger::Output(
					LogType::Engine, spdlog::level::err, "[レンダー機能] 選択効果出力を作成できません パス={}", pass.name);
				return;
			}
			executionPrimaryAlias = desc.name;
			targets.outputTargets[targets.primaryOutput.shaderResource] = executionPrimaryTarget;
		}
		if (!bypassPass) {
			std::unordered_map<std::string, std::string> inputs{};
			ApplyDefaultSceneInputs(inputs);
			// 不透明色のコピー前は現在のViewの色を命中Shaderへ渡す
			if (beforeLighting || (pass.type == RenderFeaturePassType::RayTracing && anchor_ <= RenderFeatureAnchor::BeforeTransparent)) {
				inputs[ShaderGraphBindingNames::kSceneColor] = sceneColorAlias;
			}
			for (const auto& [resourceName, targetName] : pass.sceneInputs) {
				inputs.insert_or_assign(resourceName, targetName);
			}
			for (const auto& [resourceName, targetName] : targets.historyInputs) {
				inputs.insert_or_assign(resourceName, targetName);
			}
			inputs[PostProcessBindingNames::kSourceColor] = sourceAlias;
			for (const auto& [name, reference] : pass.passInputs) {

				inputs[name] = reference.pass ? MakeOutputAlias(reference) : sceneColorAlias;
			}
			if (bloom) {
				// 複数のCompute処理を1つのPassとして合成する
				if (!BloomExecutor::Execute(graphicsCore, context, deps_, pass.id, sourceAlias, executionPrimaryAlias,
					bloomSettings, masked ? selection.selectionAlias : std::string{}, selectionGroup ? sceneColorAlias : std::string{})) {
					Logger::Output(LogType::Engine, spdlog::level::err, "[Bloom] 描画に失敗しました パス={}", pass.name);
					if (!selectionGroup) return;
					bypassPass = true;
				}
			} else if (pass.type == RenderFeaturePassType::Compute) {
				PostProcessExecutionDesc desc{};
				desc.allowInlineRayTracing = options_.allowInlineRayTracing;
				desc.material = pass.material;
				desc.passKind = pass.materialPass;
				desc.source.colors = {sourceAlias};
				desc.dest.colors = {executionPrimaryAlias};
				desc.extraSources = inputs;
				desc.parameterOverrides = pass.parameterOverrides;
				if (runtimeOverride) {
					desc.parameterOverrides.MergeFrom(runtimeOverride->parameters);
				}
				desc.textureOverrides = pass.textureOverrides;
				if (runtimeOverride) {
					for (const auto& [name, texture] : runtimeOverride->textureOverrides) {

						desc.textureOverrides[name] = texture;
					}
				}
				desc.samplerOverrides = pass.samplerOverrides;
				desc.dispatchMode = ComputeDispatchMode::FromDestSize;
				for (const auto& [resourceName, target] : targets.outputTargets) {

					if (target == executionPrimaryTarget) {
						desc.outputTargets[resourceName] = executionPrimaryAlias;
						continue;
					}
					const auto output = std::find_if(targets.defaultOutputs.begin(), targets.defaultOutputs.end(),
						[&](const RenderFeatureOutputSettings& settings) { return settings.shaderResource == resourceName; });
					if (output == targets.defaultOutputs.end()) {
						continue;
					}
					desc.outputTargets[resourceName] = MakeOutputAlias(RenderFeatureOutputReference{
						.pass = pass.id,
						.output = output->name,
					});
				}
				if (queue && queue->pass == pass.id) {
					auto& commands = *graphicsCore.GetDXObject().GetDxCommand();
					PostProcessExecutionDesc selectionDesc = desc;
					selectionDesc.material = queue->selectionMaterial;
					selectionDesc.dispatchMode = ComputeDispatchMode::Fixed;
					selectionDesc.groupCountX = queue->selectGroupsX;
					selectionDesc.groupCountY = queue->selectGroupsY;
					{
						ScopedGPUProfile selectionProfile(commandList, profileName + "/Selection");
						if (!deps_.postProcessExecutor->Execute(graphicsCore, RenderFrameRequest{}, context,
							*deps_.assetLibrary, *deps_.pipelineCache, selectionDesc)) return;
					}
					queue->jobs.Transition(commands, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
					auto& profiler = GPUFrameProfiler::GetInstance();
					if (profiler.AreDetailsEnabled()) {
						queue->arguments.Transition(commands, D3D12_RESOURCE_STATE_COPY_SOURCE);
						profiler.ReadDispatchCount(commandList, "GI/UpdateJobs", queue->arguments.GetResource());
					}
					queue->arguments.Transition(commands, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
					desc.indirectSignature = queue->signature;
					desc.indirectArguments = queue->arguments.GetResource();
					gpuProfile.emplace(commandList, profileName, pass.id.value);
				}
				if (!deps_.postProcessExecutor->Execute(
						graphicsCore, RenderFrameRequest{}, context, *deps_.assetLibrary, *deps_.pipelineCache, desc)) {

					Logger::Output(
						LogType::Engine, spdlog::level::err, "[レンダー機能] Computeパスに失敗しました パス={}", pass.name);
					if (!selectionGroup) return;
					bypassPass = true;
				}
				if (const auto* layout = deps_.postProcessExecutor->GetLastExecutedLayout(); !bypassPass && layout) {
					service.CacheReflection(pass.material, pass.materialPass, layout->GetVariables(),
						deps_.postProcessExecutor->GetLastExecutedSRVBindings(),
						deps_.postProcessExecutor->GetLastExecutedSamplerBindings(),
						deps_.postProcessExecutor->GetLastExecutedPipelineID());
				}
			} else {
				RayTracingExecutionResources resources{};
				resources.inputs = std::move(inputs);
				resources.dispatchTarget = executionPrimaryTarget->GetColorTexture(0);
				for (const auto& [resourceName, target] : targets.outputTargets) {

					resources.outputs[resourceName] = target->GetColorTexture(0);
				}
				if (!deps_.rayTracingExecutor->Execute(graphicsCore, context, *deps_.assetLibrary,
						*deps_.raytracingPipelineCache, pass, resources, runtimeOverride)) {

					if (!selectionGroup) return;
					bypassPass = true;
				}
				const uint64_t pipelineID = deps_.rayTracingExecutor->GetLastExecutedPipelineID();
				if (const ShaderReflectionInfo* reflection = deps_.rayTracingExecutor->GetLastReflection();
					!bypassPass && reflection && !service.HasReflection(pass.material, pass.materialPass, pipelineID)) {

					std::vector<ShaderConstantBufferVariable> variables{};
					std::vector<ShaderResourceBinding> resourceBindings{};
					std::vector<ShaderResourceBinding> samplers{};
					for (const ShaderConstantBufferInfo& buffer : reflection->constantBuffers) {

						if (buffer.name == "RayTracingParameters") {
							variables = buffer.variables;
							break;
						}
					}
					for (const ShaderResourceBinding& binding : reflection->resources) {

						(binding.kind == ShaderBindingKind::Sampler ? samplers : resourceBindings).emplace_back(binding);
					}
					service.CacheReflection(pass.material, pass.materialPass, variables, resourceBindings, samplers, pipelineID);
				}
			}
		}
		if (bypassPass) {
			// 主入力を引き継ぎ、追加出力だけを初期化する
			targets.outputTargets.erase(targets.primaryOutput.shaderResource);
			ClearOutputTargets(graphicsCore, targets.outputTargets);
			useSelectionComposite = isolated && selectionEnd;
			const auto alias = useSelectionComposite ? executionPrimaryAlias : MakeOutputAlias(targets.primaryReference);
			context.targetRegistry->Register(alias, sourceTarget, {alias}, std::nullopt);
		} else {
			isolatedEffectExecuted |= isolated;
			for (const std::string& historyKey : targets.writtenHistoryKeys) {
				temporalState_.MarkWritten(historyKey);
			}
		}

		if (useSelectionComposite &&
			!selection.Composite(graphicsCore, context, deps_, selectionGroup, isolated ? selectionBaseAlias : sourceAlias,
				executionPrimaryAlias, targets.primaryReference, pass.name, isolated && !isolatedEffectExecuted)) {
			return;
		}
		if (selectionEnd && !skipSelection && writeSceneColor && nodeIndex + 1 < plan.nodes.size()) {
			auto* output = ResolveOutputTarget(*context.targetRegistry, targets.primaryReference);
			if (!CopySceneOutput(graphicsCore, context, deps_, targets.primaryReference, output, sceneFinal, sceneColorAlias)) return;
		}
	}

	if (writeSceneColor && plan.sceneColorOutput.pass) {
		MultiRenderTarget* output = ResolveOutputTarget(*context.targetRegistry, plan.sceneColorOutput);
		if (!output || !output->GetColorTexture(0)) {

			constexpr std::string_view diagnostic = "SceneColorOutputMissing";
			if (lastDiagnostic_ != diagnostic) {
				Logger::Output(LogType::Engine, spdlog::level::err,
					"[レンダー機能] SceneColor出力が生成されていません "
					"PassID={} 実行ノード数={}",
					plan.sceneColorOutput.pass.value, plan.nodes.size());
				lastDiagnostic_ = diagnostic;
			}
			return;
		}
		if (!CopySceneOutput(graphicsCore, context, deps_, plan.sceneColorOutput, output, sceneFinal, sceneColorAlias)) {

			constexpr std::string_view diagnostic = "SceneColorOutputCopyFailed";
			if (lastDiagnostic_ != diagnostic) {
				Logger::Output(LogType::Engine, spdlog::level::err, "[レンダー機能] SceneColor出力のコピーに失敗しました");
				lastDiagnostic_ = diagnostic;
			}
			return;
		}
		sceneFinal->TransitionForShaderRead(*graphicsCore.GetDXObject().GetDxCommand());
	}
	executionSucceeded_ = true;
	lastDiagnostic_.clear();
}

void Engine::RenderFeaturePass::RetainViews(const std::unordered_set<std::string>& activeViews) {

	temporalState_.RetainViews(activeViews);
}
