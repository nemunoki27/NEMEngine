#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetMetadata.h>

// c++
#include <filesystem>
#include <string_view>

namespace Engine::AssetMetaStorage {

	std::string_view ResolveImporterName(Engine::AssetType type);

	std::filesystem::path MetaPathOf(const std::filesystem::path& assetFullPath);

	bool ParseMeta(const nlohmann::json& data, AssetMeta& out);

	bool ReadMetaFile(const std::filesystem::path& metaFullPath, AssetMeta& out, const std::string& assetPath = {});

	// 未知キーを保って保存用のmeta文書を作る
	bool BuildMetaDocument(const AssetMeta& meta, const nlohmann::json& source, nlohmann::json& out);

	bool WriteMetaFile(const std::filesystem::path& metaFullPath, const AssetMeta& meta);
}
