#pragma once

#include "MSDFAtlasGeneration.h"
#include <Engine/Core/Assets/AssetTypes.h>

#include <chrono>
#include <future>
#include <map>
#include <memory>
#include <unordered_set>

namespace Engine {

	class ECSWorld;
	class ECSWorldLifetime;

	class FontCharacterUpdates {
	public:
		using Clock = std::chrono::steady_clock;

		void Request(const std::filesystem::path& source, const std::u32string& characters = {});
		void Tick(AssetDatabase& database, ECSWorld* world, Clock::time_point now);

	private:

		struct RequestData {
			std::u32string characters;
			Clock::time_point lastChange;
			bool scheduled = false;
		};

		struct FontCoverage {
			uint64_t revision = 0;
			bool loaded = false;
			std::filesystem::path source;
			std::unordered_set<char32_t> characters;
		};

		void Observe(AssetDatabase& database, ECSWorld& world, Clock::time_point now);
		bool StartGeneration(AssetDatabase& database, const std::filesystem::path& source, const std::u32string& requested, bool fromScene);

		std::map<AssetID, FontCoverage> coverage_;
		std::map<std::filesystem::path, RequestData> sceneRequests_;
		std::map<std::filesystem::path, RequestData> pending_;
		std::weak_ptr<const ECSWorldLifetime> observedWorld_;
		uint64_t observedWorldRevision_ = 0;
		uint64_t observedAssetRevision_ = 0;
		uint64_t observedStructureRevision_ = 0;
		Clock::time_point nextScan_{};
		std::filesystem::path activeSource_;
		std::u32string activeCharacters_;
		bool activeFromScene_ = false;
		uint64_t activeFontRevision_ = 0;
		uint64_t activeSourceRevision_ = 0;
		std::future<MSDFAtlasGeneration::Result> active_;
	};
}
