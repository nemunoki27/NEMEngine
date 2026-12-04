#include "FoliageAssetInspectorDrawer.h"

#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Editor/Commands/Assets/EditAssetDocumentCommand.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>

#include <algorithm>

using namespace Engine;

void FoliageAssetInspectorDrawer::Draw(const EditorPanelContext& context, const AssetMeta& meta) {

	auto& database = *context.editorContext->assetDatabase;
	const auto revision = database.GetContentRevision(meta.guid);
	if (selected_ != meta.guid || projectRoot_ != database.GetProjectRoot() ||
		(!HasPendingChanges() && (contentRevision_ != revision || databaseLifetime_.lock() != database.GetCacheLifetime().lock()))) {
		projectRoot_ = database.GetProjectRoot();
		layoutModel_ = {};
		layout_.clear();
		databaseLifetime_ = database.GetCacheLifetime();
		contentRevision_ = revision;
		selected_ = meta.guid;
		loaded_ = JsonFile::TryLoad(database.ResolveFullPath(selected_), sourceDocument_) && FromJson(sourceDocument_, saved_);
		draft_ = saved_;
		status_ = loaded_ ? "" : "Could not load the foliage asset.";
	}
	ImGui::BeginDisabled(!loaded_);

	ImGui::Separator();

	if (MyGUI::AssetReferenceField("Mesh", draft_.model, &database, {AssetType::Mesh}).valueChanged) {
		draft_.subMeshes.clear();
	}
	AssetEditSetting materialField{};
	materialField.defaultAssetID = InspectorDrawerCommon::ResolveDefaultMaterial(context, DefaultMaterialSlot::Mesh);
	MyGUI::AssetReferenceField("Material", draft_.material, &database, {AssetType::Material}, materialField);
	MyGUI::EnumCombo("Type", draft_.kind);
	MyGUI::DragFloat("Root Anchor Fraction", draft_.rootFraction, { .dragSpeed = 0.01f, .minValue = 0, .maxValue = 0.99f });
	MyGUI::DragFloat("Stiffness", draft_.stiffness, { .dragSpeed = 0.01f, .minValue = 0.01f, .maxValue = 100 });
	MyGUI::DragFloat("Wind Strength", draft_.windStrength, { .dragSpeed = 0.01f, .minValue = 0, .maxValue = 100 });
	MyGUI::DragFloat("Leaf Sway", draft_.flutterStrength, { .dragSpeed = 0.01f, .minValue = 0, .maxValue = 100 });
	MyGUI::DragFloat("Recovery Speed", draft_.recoverySpeed, { .dragSpeed = 0.1f, .minValue = 0.01f, .maxValue = 100 });
	MyGUI::DragFloat("Falloff", draft_.damping, { .dragSpeed = 0.01f, .minValue = 0, .maxValue = 1 });
	MyGUI::Checkbox("Use Vertex Color Mask", draft_.useVertexMask);
	if (MyGUI::CollapsingHeader("Submesh Settings", false)) {
		ImGui::Indent();
		DrawSubMeshes(database, draft_.material ? draft_.material : materialField.defaultAssetID);
		ImGui::Unindent();
	}
	ImGui::BeginDisabled(!HasPendingChanges());
	if (ImGui::Button("Save and Apply", { -1, 0 })) ApplyPendingChanges(context);
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	if (ImGui::Button("Reload", { -1, 0 })) selected_ = {};
	if (!status_.empty()) MyGUI::Text("Status", status_);
}

void FoliageAssetInspectorDrawer::DrawSubMeshes(AssetDatabase& database, AssetID inheritedMaterial) {

	if (!draft_.model) return;
	const auto revision = database.GetContentRevision(draft_.model);
	if (layoutModel_ != draft_.model || layoutRevision_ != revision || layoutStructureRevision_ != database.GetStructureRevision()) {
		MeshSubMeshAuthoring::TryBuildLayout(&database, draft_.model, layout_);
		layoutModel_ = draft_.model;
		layoutRevision_ = revision;
		layoutStructureRevision_ = database.GetStructureRevision();
	}
	if (layout_.empty()) {
		MyGUI::Text("Could not load submesh information.");
		return;
	}

	AssetEditSetting field{};
	field.defaultAssetID = inheritedMaterial;
	for (const auto& item : layout_) {
		const uint32_t index = item.sourceSubMeshIndex;
		ImGui::PushID(static_cast<int>(index));
		if (MyGUI::CollapsingHeader(item.name.c_str(), false)) {
			auto part = std::ranges::find(draft_.subMeshes, index, &FoliageSubMesh::index);
			FoliageSubMesh edit{index, ResolveFoliageRole(draft_, index)};
			if (part != draft_.subMeshes.end()) edit = *part;
			const auto material = MyGUI::AssetReferenceField("Material", edit.material, &database, {AssetType::Material}, field);
			const bool roleChanged = MyGUI::EnumCombo("Role", edit.role).valueChanged;
			if (material.valueChanged || roleChanged) {
				if (part != draft_.subMeshes.end()) *part = edit;
				else draft_.subMeshes.push_back(edit);
			}
		}
		ImGui::PopID();
	}
}

bool FoliageAssetInspectorDrawer::ApplyPendingChanges(const EditorPanelContext& context) {

	if (!loaded_ || !context.host) return false;
	auto& database = *context.editorContext->assetDatabase;
	auto document = sourceDocument_;
	document.update(ToJson(draft_));
	auto command = std::make_unique<EditAssetDocumentCommand>(
		AssetType::Foliage, selected_, database.GetProjectRoot(), sourceDocument_, document);
	if (!context.host->ExecuteEditorCommand(std::move(command))) {
		status_ = "Could not save the foliage asset. See the Console for details.";
		return false;
	}
	saved_ = draft_;
	sourceDocument_ = std::move(document);
	databaseLifetime_ = database.GetCacheLifetime();
	contentRevision_ = database.GetContentRevision(selected_);
	status_ = "Saved";
	return true;
}
