#pragma once

//============================================================================
//	include
//============================================================================
#include "GameBuildTypes.h"
#include <Engine/Core/World/Scene/Serialization/SceneAssetStorage.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>

// c++
#include <deque>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Engine {

	class AssetDatabase;
	struct AssetMeta;

	//============================================================================
	//	GameBuildAssetCollector class
	//	製品へ配置する依存ファイルと診断を収集する
	//============================================================================
	class GameBuildAssetCollector {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		// 例外を診断へ変換して依存一覧を収集する
		static bool CollectFiles(AssetID startupScene, AssetDatabase& database, std::vector<GameBuildFileEntry>& outFiles,
			std::string& error, SceneAssetStorage* sceneStorage, std::vector<GameBuildWarning>* warnings = nullptr);

		explicit GameBuildAssetCollector(Engine::AssetDatabase& database, Engine::SceneAssetStorage* sceneStorage);
		bool Collect(Engine::AssetID startupScene, std::vector<GameBuildFileEntry>& outFiles, std::string& outError);
		const std::vector<GameBuildWarning>& GetWarnings() const { return warnings_; }

	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- variables ----------------------------------------------------

		Engine::AssetDatabase& database_;
		Engine::SceneAssetStorage standaloneStorage_;
		Engine::SceneAssetStorage* sceneStorage_ = nullptr;
		std::deque<Engine::AssetID> assetQueue_;
		std::unordered_set<Engine::AssetID> queuedAssets_;
		std::unordered_set<Engine::AssetID> requiredAssets_;
		std::unordered_set<std::string> scannedShaderFiles_;
		std::map<std::string, std::filesystem::path> files_;
		std::map<std::string, std::string> fileReasons_;
		std::unordered_map<AssetID, std::string> assetReasons_;
		std::unordered_set<std::filesystem::path> noticeDirectories_;
		std::string reason_;
		std::vector<std::string> errors_;
		std::vector<GameBuildWarning> warnings_;
		std::map<AssetID, std::map<std::pair<AssetID, std::string>, std::u32string>> fontCharacters_;
		AssetID currentAsset_{};
		bool needsGraphShaderSources_ = false;

		//--------- functions ----------------------------------------------------

		// 参照先を処理待ちへ追加
		void AddAsset(Engine::AssetID assetID, bool required = false);
		// 同じ欠損の診断を一度だけ保持する
		void AddWarning(AssetID asset, AssetID reference, std::string path, std::string detail);
		static std::string DescribeReference(const nlohmann::json& data, const std::string& target, AssetType type,
			std::string detail = "Reference not found");
		// 配置先とファイルを検証
		void AddFile(const std::filesystem::path& source, const std::string& destination, bool required = false);
		// 製品内の配置先を解決
		std::string ToBuildDestination(const std::string& assetPath) const;
		// Asset本体とmetaを配置一覧へ追加
		void AddAssetFile(const Engine::AssetMeta& meta);
		// 論理pathの本体とmetaを収集
		void AddLogicalFile(const std::string& assetPath);
		// 動的に読み込むファイルとディレクトリを収集
		void AddAdditionalAssets();
		void CollectNotices(const std::filesystem::path& directory);
		// 参照待ちのAssetを順に解析
		void ProcessAssets();
		// 形式ごとの参照解析へ振り分ける
		void InspectFile(const Engine::AssetMeta& meta, const std::filesystem::path& source);
		// Sceneの分割文書を収集
		void CollectExternalActors(
			const Engine::AssetMeta& sceneMeta, const std::filesystem::path& scenePath, const nlohmann::json& sceneData);
		// 保存データの参照を収集
		void InspectJson(const nlohmann::json& node, const std::string& sourcePath, bool indexed);
		void CollectTextCharacters(const nlohmann::json& node, const std::string& path, AssetID owner);
		void PrepareFontCharacters();
		// Shaderのincludeを再帰収集
		void CollectShaderIncludes(const std::filesystem::path& shaderPath);
		// モデル形式ごとの付随ファイルを収集
		void CollectModelSidecars(const std::filesystem::path& modelPath);
		// 実行時必須Assetと設定を収集
		void AddFixedRuntimeFiles();
		// 既定Materialを必須参照へ追加
		void AddDefaultMaterialAssets();
	};
}
