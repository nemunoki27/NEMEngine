#include "FontCharacterUpdates.h"
#include "MSDFFontGenerator.h"

#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/World/Components/Rendering/TextRendererComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

#include <algorithm>

namespace {

	using namespace Engine;
	using namespace std::chrono_literals;
	constexpr auto kUpdateInterval = 200ms;
	constexpr auto kInputDelay = 350ms;

	uint64_t GetRevision(const AssetDatabase& database, const std::filesystem::path& path) {

		const auto* meta = database.FindByPath(RuntimePaths::ToAssetPath(path));
		return meta ? database.GetContentRevision(meta->guid) : 0;
	}
}

void Engine::FontCharacterUpdates::Request(const std::filesystem::path& source, const std::u32string& characters) {

	if (source.empty() || !RuntimePaths::CanWritePath(source)) return;
	auto& request = pending_[source];
	request.characters.append(characters);
	request.lastChange = Clock::now();
}

void Engine::FontCharacterUpdates::Observe(AssetDatabase& database, ECSWorld& world, Clock::time_point now) {

	using namespace MSDFFontGenerator;
	std::map<std::filesystem::path, std::u32string> missing;
	world.ForEach<TextRendererComponent>([&](const Entity&, const TextRendererComponent& renderer) {
		if (!renderer.font || renderer.text.empty()) return;
		auto& coverage = coverage_[renderer.font];
		const uint64_t revision = database.GetContentRevision(renderer.font);
		if (!coverage.loaded || coverage.revision != revision) {
			coverage = {};
			coverage.loaded = true;
			coverage.revision = revision;
			coverage.source = ResolveSource(database, renderer.font);
			nlohmann::json document;
			const auto path = database.ResolveFullPath(renderer.font);
			if (IsFontSourceExtension(path) || !JsonFile::TryLoad(path, document) || !document.is_object()) return;
			const auto addCharacter = [&](const nlohmann::json& codepoint) {
				if (codepoint.is_number_unsigned()) coverage.characters.insert(codepoint.get<uint32_t>());
			};
			if (const auto glyphs = document.find("glyphs"); glyphs != document.end() && glyphs->is_array()) {
				for (const auto& glyph : *glyphs) {
					if (!glyph.is_object()) continue;
					if (const auto codepoint = glyph.find("unicode"); codepoint != glyph.end()) addCharacter(*codepoint);
					else if (const auto legacyCodepoint = glyph.find("codepoint"); legacyCodepoint != glyph.end()) addCharacter(*legacyCodepoint);
				}
			}
			if (const auto knownMissing = document.find("missingCodepoints"); knownMissing != document.end() && knownMissing->is_array()) {
				for (const auto& codepoint : *knownMissing) addCharacter(codepoint);
			}
		}
		if (coverage.source.empty()) return;
		std::u32string characters;
		AppendCharacters(characters, renderer.text);
		std::erase_if(characters, [&](char32_t character) { return coverage.characters.contains(character); });
		if (!characters.empty()) missing[coverage.source].append(characters);
	});
	std::erase_if(sceneRequests_, [&](const auto& request) { return !missing.contains(request.first); });
	for (auto& [source, characters] : missing) {
		std::sort(characters.begin(), characters.end());
		characters.erase(std::unique(characters.begin(), characters.end()), characters.end());
		auto& request = sceneRequests_[source];
		if (request.characters != characters) request = {std::move(characters), now};
	}
}

void Engine::FontCharacterUpdates::Tick(AssetDatabase& database, ECSWorld* world, Clock::time_point now) {

	using namespace MSDFFontGenerator;
	const bool scan = now >= nextScan_;
	if (scan || (activeFromScene_ && active_.valid() && active_.wait_for(0ms) == std::future_status::ready)) {
		if (scan) nextScan_ = now + kUpdateInterval;
		if (world) {
			if (observedWorld_.lock() != world->GetLifetime() || observedWorldRevision_ != world->GetDataRevision() ||
				observedAssetRevision_ != database.GetContentRevision() || observedStructureRevision_ != database.GetStructureRevision()) {
				Observe(database, *world, now);
				observedWorld_ = world->GetLifetime();
				observedWorldRevision_ = world->GetDataRevision();
				observedAssetRevision_ = database.GetContentRevision();
				observedStructureRevision_ = database.GetStructureRevision();
			}
		} else {
			observedWorld_.reset();
			sceneRequests_.clear();
		}
	}
	if (active_.valid()) {
		if (active_.wait_for(0ms) != std::future_status::ready) return;
		try {
			auto generated = active_.get();
			const auto request = sceneRequests_.find(activeSource_);
			const bool stillNeeded = !activeFromScene_ || (request != sceneRequests_.end() &&
				std::any_of(activeCharacters_.begin(), activeCharacters_.end(), [&](char32_t character) {
					return request->second.characters.find(character) != std::u32string::npos;
				}));
			if (!stillNeeded) return;
			if (activeSourceRevision_ != GetRevision(database, activeSource_) ||
				activeFontRevision_ != GetRevision(database, GetFontDocumentPath(activeSource_))) {
				if (activeFromScene_) request->second.scheduled = false;
				else Request(activeSource_, activeCharacters_);
			} else if (generated.atlasPNG.empty()) {
				Logger::Output(LogType::Engine, spdlog::level::warn, "[フォント] MSDF生成に失敗しました {}", Algorithm::PathToUTF8(activeSource_));
			} else {
				const auto missing = FormatCharacters(generated.missing);
				const auto result = PublishGenerated(database, activeSource_, std::move(generated));
				if (result.success) {
					if (!missing.empty()) Logger::Output(LogType::Engine, spdlog::level::warn,
						"[フォント] {} に収録されていない文字 {}", Algorithm::PathToUTF8(activeSource_.filename()), missing);
				} else {
					Logger::Output(LogType::Engine, spdlog::level::warn, "[フォント] {} {}", Algorithm::PathToUTF8(activeSource_), result.message);
				}
			}
		} catch (const std::exception& error) {
			Logger::Output(LogType::Engine, spdlog::level::warn, "[フォント] {}", error.what());
		}
	}
	for (auto it = pending_.begin(); it != pending_.end();) {
		if (now - it->second.lastChange < kInputDelay) { ++it; continue; }
		const auto request = pending_.extract(it++);
		if (StartGeneration(database, request.key(), request.mapped().characters, false)) return;
	}
	if (!scan) return;
	for (auto& [source, request] : sceneRequests_) {
		if (request.scheduled || now - request.lastChange < kInputDelay) continue;
		request.scheduled = true;
		if (StartGeneration(database, source, request.characters, true)) return;
	}
}

bool Engine::FontCharacterUpdates::StartGeneration(AssetDatabase& database, const std::filesystem::path& source,
	const std::u32string& requested, bool fromScene) {

	using namespace MSDFFontGenerator;
	try {
		if (!RuntimePaths::CanWritePath(source)) return false;
		std::u32string characters;
		if (!GetRequiredCharacters(database, source, requested, characters)) return false;
		activeSource_ = source;
		activeCharacters_ = requested;
		activeFromScene_ = fromScene;
		activeSourceRevision_ = GetRevision(database, source);
		activeFontRevision_ = GetRevision(database, GetFontDocumentPath(source));
		active_ = std::async(std::launch::async, [source, characters = std::move(characters)] {
			MSDFAtlasGeneration::Result result;
			MSDFAtlasGeneration::GenerateCharacters(source, characters, result);
			return result;
		});
		return true;
	} catch (const std::exception& error) {
		Logger::Output(LogType::Engine, spdlog::level::warn, "[フォント] {} {}", Algorithm::PathToUTF8(source), error.what());
		return false;
	}
}
