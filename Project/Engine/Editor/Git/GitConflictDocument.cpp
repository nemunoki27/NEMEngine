#include "GitConflictDocument.h"

#include <Engine/Core/Foundation/Serialization/StorageFileUtility.h>
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>
#include <Engine/Core/Foundation/Utility/Algorithm/UTFConversion.h>

#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <string_view>

namespace {

	using namespace Engine;
	constexpr size_t kTextLimit = 4 * 1024 * 1024;

	GitResult Failure(std::string message) {
		return { -1, {}, std::move(message) };
	}

	std::filesystem::path WorkingPath(const GitConflictDocument& doc) {
		const auto relative = Algorithm::PathFromUTF8(doc.path);
		const auto file = doc.repository / relative;
		if (relative.has_root_path() || file != file.lexically_normal() ||
			!StorageFileUtility::IsInside(file, doc.repository)) {
			throw std::runtime_error("Invalid conflict path.");
		}
		const auto parent = std::filesystem::weakly_canonical(file.parent_path());
		const auto root = std::filesystem::weakly_canonical(doc.repository);
		if (parent != root && !StorageFileUtility::IsInside(parent, root)) {
			throw std::runtime_error("Conflict path leaves the working tree.");
		}
		return file;
	}

	GitResult ListStages(const GitConflictDocument& doc) {
		return GitCommand::Run(doc.repository, { "--literal-pathspecs", "ls-files", "--unmerged", "-z", "--", doc.path });
	}

	bool IsText(const std::string& bytes) {
		if (bytes.find('\0') != std::string::npos) return false;
		try {
			Algorithm::ConvertStringStrict(bytes);
			return true;
		} catch (const std::runtime_error&) {
			return false;
		}
	}

	bool IsBlob(const GitConflictStage& stage) {
		return stage.mode == "100644" || stage.mode == "100755";
	}

	void LoadStages(GitConflictDocument& doc) {
		auto listing = ListStages(doc);
		if (listing.exitCode != 0) throw std::runtime_error(listing.error);
		if (listing.output.empty()) throw std::runtime_error("This file has no unresolved index entries.");
		doc.stageListing = std::move(listing.output);
		const std::string_view records = doc.stageListing;
		for (size_t offset = 0; offset < records.size();) {
			const auto end = records.find('\0', offset);
			const auto tab = records.find('\t', offset);
			const auto space = records.find(' ', offset);
			if (end == records.npos || tab == records.npos || space >= tab || tab >= end || tab < space + 4 ||
				records[tab - 2] != ' ' || records.substr(tab + 1, end - tab - 1) != doc.path) {
				throw std::runtime_error("Invalid Git conflict entry.");
			}
			const char index = records[tab - 1];
			if (index < '1' || '3' < index) throw std::runtime_error("Invalid conflict stage.");
			auto& stage = doc.stages[static_cast<size_t>(index - '1')];
			stage.mode = records.substr(offset, space - offset);
			stage.objectID = records.substr(space + 1, tab - 2 - (space + 1));
			offset = end + 1;
			if (!IsBlob(stage)) continue;
			auto size = GitCommand::Run(doc.repository, { "cat-file", "-s", stage.objectID });
			size_t length{};
			const auto parsed = std::from_chars(size.output.data(), size.output.data() + size.output.size(), length);
			if (size.exitCode || parsed.ec != std::errc{} || kTextLimit < length) continue;
			auto content = GitCommand::Run(doc.repository, { "cat-file", "blob", stage.objectID });
			if (content.exitCode != 0) throw std::runtime_error(content.error);
			if (IsText(content.output)) {
				stage.content = std::move(content.output);
				stage.previewAvailable = true;
			}
		}
	}

	std::string Revision(const std::filesystem::path& path) {
		const auto status = std::filesystem::symlink_status(path);
		if (std::filesystem::is_symlink(status)) return "link:" + Algorithm::PathToUTF8(std::filesystem::read_symlink(path));
		if (std::filesystem::is_directory(status)) return "directory";
		return StorageFileUtility::FileRevision(path);
	}

	std::string CommitLabel(const GitConflictDocument& doc, const char* rev) {
		auto ref = GitCommand::Run(doc.repository, { "show", "-s", "--format=%h%d %s", rev, "--" });
		if (ref.exitCode != 0) return {};
		ref.output.erase(ref.output.find_last_not_of("\r\n") + 1);
		return ref.output;
	}

	size_t MarkerSize(std::string_view line, char marker) {
		if (line.empty() || line.front() != marker) return 0;
		const auto end = line.find_first_not_of(marker);
		if (end == line.npos) return line.size();
		return (line[end] == ' ' || line[end] == '\t') ? end : 0;
	}

	void SplitRegions(GitConflictDocument& doc, std::string text, size_t markerSize) {
		enum class Part { Context, Current, Ancestor, Incoming };
		Part part = Part::Context;
		const std::string_view contents = text;
		for (size_t offset = 0; offset < contents.size();) {
			auto end = contents.find('\n', offset);
			if (end == contents.npos) end = contents.size();
			else ++end;
			auto line = contents.substr(offset, end - offset);
			auto marker = line;
			while (!marker.empty() && (marker.back() == '\n' || marker.back() == '\r')) marker.remove_suffix(1);
			offset = end;
			if (MarkerSize(marker, '<') == markerSize) {
				if (part != Part::Context) { doc.malformed = true; break; }
				auto& region = doc.regions.emplace_back();
				region.prefix.swap(doc.tail);
				part = Part::Current;
			} else if (part == Part::Current && MarkerSize(marker, '|') == markerSize) {
				doc.regions.back().hasAncestor = true;
				part = Part::Ancestor;
			} else if ((part == Part::Current || part == Part::Ancestor) && MarkerSize(marker, '=') == markerSize) {
				part = Part::Incoming;
			} else if (part == Part::Incoming && MarkerSize(marker, '>') == markerSize) {
				doc.regions.back().result = doc.regions.back().current;
				part = Part::Context;
			} else {
				switch (part) {
				case Part::Context: doc.tail.append(line); break;
				case Part::Current: doc.regions.back().current.append(line); break;
				case Part::Ancestor: doc.regions.back().ancestor.append(line); break;
				case Part::Incoming: doc.regions.back().incoming.append(line); break;
				}
			}
		}
		if (part != Part::Context) doc.malformed = true;
		if (doc.malformed) {
			doc.regions.clear();
			doc.tail = std::move(text);
		}
	}

	std::string WithCRLF(const std::string& text) {
		std::string result;
		result.reserve(text.size());
		char previous = 0;
		for (char c : text) {
			if (c == '\n' && previous != '\r') result += '\r';
			result += c;
			previous = c;
		}
		return result;
	}

	void LoadAncestors(GitConflictDocument& doc) {
		if (doc.regions.empty() || doc.regions.front().hasAncestor ||
			std::ranges::any_of(doc.stages, [](const auto& stage) { return !stage.previewAvailable; })) return;
		auto merged = GitCommand::Run(doc.repository, { "merge-file", "--object-id", "-p", "--diff3",
			"-L", "Current", "-L", "Base", "-L", "Incoming", doc.stages[1].objectID, doc.stages[0].objectID, doc.stages[2].objectID });
		if (merged.output.empty() || !merged.error.empty()) return;
		GitConflictDocument withBase;
		SplitRegions(withBase, doc.useCRLF ? WithCRLF(merged.output) : std::move(merged.output), 7);
		if (withBase.regions.size() != doc.regions.size()) return;
		for (size_t i = 0; i < doc.regions.size(); ++i) {
			auto& region = doc.regions[i];
			auto& original = withBase.regions[i];
			if (original.hasAncestor && region.current == original.current && region.incoming == original.incoming) {
				region.ancestor = std::move(original.ancestor);
				region.hasAncestor = true;
			}
		}
	}

	void LoadWorkingFile(GitConflictDocument& doc, const std::filesystem::path& file) {
		if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(file)) ||
			kTextLimit < std::filesystem::file_size(file)) return;
		auto attributes = GitCommand::Run(doc.repository, { "check-attr", "-z", "conflict-marker-size", "merge", "diff", "--", doc.path });
		if (attributes.exitCode != 0) throw std::runtime_error(attributes.error);
		size_t markerSize = 7;
		const std::string_view attrs = attributes.output;
		size_t offset = 0;
		while (offset < attrs.size()) {
			const auto pathEnd = attrs.find('\0', offset);
			if (pathEnd == attrs.npos) break;
			const auto keyEnd = attrs.find('\0', pathEnd + 1);
			if (keyEnd == attrs.npos) break;
			const auto valueEnd = attrs.find('\0', keyEnd + 1);
			if (valueEnd == attrs.npos) break;
			auto key = attrs.substr(pathEnd + 1, keyEnd - pathEnd - 1);
			auto value = attrs.substr(keyEnd + 1, valueEnd - keyEnd - 1);
			if ((key == "merge" && (value == "binary" || value == "unset")) || (key == "diff" && value == "unset")) return;
			if (key == "conflict-marker-size") {
				size_t size = 0;
				auto number = std::from_chars(value.data(), value.data() + value.size(), size);
				if (number.ec == std::errc{} && number.ptr == value.data() + value.size() && 0 < size) markerSize = size;
			}
			offset = valueEnd + 1;
		}
		std::string contents = StorageFileUtility::ReadVerifiedBytes(file, doc.worktreeRevision);
		if (!IsText(contents)) return;
		doc.useCRLF = contents.find("\r\n") != std::string::npos;
		if (doc.useCRLF) {
			for (size_t pos = contents.find('\n'); pos != contents.npos; pos = contents.find('\n', pos + 1)) {
				if (pos == 0 || contents[pos - 1] != '\r') { doc.useCRLF = false; break; }
			}
		}
		doc.editable = true;
		SplitRegions(doc, std::move(contents), markerSize);
		LoadAncestors(doc);
	}
}

Engine::GitConflictDocument Engine::GitConflictDocument::Load(const std::filesystem::path& repository, const std::string& path) {
	GitConflictDocument doc;
	doc.repository = repository;
	doc.path = path;
	try {
		auto file = WorkingPath(doc);
		LoadStages(doc);
		doc.worktreeRevision = Revision(file);
		doc.currentLabel = CommitLabel(doc, "HEAD");
		for (const auto* ref : { "REBASE_HEAD", "MERGE_HEAD", "CHERRY_PICK_HEAD" }) {
			doc.incomingLabel = CommitLabel(doc, ref);
			if (!doc.incomingLabel.empty()) break;
		}
		LoadWorkingFile(doc, file);
	} catch (const std::exception& exception) {
		doc.error = exception.what();
	}
	return doc;
}

Engine::GitResult Engine::GitConflictDocument::Resolve(GitConflictResolution resolution) const {
	try {
		const auto file = WorkingPath(*this);
		const auto stagesNow = ListStages(*this);
		if (stagesNow.exitCode != 0) return stagesNow;
		if (stageListing.empty() || stagesNow.output != stageListing || Revision(file) != worktreeRevision) {
			return Failure("The file or its conflict stages have changed. Reopen the conflict before applying.");
		}
		if (resolution == GitConflictResolution::Edited) {
			if (!editable) return Failure("The working file cannot be edited as text.");
			std::string contents;
			for (const auto& region : regions) {
				if (!region.resolved) return Failure("Resolve each conflict before staging.");
				contents += region.prefix;
				contents += region.result;
			}
			contents += tail;
			if (useCRLF) contents = WithCRLF(contents);
			if (!StorageFileUtility::WriteBytes(file, contents)) return Failure("Could not save the resolved file.");
		} else if (resolution != GitConflictResolution::WorkingFile) {
			const bool current = resolution == GitConflictResolution::Current;
			const auto& chosen = stages[current ? 1 : 2];
			if (chosen.objectID.empty()) {
				std::vector<std::string> args{ "--literal-pathspecs", "rm", "-f" };
				if (worktreeRevision == "directory") args.emplace_back("--cached");
				args.insert(args.end(), { "--", path });
				return GitCommand::Run(repository, args);
			}
			if (chosen.mode != "160000") {
				auto restore = GitCommand::Run(repository, { "--literal-pathspecs", "restore", current ? "--ours" : "--theirs", "--worktree", "--", path });
				if (restore.exitCode != 0) return restore;
			}
			return GitCommand::Run(repository, { "update-index", "--add", "--cacheinfo", chosen.mode + "," + chosen.objectID + "," + path });
		}
		return GitCommand::Run(repository, { "--literal-pathspecs", "add", "-A", "--", path });
	} catch (const std::exception& exception) {
		return Failure(exception.what());
	}
}
