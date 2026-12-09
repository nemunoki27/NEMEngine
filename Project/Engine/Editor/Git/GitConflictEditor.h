#pragma once

#include "GitConflictDocument.h"

#include <atomic>
#include <functional>
#include <future>
#include <memory>
#include <optional>

namespace Engine {

	class GitConflictEditor {
	public:
		using Submit = std::function<void(std::function<GitResult()>)>;

		void Open(const std::filesystem::path& repository, const std::string& path);
		void Draw(const std::filesystem::path& repository, bool writesAllowed, const Submit& submit);
		static void DrawOperation(const std::filesystem::path& repository, const std::string& operation,
			bool writesAllowed, const Submit& submit);
	private:
		std::future<GitConflictDocument> loading_;
		std::optional<GitConflictDocument> document_;
		std::filesystem::path repository_;
		std::string path_;
		std::string nextPath_;
		bool edited_ = false;
		std::shared_ptr<std::atomic_bool> resolved_;
		GitConflictResolution pending_ = GitConflictResolution::Edited;
		void Load(const std::filesystem::path& repository, const std::string& path);
		void RequestResolution(GitConflictResolution resolution);
	};
}
