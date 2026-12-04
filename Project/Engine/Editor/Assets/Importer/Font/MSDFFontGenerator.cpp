#include "MSDFFontGenerator.h"
#include "MSDFAtlasGeneration.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Database/AssetDocumentPublication.h>
#include <Engine/Core/Assets/Database/AssetDocumentRecovery.h>
#include <Engine/Core/Assets/Watch/PublishedAssetChanges.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Foundation/Utility/Algorithm/UTFConversion.h>
#include <Engine/Core/Rendering/Assets/MSDFFontAsset.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonCanonical.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Core/Foundation/Serialization/StorageFileUtility.h>

// c++
#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <utility>

namespace {

	// 既存生成物と同じ名前を使う
	constexpr std::wstring_view kFontJsonSuffix = L"_msdf.font.json";
	constexpr std::wstring_view kAtlasSuffix = L"_msdf.png";

	// 区切りを除き単語の先頭を大文字にする
	std::string MakeFontName(const std::string& stem) {

		std::string result;
		bool nextUpper = true;
		for (char value : stem) {
			if (!std::isalnum(static_cast<unsigned char>(value))) {
				nextUpper = true;
				continue;
			}
			result += nextUpper ? static_cast<char>(std::toupper(static_cast<unsigned char>(value))) : value;
			nextUpper = false;
		}
		return result.empty() ? stem : result;
	}
}

//============================================================================
//	MSDFFontGenerator namespaceMethods
//============================================================================
bool Engine::MSDFFontGenerator::IsFontSourceExtension(const std::filesystem::path& path) {

	const std::string extension = Algorithm::ToLower(path.extension().string());
	return extension == ".ttf" || extension == ".otf";
}

static Engine::MSDFFontGenerator::Result EnsureFont(Engine::AssetDatabase& database,
	const std::filesystem::path& fontSourcePath, bool forceRegenerate, Engine::MSDFAtlasGeneration::Result* prepared) {

	using namespace Engine;
	using namespace Engine::MSDFFontGenerator;

	Result result{};
	try {
		if (!IsFontSourceExtension(fontSourcePath)) {
			result.message = "Unsupported file extension.";
			return result;
		}
		if (!std::filesystem::is_regular_file(fontSourcePath)) {
			result.message = "Font file not found.";
			return result;
		}

		// ソースと同じ階層にFontとAtlasを置く
		const std::filesystem::path directory = fontSourcePath.parent_path();
		const auto stem = fontSourcePath.stem();
		const auto fontJsonPath = GetFontDocumentPath(fontSourcePath);
		const std::filesystem::path atlasPath = directory / (stem.wstring() + kAtlasSuffix.data());
		const std::string fontAssetPath = RuntimePaths::ToAssetPath(fontJsonPath);
		const std::string atlasAssetPath = RuntimePaths::ToAssetPath(atlasPath);
		result.fontAssetPath = fontAssetPath;
		result.atlasAssetPath = atlasAssetPath;
		const bool alreadyGenerated =
			std::filesystem::is_regular_file(fontJsonPath) && std::filesystem::is_regular_file(atlasPath);

		// 登録済みの生成物は全Assetの再走査なしで再利用する
		if (!forceRegenerate && alreadyGenerated) {
			const AssetMeta* existingFont = database.FindByPath(fontAssetPath);
			const AssetMeta* existingAtlas = database.FindByPath(atlasAssetPath);
			if (existingFont && existingAtlas) {
				result.success = true;
				result.fontAssetID = existingFont->guid;
				result.atlasAssetID = existingAtlas->guid;
				return result;
			}
		}

		// 生成開始前の保存先とGUIDを保持する
		const auto scope = AssetDocumentRecovery::MakeScope(AssetDocumentSaveKind::Font);
		if (!scope.isWritable(fontJsonPath) || !scope.isWritable(atlasPath)) {
			result.message = "Choose a writable asset directory for the font.";
			return result;
		}
		std::array<AssetDocumentChange, 2> changes;
		auto& atlasChange = changes[0];
		auto& fontChange = changes[1];
		if (!AssetDocumentPublication::Prepare(database, atlasAssetPath, AssetType::Texture, atlasChange, result.message) ||
			!AssetDocumentPublication::Prepare(database, fontAssetPath, AssetType::Font, fontChange, result.message)) {
			return result;
		}

		// 生成途中の画像や文書をファイルへ出さない
		if (forceRegenerate || !alreadyGenerated) {
			MSDFAtlasGeneration::Result generated;
			if (prepared) {
				generated = std::move(*prepared);
			} else {
				std::u32string characters;
				GetRequiredCharacters(database, fontSourcePath, {}, characters);
				if (!MSDFAtlasGeneration::GenerateCharacters(fontSourcePath, characters, generated)) {
					result.message = "MSDF generation failed.";
					return result;
				}
			}
			fontChange.document = std::move(generated.document);
			fontChange.document["name"] = MakeFontName(Algorithm::PathToUTF8(stem));
			atlasChange.bytes = std::move(generated.atlasPNG);
		} else {
			// 未登録の既存生成物も同じ保存窓口で登録する
			if (!JsonFile::TryLoad(fontJsonPath, fontChange.document)) {
				result.message = "Could not load the existing font data.";
				return result;
			}
			atlasChange.bytes = StorageFileUtility::ReadVerifiedBytes(atlasPath, atlasChange.fileRevision);
		}

		// 対応するAtlasのGUIDを保存前に確定する
		if (!fontChange.document.is_object()) {
			result.message = "Invalid generated font data format.";
			return result;
		}
		fontChange.document["atlasTexture"] = ToString(atlasChange.metadata.guid);
		MSDFFontAsset font;
		if (!FromJson(fontChange.document, font) || font.glyphMap.empty() || atlasChange.bytes->empty()) {
			result.message = "Could not verify the generated font data.";
			return result;
		}
		fontChange.bytes = JsonCanonical::SerializeCanonical(fontChange.document, 2);
		if (fontChange.bytes->empty()) {
			result.message = "Could not write the .font.json file.";
			return result;
		}

		// 本体とmetaと索引をまとめて確定する
		if (!AssetDocumentPublication::Commit(database, changes, scope, result.message)) {
			return result;
		}
		result.fontAssetID = fontChange.metadata.guid;
		result.atlasAssetID = atlasChange.metadata.guid;
		PublishedAssetChanges::RecordMetadataWrite(database, result.fontAssetID);
		PublishedAssetChanges::RecordMetadataWrite(database, result.atlasAssetID);
		result.success = true;
		return result;
	} catch (const std::exception& error) {
		result.message = error.what();
		return result;
	}
}

Engine::MSDFFontGenerator::Result Engine::MSDFFontGenerator::EnsureGenerated(
	AssetDatabase& database, const std::filesystem::path& source, bool forceRegenerate) {

	return EnsureFont(database, source, forceRegenerate, nullptr);
}

Engine::MSDFFontGenerator::Result Engine::MSDFFontGenerator::PublishGenerated(
	AssetDatabase& database, const std::filesystem::path& source, MSDFAtlasGeneration::Result&& generated) {

	return EnsureFont(database, source, true, &generated);
}

std::filesystem::path Engine::MSDFFontGenerator::GetFontDocumentPath(const std::filesystem::path& source) {

	return source.parent_path() / (source.stem().wstring() + kFontJsonSuffix.data());
}

std::filesystem::path Engine::MSDFFontGenerator::ResolveSource(const AssetDatabase& database, AssetID font) {

	const auto path = database.ResolveFullPath(font);
	if (IsFontSourceExtension(path)) return path;
	const std::wstring name = path.filename().wstring();
	if (!name.ends_with(kFontJsonSuffix)) return {};
	const auto stem = name.substr(0, name.size() - kFontJsonSuffix.size());
	for (const auto* extension : {L".ttf", L".otf"}) {
		const auto candidate = path.parent_path() / (stem + extension);
		if (std::filesystem::is_regular_file(candidate)) return candidate;
	}
	return {};
}

void Engine::MSDFFontGenerator::AppendCharacters(std::u32string& characters, const std::string& text) {

	for (char32_t character : Algorithm::UTF8ToCodepoints(text)) {
		if (character >= U' ' && character != 0x7f) characters.push_back(character);
	}
}

std::string Engine::MSDFFontGenerator::FormatCharacters(const std::u32string& characters) {

	std::string text;
	for (char32_t character : characters) text += Algorithm::CodepointToUTF8(character);
	return text;
}

bool Engine::MSDFFontGenerator::GetRequiredCharacters(const AssetDatabase& database,
	const std::filesystem::path& source, const std::u32string& requested, std::u32string& characters) {

	characters = requested;
	if (const auto* meta = database.FindByPath(RuntimePaths::ToAssetPath(source))) {
		AppendCharacters(characters, meta->importerSettings.value("additionalCharacters", std::string{}));
	}
	const auto atlasDocument = GetFontDocumentPath(source);
	nlohmann::json document;
	MSDFFontAsset font;
	const bool loaded = JsonFile::TryLoad(atlasDocument, document) && FromJson(document, font);
	const auto unavailable = loaded ? document.value("missingCodepoints", std::vector<uint32_t>{}) : std::vector<uint32_t>{};
	bool missing = !loaded;
	for (char32_t character : characters) {
		if (!font.glyphMap.contains(character) && std::find(unavailable.begin(), unavailable.end(), character) == unavailable.end()) missing = true;
	}
	for (const auto& [character, glyph] : font.glyphMap) characters.push_back(character);
	characters.append(unavailable.begin(), unavailable.end());
	std::sort(characters.begin(), characters.end());
	characters.erase(std::unique(characters.begin(), characters.end()), characters.end());
	return missing;
}
