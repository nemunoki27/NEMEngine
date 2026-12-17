#include "RaytracingSceneBuilder.h"

//============================================================================
//	include
//============================================================================
#include "RaytracingSceneGeometryUtility.h"
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

// c++
#include <algorithm>
#include <utility>

using namespace Engine::RaytracingSceneGeometryUtility;

bool Engine::RaytracingSceneBuilder::RefreshMeshMaterials(GraphicsCore& graphicsCore, AssetDatabase& assetDatabase,
	RenderAssetLibrary& assetLibrary, SceneState& state, uint64_t revision) {

	struct Update {

		CachedMeshMaterial* record = nullptr;
		MeshSubMeshShaderData values{};
		std::vector<uint32_t> words;
		uint64_t revision = 0;
		uint64_t previewRevision = 0;
	};
	std::vector<Update> updates;
	auto& result = state.result;
	for (auto& record : state.cachedMeshMaterials) {
		const auto& world = *record.key.world;
		const auto entityRevision = record.primitive ? 0 : world.GetMeshMaterialRevision(record.key.entity);
		const auto previewRevision = assetLibrary.GetMaterialPreviewRevision(record.material);
		if (record.revision == entityRevision && record.previewRevision == previewRevision) continue;
		if (assetLibrary.GetMaterialPreviewStateRevision(record.material) > record.previewRevision) return false;
		const auto* material = assetLibrary.LoadMaterial(record.material);
		if (!material || (record.hasFoliageOverrides && record.revision != entityRevision)) return false;
		const auto* renderer = world.TryGetComponent<MeshRendererComponent>(record.key.entity);
		MaterialParameterSet resolvedOverrides;
		const auto* overrides = &record.cachedOverrides;
		if (!record.primitive && !record.hasFoliageOverrides && renderer) {
			const auto slots = GetMeshSubMeshes(world, record.key.entity);
			if (record.slot < slots.size()) resolvedOverrides = ResolveMeshMaterialParameters(renderer, slots[record.slot]);
			else resolvedOverrides = ResolveMeshMaterialParameters(renderer, {});
			overrides = &resolvedOverrides;
		}
		MaterialParameterSet scratch;
		overrides = &ResolveRendererParameters(*material, *overrides, scratch);
		if (record.previewRevision != previewRevision) {
			CollectRenderTextureParameters(material->parameters, assetDatabase, state.renderTextureInputs);
			CollectRenderTextureParameters(*overrides, assetDatabase, state.renderTextureInputs);
		}
		const auto& geometry = result.sceneGeometryScratch_[record.geometry];
		const auto& previous = result.sceneSubMeshScratch_[geometry.subMeshDataIndex];
		auto& update = updates.emplace_back();
		update.record = &record;
		update.revision = entityRevision;
		update.previewRevision = previewRevision;
		update.values = state.materialResolver.BuildSubMeshData(graphicsCore, assetDatabase, *material, overrides, previous.uvMatrix);
		update.values._materialPad = previous._materialPad;
		if (record.useMaterialAlphaClip) {
			const float threshold = ResolveMaterialAlphaClip(*material, *overrides);
			update.values._materialPad = (previous._materialPad & 0xffff0000u) |
				static_cast<uint32_t>(std::clamp(threshold, 0.0f, 1.0f) * 65535.0f);
		}
		update.values.renderGroupIndex = previous.renderGroupIndex;
		update.values.localMatrix = previous.localMatrix;
		update.values.localNormalMatrix = previous.localNormalMatrix;
		update.values.localOrientationSign = previous.localOrientationSign;
		update.values.sourcePivot = previous.sourcePivot;
		update.values.hexTiling = previous.hexTiling;
		update.values.useRasterHitMaterial = previous.useRasterHitMaterial;
		update.values.primitiveShape = previous.primitiveShape;
		update.values.primitiveShapeOffset = previous.primitiveShapeOffset;
		if (GetEmissiveTriangleCount(update.values, record.indexCount) !=
			result.sceneGeometryBounds_[record.geometry].emissiveTriangleCount) return false;
		if (record.wordCount) {
			const auto* shader = assetLibrary.LoadShader(result.hitMaterials_[record.geometry].shader);
			if (!shader) return false;
			state.materialResolver.AppendHitParameters(graphicsCore, assetDatabase, *shader, *material, overrides, update.words);
			if (update.words.size() != record.wordCount) return false;
		}
	}
	if (state.materialResolver.HasPendingTextures()) return false;
	for (const auto& update : updates) {
		auto& record = *update.record;
		record.revision = update.revision;
		record.previewRevision = update.previewRevision;
		const uint32_t index = result.sceneGeometryScratch_[record.geometry].subMeshDataIndex;
		result.sceneSubMeshScratch_[index] = update.values;
		result.sceneSubMeshes_.MarkDirtyRange(index, 1);
		if (record.wordCount) {
			std::ranges::copy(update.words, result.materialParameterWords_.begin() + record.wordOffset);
			result.materialParameters_.MarkDirtyRange(record.wordOffset, record.wordCount);
		}
	}
	state.cachedMeshMaterialRevision = revision;
	state.cachedMaterialPreviewRevision = assetLibrary.GetMaterialPreviewRevision();
	if (!updates.empty()) UpdateSceneMaterialGeneration(state);
	return true;
}

void Engine::RaytracingSceneBuilder::UpdateSceneMaterialGeneration(SceneState& state) {

	uint64_t hash = ComputeSceneMaterialHash(state.result.sceneSubMeshScratch_);
	for (const auto& bounds : state.result.sceneGeometryBounds_) {
		if (bounds.emissiveTriangleCount) Algorithm::HashCombine(hash, bounds.emitterFaceFlags);
	}
	for (const auto& hit : state.result.hitMaterials_) {
		Algorithm::HashCombine(hash, std::hash<AssetID>{}(hit.shader));
		Algorithm::HashCombine(hash, std::hash<AssetID>{}(hit.pipeline));
	}
	for (uint32_t word : state.result.materialParameterWords_) Algorithm::HashCombine(hash, word);
	if (state.cachedSceneMaterialHash != hash || state.sceneMaterialGeneration == 0) {
		state.cachedSceneMaterialHash = hash;
		if (++state.sceneMaterialGeneration == 0) state.sceneMaterialGeneration = 1;
	}
}
