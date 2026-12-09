#pragma once

#include <Engine/Editor/UI/Panels/Core/IEditorPanel.h>
#include <Engine/Editor/Git/GitRepository.h>
#include <Engine/Editor/Git/GitConflictEditor.h>
#include <Engine/Editor/Git/GitProjectSetup.h>

#include <functional>
#include <future>
#include <memory>
#include <stop_token>

namespace Engine {

	// Git作業ツリーとステージを操作するパネル
	class GitPanel final : public IEditorPanel {
	public:
		~GitPanel() override;
		void Draw(const EditorPanelContext& context) override;
		void UpdateBackground() override;
		EditorPanelPhase GetPhase() const override { return EditorPanelPhase::PreDockSpace; }

	private:
		using Job = std::function<GitResult()>;
		using Completion = std::function<void(GitResult)>;
		struct Action {
			std::string label;
			Job job;
			bool worktree = false;
			bool summaryOnly = false;
		};

		void Start(Job job, Completion complete, const std::string& label);
		void Refresh();
		void PollRepository();
		void UpdateWatches();
		void Poll();
		void Submit(Action action, bool confirm = false);
		void RunAction(Action action);
		void Command(const std::string& label, std::vector<std::string> args, bool worktree = false, bool confirm = false);
		void ReadText(const std::string& label, std::vector<std::string> args);
		void DrawPending();
		void DrawDetails();
		void DrawTextLines(const std::string& content, const std::vector<size_t>& lines,
			const std::function<void(size_t)>& drawAction = {});
		void DrawToolbar();
		void DrawContent(const EditorPanelContext& context);
		void DrawBranchPicker();
		void DeleteBranch(const GitBranch& branch);
		void NewBranch(const std::string& source);
		void DrawNewBranch();
		void LoadIdentity();
		void DrawRepository();
		static bool IconButton(const char* glyph, const char* fallback, const char* title);
		std::string FilePaths(bool staged, bool all) const;
		Job StageFiles(bool staged, bool all) const;
		void DrawChanges();
		void DrawFiles(bool staged);
		void SelectFile(const GitFileChange& change, bool staged, bool extend);
		void DrawBranches();
		void DrawHistory();
		void DrawStashes();
		void SwitchBranch(const GitBranch& branch);
		void ReadHistory();

		struct FileList {
			enum class RowKind { File, Group, Asset, Meta };
			std::vector<std::pair<size_t, RowKind>> rows;
			std::set<std::string> expanded;
			bool dirty = true;
		};
		FileList stagedFiles_, workingFiles_;
		GitRepository repo_;
		std::shared_ptr<const GitFileDiff> diff_;
		GitFileChange currentFile_;
		GitConflictEditor conflicts_;
		GitProjectSetup setup_;
		std::filesystem::path project_;
		std::future<GitResult> job_, refreshJob_;
		std::shared_ptr<GitRepository> nextRepo_;
		bool invalidateRefresh_ = false;
		std::stop_source stop_;
		Completion complete_;
		Action pending_;
		enum class Tab { Changes, Branches, History, Stashes };
		Tab tab_ = Tab::Changes, detailsTab_ = Tab::Changes;
		std::string operation_, message_, details_, commit_, branchName_, branchSearch_, branchRef_;
		std::string stashMessage_, stashRef_, remoteName_, remoteURL_, upstream_;
		struct CommitRow { std::string graph, id, shortID, author, date, message; };
		std::vector<CommitRow> history_;
		std::string selectedCommit_;
		std::vector<size_t> detailLines_;
		std::set<std::string> selection_;
		bool stagedSelection_ = false, amend_ = false, includeUntracked_ = true;
		bool guarded_ = false, refreshPending_ = true, wasOpen_ = false, focused_ = false;
		bool openConfirm_ = false;
		bool openNewBranch_ = false, checkoutNewBranch_ = true, openIdentity_ = false;
		std::string branchSource_;
		bool expanded_ = false;
		float resizeStartWidth_ = 0.0f;
		bool showRepository_ = false, focusRepository_ = false;
		std::string historyRef_;
		size_t historyLimit_ = 75;
		std::string historyKey_;
		double lastRefresh_ = 0, lastFileEvent_ = 0;
		uint64_t assetRevision_ = 0, viewRevision_ = 0;
		void* gitWatch_ = nullptr;
		void* refsWatch_ = nullptr;
		void* commonWatch_ = nullptr;
		const EditorPanelContext* context_ = nullptr;
	};
}

