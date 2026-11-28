#include "MaterialPaintDocument.h"

#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Serialization/ContentHash.h>
#include <Engine/Core/Rendering/Materials/MaterialPaintMask.h>

#include <limits>
#include <windows.h>
#include <wincrypt.h>

#pragma comment(lib, "crypt32.lib")

namespace {

	using namespace Engine;

	std::string SourceHash(const std::string& bytes) {

		return ContentHash::SHA256({reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()});
	}

	bool EncodeSource(const std::string& bytes, std::string& encoded) {

		if (bytes.empty() || bytes.size() >= std::numeric_limits<DWORD>::max() / 2) return false;
		const auto* data = reinterpret_cast<const BYTE*>(bytes.data());
		const DWORD size = static_cast<DWORD>(bytes.size());
		const DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
		DWORD length{};
		if (!CryptBinaryToStringA(data, size, flags, nullptr, &length)) return false;
		encoded.resize(length);
		if (!CryptBinaryToStringA(data, size, flags, encoded.data(), &length)) return false;
		encoded.resize(length);
		return true;
	}

	bool DecodeSource(const std::string& encoded, std::string& bytes) {

		if (encoded.empty() || encoded.size() % 4 || encoded.size() > std::numeric_limits<DWORD>::max()) return false;
		const DWORD size = static_cast<DWORD>(encoded.size());
		const DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_STRICT;
		DWORD length{};
		if (!CryptStringToBinaryA(encoded.data(), size, flags, nullptr, &length, nullptr, nullptr) || !length) return false;
		bytes.resize(length);
		return CryptStringToBinaryA(encoded.data(), size, flags, reinterpret_cast<BYTE*>(bytes.data()),
			&length, nullptr, nullptr) != FALSE;
	}

	bool CollectSources(AssetDatabase& database, const nlohmann::json& value, nlohmann::json& sources) {

		if (value.is_structured()) {
			for (const auto& child : value) {
				if (!CollectSources(database, child, sources)) return false;
			}
		}
		if (!value.is_string()) return true;
		const auto& key = value.get_ref<const std::string&>();
		const auto id = TryParseAssetGUID32Hex(key);
		if (!id || sources.contains(key)) return true;
		const AssetMeta* meta = database.Find(*id);
		if (!meta || (!meta->assetPath.starts_with("Library/PaintData/") &&
			!meta->assetPath.starts_with("GameAssets/PaintData/"))) return true;
		const auto type = meta->type;
		if (type != AssetType::Texture && type != AssetType::PaintAtlas) return true;
		std::string bytes, encoded;
		if (!ReadMaterialPaintSource(database, *id, type, bytes) || !EncodeSource(bytes, encoded)) {
			Logger::Output(LogType::Engine, spdlog::level::err, "[MaterialPaint] ペイントデータを保存できません GUID={}", key);
			return false;
		}
		auto hash = SourceHash(bytes);
		if (hash.empty()) return false;
		sources[key] = {{"type", type == AssetType::Texture ? "Texture" : "PaintAtlas"},
			{"sha256", std::move(hash)}, {"data", std::move(encoded)}};
		return true;
	}
}

bool Engine::CaptureMaterialPaintSources(AssetDatabase& database, nlohmann::json& document) {

	if (!RestoreMaterialPaintSources(database, document)) return false;
	nlohmann::json sources = nlohmann::json::object();
	for (auto it = document.begin(); it != document.end(); ++it) {
		if (it.key() != "paintSources" && !CollectSources(database, it.value(), sources)) return false;
	}
	if (sources.empty()) document.erase("paintSources");
	else document["paintSources"] = std::move(sources);
	return true;
}

bool Engine::RestoreMaterialPaintSources(AssetDatabase& database, const nlohmann::json& document) {

	const auto sources = document.find("paintSources");
	if (sources == document.end()) return true;
	if (!sources->is_object()) return false;
	for (const auto& [key, source] : sources->items()) {
		const auto id = TryParseAssetGUID32Hex(key);
		if (!id || !source.is_object() || !source.contains("type") || !source.contains("sha256") ||
			!source.contains("data") || !source["data"].is_string()) return false;
		const auto type = source["type"] == "Texture" ? AssetType::Texture :
			source["type"] == "PaintAtlas" ? AssetType::PaintAtlas : AssetType::Unknown;
		std::string bytes;
		if (type == AssetType::Unknown || !DecodeSource(source["data"].get_ref<const std::string&>(), bytes) ||
			source["sha256"] != SourceHash(bytes) || !RestoreMaterialPaintSource(database, *id, type, bytes)) {
			Logger::Output(LogType::Engine, spdlog::level::err, "[MaterialPaint] ペイントデータを復元できません GUID={}", key);
			return false;
		}
	}
	return true;
}
