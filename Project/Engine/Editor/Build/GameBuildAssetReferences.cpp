#include "GameBuildAssetCollector.h"
#include <Engine/Editor/Assets/Importer/Font/MSDFFontGenerator.h>
#include <Engine/Editor/Assets/Importer/Font/MSDFAtlasGeneration.h>
#include <Engine/Core/Rendering/Assets/MSDFFontAsset.h>
#include <Engine/Core/World/Prefab/Serialization/PrefabBaseDocument.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include "GameBuildUtility.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/Scene/Serialization/SceneAssetStorage.h>
#include <Engine/Core/World/Scene/Serialization/SceneStorageJournal.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Database/AssetDependencyScanner.h>
#include <Engine/Core/Assets/Utility/AssetTypeResolver.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Rendering/Meshes/Import/ModelFileDependencyCollector.h>
#include <Engine/Core/Rendering/Materials/MaterialPaintDocument.h>
#include <Engine/Core/Rendering/Textures/TextureAssetResolver.h>

// c++
#include <array>
#include <fstream>
#include <regex>
#include <sstream>

// assimp
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

namespace Engine {

	using namespace GameBuildUtility;
	using BuildFileEntry = GameBuildFileEntry;

	void GameBuildAssetCollector::InspectFile(const Engine::AssetMeta& meta, const std::filesystem::path& source) {

		if (meta.type == AssetType::ShaderGraph) needsGraphShaderSources_ = true;
		const std::string extension = Engine::Algorithm::ToLower(Engine::Algorithm::PathToUTF8(source.extension()));
		if (meta.type != AssetType::Text && (extension == ".json" || AssetTypeResolver::IsJsonAssetFile(meta.type, source))) {

			nlohmann::json data = LoadJson(source);
			if (!data.is_discarded() && !data.is_null()) {
				if ((meta.type == AssetType::Scene || meta.type == AssetType::Prefab) && data.contains("paintSources")) {
					if (!RestoreMaterialPaintSources(database_, data)) {
						errors_.push_back("Could not restore paint data: " + meta.assetPath);
						return;
					}
					data.erase("paintSources");
				}
				if (meta.type == Engine::AssetType::Scene) {
					CollectExternalActors(meta, source, data);
				}
				if (meta.type == AssetType::Scene || meta.type == AssetType::Prefab) CollectTextCharacters(data, meta.assetPath, meta.guid);
				InspectJson(data, meta.assetPath, AssetTypeResolver::IsJsonAssetFile(meta.type, source));
			}
		}
		if (extension == ".hlsl" || extension == ".hlsli") {
			CollectShaderIncludes(source);
		}
		if (meta.type == Engine::AssetType::Mesh) {
			CollectModelSidecars(source);
		}
	}

	void GameBuildAssetCollector::CollectExternalActors(
		const Engine::AssetMeta& sceneMeta, const std::filesystem::path& scenePath, const nlohmann::json& sceneData) {

		if (!sceneData.contains("ExternalActors") || !sceneData["ExternalActors"].is_array()) {
			return;
		}

		const auto issues = sceneStorage_->Validate(scenePath, sceneMeta.guid);
		if (!issues.empty()) {
			for (const auto& issue : issues) {
				errors_.push_back(issue.detail + " scene=" + sceneMeta.assetPath +
								  " path=" + Engine::Algorithm::PathToUTF8(issue.actorPath) +
								  " / See Validate and Repair Scene Data in the Project panel.");
			}
			return;
		}
		const std::filesystem::path actorRoot = Engine::SceneAssetStorage::ResolveActorRoot(scenePath, sceneMeta.guid);
		for (const nlohmann::json& actorID : sceneData["ExternalActors"]) {

			if (!actorID.is_string() || !Engine::TryParseUUID16Hex(actorID.get<std::string>())) {
				errors_.push_back("Invalid External Actor ID: " + sceneMeta.assetPath);
				continue;
			}
			const std::filesystem::path actorPath = actorRoot / (actorID.get<std::string>() + ".actor.json");
			const std::string assetPath = Engine::RuntimePaths::ToAssetPath(actorPath);
			if (assetPath.empty() || !std::filesystem::is_regular_file(actorPath)) {
				errors_.push_back("External Actor not found: " + Engine::Algorithm::PathToUTF8(actorPath));
				continue;
			}

			AddFile(actorPath, ToBuildDestination(assetPath));
			const nlohmann::json actor = LoadJson(actorPath);
			if (actor.is_object()) {
				CollectTextCharacters(actor, assetPath, sceneMeta.guid);
				InspectJson(actor, assetPath, false);
			}
		}
	}

	void GameBuildAssetCollector::InspectJson(const nlohmann::json& node, const std::string& sourcePath, bool indexed) {

		// 構文解析をAssetDatabaseと共有し、製品収集の方針はここで適用する
		AssetDependencyScanner::IDReferences candidates;
		AssetDependencyScanner::PathReferences paths;
		AssetDependencyScanner::ScanReferences(node, candidates, paths, true);
		for (const auto& [id, type] : candidates) {
			if (const auto* meta = database_.Find(id)) {
				AddAsset(id, meta->assetPath.starts_with("Library/PaintData/"));
			} else if (!indexed && type != AssetType::Unknown) {
				AddWarning(currentAsset_, id, sourcePath, DescribeReference(node, ToString(id), type));
			}
		}
		for (const auto& [path, type] : paths) {
			if (const auto* meta = database_.FindByPath(path)) {
				AddAsset(meta->guid);
			} else if (type == AssetType::Shader && (StartsWith(path, "Engine/Assets/") || StartsWith(path, "GameAssets/") ||
														StartsWith(path, "package://"))) {
				AddLogicalFile(path);
			}
		}
	}

	void GameBuildAssetCollector::CollectShaderIncludes(const std::filesystem::path& shaderPath) {

		std::error_code ec;
		const std::filesystem::path normalized = std::filesystem::weakly_canonical(shaderPath, ec);
		const std::string key =
			Engine::Algorithm::ConvertString((ec ? shaderPath.lexically_normal() : normalized).generic_wstring());
		if (!scannedShaderFiles_.insert(key).second) {
			return;
		}

		std::ifstream file(shaderPath);
		if (!file.is_open()) {
			return;
		}

		static const std::regex kIncludePattern(R"(^\s*#\s*include\s*[<"]([^>"]+)[>"])");
		std::string line;
		while (std::getline(file, line)) {

			std::smatch match;
			if (!std::regex_search(line, match, kIncludePattern) || match.size() < 2) {
				continue;
			}

			const std::filesystem::path includeName = Engine::Algorithm::PathFromUTF8(match[1].str());
			const std::array<std::filesystem::path, 3> candidates = {
				shaderPath.parent_path() / includeName,
				Engine::RuntimePaths::GetEngineAssetPath("Rendering") / includeName,
				Engine::RuntimePaths::GetGameRoot() / "GameAssets/Shaders" / includeName,
			};
			for (const std::filesystem::path& candidate : candidates) {

				if (!std::filesystem::is_regular_file(candidate, ec) || ec) {
					ec.clear();
					continue;
				}
				const std::string assetPath = Engine::RuntimePaths::ToAssetPath(candidate);
				AddLogicalFile(assetPath);
				CollectShaderIncludes(candidate);
				break;
			}
		}
	}

	void GameBuildAssetCollector::CollectModelSidecars(const std::filesystem::path& modelPath) {

		std::vector<std::filesystem::path> dependencies;
		std::string diagnostic;
		const bool loaded = ModelFileDependencyCollector::Collect(modelPath, dependencies, diagnostic);
		// 実際に読んだ文書と解決済み画像を製品へ含める
		for (const auto& path : dependencies) {
			const auto assetPath = RuntimePaths::ToAssetPath(path);
			if (!assetPath.empty()) {
				AddLogicalFile(assetPath);
			}
		}
		if (!loaded) {
			Logger::Output(LogType::Engine, spdlog::level::warn, "モデルの依存ファイルを収集できません path={} 内容={}",
				Algorithm::PathToUTF8(modelPath), diagnostic);
		}
	}
}

void Engine::GameBuildAssetCollector::CollectTextCharacters(const nlohmann::json& node, const std::string& path, AssetID owner) {

	if (node.is_array()) {
		for (const auto& item : node) CollectTextCharacters(item, path, owner);
		return;
	}
	if (!node.is_object()) return;
	const auto collect = [&](const nlohmann::json& textRenderer) {
		if (!textRenderer.is_object()) return;
		const auto font = ParseAssetID(textRenderer, "font");
		const auto text = textRenderer.find("text");
		if (font && text != textRenderer.end() && text->is_string()) {
			MSDFFontGenerator::AppendCharacters(fontCharacters_[font][{owner, path}], text->get_ref<const std::string&>());
		}
	};
	if (const auto component = node.find("TextRenderer"); component != node.end()) collect(*component);
	if (node.value("Type", nlohmann::json{}) == "TextRenderer" && node.contains("Value")) collect(node["Value"]);

	const auto modifications = node.find("Modifications");
	if (modifications != node.end() && modifications->is_array()) {
		std::unordered_map<Engine::UUID, nlohmann::json> overridden;
		for (const auto& item : *modifications) {
			if (!item.is_object()) continue;
			const auto field = item.value("Path", nlohmann::json{});
			const auto target = item.value("Target", nlohmann::json{});
			if (!target.is_string() || !item.contains("Value")) continue;
			const auto id = TryParseUUID16Hex(target.get_ref<const std::string&>());
			if (!id) continue;
			if (field == "TextRenderer/font") overridden[*id]["font"] = item["Value"];
			if (field == "TextRenderer/text") overridden[*id]["text"] = item["Value"];
		}
		if (!overridden.empty()) {
			const auto prefab = ParseAssetID(node, "PrefabAsset");
			const auto base = PrefabBaseDocument::LoadPrefabBaseEntities(database_, prefab);
			for (auto& [target, values] : overridden) {
				const auto entity = base.find(target);
				if (entity != base.end()) {
					const auto component = entity->second.components.find("TextRenderer");
					if (component != entity->second.components.end()) {
						for (const auto* key : {"text", "font"}) {
							if (!values.contains(key) && component->contains(key)) values[key] = (*component)[key];
						}
					}
				}
				collect(values);
			}
		}
	}
	for (auto it = node.begin(); it != node.end(); ++it) {
		if (it.key() != "paintSources") CollectTextCharacters(it.value(), path, owner);
	}
}

void Engine::GameBuildAssetCollector::PrepareFontCharacters() {

	using namespace MSDFFontGenerator;
	for (const auto& [font, usages] : fontCharacters_) {
		const auto path = database_.ResolveFullPath(font);
		if (path.empty()) continue;
		const auto source = ResolveSource(database_, font);
		std::u32string requested;
		if (const auto* meta = database_.FindByPath(RuntimePaths::ToAssetPath(source))) {
			AppendCharacters(requested, meta->importerSettings.value("additionalCharacters", std::string{}));
		}
		const auto additional = requested;
		for (const auto& [usage, characters] : usages) requested.append(characters);
		std::u32string characters;
		if (!source.empty() && RuntimePaths::CanWritePath(source) && GetRequiredCharacters(database_, source, requested, characters)) {
			MSDFAtlasGeneration::Result generated;
			if (!MSDFAtlasGeneration::GenerateCharacters(source, characters, generated)) {
				errors_.push_back("Could not generate the font MSDF: " + Algorithm::PathToUTF8(source) +
					" / " + usages.begin()->first.second);
				continue;
			}
			const auto result = PublishGenerated(database_, source, std::move(generated));
			if (!result.success) {
				errors_.push_back("Could not save the font: " + Algorithm::PathToUTF8(source) + " / " + result.message);
				continue;
			}
		}
		nlohmann::json document;
		MSDFFontAsset asset;
		if (!JsonFile::TryLoad(path, document) || !FromJson(document, asset)) {
			AddWarning(usages.begin()->first.first, font, usages.begin()->first.second,
				"Could not load font data: " + Algorithm::PathToUTF8(path));
			continue;
		}
		const auto reportMissing = [&](AssetID owner, const std::string& usagePath, const std::u32string& used) {
			std::u32string missing;
			for (char32_t character : used) {
				if (!asset.glyphMap.contains(character)) missing.push_back(character);
			}
			std::sort(missing.begin(), missing.end());
			missing.erase(std::unique(missing.begin(), missing.end()), missing.end());
			if (!missing.empty()) AddWarning(owner, font, usagePath,
				"Font " + Algorithm::PathToUTF8(path.filename()) + " missing glyphs: " + FormatCharacters(missing));
		};
		for (const auto& [usage, used] : usages) reportMissing(usage.first, usage.second, used);
		if (!additional.empty()) reportMissing(font, RuntimePaths::ToAssetPath(source), additional);
	}
}
