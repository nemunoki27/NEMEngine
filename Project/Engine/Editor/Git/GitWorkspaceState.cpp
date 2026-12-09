#include "GitWorkspaceGuard.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Git/GitCommand.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/World/Scene/Serialization/SceneAssetStorage.h>
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>

#include <cwctype>
#include <unordered_set>

using namespace Engine;

namespace {

	struct DocumentFile {
		AssetID owner;
		std::filesystem::path path;
		std::filesystem::file_time_type modified;
	};

	bool writing = false;
	bool refreshIndex = false;
	uint64_t revision = 0;
	uint64_t conflictRevision = 0;
	std::vector<DocumentFile> documents;
	std::unordered_set<AssetID> staleDocuments;
	std::unordered_set<std::wstring> conflicts;

	std::wstring PathKey(const std::filesystem::path& path) {
		auto key = path.lexically_normal().make_preferred().native();
		for (auto& ch : key) ch = static_cast<wchar_t>(std::towlower(ch));
		return key;
	}
}

void GitWorkspaceGuard::TrackDocumentFile(AssetID owner, const std::filesystem::path& path) {
	std::error_code ec;
	documents.push_back({owner, path, std::filesystem::last_write_time(path, ec)});
}

void GitWorkspaceGuard::TrackDocument(const AssetDatabase& database, AssetID owner, AssetID asset) {
	const auto file = database.ResolveFullPath(asset);
	if (file.empty()) return;
	TrackDocumentFile(owner, file);
	TrackDocumentFile(owner, file.wstring() + L".meta");
	const auto* meta = database.Find(asset);
	if (meta && meta->type == AssetType::Scene) {
		const auto actors = SceneAssetStorage::ResolveActorRoot(file, asset);
		if (actors.empty()) return;
		TrackDocumentFile(owner, actors);
		std::error_code ec;
		for (std::filesystem::directory_iterator it(actors, ec), end; !ec && it != end; it.increment(ec)) {
			TrackDocumentFile(owner, it->path());
		}
	}
}

void GitWorkspaceGuard::StartCapture() { documents.clear(); writing = true; }
uint64_t GitWorkspaceGuard::GetRevision() { return revision; }
bool GitWorkspaceGuard::IsWriting() { return writing; }
bool GitWorkspaceGuard::HasConflicts() { return !conflicts.empty(); }

bool GitWorkspaceGuard::HasSceneConflicts() {
	for (std::wstring_view path : conflicts) {
		if (path.ends_with(L".meta")) path.remove_suffix(5);
		if (path.ends_with(L".scene.json") || path.ends_with(L".prefab") || path.ends_with(L".prefab.json") ||
			path.ends_with(L".actor.json")) return true;
	}
	return false;
}

static bool MatchesConflict(const std::unordered_set<std::wstring>& paths, const std::filesystem::path& path) {
	if (paths.empty() || path.empty()) return false;
	auto key = PathKey(path);
	if (paths.contains(key) || paths.contains(key + L".meta")) return true;
	return key.ends_with(L".meta") && paths.contains(key.substr(0, key.size() - 5));
}

bool GitWorkspaceGuard::IsConflicted(const std::filesystem::path& path) {
	return MatchesConflict(conflicts, path);
}

uint64_t GitWorkspaceGuard::GetConflictRevision() { return conflictRevision; }

void GitWorkspaceGuard::ApplyConflictFilter(AssetDatabase& database) {
	if (conflicts.empty()) database.SetDeferredPaths({});
	else database.SetDeferredPaths([paths = conflicts](const std::filesystem::path& path) { return MatchesConflict(paths, path); });
}

bool GitWorkspaceGuard::CanSave(const AssetDatabase& database, AssetID asset) {
	return !writing && !staleDocuments.contains(asset) &&
		(conflicts.empty() || !IsConflicted(database.ResolveFullPath(asset)));
}

bool GitWorkspaceGuard::NeedsIndexRefresh() { return refreshIndex; }
void GitWorkspaceGuard::MarkIndexReady() { refreshIndex = false; }
void GitWorkspaceGuard::MarkStale(AssetID asset) {
	if (asset && staleDocuments.insert(asset).second) refreshIndex = true;
}
bool GitWorkspaceGuard::NeedsReload(AssetID asset) { return staleDocuments.contains(asset); }
void GitWorkspaceGuard::MarkLoaded(AssetID asset) { staleDocuments.erase(asset); }

void GitWorkspaceGuard::SetConflicts(const std::filesystem::path& root, const std::vector<std::string>& paths) {
	std::unordered_set<std::wstring> next;
	for (const auto& path : paths) next.insert(PathKey(root / Algorithm::PathFromUTF8(path)));
	if (conflicts != next) {
		conflicts.swap(next);
		++conflictRevision;
		++revision;
	}
}


void GitWorkspaceGuard::DiscoverConflicts(const std::filesystem::path& project) {
	std::error_code ec;
	for (auto root = project; !root.empty(); root = root.parent_path()) {
		if (std::filesystem::exists(root / ".git", ec)) {
			const auto result = GitCommand::Run(root, {"ls-files", "--unmerged", "-z", "--"});
			if (result.exitCode != 0) return;
			std::vector<std::string> paths;
			for (size_t start = 0; start < result.output.size();) {
				const auto end = result.output.find('\0', start);
				if (end == std::string::npos) break;
				const auto tab = result.output.find('\t', start);
				if (tab < end) paths.push_back(result.output.substr(tab + 1, end - tab - 1));
				start = end + 1;
			}
			SetConflicts(root, paths);
			return;
		}
		if (root == root.parent_path()) break;
	}
}

void GitWorkspaceGuard::End() {
	for (const auto& file : documents) {
		std::error_code ec;
		if (file.modified != std::filesystem::last_write_time(file.path, ec) || IsConflicted(file.path))
			MarkStale(file.owner);
	}
	documents.clear();
	++revision;
	writing = false;
}

void GitWorkspaceGuard::Reset() {
	writing = false;
	refreshIndex = false;
	revision = 0;
	conflictRevision = 0;
	documents.clear();
	conflicts.clear();
	staleDocuments.clear();
}
