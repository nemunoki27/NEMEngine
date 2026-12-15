#include "RenderAssetReloadService.h"
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphAssetReferences.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Queues/RenderQueue.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Pipelines/PipelineStateCache.h>
#include <Engine/Core/Rendering/Raytracing/RaytracingPipelineStateCache.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessExecutor.h>
#include <Engine/Core/Rendering/Raytracing/RayTracingExecutor.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileService.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphArtifactCache.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <functional>
#include <unordered_set>

using namespace Engine;

RenderAssetReloadService::RenderAssetReloadService(RenderAssetLibrary& renderAssetLibrary,
	PipelineStateCache& pipelineStateCache,
	RaytracingPipelineStateCache& raytracingPipelineStateCache,
	PostProcessExecutor& postProcessExecutor,
	RayTracingExecutor& rayTracingExecutor)
	: renderAssetLibrary_(renderAssetLibrary),
	pipelineStateCache_(pipelineStateCache),
	raytracingPipelineStateCache_(raytracingPipelineStateCache),
	postProcessExecutor_(postProcessExecutor),
	rayTracingExecutor_(rayTracingExecutor) {
}

void RenderAssetReloadService::ReloadMaterial(AssetID materialAssetID) {

	// Material値とPassの参照だけを再読込する
	renderAssetLibrary_.InvalidateMaterial(materialAssetID);
	materialRenderStateCache_.erase(materialAssetID);
	RenderFeatureProfileService::GetInstance().ClearReflection(
		materialAssetID);
}

void RenderAssetReloadService::ReloadShader(AssetID shaderAssetID) {

	// Raster/Compute/DXRが同じShaderAssetを参照できるため全実行キャッシュを無効化する
	renderAssetLibrary_.InvalidateShader(shaderAssetID);
	pipelineStateCache_.InvalidateByShaderAsset(shaderAssetID);
	raytracingPipelineStateCache_.InvalidateByShaderAsset(shaderAssetID);
	postProcessExecutor_.ClearParameterLayoutCache();
	rayTracingExecutor_.ClearParameterLayoutCache();
	RenderFeatureProfileService::GetInstance().ClearReflectionCache();
}

void RenderAssetReloadService::ReloadPipeline(AssetID pipelineAssetID) {

	renderAssetLibrary_.InvalidatePipeline(pipelineAssetID);
	pipelineStateCache_.InvalidateByPipelineAsset(pipelineAssetID);
	raytracingPipelineStateCache_.InvalidateByPipelineAsset(
		pipelineAssetID);
	postProcessExecutor_.ClearParameterLayoutCache();
	rayTracingExecutor_.ClearParameterLayoutCache();
	RenderFeatureProfileService::GetInstance().ClearReflectionCache();
}

bool RenderAssetReloadService::ReloadMaterialDependencies(
	AssetDatabase& assetDatabase, AssetID materialAssetID) {

	const AssetMeta* materialMeta = assetDatabase.Find(materialAssetID);
	if (!materialMeta || materialMeta->type != AssetType::Material) {
		Logger::Output(LogType::Engine, spdlog::level::err,
			"[レンダー機能] 再読み込み対象のMaterialが見つかりません ID={}",
			ToString(materialAssetID));
		return false;
	}

	std::unordered_set<AssetID> visiting{};
	std::unordered_set<AssetID> completed{};
	size_t shaderCount = 0;
	size_t pipelineCount = 0;
	size_t materialCount = 0;
	const std::function<bool(AssetID)> reloadDependency =
		[&](AssetID assetID) {

		if (completed.contains(assetID)) {
			return true;
		}
		if (!visiting.emplace(assetID).second) {
			Logger::Output(LogType::Engine, spdlog::level::err,
				"[レンダー機能] 再読み込み依存関係が循環しています ID={}",
				ToString(assetID));
			return false;
		}

		if (!assetDatabase.RefreshDependencies(assetID)) {
			return false;
		}
		// 子の再読込で索引が更新されても走査範囲を保持する
		const auto dependencies = assetDatabase.FindDependencies(assetID);
		for (AssetID dependency : dependencies) {
			if (!reloadDependency(dependency)) {
				return false;
			}
		}

		const AssetMeta* meta = assetDatabase.Find(assetID);
		if (!meta) {
			return false;
		}
		if (meta->type == AssetType::Shader) {
			const std::filesystem::path path =
				Algorithm::PathFromUTF8(meta->assetPath);
			if (Algorithm::ToLower(
				Algorithm::PathToUTF8(path.extension())) == ".json") {

				ReloadShader(assetID);
				++shaderCount;
			}
		} else if (meta->type == AssetType::RenderPipeline) {
			ReloadPipeline(assetID);
			++pipelineCount;
		} else if (meta->type == AssetType::Material) {
			ReloadMaterial(assetID);
			++materialCount;
		}

		visiting.erase(assetID);
		completed.emplace(assetID);
		return true;
	};

	const bool reloaded = reloadDependency(materialAssetID);
	if (reloaded) {
		Logger::Output(LogType::Engine,
			"[レンダー機能] シェーダーを再読み込みしました Material={} Shader={} Pipeline={}",
			materialCount, shaderCount, pipelineCount);
	}
	return reloaded;
}

void RenderAssetReloadService::ReloadAsset(AssetDatabase& assetDatabase, AssetID assetID) {

	// 依存先の変更で索引が切り替わるため、更新した後のmetaを参照する
	if (!assetDatabase.RefreshDependencies(assetID)) {
		return;
	}
	const AssetMeta* meta = assetDatabase.Find(assetID);
	if (!meta) {
		return;
	}
	if (meta->type == AssetType::Material) {
		ReloadMaterial(assetID);
		return;
	}
	if (meta->type == AssetType::RenderPipeline) {
		ReloadPipeline(assetID);
		return;
	}
	if (meta->type == AssetType::RenderPasses) {
		renderAssetLibrary_.InvalidateRenderPasses(assetID);
		return;
	}
	if (meta->type == AssetType::RenderTexture) {
		// 次の描画で変更後のサイズを読み直す
		renderAssetLibrary_.InvalidateRenderTexture(assetID);
		return;
	}
	if (meta->type == AssetType::Font) {
		renderAssetLibrary_.InvalidateFont(assetID);
		return;
	}
	if (meta->type == AssetType::ShaderGraph) {
		std::vector<AssetID> affectedGraphs{ assetID };
		const std::vector<AssetID> referencers =
			assetDatabase.FindReferencersRecursive(assetID);
		for (AssetID referencer : referencers) {
			const AssetMeta* referencerMeta = assetDatabase.Find(referencer);
			if (referencerMeta &&
				referencerMeta->type == AssetType::ShaderGraph) {

				affectedGraphs.emplace_back(referencer);
			}
		}

		// 子Sub Graphから親Graphの順で再生成し、循環参照はDatabase側で除外する
		for (AssetID graphID : affectedGraphs) {
			ShaderGraphAsset graph{};
			ShaderGraphArtifact artifact{};
			if (!ShaderGraphAssetReferences::LoadSource(graphID, &assetDatabase, graph) ||
				!ShaderGraphArtifactCache::Compile(
					graph, graphID, artifact, &assetDatabase)) {

				continue;
			}
			artifact.ForEachTarget([&](auto& target) {
				const std::array shaderIDs{
					target.opaqueShaderID,
					target.transparentShaderID,
					target.particleGPUShaderID,
					target.depthShaderID,
					target.pickingShaderID,
					target.outlineShaderID,
					target.computeShaderID,
					target.rayTracingShaderID,
				};
				for (AssetID shaderID : shaderIDs) {
					if (shaderID) {
						pipelineStateCache_.InvalidateByShaderAsset(shaderID);
						raytracingPipelineStateCache_.InvalidateByShaderAsset(shaderID);
					}
				}
			});
			renderAssetLibrary_.RegisterCompiledShaderGraph(graphID, graph, std::move(artifact));
		}

		for (AssetID referencer : referencers) {
			const AssetMeta* referencerMeta = assetDatabase.Find(referencer);
			if (referencerMeta && referencerMeta->type == AssetType::Material) {
				ReloadMaterial(referencer);
			}
		}
		return;
	}
	if (meta->type != AssetType::Shader) {
		return;
	}

	const std::filesystem::path path = Algorithm::PathFromUTF8(meta->assetPath);
	if (Algorithm::ToLower(Algorithm::PathToUTF8(path.extension())) == ".json") {
		ReloadShader(assetID);
		return;
	}

	// HLSL変更時は参照するshader.jsonを再ロードして依存PSOを再生成する
	const std::vector<AssetID> referencers = assetDatabase.FindReferencers(assetID);
	for (AssetID referencer : referencers) {
		const AssetMeta* referencerMeta = assetDatabase.Find(referencer);
		if (referencerMeta && referencerMeta->type == AssetType::Shader) {
			ReloadShader(referencer);
		} else if (referencerMeta &&
			referencerMeta->type == AssetType::ShaderGraph) {

			ReloadAsset(assetDatabase, referencer);
		}
	}
}

bool RenderAssetReloadService::ApplyMaterialRenderStates(RenderSceneBatch& renderBatch) {

	const auto& revision = renderAssetLibrary_.GetMaterialRevision();
	if (materialStateRevision_ != revision) {
		materialRenderStateCache_.clear();
		materialStateRevision_ = revision;
	}
	const uint64_t generation = *revision;
	bool sortChanged = false;
	for (RenderItem& item : renderBatch.GetMutableItems()) {

		if (!item.material) continue;
		const uint64_t previewRevision = renderAssetLibrary_.GetMaterialPreviewStateRevision(item.material);
		if (item.materialStateRevision == generation && item.materialPreviewStateRevision == previewRevision) {
			continue;
		}

		auto found = materialRenderStateCache_.find(item.material);
		if (found == materialRenderStateCache_.end() || found->second.previewRevision != previewRevision) {
			const MaterialAsset* material =
				renderAssetLibrary_.LoadMaterial(item.material);
			const MaterialRenderState state =
				material ? material->renderState :
				MaterialRenderState{};
			found = materialRenderStateCache_.insert_or_assign(item.material, CachedMaterialState{state, previewRevision}).first;
		}

		// マテリアル更新を再評価する前に、抽出時の描画状態へ戻す
		const RenderPhase previousPhase = item.renderPhase;
		const BlendMode previousBlendMode = item.blendMode;
		const int32_t previousQueue = item.materialQueue;
		if (item.materialStateRevision == 0) {
			item.extractedMaterialState = { item.renderSettings, item.renderPhase, item.surfaceMode,
				item.blendMode, item.castShadows, item.receiveShadows };
		}
		const auto& extracted = item.extractedMaterialState;
		item.renderSettings = extracted.raster;
		item.renderPhase = extracted.phase;
		item.surfaceMode = extracted.surface;
		item.blendMode = extracted.blend;
		item.castShadows = extracted.castShadows;
		item.receiveShadows = extracted.receiveShadows;
		item.materialQueue = ResolveMaterialRenderQueue(MaterialRenderState{.surfaceMode = extracted.surface});
		item.materialStateRevision = generation;
		item.materialPreviewStateRevision = previewRevision;
		const MaterialRenderState& state = found->second.state;
		if (state.overridesRenderer) {
			item.surfaceMode = state.surfaceMode;
			item.blendMode = state.blendMode;
			if (state.allowSurfaceOverride && state.surfaceOverride) item.renderSettings = state.raster;
			item.castShadows &= state.castShadows;
			item.receiveShadows &= state.receiveShadows;
			item.materialQueue = ResolveMaterialRenderQueue(state);
		}
		item.renderPhase = ResolveMaterialRenderPhase(
			item.surfaceMode, item.renderPhase);
		item.blendMode = ResolveMaterialBlendMode(
			item.surfaceMode, item.blendMode);
		sortChanged |= previousPhase != item.renderPhase || previousBlendMode != item.blendMode || previousQueue != item.materialQueue;
	}
	return sortChanged;
}

void RenderAssetReloadService::ClearRenderStates() {

	materialRenderStateCache_.clear();
}
