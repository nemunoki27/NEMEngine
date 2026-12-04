#include "PipelineStateCache.h"

//============================================================================
//	include
//============================================================================
#include "PipelineDescriptionBuilder.h"
#include "PipelineStateBuilder.h"
#include "RendererPipelineSettings.h"
#include "Stage/BlendState.h"
#include <algorithm>
#include <string>
#include <vector>

//============================================================================
//	PipelineStateCache classMethods
//============================================================================

using namespace Engine::PipelineDescriptionBuilder;

namespace {

	void ApplyWireframe(Engine::GraphicsPipelineDesc& desc, std::span<const DXGI_FORMAT> colors, DXGI_FORMAT depth) {

		desc.rasterizer.FillMode = D3D12_FILL_MODE_WIREFRAME;
		desc.rasterizer.CullMode = D3D12_CULL_MODE_NONE;
		desc.rasterizer.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
		desc.pixel = {.file = "Builtin/Wireframe/editorWireframe.PS.hlsl", .entry = "main", .profile = "ps_6_0"};
		desc.depthStencil.StencilEnable = FALSE;
		desc.depthStencil.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		if (depth == DXGI_FORMAT_UNKNOWN) desc.depthStencil.DepthEnable = FALSE;
		desc.dsvFormat = depth;
		desc.numRenderTargets = static_cast<UINT>(colors.size());
		std::ranges::copy(colors, desc.rtvFormats);
		D3D12_BLEND_DESC blend{};
		Engine::BlendState{}.Create(Engine::BlendMode::Normal, blend.RenderTarget[0], true);
		desc.blendOverride = blend;
	}
}

bool Engine::PipelineCacheKey::operator==(const PipelineCacheKey& rhs) const noexcept {
	return pipelineAsset == rhs.pipelineAsset &&
		geometryPipelineAsset == rhs.geometryPipelineAsset &&
		pipelineShaderAsset == rhs.pipelineShaderAsset &&
		geometryShaderAsset == rhs.geometryShaderAsset &&
		shaderOverrideAsset == rhs.shaderOverrideAsset &&
		resolvedKind == rhs.resolvedKind &&
		formatHash == rhs.formatHash &&
		stateVariantIndex == rhs.stateVariantIndex &&
		geometryVariantIndex == rhs.geometryVariantIndex &&
		depthForcedTestWrite == rhs.depthForcedTestWrite &&
		twoSidedRasterizer == rhs.twoSidedRasterizer &&
		wireframe == rhs.wireframe &&
		selectionCapture == rhs.selectionCapture &&
		samplerHash == rhs.samplerHash &&
		rendererSettings == rhs.rendererSettings;
}

const Engine::PipelineState* Engine::PipelineStateCache::GetORCreateComposed(GraphicsPlatform& graphicsPlatform,
	RenderAssetLibrary& assetLibrary, AssetID pipelineAssetID, AssetID geometryPipelineAssetID,
	AssetID shaderOverrideAssetID, PipelineVariantKind desiredKind,
	std::span<const DXGI_FORMAT> runtimeRTVFormats, DXGI_FORMAT runtimeDSVFormat,
	const GraphicsRuntimeFeatures& runtimeFeatures, const PipelineVariantDesc** outVariant,
	bool forceTwoSidedRasterizer, const RendererRenderSettings* renderSettings, bool wireframe,
	SelectionCaptureMode selectionCapture) {

	const RenderPipelineAsset* statePipeline = assetLibrary.LoadPipeline(pipelineAssetID);
	const RenderPipelineAsset* geometryPipeline = assetLibrary.LoadPipeline(geometryPipelineAssetID);
	if (!statePipeline || !geometryPipeline) {
		return nullptr;
	}

	const PipelineVariantDesc* stateVariant = ResolveBestVariant(*statePipeline, desiredKind, runtimeFeatures);
	const PipelineVariantDesc* geometryVariant = ResolveBestVariant(*geometryPipeline, desiredKind, runtimeFeatures);
	if (!stateVariant || !geometryVariant) {
		return nullptr;
	}
	if (outVariant) {
		*outVariant = geometryVariant;
	}

	PipelineCacheKey key{};
	key.pipelineAsset = pipelineAssetID;
	key.geometryPipelineAsset = geometryPipelineAssetID;
	key.pipelineShaderAsset = stateVariant->shader;
	key.geometryShaderAsset = geometryVariant->shader;
	key.shaderOverrideAsset = shaderOverrideAssetID;
	key.resolvedKind = geometryVariant->kind;
	key.stateVariantIndex = static_cast<uint32_t>(stateVariant - statePipeline->variants.data());
	key.geometryVariantIndex = static_cast<uint32_t>(geometryVariant - geometryPipeline->variants.data());
	key.twoSidedRasterizer = forceTwoSidedRasterizer;
	key.wireframe = wireframe && !runtimeRTVFormats.empty() &&
		geometryVariant->topologyType == D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	key.rendererSettings = NormalizeRendererPipelineSettings(renderSettings);
	key.selectionCapture = selectionCapture;
	key.formatHash = HashFormats(key.wireframe ? runtimeRTVFormats : ResolveRTVFormats(*stateVariant, runtimeRTVFormats),
		key.wireframe ? runtimeDSVFormat : ResolveDSVFormat(*stateVariant, runtimeDSVFormat));

	if (auto found = cache_.find(key); found != cache_.end()) {
		return found->second.get();
	}
	if (failedKeys_.contains(key)) {
		return nullptr;
	}
	auto restoreFallback = [&]() -> const PipelineState* {

		auto fallback = fallbackCache_.find(key);
		if (fallback == fallbackCache_.end()) {
			return nullptr;
		}
		auto [restored, inserted] = cache_.emplace(key, std::move(fallback->second));
		fallbackCache_.erase(fallback);
		return restored->second.get();
	};

	const ShaderAsset* stateShader = assetLibrary.LoadShader(stateVariant->shader);
	const ShaderAsset* geometryShader = assetLibrary.LoadShader(geometryVariant->shader);
	if (!stateShader || !geometryShader) {
		return restoreFallback();
	}
	ShaderAsset composedShader = *geometryShader;
	for (const ShaderStageEntry& stage : stateShader->stages) {
		if (stage.stage == ShaderStage::PS) {
			ShaderAsset pixelShader{};
			pixelShader.stages.emplace_back(stage);
			pixelShader.colorParameters = stateShader->colorParameters;
			pixelShader.parameters =
				stateShader->parameters;
			OverlayShaderExports(composedShader, pixelShader);
		}
	}
	if (shaderOverrideAssetID) {
		const ShaderAsset* shaderOverride = assetLibrary.LoadShader(shaderOverrideAssetID);
		if (!shaderOverride) {
			return restoreFallback();
		}
		OverlayShaderExports(composedShader, *shaderOverride);
	}

	PipelineVariantDesc composedVariant = *stateVariant;
	composedVariant.kind = geometryVariant->kind;
	composedVariant.pipelineType = geometryVariant->pipelineType;
	composedVariant.topologyType = geometryVariant->topologyType;
	composedVariant.requiresMeshShader = geometryVariant->requiresMeshShader;
	if (shaderOverrideAssetID || !FindShaderStage(*stateShader, ShaderStage::PS)) {
		composedVariant.disableNormalBlending = false;
	}

	GraphicsPipelineDesc desc{};
	if (!BuildGraphicsPipelineDesc(composedVariant, composedShader,
		runtimeRTVFormats, runtimeDSVFormat, nullptr, desc)) {
		return restoreFallback();
	}
	if (forceTwoSidedRasterizer) {
		desc.rasterizer.CullMode = D3D12_CULL_MODE_NONE;
	}
	ApplyRendererPipelineSettings(desc, key.rendererSettings);
	desc.selectionCapture = key.selectionCapture;
	if (key.wireframe) ApplyWireframe(desc, runtimeRTVFormats, runtimeDSVFormat);
	std::unique_ptr<PipelineState> pipelineState = PipelineStateBuilder::CreateGraphics(graphicsPlatform.GetResourceRetirement(),
		graphicsPlatform.GetDevice(), graphicsPlatform.GetDxShaderCompiler(), desc, &composedShader);
	if (!pipelineState) {
		failedKeys_.insert(key);
		return restoreFallback();
	}

	auto [it, inserted] = cache_.emplace(key, std::move(pipelineState));
	fallbackCache_.erase(key);
	if (!key.wireframe) graphicsReflectionByPipeline_[pipelineAssetID] = it->second->GetGraphicsReflection();
	return it->second.get();
}

const Engine::PipelineState* Engine::PipelineStateCache::GetORCreate(GraphicsPlatform& graphicsPlatform,
	RenderAssetLibrary& assetLibrary, AssetID pipelineAssetID, PipelineVariantKind desiredKind,
	std::span<const DXGI_FORMAT> runtimeRTVFormats, DXGI_FORMAT runtimeDSVFormat) {

	return GetORCreate(graphicsPlatform, assetLibrary, pipelineAssetID, desiredKind,
		runtimeRTVFormats, runtimeDSVFormat,
		graphicsPlatform.GetFeatureController().GetRuntimeFeatures());
}

const Engine::PipelineState* Engine::PipelineStateCache::GetORCreate(GraphicsPlatform& graphicsPlatform,
	RenderAssetLibrary& assetLibrary, AssetID pipelineAssetID, PipelineVariantKind desiredKind,
	std::span<const DXGI_FORMAT> runtimeRTVFormats, DXGI_FORMAT runtimeDSVFormat,
	const GraphicsRuntimeFeatures& runtimeFeatures,
	const PipelineVariantDesc** outVariant, bool forceDepthTestWrite,
	const PipelineStaticSamplerOverrideSet* samplerOverrides,
	AssetID shaderOverrideAssetID, bool forceTwoSidedRasterizer, const RendererRenderSettings* renderSettings,
	bool wireframe, SelectionCaptureMode selectionCapture) {

	// アセットライブラリからパイプラインアセットをロード
	const RenderPipelineAsset* pipelineAsset = assetLibrary.LoadPipeline(pipelineAssetID);
	// 存在しない場合はnullptrを返す
	if (!pipelineAsset) {
		return nullptr;
	}

	// パイプラインアセットから、要求された種類とGPUの機能に最も適したバリアントを解決する
	const PipelineVariantDesc* variant = ResolveBestVariant(*pipelineAsset, desiredKind, runtimeFeatures);
	if (!variant) {
		return nullptr;
	}
	// 呼び出し側が同じロードとバリアント解決を繰り返さずに済むよう、解決済みバリアントを返す
	if (outVariant) {
		*outVariant = variant;
	}

	// キャッシュキーを構築して、キャッシュに存在するか確認する
	PipelineCacheKey key{};
	key.pipelineAsset = pipelineAssetID;
	key.pipelineShaderAsset = variant->shader;
	key.shaderOverrideAsset = shaderOverrideAssetID;
	key.resolvedKind = variant->kind;
	key.stateVariantIndex = static_cast<uint32_t>(variant - pipelineAsset->variants.data());
	if (variant->kind != PipelineVariantKind::Compute) {
		key.depthForcedTestWrite = forceDepthTestWrite;
		key.twoSidedRasterizer = forceTwoSidedRasterizer;
		key.wireframe = wireframe && !runtimeRTVFormats.empty() &&
			variant->topologyType == D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		key.rendererSettings = NormalizeRendererPipelineSettings(renderSettings);
		key.selectionCapture = selectionCapture;
		key.formatHash = HashFormats(key.wireframe ? runtimeRTVFormats : ResolveRTVFormats(*variant, runtimeRTVFormats),
			key.wireframe ? runtimeDSVFormat : ResolveDSVFormat(*variant, runtimeDSVFormat));
	}
	key.samplerHash = HashStaticSamplerOverrides(samplerOverrides);

	// キャッシュに存在する場合はそれを返す
	auto found = cache_.find(key);
	if (found != cache_.end()) {
		return found->second.get();
	}
	if (failedKeys_.contains(key)) {
		return nullptr;
	}
	auto restoreFallback = [&]() -> const PipelineState* {

		auto fallback = fallbackCache_.find(key);
		if (fallback == fallbackCache_.end()) {
			return nullptr;
		}
		auto [restored, inserted] = cache_.emplace(key, std::move(fallback->second));
		fallbackCache_.erase(fallback);
		return restored->second.get();
	};

	// キャッシュに存在しない場合は、新たにパイプラインステートを生成する
	const ShaderAsset* shaderAsset = assetLibrary.LoadShader(variant->shader);
	if (!shaderAsset) {
		return restoreFallback();
	}
	ShaderAsset composedShader{};
	if (shaderOverrideAssetID) {
		const ShaderAsset* shaderOverride =
			assetLibrary.LoadShader(shaderOverrideAssetID);
		if (!shaderOverride) {
			return restoreFallback();
		}
		composedShader = *shaderAsset;
		OverlayShaderExports(composedShader, *shaderOverride);
		shaderAsset = &composedShader;
	}

	std::unique_ptr<PipelineState> pipelineState;
	switch (variant->kind) {
	case PipelineVariantKind::GraphicsVertex:
	case PipelineVariantKind::GraphicsGeometry:
	case PipelineVariantKind::GraphicsMesh:
	{
		// グラフィックスパイプラインの記述を構築
		GraphicsPipelineDesc desc{};
		if (!BuildGraphicsPipelineDesc(*variant, *shaderAsset, runtimeRTVFormats,
			runtimeDSVFormat, samplerOverrides, desc)) {
			return restoreFallback();
		}
		// 差し替えたシェーダーでは不透明出力を保証できない
		if (shaderOverrideAssetID) {
			desc.disableNormalBlending = false;
		}
		// 次元で深度挙動を変える描画用に、深度テスト+書き込みを強制する
		// 3DテキストをMeshと同じく前後遮蔽させたいが、2Dと同じパイプラインを使うためここで上書きする
		if (forceDepthTestWrite) {

			desc.depthStencil.DepthEnable = TRUE;
			desc.depthStencil.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
			desc.depthStencil.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		}
		if (forceTwoSidedRasterizer) {
			desc.rasterizer.CullMode = D3D12_CULL_MODE_NONE;
		}
		ApplyRendererPipelineSettings(desc, key.rendererSettings);
		desc.selectionCapture = key.selectionCapture;
		if (key.wireframe) ApplyWireframe(desc, runtimeRTVFormats, runtimeDSVFormat);
		// パイプラインステートオブジェクトを生成
		pipelineState = PipelineStateBuilder::CreateGraphics(graphicsPlatform.GetResourceRetirement(), graphicsPlatform.GetDevice(),
			graphicsPlatform.GetDxShaderCompiler(), desc, shaderAsset);
		break;
	}
	case PipelineVariantKind::Compute:
	{
		// コンピュートパイプラインの記述を構築
		ComputePipelineDesc desc{};
		if (!BuildComputePipelineDesc(*variant, *shaderAsset, samplerOverrides, desc)) {
			return restoreFallback();
		}
		// パイプラインステートオブジェクトを生成
		pipelineState = PipelineStateBuilder::CreateCompute(graphicsPlatform.GetResourceRetirement(), graphicsPlatform.GetDevice(),
			graphicsPlatform.GetDxShaderCompiler(), desc, shaderAsset);
		break;
	}
	default:
		return nullptr;
	}
	// 生成に失敗した場合は退避した旧PSOへ戻す
	if (!pipelineState) {
		failedKeys_.insert(key);
		return restoreFallback();
	}
	// キャッシュに保存
	auto [it, inserted] = cache_.emplace(key, std::move(pipelineState));
	fallbackCache_.erase(key);
	// マテリアルインスペクタ等がエディタ側でPSOを再生成せず、reflectionを引けるようpipelineAsset別に保存する
	if (variant->kind != PipelineVariantKind::Compute && !key.wireframe) {
		graphicsReflectionByPipeline_[pipelineAssetID] =
			it->second->GetGraphicsReflection();
	}
	return it->second.get();
}

const Engine::ShaderReflectionInfo* Engine::PipelineStateCache::FindGraphicsReflection(AssetID pipelineAssetID) const {

	auto found = graphicsReflectionByPipeline_.find(pipelineAssetID);
	if (found == graphicsReflectionByPipeline_.end()) {
		return nullptr;
	}
	return &found->second;
}

void Engine::PipelineStateCache::Clear() {

	++contentRevision_;

	failedKeys_.clear();
	// PipelineStateはRootSignature/PSOを持つため、cache破棄前に明示resetする
	for (auto& entry : cache_) {
		entry.second.reset();
	}
	cache_.clear();
	for (auto& entry : fallbackCache_) {
		entry.second.reset();
	}
	fallbackCache_.clear();
	graphicsReflectionByPipeline_.clear();
}

void Engine::PipelineStateCache::InvalidateByPipelineAsset(AssetID pipelineAssetID) {

	++contentRevision_;

	// Pipeline更新後は失敗した構成も再試行する
	std::erase_if(failedKeys_, [pipelineAssetID](const PipelineCacheKey& key) {
		return key.pipelineAsset == pipelineAssetID || key.geometryPipelineAsset == pipelineAssetID;
	});
	for (auto it = cache_.begin(); it != cache_.end(); ) {
		if (it->first.pipelineAsset == pipelineAssetID || it->first.geometryPipelineAsset == pipelineAssetID) {
			graphicsReflectionByPipeline_.erase(it->first.pipelineAsset);
			if (it->second) {
				it->second.reset();
			}
			it = cache_.erase(it);
		} else {
			++it;
		}
	}
	for (auto it = fallbackCache_.begin(); it != fallbackCache_.end(); ) {
		if (it->first.pipelineAsset == pipelineAssetID || it->first.geometryPipelineAsset == pipelineAssetID) {
			graphicsReflectionByPipeline_.erase(it->first.pipelineAsset);
			if (it->second) {
				it->second.reset();
			}
			it = fallbackCache_.erase(it);
		} else {
			++it;
		}
	}
	graphicsReflectionByPipeline_.erase(pipelineAssetID);
}

uint64_t Engine::PipelineStateCache::HashFormats(std::span<const DXGI_FORMAT> rtvFormats, DXGI_FORMAT dsvFormat) {

	uint64_t hash = 1469598103934665603ull;
	auto mix = [&](uint64_t value) {
		hash ^= value;
		hash *= 1099511628211ull;
		};

	mix(static_cast<uint64_t>(dsvFormat));
	for (DXGI_FORMAT format : rtvFormats) {
		mix(static_cast<uint64_t>(format));
	}
	return hash;
}

void Engine::PipelineStateCache::InvalidateByShaderAsset(AssetID shaderAssetID) {

	++contentRevision_;

	// Shader更新後は旧PSOの有無に関係なく再試行する
	std::erase_if(failedKeys_, [shaderAssetID](const PipelineCacheKey& key) {
		return key.pipelineShaderAsset == shaderAssetID || key.geometryShaderAsset == shaderAssetID ||
			key.shaderOverrideAsset == shaderAssetID;
	});
	for (auto it = cache_.begin(); it != cache_.end(); ) {
		if (it->first.pipelineShaderAsset == shaderAssetID ||
			it->first.geometryShaderAsset == shaderAssetID ||
			it->first.shaderOverrideAsset == shaderAssetID) {

			graphicsReflectionByPipeline_.erase(it->first.pipelineAsset);
			fallbackCache_[it->first] = std::move(it->second);
			it = cache_.erase(it);
		} else {
			++it;
		}
	}
}

const Engine::ShaderReflectionInfo* Engine::PipelineStateCache::FindGraphicsReflection(
	AssetID pipelineAssetID, AssetID shaderOverrideAssetID) const {

	for (const auto& [key, pipeline] : cache_) {
		if (!key.wireframe && key.pipelineAsset == pipelineAssetID && key.shaderOverrideAsset == shaderOverrideAssetID && pipeline) {
			return &pipeline->GetGraphicsReflection();
		}
	}
	for (const auto& [key, pipeline] : fallbackCache_) {
		if (!key.wireframe && key.pipelineAsset == pipelineAssetID && key.shaderOverrideAsset == shaderOverrideAssetID && pipeline) {
			return &pipeline->GetGraphicsReflection();
		}
	}
	return FindGraphicsReflection(pipelineAssetID);
}

uint64_t Engine::PipelineStateCache::HashStaticSamplerOverrides(
	const PipelineStaticSamplerOverrideSet* samplerOverrides) {

	return HashPipelineStaticSamplerOverrides(samplerOverrides);
}

//============================================================================
//	PipelineStateCache classMethods
//============================================================================

namespace Engine {

	size_t PipelineStateCache::PipelineCacheKeyHash::operator()(const PipelineCacheKey& key) const noexcept {

		size_t h = std::hash<AssetID>{}(key.pipelineAsset);
		h ^= (std::hash<AssetID>{}(key.geometryPipelineAsset) << 1);
		h ^= (std::hash<AssetID>{}(key.pipelineShaderAsset) << 2);
		h ^= (std::hash<AssetID>{}(key.geometryShaderAsset) << 3);
		h ^= (std::hash<AssetID>{}(key.shaderOverrideAsset) << 4);
		h ^= (std::hash<uint32_t>{}(static_cast<uint32_t>(key.resolvedKind)) << 5);
		h ^= (std::hash<uint64_t>{}(key.formatHash) << 6);
		h ^= (std::hash<uint32_t>{}(key.stateVariantIndex) << 7);
		h ^= (std::hash<uint32_t>{}(key.geometryVariantIndex) << 8);
		h ^= (std::hash<bool>{}(key.depthForcedTestWrite) << 10);
		h ^= (std::hash<bool>{}(key.twoSidedRasterizer) << 11);
		h ^= (std::hash<uint64_t>{}(key.samplerHash) << 12);
		const auto mix = [&](auto value) {
			h ^= std::hash<uint64_t>{}(static_cast<uint64_t>(value)) + 0x9e3779b9u + (h << 6) + (h >> 2);
		};
		const auto& settings = key.rendererSettings;
		mix(key.wireframe);
		mix(key.selectionCapture);
		mix(settings.inheritMaterial);
		mix(settings.fillMode);
		mix(settings.cullMode);
		mix(settings.depthTest);
		mix(settings.depthWrite);
		mix(settings.depthComparison);
		mix(settings.stencilEnabled);
		mix(settings.separateBackFace);
		mix(settings.stencilReadMask);
		mix(settings.stencilWriteMask);
		const auto mixFace = [&](const RendererStencilFace& face) {
			mix(face.comparison);
			mix(face.fail);
			mix(face.depthFail);
			mix(face.pass);
		};
		mixFace(settings.frontFace);
		mixFace(settings.backFace);
		return h;
	}
}
