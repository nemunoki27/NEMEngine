#include "InspectorMaterialSession.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Utility/EditorDiagnosticText.h>
#include "MaterialAssetFields.h"
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphArtifactCache.h>
#include <Engine/Editor/Commands/Assets/EditAssetDocumentCommand.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphAssetReferences.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphParameterDefaults.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorPresentation.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>

// c++
#include <algorithm>
#include <filesystem>
#include <unordered_set>

namespace {

	using namespace Engine;

	void ResolveMaterialPipelineReferences(AssetDatabase& database, nlohmann::json& data) {

		if (!data.contains("passes") || !data["passes"].is_array()) {
			return;
		}
		for (auto& pass : data["passes"]) {

			const auto found = pass.find("pipeline");
			if (found == pass.end() || !found->is_string()) {
				continue;
			}
			const auto& text = found->get_ref<const std::string&>();
			if (text.empty() || TryParseAssetGUID32Hex(text)) {
				continue;
			}
			const auto path = database.ResolveAssetPath(text);
			std::error_code error;
			if (std::filesystem::is_regular_file(path, error)) {
				const AssetID id = database.ImportOrGet(text, AssetType::RenderPipeline);
				if (id) *found = ToString(id);
			}
		}
	}

	// 親に自身を含む参照を選ばない
	bool CanSetMaterialParent(RenderAssetLibrary& library, AssetID child, AssetID parent) {

		std::unordered_set<AssetID> visited{child};
		while (parent) {
			if (!visited.insert(parent).second) return false;
			const auto* material = library.LoadMaterial(parent);
			if (!material) return false;
			parent = material->parent;
		}
		return true;
	}

	ValueEditResult DrawShaderChoice(const EditorPanelContext& context, MaterialAsset& material) {

		ValueEditResult result{};
		auto& database = *context.editorContext->assetDatabase;
		auto& assets = context.renderPipeline->GetRenderAssetLibrary();
		const AssetID current = material.shader ? material.shader : material.shaderGraph;
		const auto* meta = database.Find(current);
		const auto* shader = material.shader ? assets.LoadShader(material.shader) : nullptr;
		const std::string name = shader ? shader->name : (meta ? meta->assetPath : "None");

		if (!MyGUI::BeginPropertyRow("Shader")) return result;
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		if (ImGui::BeginCombo("##MaterialShader", name.c_str())) {
			std::vector<std::pair<std::string, AssetID>> options;
			for (const auto& [id, candidate] : database.GetAssets()) {
				if (candidate.type == AssetType::ShaderGraph) {
					options.emplace_back(candidate.assetPath, id);
				} else if (candidate.type == AssetType::Shader && candidate.assetPath.ends_with(".surface.shader.json")) {
					const auto* definition = assets.LoadShader(id);
					if (definition && definition->materialDefinition) options.emplace_back(definition->name, id);
				}
			}
			std::ranges::sort(options, {}, &std::pair<std::string, AssetID>::first);
			for (const auto& [label, id] : options) {
				ImGui::PushID(ToString(id).c_str());
				const bool chosen = ImGui::Selectable(label.c_str(), id == current);
				ImGui::PopID();
				if (!chosen || id == current) continue;

				if (!assets.ChangeMaterialShader(material, id)) continue;
				result.valueChanged = result.editFinished = true;
			}
			ImGui::EndCombo();
		}
		MyGUI::EndPropertyRow();
		return result;
	}

	ValueEditResult DrawMaterialVariant(const EditorPanelContext& context, MaterialAsset& draft, const MaterialAsset& parent,
		bool readOnly) {

		ValueEditResult result{};
		if (!MyGUI::CollapsingHeader("Shader Parameters", true)) return result;
		ImGui::BeginDisabled(readOnly);
		for (const auto& record : parent.parameters.GetRecords()) {
			const auto id = record.id;
			auto edit = MaterialParameterEditor::DrawGraphOverrides(draft.parameters, parent.parameters,
				std::span(&id, 1), context.editorContext->assetDatabase);
			if (const auto* value = draft.parameters.Find(id)) {
				if (edit.valueChanged && SerializeMaterialParameterValue(*value) ==
					SerializeMaterialParameterValue(record.namedValue.second)) {
					draft.parameters.erase(id);
				} else {
					ImGui::PushID(ToString(Engine::UUID{id.value}).c_str());
					if (ImGui::SmallButton("Reset to Parent")) {
						draft.parameters.erase(id);
						edit.valueChanged = true;
						edit.editFinished = true;
					}
					ImGui::PopID();
				}
			}
			result.Merge(edit);
		}
		ImGui::EndDisabled();
		return result;
	}

	// 編集していない旧形式の項目と追加の情報は元の表現を維持する
	nlohmann::json EditedDocument(const nlohmann::json& document, const nlohmann::json& before,
		const nlohmann::json& after) {

		nlohmann::json result = document;
		for (const auto& [key, value] : after.items()) {
			const auto found = before.find(key);
			if (found == before.end() || *found != value) result[key] = value;
		}
		for (const auto& [key, value] : before.items()) {
			if (!after.contains(key)) result.erase(key);
		}
		return result;
	}
}

//============================================================================
//	InspectorMaterialSession classMethods
//============================================================================
Engine::InspectorMaterialSession::~InspectorMaterialSession() {

	ClearMaterialPreview();
}

void Engine::InspectorMaterialSession::DrawMaterialAssetInspector(const EditorPanelContext& context, const AssetMeta& meta) {

	const AssetID materialID = meta.guid;
	if (!LoadMaterialDraft(context, meta)) {
		const auto* current = context.editorContext->assetDatabase->Find(materialID);
		ImGui::TextWrapped("Could not load material %s.", current ? current->assetPath.c_str() : ToString(materialID).c_str());
		return;
	}

	const MyGUI::ScopedHeaderColors headerColors(GetInspectorHeaderColors(true));
	ImGui::BeginDisabled(readOnly_);
	ValueEditResult edit = MyGUI::InputText("Material Name", materialDraft_.name);
	RenderAssetLibrary* library = context.renderPipeline ? &context.renderPipeline->GetRenderAssetLibrary() : nullptr;
	AssetID parentID = materialDraft_.parent;
	AssetEditSetting parentSetting;
	parentSetting.acceptAsset = [&](AssetID id) { return library && CanSetMaterialParent(*library, editingMaterialAsset_, id); };
	const auto parentEdit = MyGUI::AssetReferenceField("Parent Material", parentID, context.editorContext->assetDatabase,
		{AssetType::Material}, parentSetting);
	if (parentEdit.valueChanged && library) {
		if (!CanSetMaterialParent(*library, editingMaterialAsset_, parentID)) {
			diagnostic_ = "The parent material could not be loaded or would create an inheritance cycle.";
		} else {
			if (materialDraft_.parent) {
				if (const auto* previous = library->LoadMaterial(materialDraft_.parent)) {
					materialDraft_ = ComposeMaterialVariant(*previous, materialDraft_);
				}
			}
			materialDraft_.parent = parentID;
			if (parentID) {
				const auto* parent = library->LoadMaterial(parentID);
				MaterialParameterSet overrides;
				for (const auto& record : materialDraft_.parameters.GetRecords()) {
					const auto* value = parent->parameters.Find(record.id);
					if (!value || value->value.index() != record.namedValue.second.value.index() ||
						SerializeMaterialParameterValue(*value) == SerializeMaterialParameterValue(record.namedValue.second)) continue;
					overrides.Set(record.id, record.namedValue.first, record.semantic, record.namedValue.second);
				}
				materialDraft_.parameters = std::move(overrides);
			}
			edit.Merge(parentEdit);
			diagnostic_.clear();
		}
	}
	ImGui::EndDisabled();

	const auto* parent = materialDraft_.parent && library ? library->LoadMaterial(materialDraft_.parent) : nullptr;
	if (parent) {
		const auto resolved = ComposeMaterialVariant(*parent, materialDraft_);
		preview_.Draw(context, resolved);
		edit.Merge(DrawMaterialVariant(context, materialDraft_, *parent, readOnly_));
		if (parent->renderState.overridesRenderer) {
			ImGui::BeginDisabled(readOnly_);
			auto queue = resolved.renderState;
			if (materialDraft_.renderState.renderQueue == -1) queue.renderQueue = -1;
			const auto queueEdit = MaterialAssetFields::DrawRenderQueue(queue);
			if (queueEdit.valueChanged) materialDraft_.renderState.renderQueue = queue.renderQueue;
			edit.Merge(queueEdit);
			ImGui::EndDisabled();
		}
	} else if (materialDraft_.parent) {
		ImGui::TextDisabled("Could not load the parent material.");
	} else {
		if (library) {
			ImGui::BeginDisabled(readOnly_);
			const auto shaderEdit = DrawShaderChoice(context, materialDraft_);
			ImGui::EndDisabled();
			edit.Merge(shaderEdit);
			if (shaderEdit.valueChanged) preview_.Invalidate();
		}
		if (materialDraft_.shaderGraph && graphFields_.Refresh(*context.editorContext->assetDatabase, materialDraft_.shaderGraph)) {
			preview_.Invalidate();
		}
		if (!materialDraft_.shaderGraph || graphFields_.IsLoaded()) preview_.Draw(context, materialDraft_);
		if (readOnly_) ImGui::TextWrapped("This engine material can be edited after copying it to GameAssets.");
		if (materialDraft_.shaderGraph) {
			edit.Merge(graphFields_.Draw(context, materialDraft_, readOnly_));
		} else {
			ImGui::BeginDisabled(readOnly_);
			if (materialDraft_.shader && library) {
				const auto* shader = library->LoadShader(materialDraft_.shader);
				if (shader && shader->materialDefinition) edit.Merge(MaterialAssetFields::DrawSurfaceOptions(
					materialDraft_.renderState, shader->materialDefinition->renderState, readOnly_));
			}
			edit.Merge(MaterialAssetFields::Draw(context, materialDraft_));
			ImGui::EndDisabled();
		}

		ImGui::BeginDisabled(readOnly_);
		if (materialDraft_.renderState.overridesRenderer) edit.Merge(MaterialAssetFields::DrawRenderQueue(materialDraft_.renderState));
		edit.Merge(MaterialAssetFields::DrawPaintSettings(context, materialDraft_));
		ImGui::EndDisabled();
	}
	if (readOnly_) return;
	pendingEdit_ |= edit.valueChanged;
	if (edit.editFinished && pendingEdit_) SaveMaterialDraft(context);
	if (edit.valueChanged) {
		preview_.Invalidate();
		if (pendingEdit_ && library) {
			previewLibrary_ = library;
			previewLibraryLifetime_ = library->GetMaterialEditLifetime();
			library->SetMaterialEditPreview(this, materialDraft_);
		}
	}
	if (!diagnostic_.empty()) {
		ImGui::TextWrapped("%s", FormatEditorDiagnostic(diagnostic_).c_str());
		if (ImGui::Button("Retry")) SaveMaterialDraft(context);
		ImGui::SameLine();
		if (ImGui::Button("Reload")) EndEdit();
	}
}

bool Engine::InspectorMaterialSession::LoadMaterialDraft(const EditorPanelContext& context, const AssetMeta& meta) {

	auto& database = *context.editorContext->assetDatabase;
	const auto lifetime = database.GetCacheLifetime().lock();
	const auto revision = database.GetContentRevision(meta.guid);
	if (editingMaterialAsset_ == meta.guid && databaseLifetime_.lock() == lifetime && contentRevision_ == revision) {
		return true;
	}
	EndEdit();
	const AssetID id = meta.guid;
	const auto path = database.ResolveFullPath(id);
	if (!JsonAdapter::TryLoad(path, savedDocument_)) return false;

	auto document = savedDocument_;
	ResolveMaterialPipelineReferences(database, document);
	if (!FromJson(document, materialDraft_)) return false;
	materialDraft_.guid = id;
	if (materialDraft_.name.empty()) materialDraft_.name = path.stem().stem().string();
	if (materialDraft_.shaderGraph && !document.contains("graphOverrides")) {
		ShaderGraphAsset source;
		if (ShaderGraphAssetReferences::LoadSource(materialDraft_.shaderGraph, &database, source)) {
			ShaderGraphParameterDefaults::ImportLegacyOverrides(source, materialDraft_);
		}
	}

	if (context.renderPipeline && (materialDraft_.shader || materialDraft_.shaderGraph)) {
		if (const auto* resolved = context.renderPipeline->GetRenderAssetLibrary().LoadStoredMaterial(id)) materialDraft_ = *resolved;
	}
	editingMaterialAsset_ = id;
	savedFields_ = ToJson(materialDraft_);
	contentRevision_ = database.GetContentRevision(id);
	databaseLifetime_ = database.GetCacheLifetime();
	readOnly_ = !RuntimePaths::CanWritePath(path);
	preview_.Invalidate();
	return true;
}

void Engine::InspectorMaterialSession::SaveMaterialDraft(const EditorPanelContext& context) {

	const auto fields = ToJson(materialDraft_);
	auto after = EditedDocument(savedDocument_, savedFields_, fields);
	if (after.contains("shader")) {
		for (const char* key : {"shaderGraph", "domain", "usage", "passes", "decalGraph", "paintGraph"}) after.erase(key);
	}
	if (after == savedDocument_) {
		ClearMaterialPreview();
		pendingEdit_ = false;
		diagnostic_.clear();
		return;
	}
	auto& database = *context.editorContext->assetDatabase;
	if (!materialDraft_.parent && materialDraft_.shaderGraph && !savedDocument_.contains("graphOverrides")) {
		after["graphOverrides"] = fields["graphOverrides"];
	}
	auto command = std::make_unique<EditAssetDocumentCommand>(AssetType::Material, editingMaterialAsset_, database.GetProjectRoot(),
		savedDocument_, after);
	if (!context.host || !context.host->ExecuteEditorCommand(std::move(command))) {
		pendingEdit_ = true;
		diagnostic_ = "Could not save the material. See the Console for details.";
		return;
	}
	ClearMaterialPreview();
	pendingEdit_ = false;
	diagnostic_.clear();
	savedDocument_ = std::move(after);
	savedFields_ = fields;
	contentRevision_ = database.GetContentRevision(editingMaterialAsset_);
	databaseLifetime_ = database.GetCacheLifetime();
	preview_.Invalidate();
}

void Engine::InspectorMaterialSession::EndEdit() {

	ClearMaterialPreview();
	editingMaterialAsset_ = {};
	pendingEdit_ = false;
	diagnostic_.clear();
}

void Engine::InspectorMaterialSession::ClearMaterialPreview() {

	if (previewLibrary_ && !previewLibraryLifetime_.expired()) {
		previewLibrary_->ClearMaterialEditPreview(this, editingMaterialAsset_);
	}
	previewLibrary_ = nullptr;
	previewLibraryLifetime_.reset();
}
