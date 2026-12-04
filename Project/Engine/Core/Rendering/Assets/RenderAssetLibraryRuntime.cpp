#include "RenderAssetLibrary.h"

namespace {

	bool AffectsPreviewShadow(const Engine::MaterialAsset& material, const Engine::MaterialAsset& before,
		const Engine::MaterialAsset& after) {

		using namespace Engine;
		if (material.domain != MaterialDomain::Surface || !material.renderState.castShadows) return false;
		if (material.renderState.alphaClipping || material.renderState.surfaceMode == MaterialSurfaceMode::Masked ||
			material.shaderGraph) return true;
		for (const auto semantic : {MaterialParameterSemantic::DisplacementScale,
			MaterialParameterSemantic::DisplacementMidpoint, MaterialParameterSemantic::DisplacementTexture,
			MaterialParameterSemantic::AlphaClip, MaterialParameterSemantic::Opacity, MaterialParameterSemantic::OpacityTexture}) {
			const auto* a = before.parameters.Find(semantic);
			const auto* b = after.parameters.Find(semantic);
			if (a && b ? a->value != b->value : a != b) return true;
		}
		return false;
	}
}

//============================================================================
//	RenderAssetLibrary runtimeMethods
//============================================================================
Engine::AssetID Engine::RenderAssetLibrary::InstantiateMaterial(const MaterialAsset& source) {

	MaterialAsset material = source;
	const AssetID id = AssetID::New();
	material.guid = id;
	material.parent = {};
	material.name += " (Instance)";
	runtimeMaterialInstances_.insert(id);
	RegisterDerivedMaterial(std::move(material));
	return id;
}

void Engine::RenderAssetLibrary::SetRuntimeMaterial(MaterialAsset material) {

	// 最初の変更前のEditor用データを保持する
	if (!runtimeMaterialBaselines_.contains(material.guid)) {
		if (const auto* baseline = LoadStoredMaterial(material.guid)) runtimeMaterialBaselines_.emplace(material.guid, *baseline);
	}
	RegisterDerivedMaterial(std::move(material));
}

void Engine::RenderAssetLibrary::SetRuntimeRenderTexture(RenderTextureAsset texture) {

	if (!runtimeRenderTextureBaselines_.contains(texture.guid)) {
		if (const auto* baseline = LoadRenderTexture(texture.guid)) runtimeRenderTextureBaselines_.emplace(texture.guid, *baseline);
	}
	renderTextureCache_.insert_or_assign(texture.guid, std::move(texture));
}

const Engine::MaterialAsset* Engine::RenderAssetLibrary::GetRuntimeMaterialBaseline(AssetID assetID) const {

	const auto found = runtimeMaterialBaselines_.find(assetID);
	return found == runtimeMaterialBaselines_.end() ? nullptr : &found->second;
}

void Engine::RenderAssetLibrary::ResetRuntimeAssets() {

	// GPU側の再生成は既存の世代判定と回収窓口へ任せる
	for (auto& [id, material] : runtimeMaterialBaselines_) {
		if (material.parent) InvalidateMaterial(id);
		else RegisterDerivedMaterial(std::move(material));
	}
	for (auto& [id, texture] : runtimeRenderTextureBaselines_) renderTextureCache_.insert_or_assign(id, std::move(texture));
	runtimeMaterialBaselines_.clear();
	for (const AssetID id : runtimeMaterialInstances_) InvalidateMaterial(id);
	runtimeMaterialInstances_.clear();
	runtimeRenderTextureBaselines_.clear();
}

void Engine::RenderAssetLibrary::SetMaterialEditPreview(const void* owner, const MaterialAsset& draft) {

	const auto* stored = LoadStoredMaterial(draft.guid);
	if (!stored) return;
	const auto previous = materialEditPreviews_.find(draft.guid);
	const auto local = materialVariantSources_.find(draft.guid);
	const auto& before = previous != materialEditPreviews_.end() ? previous->second.draft :
		(local != materialVariantSources_.end() ? local->second : *stored);
	const bool stateChanged = before.renderState != draft.renderState;
	const bool shadowChanged = AffectsPreviewShadow(*stored, before, draft);
	materialEditPreviews_.insert_or_assign(draft.guid, MaterialEditPreview{owner, draft});
	InvalidateComposedMaterialPreviews(draft.guid, stateChanged, shadowChanged);
}

void Engine::RenderAssetLibrary::ClearMaterialEditPreview(const void* owner, AssetID assetID) {

	const auto edit = materialEditPreviews_.find(assetID);
	if (edit == materialEditPreviews_.end() || edit->second.owner != owner) return;
	const auto* stored = LoadStoredMaterial(assetID);
	const auto local = materialVariantSources_.find(assetID);
	const auto* original = local != materialVariantSources_.end() ? &local->second : stored;
	const bool stateChanged = original && original->renderState != edit->second.draft.renderState;
	const bool shadowChanged = stored && original && AffectsPreviewShadow(*stored, edit->second.draft, *original);
	materialEditPreviews_.erase(edit);
	InvalidateComposedMaterialPreviews(assetID, stateChanged, shadowChanged);
}

uint64_t Engine::RenderAssetLibrary::GetMaterialPreviewRevision(AssetID assetID) const {

	const auto revision = materialPreviewRevisions_.find(assetID);
	return revision == materialPreviewRevisions_.end() ? 0 : revision->second.values;
}

uint64_t Engine::RenderAssetLibrary::GetMaterialPreviewStateRevision(AssetID assetID) const {

	const auto revision = materialPreviewRevisions_.find(assetID);
	return revision == materialPreviewRevisions_.end() ? 0 : revision->second.state;
}

void Engine::RenderAssetLibrary::InvalidateComposedMaterialPreviews(AssetID assetID, bool stateChanged, bool shadowChanged) {

	const uint64_t revision = ++materialPreviewRevision_;
	if (shadowChanged) ++materialPreviewShadowRevision_;
	std::vector<AssetID> pending{assetID};
	while (!pending.empty()) {
		const AssetID current = pending.back();
		pending.pop_back();
		composedMaterialPreviews_.erase(current);
		auto& target = materialPreviewRevisions_[current];
		target.values = revision;
		if (stateChanged) target.state = revision;
		const auto children = materialVariantChildren_.find(current);
		if (children != materialVariantChildren_.end()) pending.insert(pending.end(), children->second.begin(), children->second.end());
	}
}
