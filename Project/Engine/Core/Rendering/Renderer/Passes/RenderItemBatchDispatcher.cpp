#include "RenderItemBatchDispatcher.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>
#include <Engine/Core/Rendering/DxObject/Core/DxCommand.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/BackendDrawCommon.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshRenderBackend.h>
#include <Engine/Core/Rendering/Renderer/Views/RenderViewResolver.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/RenderPathResources.h>

//============================================================================
//	RenderItemBatchDispatcher classMethods
//============================================================================
void Engine::RenderItemBatchDispatcher::Dispatch(GraphicsCore& graphicsCore, const SceneExecutionContext& sceneContext,
	const RenderSceneBatch& renderBatch, RenderBackendRegistry& backendRegistry, RenderAssetLibrary& assetLibrary,
	PipelineStateCache& pipelineCache, MaterialResolver& materialResolver, const std::vector<const RenderItem*>& items,
	const MultiRenderTarget* surface, const DepthTexture2D* depthOverride, MaterialPassKind passKind, bool depthOnly) const {

	// 描画コンテキストの構築
	RenderDrawContext drawContext{};
	drawContext.vertexCounter = sceneContext.countDrawVertices && sceneContext.occlusionPhase < 3u ? sceneContext.viewVertexCounter : nullptr;
	if (sceneContext.countDrawVertices || passKind == MaterialPassKind::ZPrepass) {
		auto& platform = graphicsCore.GetDXObject();
		drawContext.occlusionDiagnosticAddress = GPUFrameProfiler::GetInstance().GetOcclusionDiagnostics().Prepare(
			platform.GetDevice(), platform.GetDxCommand()->GetCommandList(), sceneContext.view, passKind, drawContext.occlusionDiagnosticCount);
	}
	drawContext.graphicsCore = &graphicsCore;
	drawContext.view = sceneContext.view;
	// SceneView描画時でもGameViewカメラでカリングできるように別ポインタで渡す
	drawContext.cullingView = sceneContext.cullingView;
	// ビルボード計算も同様にGameViewを優先するための参照を渡す
	drawContext.billboardView = sceneContext.billboardView;
	drawContext.historyView = sceneContext.historyView;
	drawContext.systemContext = sceneContext.systemContext;
	drawContext.batch = &renderBatch;
	// View共通リソースを各Backendへ渡す
	drawContext.bufferRegistry = &sceneContext.bufferRegistry;
	drawContext.assetDatabase = sceneContext.assetDatabase;
	drawContext.assetLibrary = &assetLibrary;
	drawContext.pipelineCache = &pipelineCache;
	drawContext.materialResolver = &materialResolver;
	drawContext.passKind = passKind;
	drawContext.depthOnly = depthOnly;
	drawContext.wireframe = sceneContext.wireframe && !depthOnly &&
		(passKind == MaterialPassKind::Draw || passKind == MaterialPassKind::Masked || passKind == MaterialPassKind::Transparent);
	drawContext.forceTwoSidedRasterizer = sceneContext.forceTwoSidedRasterizer;
	drawContext.forceVertexMeshVariant = sceneContext.forceVertexMeshVariant;
	drawContext.useThumbnailTextures = sceneContext.useThumbnailTextures;
	drawContext.selectionCapture = sceneContext.selectionCapture;
	// ScreenSpaceOutline Mask描画のper-draw値を引き継ぐ
	drawContext.screenSpaceOutlineMaskStyleID = sceneContext.screenSpaceOutlineMaskStyleID;
	drawContext.screenSpaceOutlineMaskRestrictSubMeshIndex = sceneContext.screenSpaceOutlineMaskRestrictSubMeshIndex;
	drawContext.screenSpaceOutlineMaskAlphaSource = sceneContext.screenSpaceOutlineMaskAlphaSource;
	drawContext.screenSpaceOutlineMaskAlphaThreshold = sceneContext.screenSpaceOutlineMaskAlphaThreshold;

	// プレビューではTLASを作らないため、RayQueryを要求するVariantだけ外して解決する
	drawContext.runtimeFeatures = graphicsCore.GetDXObject().GetFeatureController().GetRuntimeFeatures();
	drawContext.occlusionPhase = sceneContext.occlusionPhase;
	drawContext.previousOcclusionViewProjection = sceneContext.previousOcclusionViewProjection;
	drawContext.occlusionDepthPyramidReady = sceneContext.occlusionDepthPyramidReady;
	if (drawContext.wireframe) {
		drawContext.runtimeFeatures.useOcclusionCulling = false;
		drawContext.runtimeFeatures.useContributionCulling = false;
		drawContext.runtimeFeatures.useNormalConeCulling = false;
		drawContext.occlusionDepthPyramidReady = false;
	}
	if (sceneContext.disableInlineRayTracing) {

		drawContext.runtimeFeatures.useInlineRayTracing = false;
		drawContext.runtimeFeatures.useDispatchRays = false;
	}
	if (sceneContext.disableMeshCulling) {

		drawContext.runtimeFeatures.useFrustumCulling = false;
		drawContext.runtimeFeatures.useOcclusionCulling = false;
		drawContext.occlusionDepthPyramidReady = false;
		drawContext.runtimeFeatures.useContributionCulling = false;
		drawContext.runtimeFeatures.useNormalConeCulling = false;
	}

	drawContext.rtvFormats.fill(DXGI_FORMAT_UNKNOWN);
	drawContext.numRTVFormats = 0;

	// 外部DSV指定があればそちらを優先して深度フォーマットを解決する
	const DepthTexture2D* boundDepth = depthOverride
		? depthOverride
		: (surface ? surface->GetDepthTexture() : nullptr);
	if (sceneContext.useViewportRect && surface == sceneContext.defaultSurface) {
		drawContext.viewport = {static_cast<float>(sceneContext.viewportX), static_cast<float>(sceneContext.viewportY),
			static_cast<float>(sceneContext.viewportWidth), static_cast<float>(sceneContext.viewportHeight)};
	} else if (surface) {
		drawContext.viewport = {0.0f, 0.0f, static_cast<float>(surface->GetWidth()), static_cast<float>(surface->GetHeight())};
	} else if (boundDepth) {
		drawContext.viewport = {0.0f, 0.0f, static_cast<float>(boundDepth->GetWidth()), static_cast<float>(boundDepth->GetHeight())};
	}

	// 深度描画のみを行うか
	if (depthOnly) {
		drawContext.dsvFormat = boundDepth ? boundDepth->GetDSVFormat() : DXGI_FORMAT_UNKNOWN;
	} else {
		FillColorFormats(surface, drawContext.rtvFormats, drawContext.numRTVFormats);
		drawContext.dsvFormat = boundDepth ? boundDepth->GetDSVFormat() : DXGI_FORMAT_UNKNOWN;
	}

	const DepthTexture2D* activeDepth = boundDepth;
	size_t begin = 0;
	while (begin < items.size()) {

		const RenderItem* first = items[begin];
		if (!first || (sceneContext.occlusionPhase >= 3u && first->backendID != RenderBackendID::Mesh)) {
			++begin;
			continue;
		}
		IRenderBackend* backend = backendRegistry.Find(first->backendID);
		if (!backend) {
			++begin;
			continue;
		}

		// 描画アイテムをバッチングできる限りまとめる
		size_t end = begin + 1;
		while (end < items.size()) {
			const RenderItem* next = items[end];
			if (!next) {
				break;
			}

			if (next->backendID != first->backendID ||
				!BackendDrawCommon::CanBatchRenderSettings(*first, *next) ||
				!backend->CanBatch(*first, *next, drawContext.runtimeFeatures)) {
				break;
			}
			++end;
		}
		drawContext.renderSettings = BackendDrawCommon::UsesRendererSettings(drawContext)
			? &first->renderSettings : nullptr;
		// 2Dの個別深度は3Dの深度空間と共有しない
		const DepthTexture2D* batchDepth = boundDepth;
		const auto* settings = drawContext.renderSettings;
		if (!depthOnly && surface && sceneContext.resources && settings && !settings->inheritMaterial &&
			(settings->depthTest || settings->stencilEnabled) && first->cameraDomain != RenderCameraDomain::Perspective) {
			batchDepth = sceneContext.resources->GetRendererDepthAttachments().Prepare(
				graphicsCore, surface, first->cameraDomain == RenderCameraDomain::Screen ? 1u : 0u,
				surface->GetWidth(), surface->GetHeight());
		}
		if (batchDepth != activeDepth) {
			auto& commands = *graphicsCore.GetDXObject().GetDxCommand();
			std::array<RenderTarget, D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT> targets{};
			size_t count = 0;
			for (uint32_t i = 0; surface && i < surface->GetColorCount(); ++i) {
				if (auto* color = surface->GetColorTexture(i)) targets[count++] = color->GetRenderTarget();
			}
			commands.BindRenderTargets(std::span<const RenderTarget>(targets.data(), count),
				batchDepth ? std::optional<D3D12_CPU_DESCRIPTOR_HANDLE>(batchDepth->GetDSVCPUHandle()) : std::nullopt);
			activeDepth = batchDepth;
		}
		drawContext.dsvFormat = batchDepth ? batchDepth->GetDSVFormat() : DXGI_FORMAT_UNKNOWN;
		// バッチングしたアイテムを描画
		backend->DrawBatch(drawContext, std::span(items.data() + begin, end - begin));
		// 次のアイテムへ
		begin = end;
	}
}

void Engine::RenderItemBatchDispatcher::FillColorFormats(const MultiRenderTarget* surface,
	std::array<DXGI_FORMAT, 8>& outFormats, uint32_t& outCount) {

	outFormats.fill(DXGI_FORMAT_UNKNOWN);
	outCount = 0;
	if (!surface) {
		return;
	}
	const uint32_t colorCount = (std::min)(surface->GetColorCount(), static_cast<uint32_t>(outFormats.size()));
	for (uint32_t i = 0; i < colorCount; ++i) {
		if (auto* color = surface->GetColorTexture(i)) {

			outFormats[outCount++] = color->GetFormat();
		}
	}
}

DXGI_FORMAT Engine::RenderItemBatchDispatcher::GatherDepthFormat(const MultiRenderTarget* surface) {

	if (!surface) {
		return DXGI_FORMAT_UNKNOWN;
	}
	if (auto* depth = surface->GetDepthTexture()) {
		return depth->GetDSVFormat();
	}
	return DXGI_FORMAT_UNKNOWN;
}
