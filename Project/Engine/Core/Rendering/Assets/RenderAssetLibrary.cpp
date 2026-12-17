#include "RenderAssetLibrary.h"
#include <Engine/Core/Rendering/Meshes/MeshSubMeshAuthoring.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphAssetReferences.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphArtifactCache.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphMaterialBuilder.h>
#include <Engine/Core/Rendering/Shaders/ShaderCook.h>

// c++
#include <optional>
#include <system_error>

//============================================================================
//	RenderAssetLibrary templateMethods
//============================================================================
struct Engine::RenderAssetLibrary::CachedShaderGraph {

	uint64_t revision = 0;
	ShaderGraphAsset settings;
	MaterialAsset definition;
	ShaderGraphArtifact artifact;
};

template <typename T>
const T* Engine::RenderAssetLibrary::LoadCachedAsset(std::unordered_map<AssetID, T>& cache, AssetID assetID) {

	if (!database_ || !assetID) {
		return nullptr;
	}

	// キャッシュデータを探す
	auto found = cache.find(assetID);
	if (found != cache.end()) {
		return &found->second;
	}

	// ファイルパスを検索
	const std::filesystem::path path = database_->ResolveFullPath(assetID);
	if (path.empty()) {
		return nullptr;
	}

	// データを読み込む
	nlohmann::json data = JsonAdapter::Load(path, true);
	T asset{};
	if (!FromJson(data, asset)) {
		return nullptr;
	}
	// 自身のGUIDが空ならアセットIDで補完する
	if (!asset.guid) {
		asset.guid = assetID;
	}
	ResolveRuntimeReferences(asset);
	// キャッシュに保存
	auto [it, inserted] = cache.emplace(assetID, std::move(asset));
	return &it->second;
}

//============================================================================
//	RenderAssetLibrary classMethods
//============================================================================
void Engine::RenderAssetLibrary::Init(AssetDatabase* database) {

	if (database_) {
		return;
	}

	database_ = database;
	Clear();
}

void Engine::RenderAssetLibrary::Clear() {

	const auto revision = std::make_shared<const uint64_t>(*materialRevision_ + 1);
	const auto fontIdentity = std::make_shared<const uint64_t>(*fontCacheIdentity_ + 1);
	shaderCache_.clear();
	runtimeMaterialBaselines_.clear();
	runtimeMaterialInstances_.clear();
	runtimeRenderTextureBaselines_.clear();
	pipelineCache_.clear();
	materialCache_.clear();
	importedMaterialRevisions_.clear();
	shaderGraphCache_.clear();
	materialVariantSources_.clear();
	materialEditPreviews_.clear();
	composedMaterialPreviews_.clear();
	materialPreviewRevisions_.clear();
	materialEditLifetime_ = std::make_shared<const uint8_t>(0);
	++materialPreviewRevision_;
	materialVariantChildren_.clear();
	loadingMaterials_.clear();
	fontCache_.clear();
	invalidatedFonts_.clear();
	fontCacheIdentity_ = fontIdentity;
	renderTextureCache_.clear();
	renderPassesCache_.clear();
	renderPassesPreviews_.clear();
	renderPassesAssetRevisions_.clear();
	renderPassesResetRevision_ = ++renderPassesRevision_;
	materialRevision_ = revision;
}

void Engine::RenderAssetLibrary::ResolveRuntimeReferences(ShaderAsset& asset) {

	for (ShaderStageEntry& stage : asset.stages) {
		stage.ownerShader = asset.guid;

		std::filesystem::path sourcePath{};
		if (const std::optional<AssetID> sourceID = TryParseAssetGUID32Hex(stage.file)) {

			sourcePath = database_->ResolveFullPath(*sourceID);
		} else {

			sourcePath = database_->ResolveAssetPath(stage.file);
		}

		std::error_code ec;
		if (!sourcePath.empty() && std::filesystem::is_regular_file(sourcePath, ec)) {
			stage.file = Algorithm::PathToUTF8(sourcePath.lexically_normal());
		}
	}
}

bool Engine::RenderAssetLibrary::ChangeMaterialShader(MaterialAsset& asset, AssetID shader) {

	const auto* meta = database_ ? database_->Find(shader) : nullptr;
	AssetType type = meta ? meta->type : AssetType::Unknown;
	if (!meta) ShaderCook::TryGetAssetType(shader, type);
	if (type != AssetType::Shader && type != AssetType::ShaderGraph) return false;
	MaterialAsset next;
	if (type == AssetType::ShaderGraph) {
		next.shaderGraph = shader;
		ResolveRuntimeReferences(next);
		if (next.passes.empty() && !next.decalGraph) return false;
	} else {
		next.shader = shader;
		if (!ApplyMaterialShader(next)) return false;
	}
	for (const auto& record : asset.parameters.GetRecords()) {
		const auto* value = next.parameters.Find(record.id);
		if (value && value->value.index() == record.namedValue.second.value.index()) {
			next.parameters.Set(record.id, record.namedValue.first, record.semantic, record.namedValue.second);
			if (next.shaderGraph) next.graphOverrides.emplace_back(record.id);
		}
	}
	next.guid = asset.guid;
	next.name = std::move(asset.name);
	asset = std::move(next);
	return true;
}

bool Engine::RenderAssetLibrary::ApplyMaterialShader(MaterialAsset& asset) {

	const auto* shader = LoadShader(asset.shader);
	if (!shader || !shader->materialDefinition) return false;
	ApplyMaterialDefinition(asset, *shader->materialDefinition);
	return true;
}

void Engine::RenderAssetLibrary::ApplyMaterialDefinition(MaterialAsset& asset, const MaterialAsset& definition) {

	asset.usesGraphParameters = definition.usesGraphParameters;
	asset.perInstanceParameters = definition.perInstanceParameters;
	asset.graphPreservesMeshPosition = definition.graphPreservesMeshPosition;
	asset.graphSkipsSceneColor = definition.graphSkipsSceneColor;
	asset.domain = definition.domain;
	asset.usage = definition.usage;
	asset.passes = definition.passes;
	asset.paintGraph = definition.paintGraph;
	asset.decalGraph = definition.decalGraph;
	const auto previous = asset.renderState;
	asset.renderState = definition.renderState;
	asset.renderState.renderQueue = previous.renderQueue;
	if (definition.renderState.allowSurfaceOverride && previous.surfaceOverride) {
		asset.renderState = previous;
		asset.renderState.overridesRenderer = true;
		asset.renderState.allowSurfaceOverride = true;
	}
	auto parameters = definition.parameters;
	for (const auto& record : asset.parameters.GetRecords()) {
		const auto* value = parameters.Find(record.id);
		if (!value || value->value.index() == record.namedValue.second.value.index()) {
			parameters.Set(record.id, record.namedValue.first, record.semantic, record.namedValue.second);
		}
	}
	asset.parameters = std::move(parameters);
	if (asset.shaderGraph) ShaderGraphMaterialBuilder::ApplySurfaceBlend(asset);
}

void Engine::RenderAssetLibrary::ResolveRuntimeReferences(
	MaterialAsset& asset) {

	if (asset.shader) ApplyMaterialShader(asset);

	// 製品のMaterialには元のGraph参照を残さず、Draw PassのShaderから投影式を取得する
	if (ShaderCook::IsCookedProduct()) {
		if (asset.shaderGraph) {
			MaterialAsset definition;
			if (ShaderCook::LoadGraphMaterial(asset.shaderGraph, definition)) ApplyMaterialDefinition(asset, definition);
		}
		for (const auto& pass : asset.passes) {
			if (pass.shaderOverride && (pass.passKind == MaterialPassKind::Draw || pass.passKind == MaterialPassKind::Masked)) {
				asset.paintGraph = ShaderCook::LoadPaintGraph(pass.shaderOverride);
				break;
			}
		}
		return;
	}
	if (!asset.shaderGraph) return;
	const AssetID id = asset.shaderGraph;
	const auto revision = database_->GetContentRevision(id);
	auto found = shaderGraphCache_.find(id);
	if (found == shaderGraphCache_.end() || found->second->revision != revision) {
		ShaderGraphAsset graph;
		ShaderGraphArtifact artifact;
		if (!ShaderGraphAssetReferences::LoadSource(id, database_, graph) ||
			!ShaderGraphArtifactCache::Compile(graph, id, artifact, database_)) return;
		RegisterCompiledShaderGraph(id, graph, std::move(artifact));
		found = shaderGraphCache_.find(id);
		if (found == shaderGraphCache_.end()) return;
	}
	const auto& cached = *found->second;
	ApplyMaterialDefinition(asset, cached.definition);
	ShaderGraphArtifactCache::ApplyToMaterial(cached.artifact, asset);
	ShaderGraphMaterialBuilder::ApplyRenderDefaults(cached.settings, asset);
}

void Engine::RenderAssetLibrary::RegisterCompiledShaderGraph(AssetID id, const ShaderGraphAsset& graph,
	ShaderGraphArtifact artifact) {

	artifact.ForEachTarget([&](auto& target) {
		RegisterDerivedShader(std::move(target.opaqueShader));
		RegisterDerivedShader(std::move(target.transparentShader));
		RegisterDerivedShader(std::move(target.particleGPUShader));
		RegisterDerivedShader(std::move(target.depthShader));
		RegisterDerivedShader(std::move(target.pickingShader));
		RegisterDerivedShader(std::move(target.outlineShader));
		RegisterDerivedShader(std::move(target.computeShader));
		RegisterDerivedShader(std::move(target.rayTracingShader));
		RegisterDerivedPipeline(std::move(target.opaquePipeline));
		RegisterDerivedPipeline(std::move(target.transparentPipeline));
		RegisterDerivedPipeline(std::move(target.depthPipeline));
		RegisterDerivedPipeline(std::move(target.pickingPipeline));
		RegisterDerivedPipeline(std::move(target.outlinePipeline));
		RegisterDerivedPipeline(std::move(target.computePipeline));
		RegisterDerivedPipeline(std::move(target.rayTracingPipeline));
	});
	if (!database_ || !database_->Find(id)) return;
	artifact.ForEachTarget([](auto& target) {
		ShaderGraphCompileOutput retained;
		retained.decalGraph = std::move(target.compileOutput.decalGraph);
		retained.paintGraph = std::move(target.compileOutput.paintGraph);
		retained.parameters = std::move(target.compileOutput.parameters);
		retained.defaultParameters = std::move(target.compileOutput.defaultParameters);
		target.compileOutput = std::move(retained);
	});
	auto cached = std::make_shared<CachedShaderGraph>();
	cached->revision = database_->GetContentRevision(id);
	cached->settings.domain = graph.domain;
	cached->settings.target = graph.target;
	cached->settings.surfaceMode = graph.surfaceMode;
	cached->settings.renderState = graph.renderState;
	cached->definition = ShaderGraphArtifactCache::CreateMaterial(graph, id);
	cached->artifact = std::move(artifact);
	shaderGraphCache_.insert_or_assign(id, std::move(cached));
}

void Engine::RenderAssetLibrary::InvalidatePipeline(AssetID assetID) {

	pipelineCache_.erase(assetID);
	shaderGraphCache_.clear();
}

const Engine::ShaderAsset* Engine::RenderAssetLibrary::LoadShader(AssetID assetID) {

	if (const ShaderAsset* shader = LoadCachedAsset(shaderCache_, assetID)) {
		return shader;
	}
	ShaderAsset cooked{};
	if (!ShaderCook::LoadShaderAsset(assetID, cooked)) {
		return nullptr;
	}
	auto [found, inserted] = shaderCache_.emplace(assetID, std::move(cooked));
	return &found->second;
}

const Engine::RenderPipelineAsset* Engine::RenderAssetLibrary::LoadPipeline(AssetID assetID) {

	if (const RenderPipelineAsset* pipeline =
		LoadCachedAsset(pipelineCache_, assetID)) {
		return pipeline;
	}
	RenderPipelineAsset cooked{};
	if (!ShaderCook::LoadPipelineAsset(assetID, cooked)) {
		return nullptr;
	}
	auto [found, inserted] = pipelineCache_.emplace(
		assetID, std::move(cooked));
	return &found->second;
}

const Engine::MaterialAsset* Engine::RenderAssetLibrary::LoadImportedMeshMaterial(AssetID model, uint32_t slot) {

	if (!database_ || !model) return nullptr;
	const AssetID id = ShaderGraphArtifactCache::MakeDerivedID(model, 0x4d4f444d41540000ull + slot);
	const auto revision = database_->GetContentRevision(model);
	const auto cached = importedMaterialRevisions_.find(id);
	if (cached != importedMaterialRevisions_.end() && cached->second == revision) return LoadMaterial(id);

	std::vector<MeshSubMeshLayoutItem> layout;
	if (!MeshSubMeshAuthoring::TryBuildLayout(database_, model, layout) || layout.size() <= slot) {
		materialCache_.erase(id);
		importedMaterialRevisions_.erase(id);
		return nullptr;
	}
	auto material = MeshSubMeshAuthoring::BuildImportedMaterial(layout[slot]);
	if (!ApplyMaterialShader(material)) return nullptr;
	material.guid = id;
	importedMaterialRevisions_.insert_or_assign(id, revision);
	return &materialCache_.insert_or_assign(id, std::move(material)).first->second;
}

const Engine::MaterialAsset* Engine::RenderAssetLibrary::LoadMaterial(AssetID assetID) {

	const auto* stored = LoadStoredMaterial(assetID);
	if (materialEditPreviews_.empty() || !stored) return stored;
	if (const auto cached = composedMaterialPreviews_.find(assetID); cached != composedMaterialPreviews_.end()) {
		return &cached->second;
	}
	const auto edit = materialEditPreviews_.find(assetID);
	const auto local = materialVariantSources_.find(assetID);
	const MaterialAsset* draft = edit != materialEditPreviews_.end() ? &edit->second.draft :
		(local == materialVariantSources_.end() ? nullptr : &local->second);
	if (!draft) return stored;
	if (!draft->parent) return draft;

	const auto* parent = LoadMaterial(draft->parent);
	if (!parent || (edit == materialEditPreviews_.end() && parent == LoadStoredMaterial(draft->parent))) return stored;
	return &composedMaterialPreviews_.emplace(assetID, ComposeMaterialVariant(*parent, *draft)).first->second;
}

const Engine::MaterialAsset* Engine::RenderAssetLibrary::LoadStoredMaterial(AssetID assetID) {

	if (!database_ || !assetID) return nullptr;
	if (const auto cached = materialCache_.find(assetID); cached != materialCache_.end()) return &cached->second;
	if (!loadingMaterials_.insert(assetID).second) return nullptr;
	struct LoadingGuard {
		std::unordered_set<AssetID>& ids;
		AssetID id;
		~LoadingGuard() { ids.erase(id); }
	} guard{loadingMaterials_, assetID};

	MaterialAsset material;
	const auto path = database_->ResolveFullPath(assetID);
	if (path.empty() || !FromJson(JsonAdapter::Load(path, true), material)) return nullptr;
	material.guid = assetID;
	if (material.parent) {
		const auto* meta = database_->Find(material.parent);
		const auto* parent = meta && meta->type == AssetType::Material ? LoadStoredMaterial(material.parent) : nullptr;
		if (!parent) return nullptr;
		materialVariantSources_.insert_or_assign(assetID, material);
		material = ComposeMaterialVariant(*parent, material);
		materialVariantChildren_[material.parent].insert(assetID);
	} else {
		ResolveRuntimeReferences(material);
	}
	return &materialCache_.emplace(assetID, std::move(material)).first->second;
}

const Engine::RenderTextureAsset* Engine::RenderAssetLibrary::LoadRenderTexture(AssetID assetID) {

	return LoadCachedAsset(renderTextureCache_, assetID);
}

const Engine::RenderPassesAsset* Engine::RenderAssetLibrary::LoadRenderPasses(AssetID assetID) {

	// 未保存編集をファイルのキャッシュより優先する
	const auto preview = renderPassesPreviews_.find(assetID);
	if (preview != renderPassesPreviews_.end()) {
		return &preview->second;
	}
	// 旧形式や別種類のJSONをPass設定として読まない
	if (!database_ || !database_->ResolveFullPath(assetID).filename().string().ends_with(".renderpasses.json")) {
		return nullptr;
	}
	return LoadCachedAsset(renderPassesCache_, assetID);
}

void Engine::RenderAssetLibrary::RegisterDerivedShader(
	ShaderAsset shader) {

	if (shader.guid) {
		shaderCache_.insert_or_assign(
			shader.guid, std::move(shader));
	}
}

void Engine::RenderAssetLibrary::RegisterDerivedPipeline(
	RenderPipelineAsset pipeline) {

	if (pipeline.guid) {
		pipelineCache_.insert_or_assign(
			pipeline.guid, std::move(pipeline));
	}
}

void Engine::RenderAssetLibrary::RegisterDerivedMaterial(
	MaterialAsset material) {

	if (material.guid) {
		InvalidateMaterialVariants(material.guid);
		ForgetMaterialParent(material.guid);
		composedMaterialPreviews_.erase(material.guid);
		if (material.parent) materialVariantChildren_[material.parent].insert(material.guid);
		const auto previous = materialCache_.find(material.guid);
		if (material.domain == MaterialDomain::Decal &&
			(previous == materialCache_.end() || previous->second.domain == MaterialDomain::Decal)) {
			// 投影値のPreviewでMeshやTLASのMaterialを失効させない
			materialCache_.insert_or_assign(material.guid, std::move(material));
			return;
		}
		const auto revision = std::make_shared<const uint64_t>(*materialRevision_ + 1);
		materialCache_.insert_or_assign(
			material.guid, std::move(material));
		materialRevision_ = revision;
	}
}

void Engine::RenderAssetLibrary::RegisterPreviewRenderPasses(RenderPassesAsset extension) {

	if (!extension.guid) {
		return;
	}
	// 値を所有して次の描画から新しい構成を使う
	const AssetID assetID = extension.guid;
	renderPassesPreviews_.insert_or_assign(assetID, std::move(extension));
	renderPassesAssetRevisions_[assetID] = ++renderPassesRevision_;
}

void Engine::RenderAssetLibrary::DiscardPreviewRenderPasses(AssetID assetID) {

	if (renderPassesPreviews_.erase(assetID) != 0) {
		InvalidateRenderPasses(assetID);
	}
}

void Engine::RenderAssetLibrary::InvalidateMaterialVariants(AssetID parent) {

	std::vector<AssetID> pending{parent};
	while (!pending.empty()) {
		const AssetID current = pending.back();
		pending.pop_back();
		const auto children = materialVariantChildren_.extract(current);
		if (children.empty()) continue;
		for (const AssetID child : children.mapped()) {
			pending.push_back(child);
			materialCache_.erase(child);
			composedMaterialPreviews_.erase(child);
			materialVariantSources_.erase(child);
		}
	}
}

void Engine::RenderAssetLibrary::ForgetMaterialParent(AssetID id) {

	const auto material = materialCache_.find(id);
	if (material == materialCache_.end() || !material->second.parent) return;
	const auto siblings = materialVariantChildren_.find(material->second.parent);
	if (siblings == materialVariantChildren_.end()) return;
	siblings->second.erase(id);
	if (siblings->second.empty()) materialVariantChildren_.erase(siblings);
}

void Engine::RenderAssetLibrary::InvalidateMaterial(AssetID assetID) {

	// 静的な描画結果にもMaterialの再読込を伝える
	const auto revision = std::make_shared<const uint64_t>(*materialRevision_ + 1);
	if (materialEditPreviews_.contains(assetID)) InvalidateComposedMaterialPreviews(assetID, true);
	InvalidateMaterialVariants(assetID);
	ForgetMaterialParent(assetID);
	materialCache_.erase(assetID);
	materialVariantSources_.erase(assetID);
	composedMaterialPreviews_.erase(assetID);
	materialEditPreviews_.erase(assetID);
	materialRevision_ = revision;
}

void Engine::RenderAssetLibrary::InvalidateRenderPasses(AssetID assetID) {

	// 対象Assetを使うCameraだけ実行計画を更新する
	renderPassesCache_.erase(assetID);
	renderPassesAssetRevisions_[assetID] = ++renderPassesRevision_;
}

uint64_t Engine::RenderAssetLibrary::GetRenderPassesRevision(AssetID assetID) const {

	const auto revision = renderPassesAssetRevisions_.find(assetID);
	return revision == renderPassesAssetRevisions_.end() ? renderPassesResetRevision_ : revision->second;
}
