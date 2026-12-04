#include "MaterialReflectionCache.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterDefaults.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphAssetReferences.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphParameterDefaults.h>

//============================================================================
//	MaterialReflectionCache classMethods
//============================================================================
const Engine::ShaderReflectionInfo* Engine::MaterialReflectionCache::EnsureReflection(
	const EditorPanelContext& context, AssetID materialID, AssetID defaultMaterialID) {

	current_ = nullptr;
	if (!context.renderPipeline || !context.editorContext || !context.editorContext->assetDatabase) {
		return nullptr;
	}
	// 空IDは描画に使う既定Materialへ戻す
	if (!materialID) {
		materialID = defaultMaterialID;
	}
	AssetDatabase& database = *context.editorContext->assetDatabase;
	auto lifetime = database.GetCacheLifetime();
	uint64_t revision = database.GetStructureRevision();
	uint64_t contentRevision = database.GetContentRevision(materialID);
	std::owner_less<void> less;
	bool sameDatabase = !cachedDatabaseLifetime_.expired() &&
		!less(cachedDatabaseLifetime_, lifetime) && !less(lifetime, cachedDatabaseLifetime_);
	if (!sameDatabase || cachedDatabaseRevision_ != revision) {
		entries_.clear();
		cachedDatabaseLifetime_ = lifetime;
		cachedDatabaseRevision_ = revision;
	}
	auto [it, inserted] = entries_.try_emplace(materialID);
	Entry& entry = it->second;
	const auto& materialLibraryRevision = context.renderPipeline->GetRenderAssetLibrary().GetMaterialRevision();
	const bool reload = inserted || !entry.valid || entry.materialRevision != contentRevision ||
		((entry.variant || entry.material.shader) && entry.materialLibraryRevision.lock() != materialLibraryRevision) ||
		(entry.material.shaderGraph && entry.graphRevision != database.GetContentRevision(entry.material.shaderGraph));
	if (reload) {
		entry = {};
		entry.materialRevision = contentRevision;
		const auto path = database.ResolveFullPath(materialID);
		nlohmann::json data;
		entry.valid = !path.empty() && JsonFile::TryLoad(path, data) && FromJson(data, entry.material);
		if (entry.valid && (entry.material.parent || entry.material.shader)) {
			entry.variant = static_cast<bool>(entry.material.parent);
			auto& library = context.renderPipeline->GetRenderAssetLibrary();
			const MaterialAsset* resolved = library.LoadMaterial(materialID);
			entry.valid = resolved != nullptr || !entry.variant;
			if (resolved) { entry.material = *resolved; }
			entry.materialLibraryRevision = materialLibraryRevision;
		}
		if (entry.valid && entry.material.shaderGraph) {
			entry.graphRevision = database.GetContentRevision(entry.material.shaderGraph);
			ShaderGraphAsset graph;
			entry.hasGraphParameters = ShaderGraphAssetReferences::LoadSource(entry.material.shaderGraph, &database, graph);
			if (entry.hasGraphParameters) {
				entry.graphParameters = ShaderGraphParameterDefaults::CollectExposed(graph);
				ShaderGraphParameterDefaults::ApplyMissing(ShaderGraphParameterDefaults::Build(graph), entry.material.parameters);
			}
		}
	}
	if (!entry.valid) return nullptr;
	current_ = &entry;
	return context.renderPipeline->FindMaterialDrawReflection(entry.material);
}

const Engine::MaterialAsset& Engine::MaterialReflectionCache::GetMaterial() const {

	static const MaterialAsset empty{};
	return current_ ? current_->material : empty;
}

const std::vector<Engine::MaterialParameterID>* Engine::MaterialReflectionCache::GetGraphParameters() const {

	return current_ && current_->hasGraphParameters ? &current_->graphParameters : nullptr;
}

Engine::MaterialParameterValue Engine::MaterialReflectionCache::ResolveValue(
	const MaterialInstanceParameters& parameters, const ShaderConstantBufferVariable& var) const {

	// InstanceのIDと用途を優先する
	if (const MaterialParameterValue* value =
		parameters.Find(var.parameterID)) {

		return *value;
	}
	if (var.semantic != MaterialParameterSemantic::None) {

		if (const MaterialParameterValue* value =
			parameters.Find(var.semantic)) {

			return *value;
		}
	}
	// Materialの既定値へ戻す
	if (const MaterialParameterValue* value =
		GetMaterial().parameters.Find(var.parameterID)) {

		return *value;
	}
	if (var.semantic != MaterialParameterSemantic::None) {

		if (const MaterialParameterValue* value =
			GetMaterial().parameters.Find(var.semantic)) {

			return *value;
		}
	}
	return MaterialParameterDefaults::BuildValue(var);
}
