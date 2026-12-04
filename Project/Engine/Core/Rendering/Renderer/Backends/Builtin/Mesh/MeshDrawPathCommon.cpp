#include "MeshDrawPathCommon.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Diagnostics/Assert.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/World/Components/Physics/ClothComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLookup.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Rendering/Foliage/FoliageAsset.h>
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

// c++
#include <variant>
#include <cmath>
#include <tuple>

//============================================================================
//	MeshDrawPathCommon internal
//============================================================================
namespace {


	bool IsSameRenderState(
		const Engine::MeshSubMeshRenderState& lhs,
		const Engine::MeshSubMeshRenderState& rhs) {

		return lhs.material == rhs.material &&
			lhs.surfaceMode == rhs.surfaceMode &&
			lhs.surfaceModeOverridden == rhs.surfaceModeOverridden;
	}

	// サブメッシュのテクスチャparamを取り出す、上書きが無くオーサリング確定済みならテクスチャなし扱い
	Engine::AssetID ResolveSubMeshTextureParam(
		std::span<const Engine::SubMeshMaterial> subMeshes, uint32_t subMeshIndex,
		Engine::MaterialParameterID parameterID,
		const Engine::AssetID& modelDefault) {

		if (subMeshIndex < subMeshes.size()) {

			const auto& params = subMeshes[subMeshIndex].materialInstance;
			const Engine::MaterialParameterValue* value =
				params.Find(parameterID);
			if (value &&
				std::holds_alternative<Engine::AssetID>(
					value->value)) {

				return std::get<Engine::AssetID>(
					value->value);
			}
			if (subMeshes[subMeshIndex].stableID) {
				return {};
			}
		}
		return modelDefault;
	}
}

//============================================================================
//	MeshDrawPathCommon classMethods
//============================================================================
bool Engine::MeshDrawPathCommon::HasUnclippedDepth(const MaterialParameterSet& defaults,
	const MaterialParameterSet& overrides) {

	const auto resolve = [&](MaterialParameterID id, MaterialParameterSemantic semantic,
		std::string_view name) -> const MaterialParameterValue* {
		if (const auto* value = MaterialParameterLookup::Find(overrides, id, semantic, name, &defaults)) {
			return value;
		}
		return MaterialParameterLookup::Find(defaults, id, semantic, name);
	};
	const auto unassigned = [](const MaterialParameterValue* value) {
		if (!value) return true;
		const auto* asset = std::get_if<AssetID>(&value->value);
		return asset && !*asset;
	};
	// 未ロードやErrorTextureを未割当の白として扱わない
	if (!unassigned(resolve(MaterialParameterIDs::BaseColorTexture, MaterialParameterSemantic::BaseColorTexture,
		MaterialParameterNames::BaseColorTexture)) ||
		!unassigned(resolve(MaterialParameterIDs::OpacityTexture, MaterialParameterSemantic::OpacityTexture,
			MaterialParameterNames::OpacityTexture))) {
		return false;
	}
	const auto* color = resolve(MaterialParameterIDs::BaseColor, MaterialParameterSemantic::BaseColor,
		MaterialParameterNames::BaseColor);
	if (!color) return false;
	float alpha = 0.0f;
	if (const auto* value = std::get_if<Color4>(&color->value)) {
		alpha = value->a;
	} else if (const auto* vector = std::get_if<Vector4>(&color->value)) {
		alpha = vector->w;
	} else {
		return false;
	}
	float cutoff = 0.0f;
	if (const auto* clip = resolve(MaterialParameterIDs::AlphaClip, MaterialParameterSemantic::AlphaClip,
		MaterialParameterNames::AlphaClip)) {
		const auto* value = std::get_if<float>(&clip->value);
		if (!value) return false;
		cutoff = *value;
	}
	return std::isfinite(alpha) && std::isfinite(cutoff) && alpha >= cutoff;
}

bool Engine::MeshDrawPathCommon::CanUsePositionOnlyDepthPipeline(const PipelineVariantDesc& source,
	const PipelineVariantDesc& depth) {

	const auto rasterizerState = [](const D3D12_RASTERIZER_DESC& value) {
		return std::tie(value.FillMode, value.CullMode, value.FrontCounterClockwise, value.DepthBias,
			value.DepthBiasClamp, value.SlopeScaledDepthBias, value.DepthClipEnable, value.MultisampleEnable,
			value.AntialiasedLineEnable, value.ForcedSampleCount, value.ConservativeRaster);
	};
	const auto stencilFace = [](const D3D12_DEPTH_STENCILOP_DESC& value) {
		return std::tie(value.StencilFailOp, value.StencilDepthFailOp, value.StencilPassOp, value.StencilFunc);
	};
	const auto depthState = [](const D3D12_DEPTH_STENCIL_DESC& value) {
		return std::tie(value.DepthEnable, value.DepthWriteMask, value.DepthFunc, value.StencilEnable,
			value.StencilReadMask, value.StencilWriteMask);
	};
	return source.shader == BuiltinAssets::Shaders::DefaultMeshPBRDepth &&
		depth.shader == BuiltinAssets::Shaders::DefaultMeshZPrepass &&
		depth.kind == source.kind && depth.pipelineType == source.pipelineType &&
		depth.requiresMeshShader == source.requiresMeshShader &&
		depth.requiresInlineRayTracing == source.requiresInlineRayTracing &&
		depth.requiresDispatchRays == source.requiresDispatchRays &&
		depth.topologyType == source.topologyType && depth.numRenderTargets == 0 && source.numRenderTargets == 0 &&
		depth.rtvFormats == source.rtvFormats && depth.dsvFormat == source.dsvFormat &&
		depth.dynamicRenderTargetFormats == source.dynamicRenderTargetFormats &&
		rasterizerState(depth.rasterizer) == rasterizerState(source.rasterizer) &&
		depthState(depth.depthStencil) == depthState(source.depthStencil) &&
		stencilFace(depth.depthStencil.FrontFace) == stencilFace(source.depthStencil.FrontFace) &&
		stencilFace(depth.depthStencil.BackFace) == stencilFace(source.depthStencil.BackFace) &&
		depth.sampleDesc.Count == source.sampleDesc.Count && depth.sampleDesc.Quality == source.sampleDesc.Quality;
}

void Engine::MeshDrawPathCommon::BuildSubMeshRenderGroups(
	const MeshRendererComponent& renderer,
	std::span<const SubMeshMaterial> subMeshes,
	std::vector<MeshSubMeshRenderState>& outGroups,
	std::vector<uint32_t>& outGroupIndices, const FoliageAsset* foliage) {

	outGroups.clear();
	outGroupIndices.clear();
	outGroups.reserve(subMeshes.size());
	outGroupIndices.reserve(subMeshes.size());

	for (const SubMeshMaterial& subMesh : subMeshes) {
		const MeshSubMeshRenderState state =
			ResolveSubMeshRenderState(renderer, subMesh, foliage);
		uint32_t groupIndex = 0;
		for (; groupIndex < static_cast<uint32_t>(outGroups.size());
			++groupIndex) {

			if (IsSameRenderState(outGroups[groupIndex], state)) {
				break;
			}
		}
		if (groupIndex == outGroups.size()) {
			outGroups.emplace_back(state);
		}
		outGroupIndices.emplace_back(groupIndex);
	}
}

uint64_t Engine::MeshDrawPathCommon::BuildMeshBatchKey(const MeshRenderPayload& payload, const ECSWorld& world, Entity entity) {

	uint64_t key = std::hash<AssetID>{}(payload.mesh);
	Algorithm::HashCombine(key, static_cast<uint64_t>(payload.subMeshIndex));
	Algorithm::HashCombine(key, static_cast<uint64_t>(payload.subMeshGroupIndex));
	if (IsProceduralMeshID(payload.mesh) && world.HasComponent<ClothComponent>(entity)) {
		Algorithm::HashCombine(key, entity.index);
		Algorithm::HashCombine(key, entity.generation);
	}
	return key;
}

Engine::AssetID Engine::MeshDrawPathCommon::ResolveBatchMesh(const RenderSceneBatch& batch, std::span<const RenderItem* const> items) {

	AssetID resolved{};
	for (const RenderItem* item : items) {

		if (!item) {
			continue;
		}

		const MeshRenderPayload* payload = batch.GetPayload<MeshRenderPayload>(*item);
		if (!payload || !payload->mesh) {
			continue;
		}
		if (!resolved) {

			// 先頭の有効メッシュIDを使用する
			resolved = payload->mesh;
			continue;
		}

		// バッチ内に異なるメッシュが混ざっていたらエラー
		Assert::Call(resolved == payload->mesh,
			"同じ描画Batchに異なるMesh Assetが含まれています");
	}
	return resolved;
}

Engine::AssetID Engine::MeshDrawPathCommon::ResolveSubMeshBaseColorTextureAssetID(const MeshGPUResource& gpuMesh,
	std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex) {

	const AssetID modelDefault = subMeshIndex < gpuMesh.subMeshes.size() ?
		gpuMesh.subMeshes[subMeshIndex].defaultTextureAssets.baseColorTexture : AssetID{};
	return ResolveSubMeshTextureParam(subMeshes, subMeshIndex,
		MaterialParameterIDs::BaseColorTexture, modelDefault);
}

Engine::AssetID Engine::MeshDrawPathCommon::ResolveSubMeshNormalTextureAssetID(const MeshGPUResource& gpuMesh,
	std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex) {

	const AssetID modelDefault = subMeshIndex < gpuMesh.subMeshes.size() ?
		gpuMesh.subMeshes[subMeshIndex].defaultTextureAssets.normalTexture : AssetID{};
	return ResolveSubMeshTextureParam(subMeshes, subMeshIndex,
		MaterialParameterIDs::NormalTexture, modelDefault);
}

Engine::AssetID Engine::MeshDrawPathCommon::ResolveSubMeshMetallicRoughnessTextureAssetID(const MeshGPUResource& gpuMesh,
	std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex) {

	const AssetID modelDefault = subMeshIndex < gpuMesh.subMeshes.size() ?
		gpuMesh.subMeshes[subMeshIndex].defaultTextureAssets.metallicRoughnessTexture : AssetID{};
	return ResolveSubMeshTextureParam(subMeshes, subMeshIndex,
		MaterialParameterIDs::MetallicRoughnessTexture, modelDefault);
}

Engine::AssetID Engine::MeshDrawPathCommon::ResolveSubMeshMetallicTextureAssetID(
	const MeshGPUResource& gpuMesh, std::span<const SubMeshMaterial> subMeshes,
	uint32_t subMeshIndex) {

	const AssetID modelDefault = subMeshIndex < gpuMesh.subMeshes.size() ?
		gpuMesh.subMeshes[subMeshIndex].defaultTextureAssets.metallicTexture : AssetID{};
	return ResolveSubMeshTextureParam(subMeshes, subMeshIndex,
		MaterialParameterIDs::MetallicTexture, modelDefault);
}

Engine::AssetID Engine::MeshDrawPathCommon::ResolveSubMeshRoughnessTextureAssetID(
	const MeshGPUResource& gpuMesh, std::span<const SubMeshMaterial> subMeshes,
	uint32_t subMeshIndex) {

	const AssetID modelDefault = subMeshIndex < gpuMesh.subMeshes.size() ?
		gpuMesh.subMeshes[subMeshIndex].defaultTextureAssets.roughnessTexture : AssetID{};
	return ResolveSubMeshTextureParam(subMeshes, subMeshIndex,
		MaterialParameterIDs::RoughnessTexture, modelDefault);
}

Engine::AssetID Engine::MeshDrawPathCommon::ResolveSubMeshDisplacementTextureAssetID(
	const MeshGPUResource& gpuMesh, std::span<const SubMeshMaterial> subMeshes,
	uint32_t subMeshIndex) {

	const AssetID modelDefault = subMeshIndex < gpuMesh.subMeshes.size() ?
		gpuMesh.subMeshes[subMeshIndex].defaultTextureAssets.displacementTexture : AssetID{};
	return ResolveSubMeshTextureParam(subMeshes, subMeshIndex,
		MaterialParameterIDs::DisplacementTexture, modelDefault);
}

Engine::AssetID Engine::MeshDrawPathCommon::ResolveSubMeshEmissiveTextureAssetID(const MeshGPUResource& gpuMesh,
	std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex) {

	const AssetID modelDefault = subMeshIndex < gpuMesh.subMeshes.size() ?
		gpuMesh.subMeshes[subMeshIndex].defaultTextureAssets.emissiveTexture : AssetID{};
	return ResolveSubMeshTextureParam(subMeshes, subMeshIndex,
		MaterialParameterIDs::EmissiveTexture, modelDefault);
}

Engine::AssetID Engine::MeshDrawPathCommon::ResolveSubMeshOcclusionTextureAssetID(const MeshGPUResource& gpuMesh,
	std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex) {

	const AssetID modelDefault = subMeshIndex < gpuMesh.subMeshes.size() ?
		gpuMesh.subMeshes[subMeshIndex].defaultTextureAssets.occlusionTexture : AssetID{};
	return ResolveSubMeshTextureParam(subMeshes, subMeshIndex,
		MaterialParameterIDs::AmbientOcclusionTexture, modelDefault);
}

Engine::AssetID Engine::MeshDrawPathCommon::ResolveSubMeshOpacityTextureAssetID(const MeshGPUResource& gpuMesh,
	std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex) {

	const AssetID modelDefault = subMeshIndex < gpuMesh.subMeshes.size() ?
		gpuMesh.subMeshes[subMeshIndex].defaultTextureAssets.opacityTexture : AssetID{};
	return ResolveSubMeshTextureParam(subMeshes, subMeshIndex,
		MaterialParameterIDs::OpacityTexture, modelDefault);
}

Engine::AssetID Engine::MeshDrawPathCommon::ResolveSubMeshSpecularTextureAssetID(const MeshGPUResource& gpuMesh,
	std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex) {

	const AssetID modelDefault = subMeshIndex < gpuMesh.subMeshes.size() ?
		gpuMesh.subMeshes[subMeshIndex].defaultTextureAssets.specularTexture : AssetID{};
	return ResolveSubMeshTextureParam(subMeshes, subMeshIndex,
		MaterialParameterIDs::SpecularTexture, modelDefault);
}

bool Engine::MeshDrawPathCommon::WasSubMeshBaseColorTextureAssigned(const MeshGPUResource& gpuMesh,
	std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex) {

	// オーサリング確定済みはmaterialInstanceのbaseColorTextureが権威で空ならテクスチャなし扱い
	if (subMeshIndex < subMeshes.size()) {
		if (subMeshes[subMeshIndex].stableID) {

			const auto& params = subMeshes[subMeshIndex].materialInstance;
			const MaterialParameterValue* value =
				params.Find(
					MaterialParameterIDs::
						BaseColorTexture);
			return value &&
				std::holds_alternative<AssetID>(
					value->value) &&
				static_cast<bool>(
					std::get<AssetID>(
						value->value));
		}
	}

	// インポート時にマテリアルがベースカラーテクスチャを宣言していたか(見つからなくてもtrue)
	if (subMeshIndex < gpuMesh.subMeshes.size()) {
		return gpuMesh.subMeshes[subMeshIndex].hasBaseColorTexture;
	}
	return false;
}

Engine::MeshSubMeshRenderState Engine::MeshDrawPathCommon::ResolveSubMeshRenderState(
	const Engine::MeshRendererComponent& renderer,
	const Engine::SubMeshMaterial& subMesh, const FoliageAsset* foliage) {

	Engine::MeshSubMeshRenderState state{};
	if (renderer.HasSharedMaterial()) {
		state.material = renderer.sharedMaterial;
		return state;
	}
	state.material = subMesh.material ?
		subMesh.material : renderer.material;
	if (!state.material && foliage) state.material = ResolveFoliageMaterial(*foliage, subMesh.sourceSubMeshIndex);
	state.surfaceModeOverridden =
		subMesh.surfaceMode != Engine::MaterialSurfaceMode::Auto;
	state.surfaceMode = state.surfaceModeOverridden ?
		subMesh.surfaceMode : subMesh.sourceSurfaceMode;
	if (state.surfaceMode == Engine::MaterialSurfaceMode::Auto) {
		state.surfaceMode = renderer.queue == Engine::RenderPhase::Transparent ?
			Engine::MaterialSurfaceMode::Transparent :
			Engine::MaterialSurfaceMode::Opaque;
	}
	return state;
}

const Engine::FoliageAsset* Engine::MeshDrawPathCommon::FindFoliageProfile(const AssetDatabase* database, AssetID foliage) {

	static thread_local FoliageAssetCache cache;
	return database && foliage ? cache.Find(*database, foliage) : nullptr;
}

const Engine::FoliageAsset* Engine::MeshDrawPathCommon::FindFoliageProfile(const AssetDatabase* database, const ECSWorld& world, Entity entity) {

	const auto* motion = world.TryGetComponent<FoliageMotionComponent>(entity);
	return motion && motion->enabled ? FindFoliageProfile(database, motion->foliage) : nullptr;
}

bool Engine::MeshDrawPathCommon::UsesFoliageMaterial(const FoliageAsset* foliage,
	const MeshRendererComponent* renderer, const SubMeshMaterial& subMesh) {

	if (renderer && renderer->HasSharedMaterial()) return false;
	return foliage && (subMesh.material || (renderer && renderer->material) ||
		ResolveFoliageMaterial(*foliage, subMesh.sourceSubMeshIndex));
}

Engine::MaterialParameterSet Engine::MeshDrawPathCommon::ResolveFoliageOverrides(
	const SubMeshMaterial& subMesh, const SubMeshMaterial* imported) {

	MaterialParameterSet result;
	for (const auto& record : subMesh.materialInstance.GetRecords()) {
		const auto* original = imported ? imported->materialInstance.Find(record.id) : nullptr;
		if (!original || original->value != record.namedValue.second.value) {
			result.Set(record.id, record.namedValue.first, record.semantic, record.namedValue.second);
		}
	}
	return result;
}
