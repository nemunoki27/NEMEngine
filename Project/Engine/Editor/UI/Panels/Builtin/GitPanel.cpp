#include "GitPanel.h"

#include <Engine/Editor/Git/GitWorkspaceGuard.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>

#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorPresentation.h>

#include <Windows.h>
#include <imgui_stdlib.h>

using namespace Engine;

namespace {

	std::future<GitResult> Launch(std::function<GitResult()> job, std::stop_token token) {
		return std::async(std::launch::async, [job = std::move(job), token] {
			GitCommand::SetStopToken(token);
			try { return job(); }
			catch (const std::exception& error) { return GitResult{-1, {}, error.what()}; }
		});
	}

	void CloseWatch(void*& handle) {
		if (handle) FindCloseChangeNotification(handle);
		handle = nullptr;
	}

	void* Watch(const std::filesystem::path& path, bool recursive) {
		auto handle = FindFirstChangeNotificationW(path.c_str(), recursive,
			FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
		return handle == INVALID_HANDLE_VALUE ? nullptr : handle;
	}
}

GitPanel::~GitPanel() {
	stop_.request_stop();
	if (job_.valid()) job_.wait();
	if (refreshJob_.valid()) refreshJob_.wait();
	if (guarded_) {
		GitWorkspaceGuard::DiscoverConflicts(project_);
		GitWorkspaceGuard::End();
	}
	CloseWatch(gitWatch_);
	CloseWatch(refsWatch_);
	CloseWatch(commonWatch_);
}

void GitPanel::Start(Job job, Completion complete, const std::string& label) {
	operation_ = label;
	complete_ = std::move(complete);
	job_ = Launch(std::move(job), stop_.get_token());
}

void GitPanel::Refresh() {
	if (refreshJob_.valid() || job_.valid()) { refreshPending_ = true; return; }
	refreshPending_ = invalidateRefresh_ = false;
	lastRefresh_ = ImGui::GetTime();
	nextRepo_ = std::make_shared<GitRepository>();
	refreshJob_ = Launch([next = nextRepo_, project = project_] { return next->Read(project); }, stop_.get_token());
}

void GitPanel::UpdateWatches() {
	CloseWatch(gitWatch_);
	CloseWatch(refsWatch_);
	CloseWatch(commonWatch_);
	if (repo_.gitDirectory.empty()) return;
	gitWatch_ = Watch(repo_.gitDirectory, false);
	refsWatch_ = Watch(repo_.commonDirectory / "refs", true);
	if (repo_.commonDirectory != repo_.gitDirectory) commonWatch_ = Watch(repo_.commonDirectory, false);
}

void GitPanel::PollRepository() {
	if (!refreshJob_.valid() || refreshJob_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
	const auto result = refreshJob_.get();
	if (invalidateRefresh_) { refreshPending_ = true; return; }
	if (result.exitCode == 0) {
		const bool changed = repo_.root != nextRepo_->root || repo_.head != nextRepo_->head || repo_.branch != nextRepo_->branch;
		const bool watch = repo_.gitDirectory != nextRepo_->gitDirectory || repo_.commonDirectory != nextRepo_->commonDirectory || !gitWatch_;
		repo_ = std::move(*nextRepo_);
		if (watch) UpdateWatches();
		if (changed) {
			++viewRevision_;
			selection_.clear();
			diff_.reset();
			details_.clear();
			branchRef_.clear();
			historyRef_.clear();
			stashRef_.clear();
			historyKey_.clear();
		}
		stagedFiles_.dirty = workingFiles_.dirty = true;
		GitWorkspaceGuard::SetConflicts(repo_.root, repo_.conflicts);
	} else {
		if (result.error.find("not a git repository") == std::string::npos) message_ = result.error;
		if (nextRepo_->root.empty() && !repo_.root.empty()) {
			GitWorkspaceGuard::SetConflicts(repo_.root, {});
			repo_ = {};
			UpdateWatches();
		}
	}
	nextRepo_.reset();
	if (guarded_) {
		if (result.exitCode != 0) GitWorkspaceGuard::DiscoverConflicts(project_);
		GitWorkspaceGuard::End();
		guarded_ = false;
	}
}

void GitPanel::Poll() {
	if (!job_.valid() || job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
	auto complete = std::move(complete_);
	operation_.clear();
	complete(job_.get());
}

void GitPanel::Submit(Action action, bool confirm) {
	if (job_.valid() || pending_.job || guarded_) return;
	if (action.worktree) {
		const auto reason = GitWorkspaceGuard::BlockReason(*context_);
		if (!reason.empty()) { message_ = reason; return; }
		confirm |= !GitWorkspaceGuard::Unsaved(*context_).empty();
	}
	if (!repo_.root.empty()) {
		// 確認画面を開いたまま外部でブランチを変えた場合は古い操作を破棄する
		action.job = [run = std::move(action.job), root = repo_.root, head = repo_.head, branch = repo_.branch] {
			auto ref = GitCommand::Run(root, {"symbolic-ref", "-q", "HEAD"});
			auto tip = GitCommand::Run(root, {"rev-parse", "--verify", "-q", "HEAD"});
			const bool detached = ref.exitCode == 1 && branch == "(detached)";
			const bool unborn = tip.exitCode == 1 && head == "(initial)";
			ref.output.erase(ref.output.find_last_not_of("\r\n") + 1);
			tip.output.erase(tip.output.find_last_not_of("\r\n") + 1);
			if ((!detached && (ref.exitCode != 0 || ref.output != "refs/heads/" + branch)) ||
				(!unborn && (tip.exitCode != 0 || tip.output != head))) {
				return GitResult{-1, {}, "The current branch or commit changed. Review the repository and retry."};
			}
			return run();
		};
	}
	if (confirm) {
		pending_ = std::move(action);
		openConfirm_ = true;
	} else RunAction(std::move(action));
}

void GitPanel::RunAction(Action action) {
	if (action.worktree) {
		if (!GitWorkspaceGuard::Begin(*context_, message_)) return;
		guarded_ = true;
	}
	invalidateRefresh_ = refreshJob_.valid();
	const std::string label = action.label;
	Start(std::move(action.job), [this, label, summaryOnly = action.summaryOnly](GitResult result) {
		message_ = result.exitCode == 0 ? label + " completed." : label + " failed.";
		if (result.exitCode != 0 || !summaryOnly) {
			if (!result.error.empty()) message_ += "\n" + result.error;
			if (!result.output.empty()) message_ += "\n" + result.output;
		}
		if (message_.size() > 4000) message_.resize(4000);
		if (result.exitCode == 0 && label == "Commit") { commit_.clear(); amend_ = false; }
		diff_ = {};
		details_.clear();
		historyKey_.clear();
		selection_.clear();
		Refresh();
	}, label);
}

void GitPanel::Command(const std::string& label, std::vector<std::string> args, bool worktree, bool confirm) {
	Submit({label, [root = repo_.root, args = std::move(args)] { return GitCommand::Run(root, args); }, worktree}, confirm);
}

void GitPanel::ReadText(const std::string& label, std::vector<std::string> args) {
	if (job_.valid()) return;
	auto lines = std::make_shared<std::vector<size_t>>();
	Start([root = repo_.root, args = std::move(args), lines] {
		auto result = GitCommand::Run(root, args);
		*lines = GitTextLineOffsets(result.exitCode == 0 ? result.output : result.error);
		return result;
	}, [this, lines, revision = viewRevision_, tab = tab_](GitResult result) {
		if (viewRevision_ != revision) return;
		detailsTab_ = tab;
		details_ = result.exitCode == 0 ? std::move(result.output) : std::move(result.error);
		detailLines_ = std::move(*lines);
	}, label);
}

void GitPanel::DrawPending() {
	if (openConfirm_) { ImGui::OpenPopup("Confirm Git Operation"); openConfirm_ = false; }
	if (!ImGui::BeginPopupModal("Confirm Git Operation", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
	ImGui::TextWrapped("%s", pending_.label.c_str());
	ImGui::TextDisabled("%s", Algorithm::PathToUTF8(repo_.root).c_str());
	auto dirty = pending_.worktree ? GitWorkspaceGuard::Unsaved(*context_) : std::vector<std::string>{};
	for (const auto& item : dirty) ImGui::BulletText("%s", item.c_str());
	if (ImGui::Button(dirty.empty() ? "Continue" : "Save and Continue")) {
		std::string error;
		if (!dirty.empty() && !GitWorkspaceGuard::Save(*context_, error)) {
			message_ = std::move(error);
			pending_ = {};
			ImGui::CloseCurrentPopup();
		} else {
			auto action = std::move(pending_);
			pending_ = {};
			RunAction(std::move(action));
			ImGui::CloseCurrentPopup();
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Cancel")) { pending_ = {}; ImGui::CloseCurrentPopup(); }
	if (!message_.empty()) ImGui::TextWrapped("%s", message_.c_str());
	ImGui::EndPopup();
}

void GitPanel::UpdateBackground() {
	Poll();
	PollRepository();
	const bool initial = project_.empty();
	if (initial) project_ = RuntimePaths::GetProjectDescriptorPath().parent_path();
	const double now = ImGui::GetTime();
	for (auto handle : {gitWatch_, refsWatch_, commonWatch_}) {
		if (handle && WaitForSingleObject(handle, 0) == WAIT_OBJECT_0) {
			FindNextChangeNotification(handle);
			lastFileEvent_ = now;
			refreshPending_ = true;
		}
	}
	const bool ready = guarded_ || initial || (now - lastRefresh_ > 1 && (now - lastFileEvent_ > 0.4 || now - lastRefresh_ > 5));
	if (!job_.valid() && !refreshJob_.valid() && !pending_.job && refreshPending_ && ready) Refresh();
}

bool GitPanel::IconButton(const char* glyph, const char* fallback, const char* title) {
	ImGui::PushID(title);
	ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
	const float size = ImGui::GetFrameHeight();
	const bool pressed = ImGui::Button(EditorWindowPresentation::HasIconFont() ? glyph : fallback, {size, size});
	ImGui::PopStyleColor();
	ImGui::SetItemTooltip("%s", title);
	ImGui::PopID();
	return pressed;
}

void GitPanel::LoadIdentity() {
	auto values = std::make_shared<std::pair<std::string, std::string>>();
	Start([root = repo_.root, values] {
		for (auto [key, value] : {std::pair{"user.name", &values->first}, std::pair{"user.email", &values->second}}) {
			auto result = GitCommand::Run(root, {"config", "--get", key});
			if (result.exitCode == 1) continue;
			if (result.exitCode != 0) return result;
			result.output.erase(result.output.find_last_not_of("\r\n") + 1);
			*value = std::move(result.output);
		}
		return GitResult{0, {}, {}};
	}, [this, values](GitResult result) {
		if (result.exitCode != 0) { message_ = std::move(result.error); return; }
		setup_.SetIdentity(values->first, values->second);
		openIdentity_ = true;
	}, "Read commit identity");
}

void GitPanel::DrawToolbar() {
	auto dialog = openIdentity_ ? GitProjectSetup::Dialog::Identity : GitProjectSetup::Dialog::None;
	openIdentity_ = false;
	if (repo_.root.empty()) {
		if (ImGui::Button("Initialize Repository")) dialog = GitProjectSetup::Dialog::Initialize;
		ImGui::SameLine();
		if (ImGui::Button("Clone Repository...")) dialog = GitProjectSetup::Dialog::Clone;
	} else {
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(Algorithm::PathToUTF8(repo_.root.filename()).c_str());
		ImGui::SetItemTooltip("%s", Algorithm::PathToUTF8(repo_.root).c_str());
		ImGui::SameLine();
		if (IconButton("\xef\x80\xa1", "R", "Refresh")) refreshPending_ = true;

		const float toolsWidth = 5 * (ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x);
		const float width = ImGui::GetContentRegionAvail().x;
		const bool sameRow = width >= toolsWidth + ImGui::GetFontSize() * 6;
		ImGui::SetNextItemWidth(sameRow ? width - toolsWidth : -1.0f);
		DrawBranchPicker();
		if (sameRow) ImGui::SameLine();
		ImGui::BeginDisabled(repo_.remotes.empty());
		if (IconButton("\xef\x80\x99", "F", "Fetch")) Command("Fetch", {"fetch", "--all"});
		ImGui::SameLine();
		if (IconButton("\xef\x81\xa3", "v", "Pull")) Command("Pull", {"pull", "--no-edit"}, true);
		ImGui::SameLine();
		if (IconButton("\xef\x81\xa2", "^", "Push")) Command("Push", {"push"});
		ImGui::SameLine();
		if (IconButton("\xef\x8d\xa2", "S", "Sync (Pull then Push)")) {
			Submit({"Sync (Pull then Push)", [root = repo_.root] {
				auto pull = GitCommand::Run(root, {"pull", "--no-edit"});
				if (pull.exitCode) return pull;
				return GitCommand::Run(root, {"push"});
			}, true});
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (IconButton("\xef\x85\x81", "...", "More actions")) ImGui::OpenPopup("Git actions");
		if (ImGui::BeginPopup("Git actions")) {
			if (ImGui::MenuItem("Refresh")) refreshPending_ = true;
			if (ImGui::MenuItem("Manage Branches")) focusRepository_ = true;
			ImGui::Separator();
			if (ImGui::MenuItem("Clone Repository...")) dialog = GitProjectSetup::Dialog::Clone;
			if (ImGui::MenuItem("Commit Identity...")) LoadIdentity();
			ImGui::EndPopup();
		}
		if (!repo_.upstream.empty()) {
			const auto counts = std::to_string(repo_.ahead) + " outgoing / " + std::to_string(repo_.behind) + " incoming";
			if (ImGui::TextLink(counts.c_str())) { historyRef_ = "HEAD"; focusRepository_ = true; }
		}
	}
	setup_.Draw(project_, dialog, [this](Job job) { Submit({"Project setup", std::move(job)}); });
}

void GitPanel::DrawContent(const EditorPanelContext& context) {
	const MyGUI::ScopedHeaderColors colors(GetInspectorHeaderColors(true));
	context_ = &context;
	const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	const auto* database = context.editorContext ? context.editorContext->assetDatabase : nullptr;
	const auto revision = database ? database->GetContentRevision() : 0;
	if ((focused && !focused_) || !wasOpen_ || revision != assetRevision_) refreshPending_ = true;
	focused_ = focused;
	wasOpen_ = true;
	assetRevision_ = revision;
	if (ImGui::GetTime() - lastRefresh_ > 15) refreshPending_ = true;
	ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.7f);
	if (ImGui::BeginChild("##GitContent", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()))) {
		const bool busy = job_.valid() || pending_.job || guarded_ || (refreshJob_.valid() && repo_.root.empty());
		ImGui::BeginDisabled(busy);
		DrawToolbar();
		ImGui::EndDisabled();
		if (!operation_.empty()) ImGui::TextDisabled("%s...", operation_.c_str());
		if (!message_.empty()) {
			ImGui::TextWrapped("%s", message_.c_str());
		}
		if (!repo_.root.empty()) {
			ImGui::Separator();
			ImGui::BeginDisabled(busy);
			if (showRepository_) DrawRepository();
			else { tab_ = Tab::Changes; DrawChanges(); }
			ImGui::EndDisabled();
		}
	}
	ImGui::EndChild();
	if (ImGui::BeginTabBar("GitWindows")) {
		if (ImGui::BeginTabItem("Git Changes")) { showRepository_ = false; ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Git Repository", nullptr, focusRepository_ ? ImGuiTabItemFlags_SetSelected : 0)) {
			showRepository_ = true;
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
		focusRepository_ = false;
	}
	DrawNewBranch();
	DrawPending();
	ImGui::PopFont();
	context_ = nullptr;
}
