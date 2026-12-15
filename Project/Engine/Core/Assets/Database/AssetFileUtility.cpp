#include "AssetFileUtility.h"
#include <Engine/Core/Assets/Package/ProductContentPack.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>

// c++
#include <fstream>
#include <algorithm>
#include <string_view>

namespace Engine::AssetFileUtility {

	bool ReadBytes(const std::filesystem::path& path, std::vector<uint8_t>& bytes, size_t limit) {

		std::ifstream input(path, std::ios::binary | std::ios::ate);
		const std::streamoff size = input.tellg();
		if (size <= 0 || static_cast<std::streamoff>(limit) < size) return false;
		bytes.resize(static_cast<size_t>(size));
		input.seekg(0);
		return input.read(reinterpret_cast<char*>(bytes.data()), size) && input.peek() == std::ifstream::traits_type::eof() && !input.bad();
	}

	nlohmann::json LoadJsonFileNoThrow(const std::filesystem::path& path) {

		if (ProductContentPack::Contains(path)) {
			nlohmann::json data;
			ProductContentPack::ReadJson(path, data);
			return data;
		}
		// 走査中の.metaは一括で読み、巨大な文書だけストリームで解析する
		std::vector<uint8_t> bytes;
		if (ReadBytes(path, bytes, 1024u * 1024u)) return nlohmann::json::parse(bytes, nullptr, false);
		std::ifstream input(path, std::ios::binary);
		if (!input) return {};
		return nlohmann::json::parse(input, nullptr, false);
	}

	bool IsExternalActorsDirectory(const std::filesystem::path& path) {

		return Engine::Algorithm::ToLower(Engine::Algorithm::PathToUTF8(path.filename())) == "externalactors";
	}

	bool IsAssetCopyStagingDirectory(const std::filesystem::path& path) {

		// 専用名とGUIDが揃ったディレクトリだけを除外する
		const std::string name = Algorithm::PathToUTF8(path.filename());
		constexpr std::string_view prefix = ".nem-copy-";
		if (!name.starts_with(prefix) || name.size() != prefix.size() + 32) {
			return false;
		}
		return std::all_of(name.begin() + prefix.size(), name.end(), [](char character) {
			return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f') ||
				   (character >= 'A' && character <= 'F');
		});
	}
}
