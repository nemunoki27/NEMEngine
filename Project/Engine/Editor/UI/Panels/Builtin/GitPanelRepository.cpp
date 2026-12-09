#include "GitPanel.h"
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

#include <algorithm>
#include <sstream>
#include <imgui_stdlib.h>

using namespace Engine;

namespace {

	void DrawGraph(const std::string& graph) {
		const float rowHeight = ImGui::GetTextLineHeight();
		const float step = rowHeight * 0.55f;
		const auto origin = ImGui::GetCursorScreenPos();
		const float middle = origin.y + rowHeight * 0.5f;
		const float top = origin.y - ImGui::GetStyle().CellPadding.y;
		const float bottom = origin.y + rowHeight + ImGui::GetStyle().CellPadding.y + 1.0f;
		const auto color = ImGui::GetColorU32(ImGuiCol_Text);
		auto* draw = ImGui::GetWindowDrawList();
		for (size_t i = 0; i < graph.size(); ++i) {
			const float x = origin.x + step * (static_cast<float>(i) + 0.5f);
			switch (graph[i]) {
			case '*':
				draw->AddLine({x, top}, {x, bottom}, color);
				draw->AddCircleFilled({x, middle}, step * 0.48f, color);
				break;
			case '|': draw->AddLine({x, top}, {x, bottom}, color); break;
			case '/': draw->AddLine({x + step, top}, {x - step, bottom}, color); break;
			case '\\': draw->AddLine({x - step, top}, {x + step, bottom}, color); break;
			case '_': draw->AddLine({x - step, bottom}, {x + step, bottom}, color); break;
			case '-': draw->AddLine({x - step, middle}, {x + step, middle}, color); break;
			case '.': draw->AddLine({x - step, middle}, {x, middle}, color); draw->AddLine({x, middle}, {x, bottom}, color); break;
			}
		}
		ImGui::Dummy({step * static_cast<float>(graph.size()), rowHeight});
	}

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
	std::string local = branch.name;
	if (branch.remote) {
		const auto ref = "refs/remotes/" + branch.name;
		local.clear();
		bool multiple = false;
		for (const auto& candidate : repo_.branches) {
			if (candidate.remote || candidate.upstream != ref) continue;
			if (candidate.name == repo_.branch) return;
			multiple |= !local.empty();
			local = candidate.name;
		}
		if (multiple) {
			message_ = "Multiple local branches track " + branch.name + ". Select one in Local.";
			return;
		}
		if (local.empty()) {
			Command("Track " + branch.name, {"switch", "--track", "--", ref}, true);
			return;
		}
	}
	if (local != repo_.branch) Command("Switch to " + local, {"switch", "--", local}, true);
}

void GitPanel::DeleteBranch(const GitBranch& branch) {
	if (branch.remote) {
		const auto label = "Delete branch '" + branch.remoteRef.substr(11) + "' from remote '" + branch.remoteName + "'";
		Submit({label, [root = repo_.root, branch] { return branch.DeleteRemote(root); }, false}, true);
		return;
	}
	if (branch.name == repo_.branch) return;
	Command("Delete local branch " + branch.name, {"branch", "-d", "--", branch.name}, false, true);
}

void GitPanel::NewBranch(const std::string& source) {
	branchSource_ = source;
	branchName_.clear();
	checkoutNewBranch_ = openNewBranch_ = true;
}

void GitPanel::DrawNewBranch() {
	if (openNewBranch_) {
		ImGui::OpenPopup("New Branch");
		openNewBranch_ = false;
	}
	if (!ImGui::BeginPopupModal("New Branch", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
	if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
	ImGui::InputText("Branch name", &branchName_);
	if (ImGui::BeginCombo("Create from", branchSource_.c_str())) {
		if (ImGui::Selectable("HEAD", branchSource_ == "HEAD")) branchSource_ = "HEAD";
		for (const auto& branch : repo_.branches) {
			const auto ref = (branch.remote ? "refs/remotes/" : "refs/heads/") + branch.name;
			if (ImGui::Selectable(ref.c_str(), ref == branchSource_)) branchSource_ = ref;
		}
		ImGui::EndCombo();
	}
	ImGui::Checkbox("Checkout branch", &checkoutNewBranch_);
	ImGui::BeginDisabled(!ValidArgument(branchName_));
	if (ImGui::Button("Create")) {
		const auto args = checkoutNewBranch_ ? std::vector<std::string>{"switch", "-c", branchName_, "--", branchSource_}
			: std::vector<std::string>{"branch", "--", branchName_, branchSource_};
		Command("Create branch " + branchName_, args, checkoutNewBranch_);
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
}

void GitPanel::DrawBranchPicker() {
	const auto title = EditorWindowPresentation::HasIconFont() ? "\xef\x84\xa6  " + repo_.branch : repo_.branch;
	const float width = ImGui::GetFontSize() * 30;
	ImGui::SetNextWindowSizeConstraints({width, 0}, {FLT_MAX, ImGui::GetTextLineHeightWithSpacing() * 24});
	if (!ImGui::BeginCombo("##Branch", title.c_str(), ImGuiComboFlags_HeightLarge)) return;
	const bool appearing = ImGui::IsWindowAppearing();
	if (appearing) {
		branchSearch_.clear();
		ImGui::SetKeyboardFocusHere();
	}
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("New Branch...").x
		- ImGui::GetStyle().FramePadding.x * 2 - ImGui::GetStyle().ItemSpacing.x);
	ImGui::InputTextWithHint("##SwitchSearch", "Filter branches...", &branchSearch_);
	ImGui::SameLine();
	if (ImGui::Button("New Branch...")) {
		NewBranch("HEAD");
		ImGui::CloseCurrentPopup();
	}
	if (ImGui::BeginTabBar("##BranchLocations")) {
		for (bool remote : {false, true}) {
			if (!ImGui::BeginTabItem(remote ? "Remote" : "Local", nullptr, appearing && !remote ? ImGuiTabItemFlags_SetSelected : 0)) continue;
			for (const auto& branch : repo_.branches) {
				if (branch.remote != remote || branch.name.find(branchSearch_) == branch.name.npos) continue;
				const bool current = !remote && branch.name == repo_.branch;
				ImGui::PushID(branch.name.c_str());
				if (ImGui::Selectable(branch.name.c_str(), current)) SwitchBranch(branch);
				if (ImGui::BeginPopupContextItem("Branch actions")) {
					if (ImGui::MenuItem(remote ? "Delete Remote Branch..." : "Delete...", nullptr, false,
						!current && (!remote || !branch.remoteName.empty()))) DeleteBranch(branch);
					ImGui::EndPopup();
				}
				ImGui::PopID();
			}
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
	}
	ImGui::EndCombo();
}

void GitPanel::DrawRepository() {
	const bool split = ImGui::GetContentRegionAvail().x >= ImGui::GetFontSize() * 36;
	if (split && !ImGui::BeginTable("Repository", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV)) return;
	if (split) {
		ImGui::TableSetupColumn("Branches", ImGuiTableColumnFlags_WidthStretch, 0.32f);
		ImGui::TableSetupColumn("History", ImGuiTableColumnFlags_WidthStretch, 0.68f);
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);
	}
	tab_ = Tab::Branches;
	DrawBranches();
	if (split) ImGui::TableSetColumnIndex(1);
	tab_ = Tab::History;
	ImGui::TextUnformatted(historyRef_.empty() ? "All Branches" : historyRef_ == "HEAD" ? repo_.branch.c_str() :
		historyRef_.c_str() + (historyRef_.starts_with("refs/heads/") ? 11 : 13));
	DrawHistory();
	if (detailsTab_ == Tab::Branches) { tab_ = Tab::Branches; DrawDetails(); }
	if (split) ImGui::EndTable();
}

void GitPanel::DrawBranches() {
	ImGui::SetNextItemWidth(-1);
	ImGui::InputTextWithHint("##BranchSearch", "Search branches...", &branchSearch_);
	if (ImGui::Selectable("All Branches", historyRef_.empty())) {
		historyRef_.clear();
		branchRef_.clear();
		details_.clear();
	}
	bool rename = false;
	if (ImGui::SmallButton("New Branch...")) NewBranch("HEAD");
	for (bool remote : {false, true}) {
		if (!MyGUI::CollapsingHeader(remote ? "Remotes" : "Local Branches", !remote)) continue;
		for (const auto& branch : repo_.branches) {
			if (remote != branch.remote || branch.name.find(branchSearch_) == branch.name.npos) continue;
			const auto ref = (remote ? "refs/remotes/" : "refs/heads/") + branch.name;
			const bool current = !remote && branch.name == repo_.branch;
			const auto label = (current ? "* " : "") + branch.name;
			ImGui::PushID(ref.c_str());
			if (ImGui::Selectable(label.c_str(), branchRef_ == ref, ImGuiSelectableFlags_AllowDoubleClick)) {
				branchRef_ = historyRef_ = ref;
				details_.clear();
				if (ImGui::IsMouseDoubleClicked(0)) SwitchBranch(branch);
			}
			if (ImGui::BeginPopupContextItem()) {
				branchRef_ = ref;
				if (ImGui::MenuItem("Checkout", nullptr, false, !current)) SwitchBranch(branch);
				if (ImGui::MenuItem("New Branch From...")) NewBranch(ref);
				if (ImGui::MenuItem("Compare with Current Branch", nullptr, false, !current))
					ReadText("Compare with " + branch.name, {"diff", "--no-ext-diff", "--no-textconv", "--stat", "--patch", "HEAD", ref, "--"});
				if (ImGui::MenuItem("Merge into Current Branch", nullptr, false, !current))
					Command("Merge " + branch.name + " into " + repo_.branch, {"merge", "--no-edit", ref}, true, true);
				if (ImGui::MenuItem("Rebase Current Branch onto...", nullptr, false, !current))
					Command("Rebase " + repo_.branch + " onto " + branch.name, {"rebase", ref}, true, true);
				ImGui::Separator();
				if (ImGui::MenuItem("Rename...", nullptr, false, !remote)) { rename = true; branchName_ = branch.name; }
				if (ImGui::MenuItem(remote ? "Delete Remote Branch..." : "Delete", nullptr, false,
					!current && (!remote || !branch.remoteName.empty())))
					DeleteBranch(branch);
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}
	}
	if (rename) ImGui::OpenPopup("Rename Branch");
	if (ImGui::BeginPopupModal("Rename Branch", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::TextUnformatted(branchRef_.c_str());
		ImGui::InputText("Branch name", &branchName_);
		ImGui::BeginDisabled(!ValidArgument(branchName_) || !branchRef_.starts_with("refs/heads/"));
		if (ImGui::Button("Rename")) {
			Command("Rename branch to " + branchName_, {"branch", "-m", "--", branchRef_.substr(11), branchName_}, false, true);
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

	if (MyGUI::CollapsingHeader("Remote Settings", false)) {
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
}

void GitPanel::ReadHistory() {
	const auto key = historyRef_ + "/" + repo_.head + "/" + std::to_string(repo_.refRevision) + "/" + std::to_string(historyLimit_);
	if (job_.valid() || guarded_ || pending_.job || historyKey_ == key) return;
	historyKey_ = key;
	Start([root = repo_.root, limit = historyLimit_, ref = historyRef_] {
		return GitCommand::Run(root, {"log", ref.empty() ? "--all" : ref, "--graph", "--date=short", "--no-color",
			"--format=%x1f%H%x1f%h%x1f%an%x1f%ad%x1f%s%d", "--max-count=" + std::to_string(limit), "--"});
	}, [this](GitResult result) {
		history_.clear();
		if (result.exitCode != 0) { message_ = result.error; return; }
		std::istringstream lines(result.output);
		std::string line;
		while (std::getline(lines, line)) {
			std::istringstream fields(std::move(line));
			CommitRow row;
			std::getline(fields, row.graph, '\x1f');
			std::getline(fields, row.id, '\x1f');
			std::getline(fields, row.shortID, '\x1f');
			std::getline(fields, row.author, '\x1f');
			std::getline(fields, row.date, '\x1f');
			std::getline(fields, row.message);
			history_.push_back(std::move(row));
		}
	}, "Reading history");
}

void GitPanel::DrawHistory() {
	ReadHistory();
	const auto flags = ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
		ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
	if (ImGui::BeginTable("History", 5, flags, {0, ImGui::GetTextLineHeightWithSpacing() * 16})) {
		const float em = ImGui::GetFontSize();
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Graph", ImGuiTableColumnFlags_WidthFixed, 4 * em);
		ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthFixed, (std::max)(12 * em, ImGui::GetContentRegionAvail().x - 29 * em));
		ImGui::TableSetupColumn("Author", ImGuiTableColumnFlags_WidthFixed, 9 * em);
		ImGui::TableSetupColumn("Date", ImGuiTableColumnFlags_WidthFixed, 7 * em);
		ImGui::TableSetupColumn("Commit", ImGuiTableColumnFlags_WidthFixed, 6 * em);
		ImGui::TableHeadersRow();
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(history_.size()));
		while (clipper.Step()) {
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
				const auto& row = history_[i];
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(0);
				DrawGraph(row.graph);
				if (row.id.empty()) continue;
				ImGui::TableSetColumnIndex(1);
				ImGui::PushID(row.id.c_str());
				if (ImGui::Selectable(row.message.c_str(), row.id == selectedCommit_, ImGuiSelectableFlags_SpanAllColumns)) {
					selectedCommit_ = row.id;
					ReadText("Commit details", {"show", "--no-ext-diff", "--no-textconv", "--stat", "--patch", row.id, "--"});
				}
				if (ImGui::BeginPopupContextItem()) {
					if (ImGui::MenuItem("Cherry-pick")) Command("Cherry-pick " + row.shortID + " onto " + repo_.branch, {"cherry-pick", row.id}, true, true);
					if (ImGui::MenuItem("Revert")) Command("Revert " + row.shortID + " on " + repo_.branch, {"revert", "--no-edit", row.id}, true, true);
					ImGui::EndPopup();
				}
				ImGui::PopID();
				ImGui::TableSetColumnIndex(2); ImGui::TextUnformatted(row.author.c_str());
				ImGui::TableSetColumnIndex(3); ImGui::TextUnformatted(row.date.c_str());
				ImGui::TableSetColumnIndex(4); ImGui::TextUnformatted(row.shortID.c_str());
			}
		}
		ImGui::EndTable();
	}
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
		const auto label = stash.ref + "  " + stash.description;
		ImGui::PushID(stash.id.c_str());
		if (ImGui::Selectable(label.c_str(), stashRef_ == stash.id)) {
			stashRef_ = stash.id;
			ReadText("Stash contents", {"stash", "show", "--include-untracked", "--stat", "--patch", stash.id});
		}
		if (ImGui::BeginPopupContextItem()) {
			for (const char* verb : {"apply", "pop", "drop"}) {
				const bool worktree = std::string_view(verb) != "drop";
				if (!ImGui::MenuItem(verb[0] == 'a' ? "Apply" : worktree ? "Pop" : "Drop")) continue;
				Submit({std::string(verb) + " " + stash.ref, [root = repo_.root, stash, verb] {
					auto current = GitCommand::Run(root, {"rev-parse", "--verify", stash.ref});
					if (current.exitCode != 0) return current;
					current.output.erase(current.output.find_last_not_of("\r\n") + 1);
					if (current.output != stash.id) return GitResult{-1, {}, "The stash list changed. Select the stash again."};
					return GitCommand::Run(root, {"stash", verb, stash.ref});
				}, worktree}, true);
			}
			ImGui::EndPopup();
		}
		ImGui::PopID();
	}
	DrawDetails();
}

