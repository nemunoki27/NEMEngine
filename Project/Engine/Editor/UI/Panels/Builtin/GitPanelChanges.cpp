#include "GitPanel.h"

#include <Engine/Editor/Git/GitWorkspaceGuard.h>

#include <algorithm>
#include <sstream>
#include <imgui_stdlib.h>

using namespace Engine;

void GitPanel::SelectFile(const GitFileChange& change, bool staged, bool extend) {
	if (job_.valid()) return;
	if (!extend || staged != stagedSelection_) selection_.clear();
	stagedSelection_ = staged;
	if (selection_.contains(change.path)) selection_.erase(change.path);
	else selection_.insert(change.path);
	currentFile_ = change;
	auto diff = std::make_shared<GitFileDiff>();
	Start([root = repo_.root, change, staged, diff] { return diff->Read(root, change, staged); },
		[this, diff, revision = viewRevision_](GitResult result) {
			if (viewRevision_ != revision) return;
			if (result.exitCode == 0) diff_ = diff;
			else { diff_ = {}; message_ = std::move(result.error); }
		}, "Reading diff");
}

void GitPanel::DrawFiles(bool staged) {
	if (!ImGui::CollapsingHeader(staged ? "Staged Changes" : "Changes", ImGuiTreeNodeFlags_DefaultOpen)) return;
	ImGui::PushID(staged);
	auto& list = staged ? stagedFiles_ : workingFiles_;
	if (list.dirty) {
		list.dirty = false;
		list.rows.clear();
		for (const auto& group : staged ? repo_.stagedGroups : repo_.workingGroups) {
			if (group.meta == std::string::npos) list.rows.emplace_back(group.file, FileList::RowKind::File);
			else {
				list.rows.emplace_back(group.file, FileList::RowKind::Group);
				if (list.expanded.contains(repo_.changes[group.file].path)) {
					list.rows.emplace_back(group.file, FileList::RowKind::Asset);
					list.rows.emplace_back(group.meta, FileList::RowKind::Meta);
				}
			}
		}
	}
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(list.rows.size()));
	while (clipper.Step()) {
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
			const auto [index, kind] = list.rows[row];
			const auto& file = repo_.changes[index];
			const bool group = kind == FileList::RowKind::Group;
			const bool child = kind == FileList::RowKind::Asset || kind == FileList::RowKind::Meta;
			ImGui::PushID(row);
			if (group) {
				const bool open = list.expanded.contains(file.path);
				if (ImGui::SmallButton(open ? "-" : "+")) {
					if (open) list.expanded.erase(file.path); else list.expanded.insert(file.path);
					list.dirty = true;
				}
				ImGui::SameLine();
			}
			if (child) ImGui::Indent();
			const auto code = staged ? file.index : file.worktree;
			const std::string name = kind == FileList::RowKind::Asset ? "Asset only" :
				kind == FileList::RowKind::Meta ? ".meta" : file.path;
			std::string label = std::string(1, code) + "  " + name;
			if (!file.previousPath.empty()) label += "  (from " + file.previousPath + ")";
			if (ImGui::Selectable(label.c_str(), stagedSelection_ == staged && selection_.contains(file.path))) {
				SelectFile(file, staged, ImGui::GetIO().KeyCtrl);
				if (group) {
					if (selection_.contains(file.path)) selection_.insert(file.path + ".meta");
					else selection_.erase(file.path + ".meta");
				}
			}
			if (child) ImGui::Unindent();
			ImGui::PopID();
		}
	}
	const bool canAct = staged == stagedSelection_ && !selection_.empty();
	auto pathsFor = [&](bool all) {
		std::set<std::string> result;
		for (const auto& file : repo_.changes) {
			if (file.conflict || (staged ? file.index : file.worktree) == '.' || (!all && !selection_.contains(file.path))) continue;
			result.insert(file.path);
			if ((staged ? file.index : file.worktree) == 'R') result.insert(file.previousPath);
		}
		std::string input;
		for (const auto& path : result) { input += path; input.push_back('\0'); }
		return input;
	};
	auto stage = [&](bool all) {
		auto input = pathsFor(all);
		if (input.empty()) return;
		std::vector<std::string> args{"--literal-pathspecs"};
		if (staged && repo_.head == "(initial)") args.insert(args.end(), {"rm", "--cached", "-f"});
		else if (staged) args.insert(args.end(), {"restore", "--staged"});
		else args.insert(args.end(), {"add", "-A"});
		args.insert(args.end(), {"--pathspec-from-file=-", "--pathspec-file-nul"});
		Submit({staged ? "Unstage files" : "Stage files", [root = repo_.root, args, input = std::move(input)] {
			auto unmerged = GitCommand::Run(root, {"diff", "--name-only", "--diff-filter=U", "-z", "--"});
			if (unmerged.exitCode != 0) return unmerged;
			if (!unmerged.output.empty()) {
				std::set<std::string> conflicts;
				std::istringstream unresolved(std::move(unmerged.output)), selected(input);
				std::string path;
				while (std::getline(unresolved, path, '\0')) conflicts.insert(path);
				while (std::getline(selected, path, '\0')) {
					if (conflicts.contains(path)) return GitResult{-1, {}, "A selected file has an unresolved conflict. Review it in Changes."};
				}
			}
			return GitCommand::Run(root, args, input);
		}});
	};
	ImGui::BeginDisabled(!canAct);
	if (ImGui::Button(staged ? "Unstage Selected" : "Stage Selected")) stage(false);
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(list.rows.empty());
	if (ImGui::Button(staged ? "Unstage All" : "Stage All")) stage(true);
	ImGui::EndDisabled();
	if (!staged) {
		ImGui::SameLine();
		const bool tracked = canAct && std::ranges::none_of(repo_.changes, [&](const auto& file) {
			return file.worktree == '?' && selection_.contains(file.path);
		});
		ImGui::BeginDisabled(!tracked);
		if (ImGui::Button("Discard Changes")) {
			auto input = pathsFor(false);
			Submit({"Discard working changes in " + std::to_string(selection_.size()) + " selected file(s)",
				[root = repo_.root, input] {
					return GitCommand::Run(root, {"--literal-pathspecs", "restore", "--worktree",
						"--pathspec-from-file=-", "--pathspec-file-nul"}, input);
				}, true}, true);
		}
		ImGui::EndDisabled();
	}
	ImGui::PopID();
}

void GitPanel::DrawChanges() {
	ImGui::InputTextMultiline("##Message", &commit_, ImVec2(-1, ImGui::GetTextLineHeightWithSpacing() * 3));
	ImGui::Checkbox("Amend last commit", &amend_);
	ImGui::SameLine();
	ImGui::BeginDisabled(commit_.find_first_not_of(" \n\t\r") == commit_.npos || !repo_.conflicts.empty() || !repo_.operation.empty());
	if (ImGui::Button("Commit")) {
		std::vector<std::string> args{"commit", "--file=-"};
		if (amend_) args.emplace_back("--amend");
		Submit({"Commit", [root = repo_.root, args, message = commit_] {
			return GitCommand::Run(root, args, message);
		}}, amend_);
	}
	ImGui::EndDisabled();
	const bool writable = !context_->IsPlaying();
	auto submit = [this](Job job) { Submit({"Update worktree", std::move(job), true}); };
	if (!repo_.operation.empty()) conflicts_.DrawOperation(repo_.root, repo_.operation, writable, submit);
	if (!repo_.conflicts.empty()) {
		ImGui::SeparatorText("Conflicts");
		for (const auto& path : repo_.conflicts) if (ImGui::Selectable(path.c_str())) conflicts_.Open(repo_.root, path);
		conflicts_.Draw(repo_.root, writable, submit);
	}
	DrawFiles(false);
	DrawFiles(true);
	if (!diff_) return;
	ImGui::SeparatorText(diff_->staged ? "Staged Diff" : "Working Diff");
	ImGui::TextWrapped("%s", diff_->path.c_str());
	ImGui::BeginChild("##Patch", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 16), ImGuiChildFlags_Borders,
		ImGuiWindowFlags_HorizontalScrollbar);
	if (diff_->text.empty()) ImGui::TextDisabled("No textual changes.");
	else DrawTextLines(diff_->text, diff_->lines, [this](size_t offset) {
		const auto hunk = std::lower_bound(diff_->hunks.begin(), diff_->hunks.end(), offset);
		if (hunk == diff_->hunks.end() || *hunk != offset) return;
		const auto index = static_cast<size_t>(hunk - diff_->hunks.begin());
		ImGui::PushID(static_cast<int>(index));
		if (ImGui::SmallButton(diff_->staged ? "Unstage Hunk" : "Stage Hunk")) {
			Submit({"Apply selected hunk", [root = repo_.root, diff = diff_, file = currentFile_, index] {
				return diff->ApplyHunk(root, file, index);
			}});
		}
		ImGui::PopID();
		ImGui::SameLine();
	});
	ImGui::EndChild();
}

