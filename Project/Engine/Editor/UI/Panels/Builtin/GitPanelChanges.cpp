#include "GitPanel.h"
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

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

std::string GitPanel::FilePaths(bool staged, bool all) const {
	std::set<std::string> result;
	for (const auto& file : repo_.changes) {
		if (file.conflict || (staged ? file.index : file.worktree) == '.' || (!all && !selection_.contains(file.path))) continue;
		result.insert(file.path);
		if ((staged ? file.index : file.worktree) == 'R') result.insert(file.previousPath);
	}
	std::string input;
	for (const auto& path : result) { input += path; input.push_back('\0'); }
	return input;
}

GitPanel::Job GitPanel::StageFiles(bool staged, bool all) const {
	auto input = FilePaths(staged, all);
	std::vector<std::string> args{"--literal-pathspecs"};
	if (staged && repo_.head == "(initial)") args.insert(args.end(), {"rm", "--cached", "-f"});
	else if (staged) args.insert(args.end(), {"restore", "--staged"});
	else args.insert(args.end(), {"add", "-A"});
	args.insert(args.end(), {"--pathspec-from-file=-", "--pathspec-file-nul"});
	return [root = repo_.root, args, input = std::move(input)] {
		if (input.empty()) return GitResult{-1, {}, "No matching changes to stage or unstage."};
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
	};
}

void GitPanel::DrawFiles(bool staged) {
	const auto& groups = staged ? repo_.stagedGroups : repo_.workingGroups;
	ImGui::PushID(staged);
	bool open = false;
	if (ImGui::BeginTable("Header", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoPadOuterX)) {
		ImGui::TableSetupColumn("Section", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);
		const auto title = std::string(staged ? "Staged Changes (" : "Changes (") + std::to_string(groups.size()) + ")###Files";
		open = MyGUI::CollapsingHeader(title.c_str(), true);
		ImGui::TableSetColumnIndex(1);
		ImGui::BeginDisabled(groups.empty());
		if (IconButton(staged ? "\xef\x81\xa8" : "\xef\x81\xa7", staged ? "-" : "+", staged ? "Unstage All" : "Stage All"))
			Submit({staged ? "Unstage files" : "Stage files", StageFiles(staged, true), false, true});
		ImGui::EndDisabled();
		ImGui::EndTable();
	}
	if (!open) { ImGui::PopID(); return; }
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
	clipper.Begin(static_cast<int>(list.rows.size()), ImGui::GetFrameHeightWithSpacing());
	while (clipper.Step()) {
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
			const auto [index, kind] = list.rows[row];
			const auto& file = repo_.changes[index];
			const bool group = kind == FileList::RowKind::Group;
			const bool child = kind == FileList::RowKind::Asset || kind == FileList::RowKind::Meta;
			ImGui::PushID(row);
			if (group) {
				const bool expanded = list.expanded.contains(file.path);
				if (ImGui::SmallButton(expanded ? "-" : "+")) {
					if (expanded) list.expanded.erase(file.path); else list.expanded.insert(file.path);
					list.dirty = true;
				}
				ImGui::SameLine();
			}
			if (child) ImGui::Indent();
			const auto code = staged ? file.index : file.worktree;
			const auto slash = file.path.rfind('/');
			std::string name = kind == FileList::RowKind::Asset ? "Asset only" :
				kind == FileList::RowKind::Meta ? ".meta" : file.path.substr(slash + 1);
			if (!child && slash != std::string::npos) name += "   " + file.path.substr(0, slash);
			const float size = ImGui::GetFrameHeight();
			const float width = (std::max)(1.0f, ImGui::GetContentRegionAvail().x - size * 2 - ImGui::GetStyle().ItemSpacing.x * 2);
			const bool selected = stagedSelection_ == staged && selection_.contains(file.path);
			auto select = [&](bool extend) {
				SelectFile(file, staged, extend);
				if (group) {
					if (selection_.contains(file.path)) selection_.insert(file.path + ".meta");
					else selection_.erase(file.path + ".meta");
				}
			};
			if (ImGui::Selectable(name.c_str(), selected, 0, {width, size})) select(ImGui::GetIO().KeyCtrl);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", file.path.c_str());
			ImGui::SameLine();
			ImGui::TextDisabled("%c", code);
			ImGui::SameLine();
			if (IconButton(staged ? "\xef\x81\xa8" : "\xef\x81\xa7", staged ? "-" : "+", staged ? "Unstage" : "Stage")) {
				if (!selected) {
					selection_ = {file.path};
					stagedSelection_ = staged;
					if (group) selection_.insert(file.path + ".meta");
				}
				Submit({staged ? "Unstage file" : "Stage file", StageFiles(staged, false), false, true});
			}
			if (child) ImGui::Unindent();
			ImGui::PopID();
		}
	}
	const bool canAct = staged == stagedSelection_ && !selection_.empty();
	if (!staged && canAct) {
		const bool tracked = std::ranges::none_of(repo_.changes, [&](const auto& file) {
			return file.worktree == '?' && selection_.contains(file.path);
		});
		ImGui::BeginDisabled(!tracked);
		if (ImGui::Button("Discard Changes")) {
			auto input = FilePaths(false, false);
			if (!input.empty()) Submit({"Discard working changes in " + std::to_string(selection_.size()) + " selected file(s)",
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
	if (commit_.empty() && !ImGui::IsItemActive()) {
		const ImVec2 pos = ImGui::GetItemRectMin();
		const ImVec2 padding = ImGui::GetStyle().FramePadding;
		ImGui::GetWindowDrawList()->PushClipRect(pos, ImGui::GetItemRectMax(), true);
		ImGui::GetWindowDrawList()->AddText({pos.x + padding.x, pos.y + padding.y}, ImGui::GetColorU32(ImGuiCol_TextDisabled), "Enter a message");
		ImGui::GetWindowDrawList()->PopClipRect();
	}
	const bool hasStaged = !repo_.stagedGroups.empty();
	const bool all = !hasStaged && !amend_ && !repo_.workingGroups.empty();
	ImGui::BeginDisabled(commit_.find_first_not_of(" \n\t\r") == commit_.npos || !repo_.conflicts.empty() ||
		!repo_.operation.empty() || (!all && !hasStaged && !amend_));
	if (ImGui::Button(amend_ ? "Amend Commit" : all ? "Commit All" : "Commit Staged")) {
		std::vector<std::string> args{"commit", "--file=-"};
		if (amend_) args.emplace_back("--amend");
		Submit({"Commit", [root = repo_.root, args, stage = all ? StageFiles(false, true) : Job{}, message = commit_] {
			if (stage) {
				auto result = stage();
				if (result.exitCode) return result;
			}
			return GitCommand::Run(root, args, message);
		}}, amend_);
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(repo_.head == "(initial)");
	ImGui::Checkbox("Amend", &amend_);
	ImGui::SetItemTooltip("Replace the last commit with this message and any staged changes. Usually used before pushing.");
	ImGui::EndDisabled();
	const bool writable = !context_->IsPlaying();
	auto submit = [this](Job job) { Submit({"Update worktree", std::move(job), true}); };
	if (!repo_.operation.empty()) conflicts_.DrawOperation(repo_.root, repo_.operation, writable, submit);
	if (!repo_.conflicts.empty()) {
		ImGui::SeparatorText("Conflicts");
		for (const auto& path : repo_.conflicts) if (ImGui::Selectable(path.c_str())) conflicts_.Open(repo_.root, path);
		conflicts_.Draw(repo_.root, writable, submit);
	}
	DrawFiles(true);
	DrawFiles(false);
	if (MyGUI::CollapsingHeader("Stashes", false)) {
		tab_ = Tab::Stashes;
		DrawStashes();
		tab_ = Tab::Changes;
	}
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

