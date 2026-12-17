#include "TextRenderBackend.h"
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>

//============================================================================
//	include
//============================================================================
#include "TextLayoutBuilder.h"
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include "TextGlyphInstanceBuilder.h"
#include <Engine/Core/Rendering/Assets/FontRenderService.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/DxObject/Core/DxCommand.h>
#include <Engine/Core/Rendering/Pipelines/Bind/RootBindingCommandHelper.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/BackendDrawCommon.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/RenderBillboardUtility.h>
#include <Engine/Core/World/Components/Rendering/TextRendererComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>

using namespace Engine::TextLayoutBuilder;
using namespace Engine::TextGlyphInstanceBuilder;

//============================================================================
//	TextRenderBackend classMethods
//============================================================================
Engine::TextRenderBackend::~TextRenderBackend() {

	// FrameBatchResourcePool内のunique_ptrを終了時に明示resetする
	resourcePool_.Clear();
	vsGlyphScratch_.clear();
	psGlyphScratch_.clear();
}

namespace {

	// 描画に使用するフォントを描画アイテムのペイロードから解決する
	Engine::FontRenderGeneration ResolveFont(const Engine::RenderDrawContext& context, const Engine::RenderItem& item) {

		const auto* payload = context.batch->GetPayload<Engine::TextRenderPayload>(item);
		if (!payload || !payload->font) {
			return {};
		}
		return context.graphicsCore->GetFontRenderService().Resolve(*context.assetLibrary, payload->font);
	}
}

void Engine::TextRenderBackend::BeginFrame([[maybe_unused]] GraphicsCore& graphicsCore) {

	resourcePool_.BeginFrame();
	BeginFrameCommon();
}

void Engine::TextRenderBackend::DrawBatch(const RenderDrawContext& context,
	std::span<const RenderItem* const> items) {

	GraphicsCore& graphicsCore = *context.graphicsCore;

	// マテリアルパスを解決する
	BackendDrawCommon::ResolvedMaterialPass resolvedPass{};
	const bool picking = context.passKind == MaterialPassKind::EditorPicking;
	if (!BackendDrawCommon::ResolveMaterialPass(context,
		picking ? BuiltinAssets::Materials::DefaultText : items.front()->material,
		DefaultMaterialSlot::Text, { picking ? MaterialPassKind::EditorPicking : MaterialPassKind::Draw }, resolvedPass)) {
		return;
	}
	BackendDrawCommon::ResolvedMaterialPass sourcePass = resolvedPass;
	if (picking && !BackendDrawCommon::ResolveMaterialPass(context, items.front()->material,
		DefaultMaterialSlot::Text, { MaterialPassKind::Draw }, sourcePass)) return;
	const MaterialAsset* bindingMaterial = sourcePass.material;
	// 3Dテキストはメッシュと同じく前後遮蔽させたいので深度テスト+書き込みを有効にしたPSOを使う
	const bool is3D = items.front()->cameraDomain == RenderCameraDomain::Perspective;
	// パイプラインを解決する
	const PipelineState* pipelineState = BackendDrawCommon::ResolveGraphicsPipeline(context, *resolvedPass.pass, nullptr, is3D);
	// 生成失敗時は未成立のPSOを使わない
	if (!pipelineState) {
		return;
	}

	const TextRenderPayload* firstPayload = context.batch->GetPayload<TextRenderPayload>(*items.front());
	const auto* values = firstPayload ? firstPayload->materialInstance : nullptr;
	const bool useInstanceColor = bindingMaterial &&
		BackendDrawCommon::SupportsInstanceColor(*pipelineState, items.size(), values);
	if (!useInstanceColor && BackendDrawCommon::DrawSplitMaterialBatch<TextRenderPayload>(context, items,
		[&](auto batch) { DrawBatch(context, batch); })) return;
	MaterialParameterSet scratch;
	const auto* parameters = BackendDrawCommon::ResolveBatchParameters(bindingMaterial, values, useInstanceColor, scratch);

	// バッチ描画に使用するリソースを取得する
	TextBatchResources& resources = resourcePool_.Acquire(graphicsCore,
		[](TextBatchResources& resource, GraphicsCore& core) {
			resource.Init(core);
		});

	// 描画に使用するフォントを解決する
	const auto generation = ResolveFont(context, *items.front());
	const MSDFFontAsset* font = generation.font;
	const GPUTextureResource* atlasTexture = generation.atlas;
	if (!font || !atlasTexture) {
		return;
	}

	// GPUリソースの更新、2D/3Dで参照するカメラが異なるのでアイテムのドメインに合わせる
	resources.UpdateView(*context.view, items.front()->cameraDomain, useInstanceColor);

	// データクリア
	vsGlyphScratch_.clear();
	psGlyphScratch_.clear();

	for (const RenderItem* item : items) {

		const TextRenderPayload* payload = context.batch->GetPayload<TextRenderPayload>(*item);
		if (!payload) {
			continue;
		}

		// コンポーネント本体を取得してランタイムキャッシュを使う
		if (!item->world) {
			continue;
		}

		auto* renderer = item->world->TryGetComponent<TextRendererComponent>(item->entity);
		if (!renderer) {
			continue;
		}

		// テキストやサイズが変わった時だけレイアウトを再構築する
		if (NeedsTextLayoutRebuild(*item->world, item->entity, *renderer, *font)) {
			if (!RebuildTextLayoutCache(
				*font, *item->world, item->entity, *renderer)) {
				continue;
			}
		}
		const TextLayoutRuntimeComponent* cache =
			item->world->TryGetComponent<TextLayoutRuntimeComponent>(item->entity);
		const std::span<const TextLayoutGlyph> glyphs =
			GetTextLayoutGlyphs(*item->world, item->entity);
		if (!cache || glyphs.empty()) {
			continue;
		}
		// キャッシュ済みレイアウトからVS/PSインスタンスだけ構築する
		Matrix4x4 worldMatrix = RenderBillboard::ResolveWorldMatrix(*item, *context.view);
		if (item->cameraDomain == RenderCameraDomain::Perspective) {

			// グリフ座標はピクセル単位なのでワールド単位へ縮小し、3DはY+が上向きなので上下反転する
			const float s = renderer->worldScale;
			worldMatrix = Matrix4x4::MakeScaleMatrix(Vector3(s, -s, s)) * worldMatrix;
		}
		const Color4 color = useInstanceColor && payload->materialInstance ?
			ResolveRendererBaseColor(bindingMaterial->parameters, *payload->materialInstance) : Color4::White();
		AppendGlyphInstancesFromCache(item->entity, *renderer, *cache, glyphs,
			GetTextCharTransforms(*item->world, item->entity),
			GetTextCharAnimationPoses(*item->world, item->entity, *cache, glyphs.size()),
			worldMatrix, payload->uvMatrix, ResolveShineHighlight(context, *item),
			vsGlyphScratch_, psGlyphScratch_, color);
	}
	// 描画に使用するグリフがない場合は描画しない
	if (vsGlyphScratch_.empty() || psGlyphScratch_.empty()) {
		return;
	}
	// グリフインスタンスのデータをGPUにアップロードする
	resources.UploadGlyphs(vsGlyphScratch_, psGlyphScratch_);

	// パイプラインを設定
	ID3D12GraphicsCommandList* commandList = BackendDrawCommon::SetupGraphicsPipeline(
		context, *pipelineState, items.front()->blendMode);

	// IAステージ設定
	{
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		commandList->IASetVertexBuffers(0, 1, &resources.GetVBV());
		commandList->IASetIndexBuffer(&resources.GetIBV());
	}

	// ルートパラメータをバインド
	{
		// レジストリのオートバインドとスロット解決をまとめて行う
		SyncAndBindRegistry(*pipelineState, context, commandList, items.front()->cameraDomain);
		BackendDrawCommon::BindTransparentFog(context, *pipelineState, *items.front(), constantBufferAllocator_, commandList);
		if (perDrawBindCache_.Has(viewCBVSlot_)) {
			RootBindingCommand::SetGraphicsCBV(commandList, perDrawBindCache_.Get(viewCBVSlot_),
				resources.GetViewGPUAddress());
		}
		if (perDrawBindCache_.Has(vsInstSRVSlot_) && resources.GetInstanceVSGPUAddress() != 0) {
			RootBindingCommand::SetGraphicsSRV(commandList, perDrawBindCache_.Get(vsInstSRVSlot_),
				resources.GetInstanceVSGPUAddress(), {});
		}
		if (perDrawBindCache_.Has(psInstSRVSlot_) && resources.GetInstancePSGPUAddress() != 0) {
			RootBindingCommand::SetGraphicsSRV(commandList, perDrawBindCache_.Get(psInstSRVSlot_),
				resources.GetInstancePSGPUAddress(), {});
		}
		// テクスチャはDescriptorHandle経由でバインドする
		if (perDrawBindCache_.Has(atlasSRVSlot_) && atlasTexture->gpuHandle.ptr != 0) {
			RootBindingCommand::SetGraphicsSRV(commandList, perDrawBindCache_.Get(atlasSRVSlot_),
				0, atlasTexture->gpuHandle);
		}
		if (bindingMaterial) {
			BindMaterial(context, *pipelineState, *bindingMaterial, parameters, commandList);
		}
	}

	// 文字をインスタンシングで描画
	commandList->DrawIndexedInstanced(6, resources.GetInstanceCount(), 0, 0, 0);
	if (context.vertexCounter) context.vertexCounter->Add(4, resources.GetInstanceCount());
}

//============================================================================
//	TextRenderBackend classMethods
//============================================================================

namespace Engine {

	TextRenderBackend::TextRenderBackend() {

		vsInstSRVSlot_ = perDrawBindCache_.AddSlot("gVSInstances",  ShaderBindingKind::SRV);
		psInstSRVSlot_ = perDrawBindCache_.AddSlot("gPSInstances",  ShaderBindingKind::SRV);
		atlasSRVSlot_  = perDrawBindCache_.AddSlot("gAtlas",        ShaderBindingKind::SRV);
	}
}
