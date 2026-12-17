#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Backends/Core/IRenderBackend.h>
#include <Engine/Core/Rendering/Renderer/Queues/RenderQueue.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/Materials/MaterialResolver.h>
#include <Engine/Core/Rendering/Pipelines/PipelineStateCache.h>
#include <Engine/Core/Rendering/Pipelines/PipelineState.h>
#include <Engine/Core/Rendering/Pipelines/Bind/GraphicsRootBinder.h>
#include <Engine/Core/Rendering/Pipelines/Bind/PipelineBindingCache.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterBinder.h>
#include <Engine/Core/Rendering/Textures/GPUTextureResource.h>
#include <Engine/Core/Rendering/Textures/TextureUploadService.h>
#include <Engine/Core/Rendering/Textures/BuiltinTextureLibrary.h>
#include <Engine/Core/Rendering/DxObject/Core/DxCommand.h>
#include <Engine/Core/Rendering/DxObject/Buffers/RenderBufferRegistry.h>
#include <Engine/Core/Rendering/DxObject/Buffers/FrameConstantBufferAllocator.h>

// c++
#include <filesystem>
#include <initializer_list>
#include <span>
#include <string_view>
#include <variant>

//============================================================================
//	BackendDrawCommon namespace
//============================================================================
namespace Engine::BackendDrawCommon {

	// マテリアルパスの解決結果
	struct ResolvedMaterialPass {

		AssetID materialID{};
		const MaterialAsset* material = nullptr;
		const MaterialPassBinding* pass = nullptr;
	};

	inline bool SupportsInstanceColor(const PipelineState& pipeline, size_t count, const MaterialParameterSet* first) {

		if (count == 1 && (!first || first->empty())) return false;
		if (const auto* view = FindConstantBuffer(pipeline.GetGraphicsReflection(), "ViewConstants")) {
			for (const auto& variable : view->variables) {
				if (variable.used && variable.name == "useInstanceColor") return true;
			}
		}
		return false;
	}

	// 色のみ上書きした場合は既定のマテリアル定数とテクスチャをそのまま再利用する
	inline const MaterialParameterSet* ResolveBatchParameters(const MaterialAsset* material,
		const MaterialParameterSet* values, bool useInstanceColor, MaterialParameterSet& scratch) {

		if (!material || !values || values->empty()) return nullptr;
		if (useInstanceColor && values->size() == 1) {
			const auto& record = values->GetRecords().front();
			const auto& value = record.namedValue.second.value;
			if (record.semantic == MaterialParameterSemantic::BaseColor &&
				(std::holds_alternative<Color4>(value) || std::holds_alternative<Vector4>(value))) return nullptr;
		}
		return &ResolveRendererParameters(*material, *values, scratch);
	}

	// カスタムシェーダーがインスタンス色を参照しない場合は従来どおり全パラメータで分割する
	template<class Payload, class Draw>
	bool DrawSplitMaterialBatch(const RenderDrawContext& context, std::span<const RenderItem* const> items,
		Draw&& draw) {

		if (items.size() < 2) return false;
		const auto hash = [&](const RenderItem* item) -> uint64_t {
			const auto* payload = context.batch->GetPayload<Payload>(*item);
			return payload && payload->materialInstance ? payload->materialInstance->GetContentHash() : 0;
		};
		size_t first = 0;
		uint64_t current = hash(items.front());
		for (size_t index = 1; index < items.size(); ++index) {
			const uint64_t next = hash(items[index]);
			if (current == next) continue;
			draw(items.subspan(first, index - first));
			first = index;
			current = next;
		}
		if (first == 0) return false;
		draw(items.subspan(first));
		return true;
	}

	// 指定したマテリアルパスを探す
	const MaterialPassBinding* FindFirstPass(const MaterialAsset& material,
		const std::initializer_list<MaterialPassKind>& passKinds,
		MaterialPassTarget target = MaterialPassTarget::Any);

	// マテリアルからパスを取得
	bool ResolveMaterialPass(const RenderDrawContext& context, AssetID requestedMaterial,
		DefaultMaterialSlot defaultSlot, const std::initializer_list<MaterialPassKind>& passKinds,
		ResolvedMaterialPass& outResolved);

	// Renderer設定を適用する描画パスか
	bool UsesRendererSettings(const RenderDrawContext& context);

	// パイプラインを取得、outVariantを渡すと解決済みバリアントも受け取れる
	// forceDepthTestWriteを立てると深度テスト+書き込みを強制した別PSOを取得する
	const PipelineState* ResolveGraphicsPipeline(const RenderDrawContext& context,
		const MaterialPassBinding& passBinding, const PipelineVariantDesc** outVariant = nullptr,
		bool forceDepthTestWrite = false,
		const PipelineStaticSamplerOverrideSet* samplerOverrides = nullptr);
	// Renderer側の形状パイプラインとMaterial側の部分シェーダーを合成する
	const PipelineState* ResolveComposedGraphicsPipeline(const RenderDrawContext& context,
		const MaterialPassBinding& passBinding, AssetID geometryPipeline,
		PipelineVariantKind desiredKind, const PipelineVariantDesc** outVariant = nullptr);

	// パイプラインをセットアップしてコマンドリストを取得
	ID3D12GraphicsCommandList6* SetupGraphicsPipeline(const RenderDrawContext& context,
		const PipelineState& pipelineState, BlendMode blendMode);
	// 3D透明物へ霧を接続しUIと不透明物では無効にする
	void BindTransparentFog(const RenderDrawContext& context, const PipelineState& pipeline,
		const RenderItem& item, FrameConstantBufferAllocator& allocator, ID3D12GraphicsCommandList* commands);

	// スクラッチデータを毎回作り直さず使いまわすための準備
	void PrepareGraphicsBindItemsScratch(const RenderBufferRegistry& globalRegistry,
		size_t localNamedBufferCount, size_t extraDescriptorCount,
		std::vector<GraphicsBindItem>& outBindItems);
	// 名前付きCBV/SRVを直接バインドアイテムに積む
	void AppendGraphicsCBV(const PipelineState& pipelineState,
		std::string_view name, D3D12_GPU_VIRTUAL_ADDRESS gpuAddress,
		std::vector<GraphicsBindItem>& outBindItems);
	void AppendGraphicsSRV(const PipelineState& pipelineState,
		std::string_view name, D3D12_GPU_VIRTUAL_ADDRESS gpuAddress,
		D3D12_GPU_DESCRIPTOR_HANDLE descriptor,
		std::vector<GraphicsBindItem>& outBindItems);

	// バッファレジストリから名前付きバッファをバインドアイテムへ展開する
	void AppendGraphicsBufferBindings(const RenderBufferRegistry& registry,
		const PipelineState& pipelineState, std::vector<GraphicsBindItem>& outBindItems);


	// テクスチャアセットIDからGPUテクスチャを取得、失敗したらエラーテクスチャ
	const GPUTextureResource* ResolveTextureAsset(const RenderDrawContext& context,
		GraphicsCore& graphicsCore, AssetID textureAssetID,
		TextureColorSpace requestedColorSpace = TextureColorSpace::Auto);
	// MaterialParameters内のTexture2Dをbindless SRV indexへ解決する
	MaterialParameterBufferBuilder::TextureResolveResult ResolveMaterialTextureIndex(
		const RenderDrawContext& context, MaterialParameterSemantic semantic,
		const AssetID& textureAssetID);

	// 通常TextureとCamera出力の公開世代を合わせる
	uint64_t GetMaterialTextureRevision(const RenderDrawContext& context);

	// マテリアルテクスチャをreflection駆動でバインドする
	// 規約はregister space2のテクスチャSRVだけマテリアルテクスチャ扱い、エンジン供給SRVはspace0か1
	// material.parametersの同名AssetIDを解決し、未指定や失敗なら既定の白テクスチャを使う
	// space2テクスチャを宣言しないBuiltinでは何もせず無回帰
	// overridesを渡すとレンダラー個別のテクスチャ上書きをマテリアル既定より優先する
	void BindMaterialTextures(const RenderDrawContext& context, const PipelineState& pipelineState,
		MaterialParameterBinder& binder, const MaterialAsset& material,
		ID3D12GraphicsCommandList* commandList,
		const MaterialParameterSet* overrides = nullptr);

	// MaterialParameters cbufferをreflection駆動でアップロードしバインドする
	// overridesはエンティティごとの個別マテリアル用、nullや空なら既定値のみになる
	void BindReflectedMaterialParameters(const RenderDrawContext& context, MaterialParameterBinder& binder,
		const PipelineState& pipelineState, const MaterialAsset& material,
		const MaterialParameterSet* overrides,
		PipelineBindingCache& bindCache, PipelineBindingCache::SlotID slot,
		ID3D12GraphicsCommandList* commandList);

	// Rendererの描画状態を同じバッチへまとめられるか
	bool CanBatchRenderSettings(const RenderItem& first, const RenderItem& next);

	// 描画アイテムがバッチ可能か
	bool CanBatchBasic(const RenderItem& first, const RenderItem& next);
} // Engine
