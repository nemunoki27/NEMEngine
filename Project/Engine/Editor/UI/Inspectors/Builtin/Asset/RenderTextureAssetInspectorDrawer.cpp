#include "RenderTextureAssetInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Foundation/Serialization/StorageFileUtility.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>

// c++
#include <algorithm>
#include <fstream>

void Engine::RenderTextureAssetInspectorDrawer::Load(const EditorPanelContext& context, const AssetMeta& meta) {

	selectedAsset_ = meta.guid;
	loaded_ = false;
	status_.clear();
	try {
		std::ifstream stream(context.editorContext->assetDatabase->ResolveFullPath(meta.guid));
		const auto document = nlohmann::json::parse(stream);
		loaded_ = FromJson(document, saved_);
		if (loaded_) {
			saved_.guid = meta.guid;
			draft_ = saved_;
		}
	} catch (const std::exception&) {
		status_ = "Could not load Render Texture settings.";
	}
}

void Engine::RenderTextureAssetInspectorDrawer::Draw(const EditorPanelContext& context, const AssetMeta& meta) {

	if (selectedAsset_ != meta.guid) {
		Load(context, meta);
	}
	ImGui::SeparatorText("Render Texture Settings");
	ImGui::BeginDisabled(!loaded_);
	int32_t width = static_cast<int32_t>(draft_.width);
	int32_t height = static_cast<int32_t>(draft_.height);
	MyGUI::DragInt("Width", width, { .dragSpeed = 1.0f, .minValue = 1, .maxValue = 16384 });
	MyGUI::DragInt("Height", height, { .dragSpeed = 1.0f, .minValue = 1, .maxValue = 16384 });
	draft_.width = static_cast<uint32_t>(std::clamp(width, 1, 16384));
	draft_.height = static_cast<uint32_t>(std::clamp(height, 1, 16384));
	ImGui::EndDisabled();
	const float buttonWidth = (std::max)(1.0f, (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f);
	ImGui::BeginDisabled(!loaded_ || !HasPendingChanges());
	if (ImGui::Button("Save", ImVec2(buttonWidth, 0.0f))) {
		ApplyPendingChanges(context);
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Reload", ImVec2(buttonWidth, 0.0f))) {
		Load(context, meta);
	}
	if (!status_.empty()) {
		MyGUI::Text("Status", status_);
	}
}

bool Engine::RenderTextureAssetInspectorDrawer::ApplyPendingChanges(const EditorPanelContext& context) {

	if (!loaded_ || !context.editorContext || !context.editorContext->assetDatabase) {
		return false;
	}
	AssetDatabase& database = *context.editorContext->assetDatabase;
	// 完成した設定を保存してから描画cacheを更新する
	if (!StorageFileUtility::WriteBytes(database.ResolveFullPath(selectedAsset_), JsonAdapter::SerializeCanonical(ToJson(draft_), 2))) {
		status_ = "Could not save Render Texture settings.";
		return false;
	}
	database.NotifyContentChanged(selectedAsset_);
	if (context.renderPipeline) {
		context.renderPipeline->ReloadAsset(database, selectedAsset_);
	}
	saved_ = draft_;
	status_ = "Saved";
	return true;
}
