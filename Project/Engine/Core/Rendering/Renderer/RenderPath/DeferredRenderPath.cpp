#include "DeferredRenderPath.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Renderer/Lighting/ShadowSceneStamp.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPassExecutionHelper.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/RenderPathResources.h>
#include <Engine/Core/Foundation/Utility/ScopedValue.h>
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>
#include <Engine/Core/Rendering/DxObject/Debug/DxGPUEventScope.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/ClearRenderTargetsPass.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/SkyboxPass.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/DepthPrepass.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/QueueRenderPass.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/LightingPass.h>
#include "Passes/CameraSurfacePass.h"
#include "Passes/DynamicGIPass.h"
#include "Passes/HeightFogPass.h"
#include "Passes/DecalPass.h"
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/RenderFeaturePass.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/InvertedHullOutlinePass.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/RuntimeScreenSpaceOutlinePass.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/EditorSelectionScreenSpaceOutlinePass.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/BlitToViewPass.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/DebugOverlayPass.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/EditorOverlayPass.h>
#include "Passes/AntialiasingPass.h"
#include "Passes/RenderFeatureResourceUtility.h"

// c++
#include <array>

//============================================================================
//	DeferredRenderPath classMethods
//============================================================================
uint64_t Engine::DeferredRenderPath::GetShadowAnalysisCount() const {

	return deps_.shadowStamps ? deps_.shadowStamps->GetRebuildCount() : 0;
}

void Engine::DeferredRenderPath::Initialize(const RenderPipelineDeps& deps, bool materialPreview) {

	deps_ = deps;
	deps_.shadowStamps = std::make_shared<ShadowSceneStampCache>();

	// 固定のパス列、RenderFeatureはAnchor位置へ後から挿入する
	std::vector<std::unique_ptr<IRenderPass>> fixedPasses;
	fixedPasses.reserve(13);
	fixedPasses.emplace_back(std::make_unique<ClearRenderTargetsPass>(deps_));
	fixedPasses.emplace_back(std::make_unique<DepthPrepass>(deps_));
	fixedPasses.emplace_back(std::make_unique<QueueRenderPass>(deps_, QueueRenderPass::Desc{
		.kind = RenderPathPassKind::Opaque,
		.phase = RenderPhase::Opaque,
		.target = QueueRenderPass::Target::SceneMain
		}));
	fixedPasses.emplace_back(std::make_unique<DecalPass>(deps_));
	fixedPasses.emplace_back(std::make_unique<CameraSurfacePass>(deps_, true));
	fixedPasses.emplace_back(std::make_unique<DynamicGIPass>(deps_));
	fixedPasses.emplace_back(std::make_unique<LightingPass>(deps_));
	fixedPasses.emplace_back(std::make_unique<InvertedHullOutlinePass>(deps_));
	fixedPasses.emplace_back(std::make_unique<QueueRenderPass>(deps_, QueueRenderPass::Desc{
		.kind = RenderPathPassKind::Transparent,
		.phase = RenderPhase::Transparent,
		.target = QueueRenderPass::Target::SceneFinal,
		.materialPass = MaterialPassKind::Transparent,
		.reuseSceneDepth = true
		}));
	fixedPasses.emplace_back(std::make_unique<RuntimeScreenSpaceOutlinePass>(deps_));
	fixedPasses.emplace_back(std::make_unique<RuntimeScreenSpaceOutlinePass>(
		deps_, RuntimeScreenSpaceOutlinePass::Scope::PostProcessUI));
	fixedPasses.emplace_back(std::make_unique<EditorSelectionScreenSpaceOutlinePass>(deps_));
	fixedPasses.emplace_back(std::make_unique<BlitToViewPass>(deps_));
	fixedPasses.emplace_back(std::make_unique<AntialiasingPass>(deps_));
	// UI通常描画と描画順アウトラインは同じパスで処理する
	fixedPasses.emplace_back(std::make_unique<RuntimeScreenSpaceOutlinePass>(
		deps_, RuntimeScreenSpaceOutlinePass::Scope::ScreenUI));
	fixedPasses.emplace_back(std::make_unique<DebugOverlayPass>());
	fixedPasses.emplace_back(std::make_unique<EditorOverlayPass>());

	// アンカーと、その直前に置く固定パス種別の対応表
	struct AnchorPoint {
		RenderFeatureAnchor anchor;
		RenderPathPassKind after;
	};
	const std::array<AnchorPoint, 7> kAnchorPoints = { {
		{ RenderFeatureAnchor::BeforeLighting, RenderPathPassKind::Decal },
		{ RenderFeatureAnchor::AfterLighting, RenderPathPassKind::Lighting },
		{ RenderFeatureAnchor::BeforeTransparent, RenderPathPassKind::InvertedHullOutline },
		{ RenderFeatureAnchor::AfterTransparent, RenderPathPassKind::Transparent },
		{ RenderFeatureAnchor::AfterPostProcessUI,
			RenderPathPassKind::PostProcessUI },
		{ RenderFeatureAnchor::BeforeBlit, RenderPathPassKind::EditorSelectionScreenSpaceOutline },
		{ RenderFeatureAnchor::AfterToneMap, RenderPathPassKind::Antialiasing },
	} };

	// 固定パスを順に積みつつ、対応する位置へ共通Feature実行パスを挿入する
	passes_.reserve(fixedPasses.size() + kAnchorPoints.size());
	for (auto& pass : fixedPasses) {

		const RenderPathPassKind kind = pass->GetKind();
		if (materialPreview) {
			switch (kind) {
			case RenderPathPassKind::ClearRenderTargets:
			case RenderPathPassKind::DepthPrepass:
			case RenderPathPassKind::Opaque:
			case RenderPathPassKind::Decal:
			case RenderPathPassKind::Lighting:
			case RenderPathPassKind::Transparent:
			case RenderPathPassKind::PostProcessUI:
			case RenderPathPassKind::BlitToView:
			case RenderPathPassKind::ScreenUI:
				passes_.emplace_back(std::move(pass));
				break;
			default:
				break;
			}
			continue;
		}
		passes_.emplace_back(std::move(pass));
		// 固定反射を任意のポストプロセスより先に合成する
		if (kind == RenderPathPassKind::Lighting) {
			passes_.emplace_back(std::make_unique<CameraSurfacePass>(deps_, false));
			passes_.emplace_back(std::make_unique<HeightFogPass>());
		}
		for (const AnchorPoint& point : kAnchorPoints) {
			if (point.after == kind) {
				passes_.emplace_back(
					std::make_unique<RenderFeaturePass>(deps_, point.anchor));
			}
		}
	}
}

void Engine::DeferredRenderPath::Finalize() {

	for (auto& pass : passes_) {
		pass.reset();
	}
	passes_.clear();
	deps_ = {};
}

void Engine::DeferredRenderPath::Execute(GraphicsCore& graphicsCore,
	const RenderPassPhaseBuckets& passBuckets, SceneExecutionContext& context) {

	if (context.wireframe) {
		ExecuteWireframe(graphicsCore, passBuckets, context);
		return;
	}
	RenderFeatureResourceUtility::PrepareSceneInputs(graphicsCore, context, passBuckets, deps_);
	auto* dxCommand = graphicsCore.GetDXObject().GetDxCommand();
	for (auto& pass : passes_) {

		ID3D12GraphicsCommandList6* commandList = dxCommand->GetCommandList();

		// イベントパス名を取得、シーンごとに名前を分ける
		std::string eventPassName = std::string(EnumAdapter<RenderViewKind>::ToStringView(context.kind)) + "/" +
			std::string(EnumAdapter<RenderPathPassKind>::ToStringView(pass->GetKind()));

		// GPUPIXイベント発行
		DxGPUEventScope eventScope{ commandList, eventPassName };

		// RenderFeatureとLightingは内部処理ごとに計測する
		const bool profileWholePass =
			pass->GetKind() != RenderPathPassKind::RenderFeature && pass->GetKind() != RenderPathPassKind::Lighting;
		if (profileWholePass) {
			GPUFrameProfiler::GetInstance().BeginPass(
				commandList, eventPassName);
		}

		// パス実行
		pass->Execute(graphicsCore, passBuckets, context);

		if (profileWholePass) {
			GPUFrameProfiler::GetInstance().EndPass(commandList);
		}
	}
}

void Engine::DeferredRenderPath::ExecuteWireframe(GraphicsCore& graphicsCore,
	const RenderPassPhaseBuckets& passBuckets, SceneExecutionContext& context) {

	if (!context.resources || !context.resources->IsValid()) return;
	auto* sceneFinal = context.resources->GetSceneFinal();
	auto* sceneDepth = context.resources->GetSceneMain()->GetDepthTexture();
	auto& commands = *graphicsCore.GetDXObject().GetDxCommand();
	ScopedValue countVertices(context.countDrawVertices, true);
	auto draw = [&](RenderPhase phase, MultiRenderTarget* target, MaterialPassKind pass, DepthTexture2D* depth = nullptr) {
		RenderPassExecutionHelper::Execute(graphicsCore, context, passBuckets, deps_, phase, target, pass, false, depth);
	};
	for (const auto& pass : passes_) {
		switch (pass->GetKind()) {
		case RenderPathPassKind::ClearRenderTargets:
			pass->Execute(graphicsCore, passBuckets, context);
			sceneFinal->TransitionForRender(commands);
			sceneFinal->Clear(commands, {.clearColor = true, .clearColorValue = Color4(0.015f, 0.018f, 0.024f, 1.0f)});
			break;
		case RenderPathPassKind::Opaque:
			draw(RenderPhase::Opaque, sceneFinal, MaterialPassKind::Draw, sceneDepth);
			break;
		case RenderPathPassKind::Transparent:
			draw(RenderPhase::Transparent, sceneFinal, MaterialPassKind::Transparent, sceneDepth);
			break;
		case RenderPathPassKind::PostProcessUI:
			draw(RenderPhase::PostProcessUI, sceneFinal, MaterialPassKind::Draw);
			break;
		case RenderPathPassKind::ScreenUI:
			draw(RenderPhase::ScreenUI, context.defaultSurface, MaterialPassKind::Draw);
			break;
		case RenderPathPassKind::EditorSelectionScreenSpaceOutline:
		case RenderPathPassKind::BlitToView:
		case RenderPathPassKind::DebugOverlay:
		case RenderPathPassKind::EditorOverlay:
			pass->Execute(graphicsCore, passBuckets, context);
			break;
		default:
			break;
		}
	}
}

void Engine::DeferredRenderPath::RetainViews(const std::unordered_set<std::string>& activeViews) {

	// 描画対象から外れたCameraの履歴を回収する
	for (const auto& pass : passes_) {
		pass->RetainViews(activeViews);
	}
}
