#pragma once

//============================================================================
//	include
//============================================================================
#include "ProjectAssetFileTypes.h"
#include <Engine/Core/Assets/Watch/PublishedAssetChanges.h>
#include <Engine/Core/World/ECS/Entity/Entity.h>
#include <deque>
#include <future>

namespace Engine {

	struct EditorPanelContext;
	class ECSWorld;
	class SceneAssetStorage;

	enum class ProjectFileAction { Move, Delete, Duplicate, Copy, Rename };

	struct ProjectFileRequest {
		ProjectFileAction action;
		ProjectAssetSource source;
		std::string folder;
		ProjectAssetEntry asset;
		std::string destination;
	};

	class ProjectFileQueue {
	public:
		struct Completion {
			uint64_t number = 0;
			std::string panel;
			ProjectFileRequest request{};
			ProjectAssetFileResult result;
		};

		bool Submit(ProjectFileRequest request, const std::string& panel);
		void Update(AssetDatabase& database, const std::shared_ptr<SceneAssetStorage>& storage, bool canStart);
		void Wait(AssetDatabase& database, const std::shared_ptr<SceneAssetStorage>& storage);
		bool IsBusy() const { return pending_.has_value() || worker_.valid(); }
		bool IsWriting() const { return worker_.valid(); }
		const Completion& GetCompletion() const { return completion_; }
		bool ApplyChanges(ProjectAssetIndex& index, const AssetDatabase& database, uint64_t& revision) const;

	private:
		struct Changes {
			uint64_t before = 0, after = 0;
			ProjectAssetIndexChanges browser;
		};
		struct Prepared {
			Completion completion;
			Changes changes;
			std::vector<std::filesystem::path> addedFiles;
			std::vector<std::filesystem::path> watchedPaths;
			PublishedAssetChanges::FileVersions versions;
			uint64_t structureRevision = 0, contentRevision = 0;
			// 編集中に切り離された索引もメインスレッドで回収する
			std::unique_ptr<const AssetDatabase> source;
			std::unique_ptr<AssetDatabase> database;
		};

		std::optional<Completion> pending_;
		std::future<Prepared> worker_;
		Completion completion_;
		std::deque<Changes> changes_;

		static void Execute(Prepared& prepared, const std::shared_ptr<SceneAssetStorage>& storage);
		void Start(Prepared prepared, AssetDatabase& database, const std::shared_ptr<SceneAssetStorage>& storage, bool execute);
	};

	namespace ProjectAssetOperations {

		// Entity階層を保存してPrefab参照を設定する
		bool SavePrefab(AssetDatabase& database, ECSWorld& world, const Entity& entity,
			ProjectAssetSource source, const std::string& directoryVirtualPath, ProjectAssetFileResult& result);
		// 改名したSceneを参照するロード済み文書の表示名を更新する
		void UpdateLoadedSceneName(const EditorPanelContext& context, AssetID assetID, const std::filesystem::path& path);
	}
}
