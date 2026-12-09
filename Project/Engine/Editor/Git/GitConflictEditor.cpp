#include "GitConflictEditor.h"
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

#include <chrono>
#include <memory>
#include <imgui.h>
#include <imgui_stdlib.h>

namespace {

	using namespace Engine;

	void PreviewText(const char* id, const std::string& text) {
		if (ImGui::BeginChild(id, ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 6),
			ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
			ImGui::TextUnformatted(text.data(), text.data() + text.size());
		}
		ImGui::EndChild();
	}

	void DrawStages(GitConflictDocument& doc) {
		if (!MyGUI::CollapsingHeader("File versions", false)) return;
		const char* names[] = { "Base", "Current", "Incoming" };
		if (ImGui::BeginTabBar("##ConflictVersions")) {
			for (size_t i = 0; i < doc.stages.size(); ++i) {
				if (!ImGui::BeginTabItem(names[i])) continue;
				const auto& stage = doc.stages[i];
				if (stage.objectID.empty()) ImGui::TextDisabled("File absent");
				else if (stage.previewAvailable) PreviewText("##stage", stage.content);
				else ImGui::TextDisabled("Text preview unavailable");
				ImGui::EndTabItem();
			}
			ImGui::EndTabBar();
		}
	}

	bool DrawRegion(GitConflictRegion& region, size_t index) {
		bool changed = false;
		ImGui::PushID(static_cast<int>(index));
		const auto label = "Conflict " + std::to_string(index + 1) + (region.resolved ? " (resolved)" : "") + "###region";
		if (MyGUI::CollapsingHeader(label.c_str(), index == 0)) {
			if (region.hasAncestor && MyGUI::CollapsingHeader("Base", false)) {
				PreviewText("##ancestor", region.ancestor);
			}
			const bool columns = ImGui::GetContentRegionAvail().x >= 28 * ImGui::GetFontSize();
			const bool split = columns && ImGui::BeginTable("Sides", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable);
			for (bool incoming : {true, false}) {
				if (split) ImGui::TableNextColumn();
				const auto& content = incoming ? region.incoming : region.current;
				ImGui::TextUnformatted(incoming ? "Incoming" : "Current");
				PreviewText(incoming ? "##theirs" : "##ours", content);
				if (ImGui::Button(incoming ? "Use Incoming" : "Use Current")) {
					region.result = content;
					changed = true;
					region.resolved = true;
				}
			}
			if (split) ImGui::EndTable();
			ImGui::TextUnformatted("Result");
			if (ImGui::InputTextMultiline("##result", &region.result, ImVec2(-1, ImGui::GetTextLineHeightWithSpacing() * 5),
				ImGuiInputTextFlags_AllowTabInput)) {
				changed = true;
				region.resolved = true;
			}
		}
		ImGui::PopID();
		return changed;
	}
}

void Engine::GitConflictEditor::Open(const std::filesystem::path& repository, const std::string& path) {
	if (resolved_ && resolved_->load()) {
		Load(repository, path);
		return;
	}
	if (repository_ == repository && path_ == path && document_ && document_->error.empty()) return;
	if (edited_ && repository_ == repository) {
		nextPath_ = path;
		return;
	}
	Load(repository, path);
}

void Engine::GitConflictEditor::Load(const std::filesystem::path& repository, const std::string& path) {
	repository_ = repository;
	path_ = path;
	nextPath_.clear();
	edited_ = false;
	resolved_.reset();
	document_.reset();
	if (!loading_.valid()) {
		loading_ = std::async(std::launch::async, GitConflictDocument::Load, repository, path);
	}
}

void Engine::GitConflictEditor::RequestResolution(GitConflictResolution resolution) {
	pending_ = resolution;
	ImGui::OpenPopup("Resolve file");
}

void Engine::GitConflictEditor::Draw(const std::filesystem::path& repository, bool writesAllowed, const Submit& submit) {
	if (repository != repository_ || path_.empty()) return;
	if (resolved_ && resolved_->load()) {
		document_.reset();
		path_.clear();
		edited_ = false;
		return;
	}
	if (loading_.valid()) {
		if (loading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
			ImGui::TextDisabled("Loading conflict...");
			return;
		}
		auto loaded = loading_.get();
		if (loaded.repository != repository_ || loaded.path != path_) {
			Load(repository_, path_);
			return;
		}
		document_ = std::move(loaded);
	}
	if (!document_) return;
	ImGui::PushID("GitConflictEditor");
	if (!nextPath_.empty()) ImGui::OpenPopup("Discard resolution edits?");
	if (ImGui::BeginPopupModal("Discard resolution edits?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::TextWrapped("Discard the unsaved resolution for %s?", path_.c_str());
		if (ImGui::Button("Discard")) {
			auto next = std::move(nextPath_);
			Load(repository_, next);
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Keep Editing")) {
			nextPath_.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	if (!document_) { ImGui::PopID(); return; }
	auto& doc = *document_;
	ImGui::SeparatorText("Resolve Conflict");
	ImGui::TextWrapped("%s", doc.path.c_str());
	if (!doc.error.empty()) {
		ImGui::TextWrapped("%s", doc.error.c_str());
		if (ImGui::Button("Reload")) Load(repository_, path_);
		ImGui::PopID();
		return;
	}
	if (ImGui::SmallButton("Reload Working File")) {
		if (edited_) nextPath_ = path_;
		else Load(repository_, path_);
		ImGui::PopID();
		return;
	}
	if (!doc.currentLabel.empty()) ImGui::TextWrapped("Current: %s", doc.currentLabel.c_str());
	if (!doc.incomingLabel.empty()) ImGui::TextWrapped("Incoming: %s", doc.incomingLabel.c_str());
	DrawStages(doc);
	ImGui::BeginDisabled(!writesAllowed);
	if (ImGui::Button(doc.stages[1].objectID.empty() ? "Use Current (Delete)" : "Use Current File")) {
		RequestResolution(GitConflictResolution::Current);
	}
	ImGui::SameLine();
	if (ImGui::Button(doc.stages[2].objectID.empty() ? "Use Incoming (Delete)" : "Use Incoming File")) {
		RequestResolution(GitConflictResolution::Incoming);
	}
	ImGui::EndDisabled();

	bool complete = true;
	if (doc.editable) {
		if (doc.regions.empty()) {
			if (doc.malformed) ImGui::TextWrapped("Review incomplete conflict markers before staging.");
			ImGui::TextUnformatted("Working file");
			edited_ |= ImGui::InputTextMultiline("##working", &doc.tail, ImVec2(-1, ImGui::GetTextLineHeightWithSpacing() * 9),
				ImGuiInputTextFlags_AllowTabInput);
		} else {
			for (size_t i = 0; i < doc.regions.size(); ++i) {
				edited_ |= DrawRegion(doc.regions[i], i);
				complete &= doc.regions[i].resolved;
			}
		}
	}
	ImGui::BeginDisabled(!writesAllowed || !complete);
	if (ImGui::Button(doc.editable ? "Save and Stage Resolution" : "Stage Working File")) {
		RequestResolution(doc.editable ? GitConflictResolution::Edited : GitConflictResolution::WorkingFile);
	}
	ImGui::EndDisabled();
	if (ImGui::BeginPopupModal("Resolve file", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		const char* action = "Keep and stage the working file";
		if (pending_ == GitConflictResolution::Edited) action = "Save and stage the edited result";
		else if (pending_ == GitConflictResolution::Current) {
			action = doc.stages[1].objectID.empty() ? "Delete the file and stage its removal" : "Replace the file with Current and stage it";
		} else if (pending_ == GitConflictResolution::Incoming) {
			action = doc.stages[2].objectID.empty() ? "Delete the file and stage its removal" : "Replace the file with Incoming and stage it";
		}
		ImGui::Text("%s?", action);
		ImGui::TextWrapped("%s", path_.c_str());
		ImGui::BeginDisabled(!writesAllowed);
		if (ImGui::Button("Apply")) {
			auto selected = std::make_shared<GitConflictDocument>(*document_);
			resolved_ = std::make_shared<std::atomic_bool>(false);
			submit([selected, resolution = pending_, resolved = resolved_] {
				auto result = selected->Resolve(resolution);
				resolved->store(result.exitCode == 0);
				return result;
			});
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	ImGui::PopID();
}

void Engine::GitConflictEditor::DrawOperation(const std::filesystem::path& repository, const std::string& operation,
	bool writesAllowed, const Submit& submit) {
	if (operation != "merge" && operation != "rebase" && operation != "cherry-pick" && operation != "revert") return;
	ImGui::PushID(operation.c_str());
	ImGui::Text("%s in progress", operation.c_str());
	ImGui::BeginDisabled(!writesAllowed);
	if (ImGui::Button("Continue")) {
		submit([repository, operation] {
			return GitCommand::Run(repository, { "-c", "core.editor=true", operation, "--continue" });
		});
	}
	ImGui::SameLine();
	if (ImGui::Button("Abort...")) ImGui::OpenPopup("Abort operation");
	ImGui::EndDisabled();
	if (ImGui::BeginPopupModal("Abort operation", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::Text("Abort the current %s and discard its conflict resolutions?", operation.c_str());
		ImGui::BeginDisabled(!writesAllowed);
		if (ImGui::Button("Abort")) {
			submit([repository, operation] { return GitCommand::Run(repository, { operation, "--abort" }); });
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	ImGui::PopID();
}
