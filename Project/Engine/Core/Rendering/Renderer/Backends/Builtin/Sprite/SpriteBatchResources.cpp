#include "SpriteBatchResources.h"
#include <Engine/Core/Rendering/Renderer/Backends/Core/IRenderBackend.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/QuadGeometry.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/BackendDrawCommon.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/RenderBillboardUtility.h>
#include <Engine/Core/Foundation/Diagnostics/Assert.h>

//============================================================================
//	SpriteBatchResources classMethods
//============================================================================
void Engine::SpriteBatchResources::Init(GraphicsCore& graphicsCore) {

	// すでに初期化されている場合は何もしない
	if (initialized_) {
		return;
	}

	ID3D12Device* device = graphicsCore.GetDXObject().GetDevice();
	SRVDescriptor* srvDescriptor = &graphicsCore.GetSRVDescriptor();

	// バッファ作成
	CreateQuadBuffers(device, graphicsCore.GetBufferUploadService());
	view_.Init(graphicsCore.GetDXObject().GetResourceRetirement(), device);
	vsData_.Init(device, srvDescriptor);
	psData_.Init(device, srvDescriptor);
	vsData_.EnsureCapacity(256);
	psData_.EnsureCapacity(256);
	vsScratch_.reserve(256);
	psScratch_.reserve(256);

	// 初期化完了
	initialized_ = true;
}

void Engine::SpriteBatchResources::CreateQuadBuffers(
	ID3D12Device* device, BufferUploadService& uploadService) {

	// 単位矩形の静的Bufferを作成
	QuadGeometry::CreateBuffers(device, uploadService, vertexBuffer_, indexBuffer_);
}

void Engine::SpriteBatchResources::UpdateView(const ResolvedRenderView& view, RenderCameraDomain cameraDomain,
	const Matrix4x4& previousViewProjection, bool useInstanceColor) {

	// 定数バッファにビュー行列を転送する
	SpriteViewConstants constants{};
	constants.useInstanceColor = useInstanceColor ? 1u : 0u;
	if (const ResolvedCameraView* camera = view.FindCamera(cameraDomain)) {

		constants.viewProjection = camera->matrices.viewProjectionMatrix;
		constants.unjitteredViewProjection = camera->matrices.unjitteredViewProjectionMatrix;
		constants.previousViewProjection = previousViewProjection;
	}
	view_.Upload(constants);
}

void Engine::SpriteBatchResources::UploadInstances(const RenderDrawContext& context, std::span<const RenderItem* const> items,
	RenderTransformHistory& history, const MaterialParameterSet* defaults) {

	// 描画アイテムからインスタンスデータを構築する
	const auto& view = *context.view;
	const auto& batch = *context.batch;
	vsScratch_.clear();
	psScratch_.clear();
	if (vsScratch_.capacity() < items.size()) {
		vsScratch_.reserve(items.size());
	}
	if (psScratch_.capacity() < items.size()) {
		psScratch_.reserve(items.size());
	}
	const auto historyKey = view.GetHistoryKey();
	const auto frameSerial = GraphicsFrameState::GetFrameSerial();
	const MaterialParameterSet empty;
	const auto inherited = defaults ? ResolveRendererBaseColor(*defaults, empty) : Color4::White();
	for (const RenderItem* item : items) {

		const SpriteRenderPayload* payload = batch.GetPayload<SpriteRenderPayload>(*item);
		if (!payload) {
			continue;
		}

		// VS
		{
			auto& instance = vsScratch_.emplace_back();
			instance.worldMatrix = RenderBillboard::ResolveWorldMatrix(*item, view);
			instance.previousWorldMatrix = history.Update(historyKey, {item->world, item->entity},
				0, frameSerial, instance.worldMatrix);
			instance.size = payload->size;
			instance.pivot = payload->pivot;
		}
		// PS
		{
			auto& instance = psScratch_.emplace_back();
			instance.uvMatrix = payload->uvMatrix;
			instance.entity = item->entity;
			instance.instanceColor = defaults && payload->materialInstance && !payload->materialInstance->empty() ?
				ResolveRendererBaseColor(*defaults, *payload->materialInstance) : inherited;
			instance.shine = ResolveShineHighlight(context, *item);
		}
	}

	// インスタンス数を設定
	instanceCount_ = static_cast<uint32_t>(vsScratch_.size());

	// インスタンスデータを転送する
	vsData_.Upload(vsScratch_);
	psData_.Upload(psScratch_);
}
