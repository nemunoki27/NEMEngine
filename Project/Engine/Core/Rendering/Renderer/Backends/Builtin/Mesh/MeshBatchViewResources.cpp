#include "MeshBatchViewResources.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Backends/Common/BackendDrawCommon.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Renderer/Outline/ScreenSpaceOutlineGPUTypes.h>

// c++
#include <cmath>
#include <cstring>

namespace {

	// 背面Outlineの膨張描画か
	bool IsHullOutlinePass(Engine::MaterialPassKind passKind) {

		return passKind == Engine::MaterialPassKind::Outline ||
			passKind == Engine::MaterialPassKind::OutlineStencilTest;
	}
}

void Engine::MeshBatchViewResources::BeginDynamicConstantsFrame() {

	const uint64_t frameSerial = GraphicsFrameState::GetFrameSerial();
	if (dynamicConstantFrameSerial_ == frameSerial) {
		return;
	}
	dynamicConstantAllocator_.BeginFrame();
	dynamicConstantFrameSerial_ = frameSerial;
}

void Engine::MeshBatchViewResources::UpdateDrawConstants(const RenderDrawContext& drawContext,
	const MeshGPUResource& gpuMesh, uint32_t subMeshIndex,
	uint32_t subMeshGroupIndex, ID3D12Device* device, uint32_t instanceCount,
	const OutlineBatchMetrics& outlineMetrics, float maxDisplacement, bool normalConeAllowed, bool useDeformedBounds) {

	const bool hullOutline = IsHullOutlinePass(drawContext.passKind);
	bool canCull = drawContext.view && drawContext.cullingView && drawContext.cullingView->valid &&
		(!gpuMesh.isSkinned || useDeformedBounds);
	if (canCull) {
		// カリング用カメラが取れない場合は全描画に倒す
		const ResolvedCameraView* cullingCamera = drawContext.cullingView->FindCamera(RenderCameraDomain::Perspective);
		if (!cullingCamera) {
			canCull = false;
		}
	}

	// 画面幅のOutlineはBoundsによる省略を避ける
	if (hullOutline && outlineMetrics.hasScreenPixelWidth) {
		canCull = false;
	}
	// 個別の背面描画やステンシル失敗処理をカリングで省略しない
	const auto* settings = BackendDrawCommon::UsesRendererSettings(drawContext) ? drawContext.renderSettings : nullptr;
	const bool individualSettings = settings && !settings->inheritMaterial;
	const bool stencilEnabled = individualSettings && settings->stencilEnabled;
	const bool normalConeCompatible = !individualSettings || settings->cullMode == RendererCullMode::BACK;
	const bool occlusionCompatible = !individualSettings || (settings->depthTest && !stencilEnabled &&
		(settings->depthComparison == RendererDepthComparison::LESS ||
			settings->depthComparison == RendererDepthComparison::LESS_EQUAL));
	const bool frustumCullingEnabled =
		canCull &&
		drawContext.runtimeFeatures.useFrustumCulling;
	const bool contributionCullingEnabled =
		!hullOutline && canCull && !stencilEnabled &&
		drawContext.runtimeFeatures.useContributionCulling;
	const bool normalConeCullingEnabled =
		!hullOutline && canCull && !useDeformedBounds && normalConeAllowed && normalConeCompatible && maxDisplacement == 0.0f &&
		drawContext.runtimeFeatures.useNormalConeCulling;
	const bool occlusionCullingEnabled =
		!hullOutline && canCull && occlusionCompatible &&
		(drawContext.passKind != MaterialPassKind::ZPrepass || drawContext.occlusionPhase != 0u) &&
		drawContext.passKind != MaterialPassKind::EditorPicking &&
		drawContext.runtimeFeatures.useOcclusionCulling &&
		(drawContext.occlusionDepthPyramidReady || drawContext.occlusionPhase != 0u);
	const bool cullingEnabled =
		frustumCullingEnabled ||
		contributionCullingEnabled ||
		normalConeCullingEnabled ||
		occlusionCullingEnabled;
	MeshDrawConstants drawConstants{};
	drawConstants.meshletCount = 0;
	drawConstants.subMeshCount = static_cast<uint32_t>(gpuMesh.subMeshes.size());
	drawConstants.instanceCount = instanceCount;
	drawConstants.cullingEnabled = (cullingEnabled || drawContext.occlusionPhase >= 3u) ? 1u : 0u;
	drawConstants.packedMeshletVertexIndices = gpuMesh.usePackedMeshletVertexIndices ? 1u : 0u;
	drawConstants.frustumCullingEnabled =
		frustumCullingEnabled ? 1u : 0u;

	// 輪郭の形状を省略せず描画
	drawConstants.contributionCullingEnabled =
		contributionCullingEnabled ? 1u : 0u;
	drawConstants.normalConeCullingEnabled =
		normalConeCullingEnabled ? 1u : 0u;
	drawConstants.occlusionCullingEnabled =
		occlusionCullingEnabled ? (drawContext.occlusionPhase == 0u ? 1u : drawContext.occlusionPhase) :
		(drawContext.occlusionPhase >= 3u ? 4u : 0u);
	if (drawContext.previousOcclusionViewProjection) {
		drawConstants.previousOcclusionViewProjection = *drawContext.previousOcclusionViewProjection;
		if (drawContext.occlusionPhase == 1u && occlusionCullingEnabled && drawContext.occlusionDiagnosticCount != 0u) {
			drawConstants.occlusionCullingEnabled = 6u;
		}
	}
	drawConstants.subMeshGroupIndex = subMeshGroupIndex;
	drawConstants.occlusionDiagnosticCount = drawContext.occlusionDiagnosticCount;

	drawConstants.deformedBoundsStride = useDeformedBounds ? gpuMesh.meshletCount : 0u;
	drawConstants.meshBoundsCenter = gpuMesh.boundsCenter;
	drawConstants.meshBoundsRadius = gpuMesh.boundsRadius + maxDisplacement;
	drawConstants.maxDisplacement = maxDisplacement;
	// 小さい形状の省略によるちらつきを抑える
	drawConstants.contributionPixelThreshold = 0.5f;
	drawConstants.preserveInstanceOrder =
		drawContext.passKind == MaterialPassKind::Transparent ? 1u : 0u;

	drawConstants.invertedHullOutlinePass = hullOutline ? 1u : 0u;
	drawConstants.outlineMaxModelExpansion = hullOutline ? outlineMetrics.maxModelExpansion : 0.0f;
	drawConstants.outlineMaxAbsCameraZOffset = hullOutline ? outlineMetrics.maxAbsCameraZOffset : 0.0f;
	drawConstants.outlineHasScreenPixelWidth = (hullOutline && outlineMetrics.hasScreenPixelWidth) ? 1u : 0u;
	const bool drawSingleSubMesh =
		subMeshIndex != kAllMeshSubMeshes &&
		subMeshIndex < gpuMesh.subMeshes.size();
	drawConstants.meshIndexOffset = drawSingleSubMesh ? gpuMesh.subMeshes[subMeshIndex].indexOffset : 0u;
	drawConstants.meshletOffset = drawSingleSubMesh ? gpuMesh.subMeshes[subMeshIndex].meshletOffset : 0u;
	drawConstants.meshletCount = drawSingleSubMesh ? gpuMesh.subMeshes[subMeshIndex].meshletCount : gpuMesh.meshletCount;

	BeginDynamicConstantsFrame();
	drawGPUAddress_ =
		dynamicConstantAllocator_.AllocateAndUpload(
			*retirement_,
			device, drawConstants).gpuAddress;

	if (drawContext.passKind == MaterialPassKind::ScreenSpaceOutlineMask ||
		drawContext.passKind == MaterialPassKind::ScreenSpaceOutlineCoverageMask) {

		ScreenSpaceOutlineMaskConstants params{};
		params.styleID = drawContext.screenSpaceOutlineMaskStyleID;
		params.restrictSubMeshIndex = drawContext.screenSpaceOutlineMaskRestrictSubMeshIndex;
		params.alphaSource = drawContext.screenSpaceOutlineMaskAlphaSource;
		params.alphaThreshold = drawContext.screenSpaceOutlineMaskAlphaThreshold;
		screenSpaceOutlineMaskGPUAddress_ =
			dynamicConstantAllocator_.AllocateAndUpload(*retirement_, device, params).gpuAddress;
	}
}

void Engine::MeshBatchViewResources::UpdateIndexedIndirectArgsConstants(const MeshIndirectArgsConstants& constants, ID3D12Device* device) {

	// 間接描画のIndex数を転送
	BeginDynamicConstantsFrame();
	indirectArgsGPUAddress_ =
		dynamicConstantAllocator_.AllocateAndUpload(*retirement_, device, constants).gpuAddress;
}

void Engine::MeshBatchViewResources::UpdateView(const ResolvedRenderView& view,
	const ResolvedRenderView* cullingView, const ResolvedRenderView* historyView) {

	const size_t viewIndex = ToViewIndex(view.kind);
	const uint64_t frameSerial = GraphicsFrameState::GetFrameSerial();
	const bool firstViewInFrame = viewUploadFrameSerials_[viewIndex] != frameSerial;

	// 定数バッファにビュー行列を転送する
	MeshViewConstants constants{};
	if (const ResolvedCameraView* camera = view.FindCamera(RenderCameraDomain::Perspective)) {

		constants.viewProjection = camera->matrices.viewProjectionMatrix;
		constants.unjitteredViewProjection = camera->matrices.unjitteredViewProjectionMatrix;
		// 補助描画では画面Cameraの履歴を使う
		constants.previousViewProjection = cameraHistory_.Update(
			historyView ? *historyView : view, RenderCameraDomain::Perspective, frameSerial);
		constants.renderCameraPos = camera->cameraPos;
	}
	constants.frameSerial = static_cast<uint32_t>(frameSerial);
	// ScreenPixelsの輪郭幅は表示先の縮小前の座標で扱う
	constants.viewSize = Vector2(static_cast<float>((std::max)(view.GetReferenceWidth(), 1u)),
		static_cast<float>((std::max)(view.GetReferenceHeight(), 1u)));
	const ResolvedRenderView* cullView = cullingView ? cullingView : &view;
	if (const ResolvedCameraView* camera = cullView->FindCamera(RenderCameraDomain::Perspective)) {

		// 描画とカリングのCameraを分けて転送
		constants.cullingViewProjection = camera->matrices.viewProjectionMatrix;
		constants.cullingView = camera->matrices.viewMatrix;
		constants.cullingCameraPos = camera->cameraPos;
		constants.cullingNearClip = camera->nearClip;
		constants.cullingCameraForward = camera->forward;
		constants.cullingViewSize = Vector2(static_cast<float>((std::max)(cullView->width, 1u)),
			static_cast<float>((std::max)(cullView->height, 1u)));
		constants.cullingProjectionScale = Vector2(
			std::abs(camera->matrices.projectionMatrix.m[0][0]),
			std::abs(camera->matrices.projectionMatrix.m[1][1]));
	} else {
		constants.cullingViewProjection = constants.viewProjection;
		constants.cullingView = Matrix4x4::Identity();
		constants.cullingViewSize = Vector2(static_cast<float>((std::max)(view.width, 1u)),
			static_cast<float>((std::max)(view.height, 1u)));
		constants.cullingProjectionScale = Vector2::AnyInit(1.0f);
	}
	// 同じ種類のViewでもCameraが変われば別の定数領域へ転送する
	if (firstViewInFrame || std::memcmp(&uploadedViews_[viewIndex], &constants, sizeof(constants)) != 0) {
		view_[viewIndex].Upload(constants);
		uploadedViews_[viewIndex] = constants;
		viewUploadFrameSerials_[viewIndex] = frameSerial;
	}
}

void Engine::MeshBatchViewResources::Init(GraphicsResourceRetirement& retirement, ID3D12Device* device) {

	if (retirement_ && retirement_ != &retirement) throw std::logic_error("Mesh定数Bufferの回収先は変更できません");
	retirement_ = &retirement;

	for (auto& viewBuffer : view_) {
		viewBuffer.Init(retirement, device);
	}
}

void Engine::MeshBatchViewResources::Release() {

	// 再利用時へ前のWorldのViewと履歴を持ち越さない
	for (auto& view : view_) {
		view.Release();
	}
	cameraHistory_.Clear();
	retirement_ = nullptr;
	dynamicConstantAllocator_.Release();
	dynamicConstantFrameSerial_ = 0;
	viewUploadFrameSerials_ = { 0, 0 };
	drawGPUAddress_ = 0;
	screenSpaceOutlineMaskGPUAddress_ = 0;
	indirectArgsGPUAddress_ = 0;
}
