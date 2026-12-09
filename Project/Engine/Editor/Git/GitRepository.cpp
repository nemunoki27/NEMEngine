#include "GitRepository.h"

#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>

#include <charconv>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace {

	std::string TrimLine(std::string text) {
		while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
		return text;
	}

	std::string_view Token(std::string_view& data, char delimiter) {
		const auto end = data.find(delimiter);
		const auto value = data.substr(0, end);
		if (end == data.npos) data = {};
		else data.remove_prefix(end + 1);
		return value;
	}

	void ParseStatus(Engine::GitRepository& repo, std::string_view data) {
		while (!data.empty()) {
			auto row = Token(data, '\0');
			if (row.starts_with("# branch.")) {
				const auto key = Token(row, ' ');
				(void)key;
				const auto name = Token(row, ' ');
				if (name == "branch.head") repo.branch = row;
				else if (name == "branch.oid") repo.head = row;
				else if (name == "branch.upstream") repo.upstream = row;
				else if (name == "branch.ab") {
					auto ahead = Token(row, ' ');
					if (!ahead.empty()) std::from_chars(ahead.data() + 1, ahead.data() + ahead.size(), repo.ahead);
					if (!row.empty()) std::from_chars(row.data() + 1, row.data() + row.size(), repo.behind);
				}
				continue;
			}
			const auto type = Token(row, ' ');
			Engine::GitFileChange change;
			if (type == "?") {
				change.worktree = '?';
			} else if (type == "1" || type == "2" || type == "u") {
				const auto xy = Token(row, ' ');
				if (xy.size() != 2) continue;
				change.index = xy[0];
				change.worktree = xy[1];
				change.conflict = type == "u";
				const int fields = type == "u" ? 8 : type == "2" ? 7 : 6;
				for (int index = 0; index < fields; ++index) Token(row, ' ');
				if (type == "2") change.previousPath = Token(data, '\0');
			} else continue;
			change.path = row;
			if (change.conflict) repo.conflicts.push_back(change.path);
			repo.changes.push_back(std::move(change));
		}
	}

	std::vector<Engine::GitFileGroup> GroupFiles(const std::vector<Engine::GitFileChange>& changes, bool staged) {
		std::unordered_map<std::string_view, size_t> paths;
		for (size_t i = 0; i < changes.size(); ++i) {
			const auto& change = changes[i];
			if (!change.conflict && (staged ? change.index : change.worktree) != '.') paths.emplace(change.path, i);
		}
		std::vector<Engine::GitFileGroup> groups;
		for (size_t i = 0; i < changes.size(); ++i) {
			const auto& path = changes[i].path;
			if (!paths.contains(path)) continue;
			if (path.ends_with(".meta") && paths.contains(std::string_view(path).substr(0, path.size() - 5))) continue;
			const auto meta = paths.find(path + ".meta");
			groups.push_back({i, meta == paths.end() ? std::string::npos : meta->second});
		}
		return groups;
	}

	std::vector<std::string> Lines(const std::string& text) {
		std::istringstream stream(text);
		std::vector<std::string> lines;
		std::string line;
		while (std::getline(stream, line)) lines.push_back(TrimLine(line));
		return lines;
	}

	struct FetchMapping {
		std::string_view remote, source, destination;
	};

	void ResolveRemote(Engine::GitBranch& branch, std::string_view ref, const std::vector<FetchMapping>& mappings) {
		for (const auto& mapping : mappings) {
			auto source = std::string(mapping.source);
			const auto star = mapping.destination.find('*');
			if (star == ref.npos) {
				if (ref != mapping.destination) continue;
			} else {
				const auto prefix = mapping.destination.substr(0, star);
				const auto suffix = mapping.destination.substr(star + 1);
				if (ref.size() < prefix.size() + suffix.size() || !ref.starts_with(prefix) || !ref.ends_with(suffix)) continue;
				const auto sourceStar = source.find('*');
				if (sourceStar == source.npos) continue;
				source.replace(sourceStar, 1, ref.substr(star, ref.size() - prefix.size() - suffix.size()));
			}
			if (!source.starts_with("refs/heads/") || (!branch.remoteName.empty() &&
				(branch.remoteName != mapping.remote || branch.remoteRef != source))) {
				branch.remoteName.clear();
				branch.remoteRef.clear();
				return;
			}
			branch.remoteName = mapping.remote;
			branch.remoteRef = std::move(source);
		}
	}
}

Engine::GitResult Engine::GitBranch::DeleteRemote(const std::filesystem::path& root) const {
	if (!remote || remoteName.empty() || !remoteRef.starts_with("refs/heads/") || objectID.empty())
		return {-1, {}, "Could not identify the remote branch to delete."};
	auto configured = GitCommand::Run(root, {"remote", "get-url", "--push", "--", remoteName});
	if (configured.exitCode != 0) return configured;
	return GitCommand::Run(root, {"-c", "remote." + remoteName + ".mirror=false", "push", "--no-follow-tags",
		"--force-with-lease=" + remoteRef + ":" + objectID, "--", remoteName, ":" + remoteRef});
}

Engine::GitResult Engine::GitRepository::Read(const std::filesystem::path& project) {
	*this = {};
	auto location = GitCommand::Run(project, {"rev-parse", "--show-toplevel"});
	if (location.exitCode != 0) return location;
	root = Algorithm::PathFromUTF8(TrimLine(location.output));
	auto dirs = GitCommand::Run(root, {"rev-parse", "--path-format=absolute", "--git-dir", "--git-common-dir"});
	if (dirs.exitCode != 0) return dirs;
	const auto paths = Lines(dirs.output);
	if (paths.size() != 2) return {-1, {}, "Could not locate the Git index."};
	gitDirectory = Algorithm::PathFromUTF8(paths[0]);
	commonDirectory = Algorithm::PathFromUTF8(paths[1]);
	auto status = GitCommand::Run(root, {"--no-optional-locks", "status", "--porcelain=v2", "-z", "--branch", "--untracked-files=all"});
	if (status.exitCode != 0) return status;
	ParseStatus(*this, status.output);
	workingGroups = GroupFiles(changes, false);
	stagedGroups = GroupFiles(changes, true);
	if (std::filesystem::exists(gitDirectory / "rebase-merge") || std::filesystem::exists(gitDirectory / "rebase-apply")) operation = "rebase";
	else if (std::filesystem::exists(gitDirectory / "MERGE_HEAD")) operation = "merge";
	else if (std::filesystem::exists(gitDirectory / "CHERRY_PICK_HEAD")) operation = "cherry-pick";
	else if (std::filesystem::exists(gitDirectory / "REVERT_HEAD")) operation = "revert";
	else {
		std::ifstream sequence(gitDirectory / "sequencer" / "todo");
		std::string command;
		while (std::getline(sequence, command)) {
			if (command.empty() || command.front() == '#') continue;
			if (command.starts_with("pick ")) operation = "cherry-pick";
			if (command.starts_with("revert ")) operation = "revert";
			break;
		}
	}
	auto refs = GitCommand::Run(root, {"for-each-ref", "--format=%(refname)%09%(objectname)%09%(upstream)%09%(symref)", "refs/heads", "refs/remotes"});
	if (refs.exitCode != 0) return refs;
	refRevision = std::hash<std::string>{}(refs.output);
	// 追跡ブランチの表示名と送信先はfetchの設定によって異なる
	auto config = GitCommand::Run(root, {"config", "--null", "--get-regexp", "^remote\\..*\\.fetch$"});
	if (config.exitCode != 0 && config.exitCode != 1) return config;
	std::vector<FetchMapping> mappings;
	std::string_view entries(config.output);
	while (!entries.empty()) {
		auto entry = Token(entries, '\0');
		const auto key = Token(entry, '\n');
		if (entry.starts_with('+')) entry.remove_prefix(1);
		const auto source = Token(entry, ':');
		if (!entry.empty()) mappings.push_back({key.substr(7, key.size() - 13), source, entry});
	}
	for (const auto& line : Lines(refs.output)) {
		std::string_view row(line);
		const auto ref = Token(row, '\t');
		const auto objectID = Token(row, '\t');
		const auto trackingRef = Token(row, '\t');
		if (!row.empty()) continue;
		if (ref.starts_with("refs/heads/")) branches.push_back({std::string(ref.substr(11)), false, std::string(trackingRef)});
		if (ref.starts_with("refs/remotes/")) {
			auto& item = branches.emplace_back();
			item.name = ref.substr(13);
			item.remote = true;
			item.objectID = objectID;
			ResolveRemote(item, ref, mappings);
		}
	}
	auto remote = GitCommand::Run(root, {"remote"});
	if (remote.exitCode != 0) return remote;
	remotes = Lines(remote.output);
	auto stash = GitCommand::Run(root, {"stash", "list", "--format=%gd%x09%H%x09%gs"});
	if (stash.exitCode != 0) return stash;
	for (const auto& line : Lines(stash.output)) {
		std::string_view row(line);
		auto ref = Token(row, '\t');
		auto id = Token(row, '\t');
		stashes.push_back({std::string(ref), std::string(id), std::string(row)});
	}
	return {0, {}, {}};
}

std::vector<size_t> Engine::GitTextLineOffsets(const std::string& text) {
	std::vector<size_t> lines;
	for (size_t start = 0; start < text.size();) {
		lines.push_back(start);
		const size_t end = text.find('\n', start);
		if (end == text.npos) break;
		start = end + 1;
	}
	return lines;
}

Engine::GitResult Engine::GitFileDiff::Read(const std::filesystem::path& root, const GitFileChange& change, bool fromIndex) {
	*this = {};
	staged = fromIndex;
	path = change.path;
	std::vector<std::string> args{"--literal-pathspecs", "diff", "--no-ext-diff", "--no-textconv", "--no-color", "--no-renames"};
	if (staged) args.emplace_back("--cached");
	const bool untracked = !staged && change.worktree == '?';
	if (untracked) args.emplace_back("--no-index");
	args.emplace_back("--");
	if (untracked) args.emplace_back("/dev/null");
	args.push_back(path);
	auto diff = GitCommand::Run(root, args);
	if (diff.exitCode != 0 && !(untracked && diff.exitCode == 1)) return diff;
	text = std::move(diff.output);
	lines = GitTextLineOffsets(text);
	// 通常ファイルの内容変更だけを部分ステージの対象にする
	if ((staged ? change.index : change.worktree) == 'M' && text.find("old mode ") == text.npos &&
		!text.starts_with("Submodule ")) {
		for (size_t pos = text.find("\n@@ "); pos != text.npos; pos = text.find("\n@@ ", pos + 1)) hunks.push_back(pos + 1);
	}
	return {0, {}, {}};
}

Engine::GitResult Engine::GitFileDiff::ApplyHunk(const std::filesystem::path& root, const GitFileChange& change, size_t hunk) const {
	GitFileDiff current;
	auto result = current.Read(root, change, staged);
	if (result.exitCode != 0) return result;
	if (current.text != text || hunk >= hunks.size()) return {-1, {}, "The diff changed. Select the file again."};
	const size_t end = hunk + 1 < hunks.size() ? hunks[hunk + 1] : text.size();
	const std::string patch = text.substr(0, hunks.front()) + text.substr(hunks[hunk], end - hunks[hunk]);
	std::vector<std::string> args{"apply", "--cached", "--whitespace=nowarn"};
	if (staged) args.emplace_back("--reverse");
	args.emplace_back("-");
	return GitCommand::Run(root, args, patch);
}

