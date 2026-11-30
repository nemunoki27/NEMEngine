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
	};
	std::vector<Update> updates;
	auto& result = state.result;
	for (auto& record : state.cachedMeshMaterials) {
		auto& world = *record.key.world;
		const auto entityRevision = world.GetMeshMaterialRevision(record.key.entity);
		if (record.revision == entityRevision) continue;
		const auto meshes = GetMeshSubMeshes(std::as_const(world), record.key.entity);
		const auto* material = assetLibrary.LoadMaterial(record.material);
		if (record.hasFoliageOverrides || record.slot >= meshes.size() || !material) return false;
		const auto& overrides = meshes[record.slot].materialInstance;
		const auto& geometry = result.sceneGeometryScratch_[record.geometry];
		const auto& previous = result.sceneSubMeshScratch_[geometry.subMeshDataIndex];
		auto& update = updates.emplace_back();
		update.record = &record;
		update.revision = entityRevision;
		update.values = state.materialResolver.BuildSubMeshData(graphicsCore, assetDatabase, *material, &overrides, previous.uvMatrix);
		update.values._materialPad = previous._materialPad;
		update.values.renderGroupIndex = previous.renderGroupIndex;
		update.values.localMatrix = previous.localMatrix;
		update.values.localNormalMatrix = previous.localNormalMatrix;
		update.values.localOrientationSign = previous.localOrientationSign;
		update.values.sourcePivot = previous.sourcePivot;
		update.values.hexTiling = previous.hexTiling;
		update.values.useRasterHitMaterial = previous.useRasterHitMaterial;
		if (GetEmissiveTriangleCount(update.values, record.indexCount) !=
			result.sceneGeometryBounds_[record.geometry].emissiveTriangleCount) return false;
		if (record.wordCount) {
			const auto* shader = assetLibrary.LoadShader(result.hitMaterials_[record.geometry].shader);
			if (!shader) return false;
			state.materialResolver.AppendHitParameters(graphicsCore, assetDatabase, *shader, *material, &overrides, update.words);
			if (update.words.size() != record.wordCount) return false;
		}
	}
	if (state.materialResolver.HasPendingTextures()) return false;
	for (const auto& update : updates) {
		auto& record = *update.record;
		record.revision = update.revision;
		const uint32_t index = result.sceneGeometryScratch_[record.geometry].subMeshDataIndex;
		result.sceneSubMeshScratch_[index] = update.values;
		result.sceneSubMeshes_.MarkDirtyRange(index, 1);
		if (record.wordCount) {
			std::ranges::copy(update.words, result.materialParameterWords_.begin() + record.wordOffset);
			result.materialParameters_.MarkDirtyRange(record.wordOffset, record.wordCount);
		}
	}
	state.cachedMeshMaterialRevision = revision;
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
