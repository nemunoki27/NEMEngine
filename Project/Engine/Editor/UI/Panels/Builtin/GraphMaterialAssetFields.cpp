#include "GraphMaterialAssetFields.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphEditorTool.h>
#include <Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphEnumWidget.h>
#include <Engine/Core/Tools/Registry/ToolRegistry.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphArtifactCache.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphAssetReferences.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphParameterDefaults.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphMaterialBuilder.h>

// c++
#include <algorithm>
#include <array>

namespace {

	using namespace Engine;

	ValueEditResult DrawSurfaceOptions(MaterialRenderState& state, const MaterialRenderState& defaults, bool readOnly) {

		ValueEditResult result{};
		if (!defaults.allowSurfaceOverride || !state.surfaceOverride) state = defaults;
		if (!defaults.allowSurfaceOverride || !MyGUI::CollapsingHeader("表面設定", true)) return result;
		ImGui::BeginDisabled(readOnly);
		bool overwrite = state.surfaceOverride;
		auto enable = MyGUI::CheckboxField("表面設定を上書き", overwrite);
		if (enable.valueChanged) {
			state = defaults;
			state.surfaceOverride = overwrite;
			state.raster.inheritMaterial = !overwrite;
		}
		result.Merge(enable);
		ImGui::BeginDisabled(!state.surfaceOverride);
		int transparent = state.surfaceMode == MaterialSurfaceMode::Transparent ? 1 : 0;
		constexpr const char* surfaceTypes[]{"Opaque", "Transparent"};
		if (MyGUI::BeginPropertyRow("Surface Type")) {
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
			const bool changed = ImGui::Combo("##SurfaceType", &transparent, surfaceTypes, 2);
			result.Merge({changed, false, changed});
			MyGUI::EndPropertyRow();
		}
		if (transparent != 0) result.Merge(ShaderGraphWidgets::DrawSurfaceBlendMode("Blending Mode", state.blendMode));
		result.Merge(MyGUI::CheckboxField("Alpha Clipping", state.alphaClipping));
		constexpr std::array cullModes{RendererCullMode::BACK, RendererCullMode::FRONT, RendererCullMode::NONE};
		constexpr const char* faces[]{"Front", "Back", "Both"};
		const auto cullMode = std::ranges::find(cullModes, state.raster.cullMode);
		int face = cullMode == cullModes.end() ? 0 : static_cast<int>(cullMode - cullModes.begin());
		if (MyGUI::BeginPropertyRow("Render Face")) {
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
			const bool changed = ImGui::Combo("##RenderFace", &face, faces, IM_ARRAYSIZE(faces));
			if (changed) state.raster.cullMode = cullModes[face];
			result.Merge({changed, false, changed});
			MyGUI::EndPropertyRow();
		}
		result.Merge(MyGUI::EnumCombo("Depth Write", state.depthWriteMode));
		result.Merge(MyGUI::CheckboxField("Depth Test", state.raster.depthTest));
		if (state.raster.depthTest) result.Merge(MyGUI::EnumCombo("Depth Comparison", state.raster.depthComparison));
		result.Merge(MyGUI::CheckboxField("Cast Shadows", state.castShadows));
		result.Merge(MyGUI::CheckboxField("Receive Shadows", state.receiveShadows));
		if (state.surfaceOverride) {
			state.surfaceMode = transparent ? MaterialSurfaceMode::Transparent :
				(state.alphaClipping ? MaterialSurfaceMode::Masked : MaterialSurfaceMode::Opaque);
			state.phase = transparent ? RenderPhase::Transparent : RenderPhase::Opaque;
			state.raster.depthWrite = ResolveMaterialDepthWrite(state.depthWriteMode, transparent != 0);
		}
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		return result;
	}
}

//============================================================================
//	GraphMaterialAssetFields classMethods
//============================================================================
bool Engine::GraphMaterialAssetFields::Refresh(const AssetDatabase& database, AssetID graphID) {

	const auto lifetime = database.GetCacheLifetime().lock();
	const auto revision = database.GetContentRevision(graphID);
	if (graphID_ != graphID || databaseLifetime_.lock() != lifetime ||
		structureRevision_ != database.GetStructureRevision() || graphRevision_ != revision) {
		graphID_ = graphID;
		databaseLifetime_ = lifetime;
		structureRevision_ = database.GetStructureRevision();
		graphRevision_ = revision;
		ShaderGraphAsset graph;
		const auto* meta = database.Find(graphID_);
		loaded_ = meta && meta->type == AssetType::ShaderGraph && ShaderGraphAssetReferences::LoadSource(graphID_, &database, graph);
		diagnostic_.clear();
		if (loaded_) {
			graphName_ = graph.name.empty() ? meta->assetPath : graph.name;
			defaults_ = ShaderGraphParameterDefaults::Build(graph);
			exposed_ = ShaderGraphParameterDefaults::CollectExposed(graph);
			MaterialAsset preview;
			ShaderGraphMaterialBuilder::ApplyRenderDefaults(graph, preview);
			surfaceDefaults_ = preview.renderState;
		}
		return true;
	}
	return false;
}

Engine::ValueEditResult Engine::GraphMaterialAssetFields::Draw(
	const EditorPanelContext& context, MaterialAsset& material, bool readOnly) {

	auto& database = *context.editorContext->assetDatabase;

	ValueEditResult result{};
	if (!loaded_) {
		ImGui::TextWrapped("%s の参照元シェーダーグラフを読み込めません", material.name.c_str());
		AssetID replacement{};
		ImGui::BeginDisabled(readOnly);
		const auto edit = MyGUI::AssetReferenceField("参照元を再設定", replacement, &database, { AssetType::ShaderGraph });
		ImGui::EndDisabled();
		if (edit.valueChanged && replacement) {
			ShaderGraphAsset graph;
			ShaderGraphArtifact artifact;
			std::vector<ShaderGraphDiagnostic> diagnostics;
			if (ShaderGraphAssetReferences::LoadSource(replacement, &database, graph) &&
				ShaderGraphArtifactCache::Compile(graph, replacement, artifact, &database, &diagnostics)) {
				auto repaired = ShaderGraphArtifactCache::CreateMaterial(graph, replacement);
				ShaderGraphArtifactCache::ApplyToMaterial(artifact, repaired);
				ShaderGraphParameterDefaults::RestoreOverrides(graph, material, repaired);
				repaired.name = material.name;
				repaired.guid = material.guid;
				material = std::move(repaired);
				diagnostic_.clear();
				return edit;
			}
			diagnostic_ = diagnostics.empty() ? "指定されたグラフからマテリアルを生成できません" : diagnostics.front().message;
		}
		if (!diagnostic_.empty()) ImGui::TextWrapped("%s", diagnostic_.c_str());
		return result;
	}
	if (MyGUI::BeginPropertyRow("シェーダーグラフ")) {
		const std::string label = graphName_ + " を開く###OpenGraph";
		if (ImGui::Button(label.c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 0))) {
			if (auto* tool = dynamic_cast<ShaderGraphEditorTool*>(ToolRegistry::GetInstance().Find("engine.shader_graph"))) {
				tool->OpenAsset(graphID_);
			}
		}
		MyGUI::EndPropertyRow();
	}
	const auto surface = DrawSurfaceOptions(material.renderState, surfaceDefaults_, readOnly);
	if (surface.valueChanged) ShaderGraphMaterialBuilder::ApplySurfaceBlend(material);
	result.Merge(surface);
	if (!MyGUI::CollapsingHeader("シェーダーパラメータ", true)) return result;
	if (exposed_.empty()) ImGui::TextDisabled("公開パラメータはありません");
	ImGui::BeginDisabled(readOnly);
	for (const auto id : exposed_) {
		const auto edit = MaterialParameterEditor::DrawGraphOverrides(material.parameters, defaults_,
			std::span(&id, 1), &database);
		if (edit.valueChanged) {
			const auto* value = material.parameters.Find(id);
			const auto* fallback = defaults_.Find(id);
			if (value && fallback && SerializeMaterialParameterValue(*value) == SerializeMaterialParameterValue(*fallback)) {
				std::erase(material.graphOverrides, id);
			} else if (std::ranges::find(material.graphOverrides, id) == material.graphOverrides.end()) {
				material.graphOverrides.push_back(id);
			}
		}
		result.Merge(edit);
	}
	ImGui::EndDisabled();
	return result;
}
