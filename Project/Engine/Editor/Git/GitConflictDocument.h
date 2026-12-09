#pragma once

#include "GitCommand.h"

#include <array>

namespace Engine {

	struct GitConflictStage {
		std::string objectID;
		std::string mode;
		std::string content;
		bool previewAvailable = false;
	};

	struct GitConflictRegion {
		std::string prefix;
		std::string current;
		std::string incoming;
		std::string ancestor;
		std::string result;
		bool hasAncestor = false;
		bool resolved = false;
	};

	enum class GitConflictResolution { Edited, Current, Incoming, WorkingFile };

	// インデックスの三世代と作業ファイルを照合して競合を解決する
	struct GitConflictDocument {
		std::filesystem::path repository;
		std::string path;
		std::string stageListing;
		std::string worktreeRevision;
		std::array<GitConflictStage, 3> stages;
		std::string currentLabel;
		std::string incomingLabel;
		std::vector<GitConflictRegion> regions;
		std::string tail;
		std::string error;
		bool editable = false;
		bool useCRLF = false;
		bool malformed = false;

		static GitConflictDocument Load(const std::filesystem::path& repository, const std::string& path);
		GitResult Resolve(GitConflictResolution resolution) const;
	};
}
