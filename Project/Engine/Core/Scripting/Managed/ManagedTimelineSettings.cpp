#include "ManagedTimelineSettings.h"

//============================================================================
//	include
//============================================================================
#include "ManagedScriptUtility.h"
#include <Engine/Core/World/Components/Animation/TimelinePlayerComponent.h>

using namespace Engine;

bool Engine::ReadTimelinePlayerSettings(ECSWorld& world, Entity entity, nlohmann::json& data) {

	const auto* record = TryGetTimelinePlayer(world, entity);
	if (!record) return false;
	const auto& settings = record->settings;
	data = {{"enabled", settings.enabled}, {"playOnStart", settings.playOnStart},
		{"playInEditMode", settings.playInEditMode}, {"speed", settings.speed}, {"startDelay", settings.startDelay},
		{"loop", settings.loop}, {"priority", settings.priority}, {"events", nlohmann::json::array()}};
	const auto& runtime = record->runtime;
	for (const auto& event : runtime.notifications) {
		const auto target = MakeNativeEntity(world, event.target);
		data["events"].push_back({{"name", event.name}, {"time", event.time}, {"floatParam", event.floatParam},
			{"intParam", event.intParam}, {"stringParam", event.stringParam}, {"targetNative", {
				{"world", {{"index", target.world.index}, {"generation", target.world.generation}}},
				{"index", target.index}, {"generation", target.generation}}}});
	}
	return true;
}

bool Engine::ApplyTimelinePlayerSettings(ECSWorld& world, Entity entity, const nlohmann::json& data) {

	auto* record = TryGetTimelinePlayer(world, entity);
	if (!record) return false;
	if (data.value("consumeEvents", false)) {
		record->runtime.notifications.clear();
		return true;
	}
	// 対象の割り当てとパラメーターは再生設定の更新に含めない
	const auto next = data.get<TimelinePlayerSettings>();
	auto& settings = record->settings;
	settings.enabled = next.enabled;
	settings.playOnStart = next.playOnStart;
	settings.playInEditMode = next.playInEditMode;
	settings.speed = next.speed;
	settings.startDelay = next.startDelay;
	settings.loop = next.loop;
	settings.priority = next.priority;
	world.MarkComponentModified<TimelinePlayerComponent>(entity);
	return true;
}
