#pragma once

//============================================================================
//	include
//============================================================================

// c++
#include <cstdint>
#include <filesystem>
#include <vector>
// json
#include <json.hpp>

namespace Engine::AssetFileUtility {

	bool ReadBytes(const std::filesystem::path& path, std::vector<uint8_t>& bytes, size_t limit);

	nlohmann::json LoadJsonFileNoThrow(const std::filesystem::path& path);

	bool IsExternalActorsDirectory(const std::filesystem::path& path);

	// Assetコピー中の作業先を判定する
	bool IsAssetCopyStagingDirectory(const std::filesystem::path& path);
}
