#include "ManagedMotionAnimationSettings.h"

//============================================================================
//	include
//============================================================================
#include "ManagedScriptRuntime.h"
#include "ManagedScriptUtility.h"
#include <Engine/Core/World/Components/Animation/MotionAnimationComponent.h>
#include <Engine/Core/World/Components/Transform/SplineComponent.h>

// c++
#include <algorithm>
#include <cmath>
#include <limits>

using namespace Engine;

namespace {

	bool RequestMotionAnimation(MotionAnimationRuntime& runtime, int32_t command, double time) {

		if (command < 1 || command > 9 || !std::isfinite(time) || time < 0) return false;
		runtime.seekTime = time;
		runtime.request = command;
		return true;
	}
}

int32_t ManagedScriptRuntime::MotionAnimationCommandCallback(ManagedNativeEntity entity, int32_t command, double time) {

	auto* world = ResolveWorld(entity);
	const auto target = ResolveEntity(entity);
	if (!world || !world->IsAlive(target)) return 0;
	auto* record = TryGetMotionAnimation(*world, target);
	return record && RequestMotionAnimation(record->runtime, command, time);
}

int32_t ManagedScriptRuntime::ConsumeMotionAnimationEventsCallback(ManagedNativeEntity entity, uint64_t* segments,
	int32_t capacity, uint64_t* cycles, uint64_t* completions) {

	auto* world = ResolveWorld(entity);
	const auto target = ResolveEntity(entity);
	if (!cycles || !completions || capacity < 0 || !world || !world->IsAlive(target)) return -1;
	auto* record = TryGetMotionAnimation(*world, target);
	if (!record) return -1;
	auto& runtime = record->runtime;
	if (runtime.pendingSegments.size() > (std::numeric_limits<int32_t>::max)()) return -1;
	const auto count = static_cast<int32_t>(runtime.pendingSegments.size());
	if (count > capacity) return count;
	if (count > 0) {
		if (!segments) return -1;
		std::copy(runtime.pendingSegments.begin(), runtime.pendingSegments.end(), segments);
	}
	*cycles = runtime.pendingCycles;
	*completions = runtime.pendingCompletions;
	runtime.pendingSegments.clear();
	runtime.pendingCycles = runtime.pendingCompletions = 0;
	return count;
}

bool Engine::ReadMotionAnimationSettings(ECSWorld& world, Entity entity, nlohmann::json& data) {

	const auto* record = TryGetMotionAnimation(world, entity);
	if (!record) return false;
	data = record->settings;
	return true;
}

bool Engine::ApplyMotionAnimationSettings(ECSWorld& world, Entity entity, const nlohmann::json& data) {

	auto* record = TryGetMotionAnimation(world, entity);
	if (!record) return false;
	if (data.contains("command")) {
		return RequestMotionAnimation(record->runtime, data.at("command").get<int32_t>(), data.value("time", 0.0));
	}
	if (data.contains("targetNative") || data.contains("splineNative")) {
		const bool spline = data.contains("splineNative");
		const auto& value = data.at(spline ? "splineNative" : "targetNative");
		ManagedNativeEntity native{};
		native.world.index = value.at("world").at("index").get<uint32_t>();
		native.world.generation = value.at("world").at("generation").get<uint32_t>();
		native.index = value.at("index").get<uint32_t>();
		native.generation = value.at("generation").get<uint32_t>();
		Entity reference = Entity::Null();
		if (native.IsValid()) {
			if (ResolveWorld(native) != &world || !world.IsAlive(ResolveEntity(native))) return false;
			reference = ResolveEntity(native);
			if (world.IsPendingDestroy(reference)) return false;
			if (spline && !world.TryGetComponentForBinding<SplineComponent>(reference)) return false;
		}
		if (spline) {
			record->settings.spline = native.IsValid() ? SceneEntityReference::FromEntity(world, reference) : SceneEntityReference{};
			record->runtime.hasSplineOverride = native.IsValid();
			record->runtime.splineOverride = reference;
			record->runtime.splineSamples.clear();
			record->runtime.resourcesDirty = true;
		} else {
			record->settings.target = native.IsValid() ? SceneEntityReference::FromEntity(world, reference) : SceneEntityReference{};
			record->runtime.hasTargetOverride = native.IsValid();
			record->runtime.targetOverride = reference;
			if (data.value("capture", true)) record->runtime.request = 9;
		}
		world.MarkComponentModified<MotionAnimationComponent>(entity);
		return true;
	}
	nlohmann::json current = record->settings;
	current.merge_patch(data);
	auto candidate = current.get<MotionAnimationSettings>();
	if (!data.contains("timeSource")) PreserveTimeSourceRuntime(record->settings.timeSource, candidate.timeSource);
	SetMotionAnimationSettings(world, entity, candidate);
	return true;
}
