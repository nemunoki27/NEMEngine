#include "GitPanel.h"

#include <algorithm>
#include <sstream>
#include <imgui_stdlib.h>

using namespace Engine;

namespace {

	bool ValidArgument(const std::string& text) {
		return !text.empty() && text.front() != '-' && text.find_first_of("\r\n") == text.npos;
	}

}

void GitPanel::DrawTextLines(const std::string& content, const std::vector<size_t>& lines,
	const std::function<void(size_t)>& drawAction) {
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(lines.size()), ImGui::GetTextLineHeightWithSpacing());
	while (clipper.Step()) {
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
			const size_t begin = lines[row];
			size_t end = row + 1 < static_cast<int>(lines.size()) ? lines[row + 1] : content.size();
			while (end > begin && (content[end - 1] == '\n' || content[end - 1] == '\r')) --end;
			if (drawAction) drawAction(begin);
			ImGui::TextUnformatted(content.data() + begin, content.data() + end);
		}
	}
}

void GitPanel::DrawDetails() {
	if (details_.empty() || detailsTab_ != tab_) return;
	ImGui::SeparatorText("Details");
	ImGui::BeginChild("##Details", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 16),
		ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
	DrawTextLines(details_, detailLines_);
	ImGui::EndChild();
}

void GitPanel::SwitchBranch(const GitBranch& branch) {
	if (!branch.remote && branch.name == repo_.branch) return;
	std::vector<std::string> args{"switch"};
	if (branch.remote) args.emplace_back("--track");
	args.emplace_back(branch.remote ? "refs/remotes/" + branch.name : branch.name);
	Command("Switch from " + repo_.branch + " to " + branch.name, std::move(args), true);
}

void GitPanel::DrawBranches() {
	ImGui::InputTextWithHint("##BranchSearch", "Search branches...", &branchSearch_);
	ImGui::BeginChild("##Branches", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 10), ImGuiChildFlags_Borders);
	for (const auto& branch : repo_.branches) {
		if (branch.name.find(branchSearch_) == branch.name.npos) continue;
		const auto ref = (branch.remote ? "refs/remotes/" : "refs/heads/") + branch.name;
		const std::string label = (branch.name == repo_.branch && !branch.remote ? "* " : "") + branch.name;
		ImGui::PushID(ref.c_str());
		if (ImGui::Selectable(label.c_str(), branchRef_ == ref)) { branchRef_ = ref; details_.clear(); }
		ImGui::PopID();
	}
	ImGui::EndChild();
	const bool local = branchRef_.starts_with("refs/heads/");
	const auto selected = branchRef_.substr(local ? 11 : branchRef_.starts_with("refs/remotes/") ? 13 : 0);
	const bool isCurrent = local && selected == repo_.branch;
	const bool exists = std::ranges::any_of(repo_.branches, [&](const GitBranch& branch) {
		return branch.name == selected && branch.remote != local;
	});
	ImGui::InputTextWithHint("##NewBranch", "New branch name...", &branchName_);
	ImGui::BeginDisabled(!ValidArgument(branchName_));
	if (ImGui::Button("Create Branch")) {
		Command("Create branch " + branchName_, {"branch", "--", branchName_, exists ? branchRef_ : "HEAD"});
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(!exists || !local || !ValidArgument(branchName_));
	if (ImGui::Button("Rename")) Command("Rename " + selected + " to " + branchName_,
		{"branch", "-m", "--", selected, branchName_}, false, true);
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(!exists || !local || isCurrent);
	if (ImGui::Button("Delete Branch")) Command("Delete branch " + selected, {"branch", "-d", "--", selected}, false, true);
	ImGui::EndDisabled();
	ImGui::BeginDisabled(!exists || isCurrent);
	if (ImGui::Button("Switch")) SwitchBranch({selected, !local});
	ImGui::SameLine();
	if (ImGui::Button("Compare")) ReadText("Compare with " + selected, {"diff", "--no-ext-diff", "--no-textconv", "--stat", "--patch", "HEAD", branchRef_, "--"});
	ImGui::SameLine();
	if (ImGui::Button("Merge")) Command("Merge " + selected + " into " + repo_.branch,
		{"merge", "--no-edit", branchRef_}, true, true);
	ImGui::SameLine();
	if (ImGui::Button("Rebase")) Command("Rebase " + repo_.branch + " onto " + selected,
		{"rebase", branchRef_}, true, true);
	ImGui::EndDisabled();

	if (ImGui::CollapsingHeader("Remotes and Upstream")) {
		for (const auto& remote : repo_.remotes) if (ImGui::Selectable(remote.c_str(), remote == remoteName_)) remoteName_ = remote;
		ImGui::InputText("Remote Name", &remoteName_);
		ImGui::InputText("Remote URL", &remoteURL_);
		const bool known = std::ranges::find(repo_.remotes, remoteName_) != repo_.remotes.end();
		ImGui::BeginDisabled(!ValidArgument(remoteName_) || !ValidArgument(remoteURL_));
		if (ImGui::Button(known ? "Update URL" : "Add Remote")) {
			Command(known ? "Update remote URL" : "Add remote", {"remote", known ? "set-url" : "add", "--", remoteName_, remoteURL_}, false, known);
		}
		ImGui::EndDisabled();
		ImGui::BeginDisabled(!known || repo_.head == "(initial)" || repo_.branch == "(detached)");
		if (ImGui::Button("Push and Set Upstream")) Command("Publish " + repo_.branch + " to " + remoteName_,
			{"push", "--set-upstream", "--", remoteName_, repo_.branch}, false, true);
		ImGui::EndDisabled();
		ImGui::InputTextWithHint("Upstream", "origin/main", &upstream_);
		ImGui::BeginDisabled(!ValidArgument(upstream_) || repo_.branch == "(detached)");
		if (ImGui::Button("Set Upstream")) Command("Set upstream for " + repo_.branch, {"branch", "--set-upstream-to=" + upstream_, "--", repo_.branch});
		ImGui::EndDisabled();
	}
	DrawDetails();
}

void GitPanel::ReadHistory() {
	const auto key = repo_.head + "/" + std::to_string(repo_.refRevision) + "/" + std::to_string(historyLimit_);
	if (job_.valid() || guarded_ || pending_.job || historyKey_ == key) return;
	historyKey_ = key;
	Start([root = repo_.root, limit = historyLimit_] {
		return GitCommand::Run(root, {"log", "--all", "--graph", "--date=short", "--no-color",
			"--format=%x1f%H%x1f%h %ad %s%d", "--max-count=" + std::to_string(limit)});
	}, [this](GitResult result) {
		history_.clear();
		if (result.exitCode != 0) { message_ = result.error; return; }
		std::istringstream lines(result.output);
		std::string line;
		while (std::getline(lines, line)) {
			const auto first = line.find('\x1f');
			const auto last = first == line.npos ? line.npos : line.find('\x1f', first + 1);
			if (last == line.npos) history_.emplace_back("", line);
			else history_.emplace_back(line.substr(first + 1, last - first - 1), line.substr(0, first) + line.substr(last + 1));
		}
	}, "Reading history");
}

void GitPanel::DrawHistory() {
	ReadHistory();
	ImGui::BeginChild("##History", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 15), ImGuiChildFlags_Borders,
		ImGuiWindowFlags_HorizontalScrollbar);
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(history_.size()));
	while (clipper.Step()) {
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
			const auto& [id, label] = history_[i];
			if (id.empty()) { ImGui::TextUnformatted(label.c_str()); continue; }
			ImGui::PushID(id.c_str());
			if (ImGui::Selectable(label.c_str(), false)) {
				ReadText("Commit details", {"show", "--no-ext-diff", "--no-textconv", "--stat", "--patch", id, "--"});
			}
			if (ImGui::BeginPopupContextItem()) {
				if (ImGui::MenuItem("Cherry-pick")) Command("Cherry-pick " + id.substr(0, 8) + " onto " + repo_.branch, {"cherry-pick", id}, true, true);
				if (ImGui::MenuItem("Revert")) Command("Revert " + id.substr(0, 8) + " on " + repo_.branch, {"revert", "--no-edit", id}, true, true);
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}
	}
	ImGui::EndChild();
	if (ImGui::Button("Load More")) historyLimit_ += 75;
	DrawDetails();
}

void GitPanel::DrawStashes() {
	ImGui::InputTextWithHint("##StashMessage", "Stash message...", &stashMessage_);
	ImGui::Checkbox("Include untracked files", &includeUntracked_);
	if (ImGui::Button("Create Stash")) {
		std::vector<std::string> args{"stash", "push"};
		if (includeUntracked_) args.emplace_back("-u");
		if (!stashMessage_.empty()) args.insert(args.end(), {"-m", stashMessage_});
		Command("Stash working changes", std::move(args), true, true);
	}
	for (const auto& stash : repo_.stashes) {
		const auto text = stash.ref + "  " + stash.description;
		if (ImGui::Selectable(text.c_str(), stashRef_ == stash.id)) {
			stashRef_ = stash.id;
			ReadText("Stash contents", {"stash", "show", "--include-untracked", "--stat", "--patch", stash.id});
		}
	}
	const auto selected = std::ranges::find(repo_.stashes, stashRef_, &GitRepository::Stash::id);
	auto submit = [&](const char* verb, bool worktree) {
		const auto stash = *selected;
		Submit({std::string(verb) + " " + stash.ref, [root = repo_.root, stash, verb] {
			auto current = GitCommand::Run(root, {"rev-parse", "--verify", stash.ref});
			if (current.exitCode != 0) return current;
			current.output.erase(current.output.find_last_not_of("\r\n") + 1);
			if (current.output != stash.id) return GitResult{-1, {}, "The stash list changed. Select the stash again."};
			return GitCommand::Run(root, {"stash", verb, stash.ref});
		}, worktree}, true);
	};
	ImGui::BeginDisabled(selected == repo_.stashes.end());
	if (ImGui::Button("Apply")) submit("apply", true);
	ImGui::SameLine();
	if (ImGui::Button("Pop")) submit("pop", true);
	ImGui::SameLine();
	if (ImGui::Button("Drop")) submit("drop", false);
	ImGui::EndDisabled();
	DrawDetails();
}

