#include "TagManagerTool.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/Settings/ProjectTagSettings.h>
#include <Engine/Editor/Settings/ProjectRenderingLayerSettings.h>
#include <Engine/Editor/Settings/ProjectSettingsOperations.h>
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <Engine/Core/Rendering/Renderer/Queues/RenderQueue.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

// c++
#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

void Engine::TagManagerTool::OpenEditorTool() {

	openWindow_ = true;
}

void Engine::TagManagerTool::DrawEditorTool(const EditorToolContext& context) {

	if (openWindow_) {
		DrawWindow(context);
	}
}

void Engine::TagManagerTool::DrawWindow(const EditorToolContext& context) {

	if (!Engine::EditorWindowPresentation::Begin(MakeWindowName("タグ・描画レイヤー").c_str(), &openWindow_)) {
		ImGui::End();
		return;
	}

	ImGui::TextWrapped("Gameplay Tags");
	ImGui::Separator();

	// 保存は明示操作で行い、編集済み状態はdirtyで知らせる
	const float buttonWidth = MyGUI::CalcEqualItemWidth(2);
	if (ImGui::Button("Save", ImVec2(buttonWidth, 0.0f))) {
		context.panelContext->tagSettings->Save();
	}
	ImGui::SameLine();
	if (ImGui::Button("Reload", ImVec2(buttonWidth, 0.0f))) {
		context.panelContext->tagSettings->Reload();
	}
	if (context.panelContext->tagSettings->IsDirty()) {
		ImGui::TextColored(Engine::EditorPalette::Get("Panels.warning"), "Unsaved changes");
	}

	// 新規タグ追加、入力が有効なときだけ追加できる
	ImGui::SetNextItemWidth(220.0f);
	ImGui::InputTextWithHint("##AddTag", "New Tag Name", addBuffer_, sizeof(addBuffer_));
	ImGui::SameLine();
	const bool canAdd = context.panelContext->tagSettings->IsValidNewTag(addBuffer_);
	ImGui::BeginDisabled(!canAdd);
	if (ImGui::Button("Add")) {
		if (context.panelContext->tagSettings->AddTag(addBuffer_)) {
			addBuffer_[0] = '\0';
		}
	}
	ImGui::EndDisabled();

	ImGui::Separator();

	// 編集中にg_tagsが変化してもよいように一覧は複製して走査する
	const std::vector<std::string> tags = context.panelContext->tagSettings->GetTags();
	const bool canEditScene = context.CanEditScene();

	const ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg
		| ImGuiTableFlags_SizingStretchProp;
	if (ImGui::BeginTable("##TagTable", 2, tableFlags)) {

		ImGui::TableSetupColumn("Tags", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Controls", ImGuiTableColumnFlags_WidthFixed, 180.0f);
		ImGui::TableHeadersRow();

		for (int32_t i = 0; i < static_cast<int32_t>(tags.size()); ++i) {

			const std::string& tag = tags[i];
			// Untaggedは予約タグなので削除リネーム不可
			const bool reserved = tag == "Untagged";

			ImGui::TableNextRow();
			ImGui::PushID(i);

			ImGui::TableSetColumnIndex(0);
			if (renamingTag_ == tag) {

				// リネーム入力中、確定で付け替えコマンドを発行する
				ImGui::SetNextItemWidth(-FLT_MIN);
				const bool committed = ImGui::InputText("##RenameTag", renameBuffer_, sizeof(renameBuffer_),
					ImGuiInputTextFlags_EnterReturnsTrue);
				if (committed) {
					if (context.panelContext->tagSettings->IsValidNewTag(renameBuffer_) &&
						ProjectSettingsOperations::RemapTags(context, tag, renameBuffer_)) {

						context.panelContext->tagSettings->RenameTag(tag, renameBuffer_);
					}
					renamingTag_.clear();
				}
			} else {
				ImGui::TextUnformatted(tag.c_str());
			}

			ImGui::TableSetColumnIndex(1);
			if (renamingTag_ == tag) {

				if (ImGui::SmallButton("Confirm")) {
					if (context.panelContext->tagSettings->IsValidNewTag(renameBuffer_) &&
						ProjectSettingsOperations::RemapTags(context, tag, renameBuffer_)) {

						context.panelContext->tagSettings->RenameTag(tag, renameBuffer_);
					}
					renamingTag_.clear();
				}
				ImGui::SameLine();
				if (ImGui::SmallButton("Cancel")) {
					renamingTag_.clear();
				}
			} else {

				// 予約タグや編集不可状態では操作させない
				ImGui::BeginDisabled(reserved || !canEditScene);
				if (ImGui::SmallButton("Rename")) {
					renamingTag_ = tag;
					std::snprintf(renameBuffer_, sizeof(renameBuffer_), "%s", tag.c_str());
				}
				ImGui::SameLine();
				if (ImGui::SmallButton("Delete")) {
					// 使用中のエンティティはUntaggedへ戻す
					if (ProjectSettingsOperations::RemapTags(context, tag, "Untagged")) {
						context.panelContext->tagSettings->RemoveTag(tag);
					}
				}
				ImGui::EndDisabled();
			}

			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	if (!canEditScene) {
		ImGui::TextDisabled("Stop playback before renaming or deleting.");
	}

	ImGui::Separator();
	if (ImGui::CollapsingHeader("Rendering Layers")) {
		const float layerButtonWidth = MyGUI::CalcEqualItemWidth(2);
		if (ImGui::Button("Save##RenderingLayer", ImVec2(layerButtonWidth, 0.0f))) {
			context.panelContext->renderingLayerSettings->Save();
		}
		ImGui::SameLine();
		if (ImGui::Button("Reload##RenderingLayer", ImVec2(layerButtonWidth, 0.0f))) {
			context.panelContext->renderingLayerSettings->Reload();
		}
		if (context.panelContext->renderingLayerSettings->IsDirty()) {
			ImGui::TextColored(Engine::EditorPalette::Get("Panels.warning"),
				"Unsaved changes");
		}

		ImGui::SetNextItemWidth(220.0f);
		ImGui::InputTextWithHint("##AddRenderingLayer",
			"New Rendering Layer Name", addRenderingLayerBuffer_,
			sizeof(addRenderingLayerBuffer_));
		ImGui::SameLine();
		const bool canAddLayer =
			context.panelContext->renderingLayerSettings->IsValidNewLayer(
				addRenderingLayerBuffer_);
		ImGui::BeginDisabled(!canAddLayer);
		if (ImGui::Button("Add##RenderingLayer")) {
			if (context.panelContext->renderingLayerSettings->AddLayer(
				addRenderingLayerBuffer_)) {

				addRenderingLayerBuffer_[0] = '\0';
			}
		}
		ImGui::EndDisabled();

		const auto& layerNames = context.panelContext->renderingLayerSettings->GetNames();
		for (uint32_t index = 0u;
			index < ProjectRenderingLayerSettings::kLayerCount; ++index) {

			if (layerNames[index].empty()) {
				continue;
			}
			char nameBuffer[128]{};
			std::snprintf(nameBuffer, sizeof(nameBuffer), "%s",
				layerNames[index].c_str());
			ImGui::PushID(static_cast<int>(index));
			ImGui::Text("%u", index);
			ImGui::SameLine();
			const float deleteButtonWidth = 56.0f;
			ImGui::SetNextItemWidth(index == 0u ? -FLT_MIN :
				ImGui::GetContentRegionAvail().x - deleteButtonWidth);
			ImGui::BeginDisabled(index == 0u);
			if (ImGui::InputText("##LayerName", nameBuffer,
				sizeof(nameBuffer)) &&
				context.panelContext->renderingLayerSettings->SetName(index, nameBuffer)) {
			}
			ImGui::EndDisabled();
			if (index != 0u) {
				ImGui::SameLine();
				if (ImGui::Button("Delete", ImVec2(deleteButtonWidth, 0.0f)) &&
					ProjectSettingsOperations::ClearRenderingLayer(context, index)) {

					context.panelContext->renderingLayerSettings->RemoveLayer(index);
				}
			}
			ImGui::PopID();
		}
	}


	if (ImGui::CollapsingHeader("Sorting Layers")) {
		const auto current = SortingLayers::GetEntries();
		std::vector<SortingLayerEntry> layers(current.begin(), current.end());
		const auto uniqueName = [&](const char* name, int32_t id) {
			return name[0] != '\0' && std::ranges::none_of(layers, [&](const SortingLayerEntry& layer) {
				return layer.id != id && layer.name == name;
			});
		};
		bool changed = false;
		ImGui::BeginDisabled(!canEditScene);
		ImGui::SetNextItemWidth(220.0f);
		ImGui::InputTextWithHint("##SortingLayer", "New Layer Name", addSortingLayerBuffer_, sizeof(addSortingLayerBuffer_));
		ImGui::SameLine();
		const bool canAddSortingLayer = uniqueName(addSortingLayerBuffer_, -1);
		ImGui::BeginDisabled(!canAddSortingLayer);
		if (ImGui::Button("Add##SortingLayer")) {
			layers.push_back({ SortingLayers::GetNextID(), addSortingLayerBuffer_ });
			changed = true;
		}
		ImGui::EndDisabled();
		for (size_t index = 0; !changed && index < layers.size(); ++index) {
			auto& layer = layers[index];
			ImGui::PushID(layer.id);
			char name[128]{};
			std::snprintf(name, sizeof(name), "%s", layer.name.c_str());
			ImGui::BeginDisabled(layer.id == 0);
			ImGui::SetNextItemWidth(180.0f);
			if (ImGui::InputText("##Name", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue) &&
				uniqueName(name, layer.id)) {
				layer.name = name;
				changed = true;
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled(index == 0);
			if (ImGui::SmallButton("Move Up")) {
				std::swap(layers[index], layers[index - 1]);
				changed = true;
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled(index + 1 == layers.size());
			if (ImGui::SmallButton("Move Down")) {
				std::swap(layers[index], layers[index + 1]);
				changed = true;
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled(layer.id == 0);
			if (ImGui::SmallButton("Delete")) {
				layers.erase(layers.begin() + index);
				changed = true;
			}
			ImGui::EndDisabled();
			ImGui::PopID();
		}
		ImGui::EndDisabled();
		if (changed && SortingLayers::Save(layers)) {
			addSortingLayerBuffer_[0] = '\0';
			if (auto* world = context.panelContext->GetWorld()) world->MarkRenderDataModified();
		}
	}

	ImGui::End();
}
