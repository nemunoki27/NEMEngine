#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/AssetTypes.h>
#include <filesystem>
#include <string>
#include <vector>

namespace Engine {
	struct EditorPanelContext;

	class AssetDatabase;
}

namespace Engine::GitWorkspaceGuard {

	std::string BlockReason(const EditorPanelContext& context);
	std::vector<std::string> Unsaved(const EditorPanelContext& context);
	bool Save(const EditorPanelContext& context, std::string& error);
	bool Begin(const EditorPanelContext& context, std::string& error);
	void End();
	void StartCapture();
	void TrackDocument(const AssetDatabase& database, AssetID owner, AssetID asset);
	void TrackDocumentFile(AssetID owner, const std::filesystem::path& path);
	void MarkStale(AssetID asset);
	uint64_t GetRevision();
	void DiscoverConflicts(const std::filesystem::path& project);
	uint64_t GetConflictRevision();
	void ApplyConflictFilter(AssetDatabase& database);
	void SetConflicts(const std::filesystem::path& root, const std::vector<std::string>& paths);

	bool IsWriting();
	bool HasConflicts();
	bool HasSceneConflicts();
	bool IsConflicted(const std::filesystem::path& path);
	bool CanSave(const AssetDatabase& database, AssetID asset);
	bool NeedsReload(AssetID asset);
	bool NeedsIndexRefresh();
	void MarkIndexReady();
	void MarkLoaded(AssetID asset);
	void Reset();
}
