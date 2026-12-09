#pragma once

#include <Engine/Editor/Git/GitCommand.h>

#include <set>

namespace Engine {

	struct GitFileChange {
		std::string path;
		std::string previousPath;
		char index = '.';
		char worktree = '.';
		bool conflict = false;
	};

	struct GitFileGroup {
		size_t file = 0;
		size_t meta = std::string::npos;
	};

	struct GitBranch {
		std::string name;
		bool remote = false;
		std::string upstream;
		std::string remoteName, remoteRef, objectID;

		GitResult DeleteRemote(const std::filesystem::path& root) const;
	};

	struct GitRepository {
		std::filesystem::path root;
		std::filesystem::path gitDirectory;
		std::filesystem::path commonDirectory;
		std::string branch, head, upstream, operation;
		size_t refRevision = 0;
		int ahead = 0, behind = 0;
		std::vector<GitFileChange> changes;
		std::vector<GitFileGroup> workingGroups, stagedGroups;
		std::vector<std::string> conflicts, remotes;
		std::vector<GitBranch> branches;
		struct Stash {
			std::string ref, id, description;
		};
		std::vector<Stash> stashes;

		GitResult Read(const std::filesystem::path& project);
	};

	std::vector<size_t> GitTextLineOffsets(const std::string& text);

	struct GitFileDiff {
		std::string text, path;
		bool staged = false;
		std::vector<size_t> hunks, lines;

		GitResult Read(const std::filesystem::path& root, const GitFileChange& change, bool fromIndex);
		GitResult ApplyHunk(const std::filesystem::path& root, const GitFileChange& change, size_t hunk) const;
	};
}

