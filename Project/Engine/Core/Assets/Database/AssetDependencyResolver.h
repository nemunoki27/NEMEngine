#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Database/AssetDependencyScanner.h>

namespace Engine::AssetDependencyResolver {

	// 解決前の参照を保存し、移動やGUID変更は現在の索引で再判定する
	class ScanCache {
	public:
		explicit ScanCache(const std::filesystem::path& path);

		bool Scan(const AssetMeta& meta, const std::filesystem::path& fullPath, nlohmann::json& data,
			AssetDependencyScanner::IDReferences& ids, AssetDependencyScanner::PathReferences& paths);
		bool Save() const;
		size_t GetHitCount() const { return hits_; }

	private:
		std::filesystem::path path_;
		nlohmann::json previous_ = nlohmann::json::object();
		nlohmann::json current_ = nlohmann::json::object();
		size_t hits_ = 0;
	};

	// 索引を参照して依存先と診断を抽出する
	std::vector<AssetID> ExtractDependencies(const AssetDatabase& database, const AssetMeta& meta,
		std::vector<AssetDatabaseIssue>& issues, ScanCache* cache = nullptr);
}
