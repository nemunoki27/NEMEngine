#include "FoliageComponent.h"

#include <cmath>

namespace {

	template<class T>
	void ReadMotion(const nlohmann::json& in, T& component) {

		component = {};
		component.enabled = in.value("enabled", true);
		component.windMultiplier = in.value("windMultiplier", 1.0f);
		if (!std::isfinite(component.windMultiplier)) component.windMultiplier = 1.0f;
		component.contactEnabled = in.value("contactEnabled", true);
		component.collisionMask = in.value("collisionMask", UINT32_MAX);
		component.windCollisionMask = in.value("windCollisionMask", UINT32_MAX);
	}

	template<class T>
	void WriteMotion(nlohmann::json& out, const T& component) {

		out = {{"enabled", component.enabled}, {"windMultiplier", component.windMultiplier},
			{"contactEnabled", component.contactEnabled}, {"collisionMask", component.collisionMask},
			{"windCollisionMask", component.windCollisionMask}};
	}
}

void Engine::from_json(const nlohmann::json& in, FoliageMotionComponent& component) {

	ReadMotion(in, component);
	component.foliage = ParseAssetID(in, "foliage");
	component.deformRaytracing = in.value("deformRaytracing", false);
}

void Engine::to_json(nlohmann::json& out, const FoliageMotionComponent& component) {

	WriteMotion(out, component);
	out["foliage"] = ToAssetReferenceJson(component.foliage);
	out["deformRaytracing"] = component.deformRaytracing;
}

void Engine::from_json(const nlohmann::json& in, FoliageRendererComponent& component) {

	ReadMotion(in, component);
	const auto layers = in.find("layers");
	if (layers == in.end() || !layers->is_array()) return;
	component.layers.reserve(layers->size());
	for (const auto& entry : *layers) {
		auto& layer = component.layers.emplace_back();
		layer.foliage = ParseAssetID(entry, "foliage");
		const auto instances = entry.find("instances");
		if (instances == entry.end() || !instances->is_array()) continue;
		layer.instances.reserve(instances->size());
		for (const auto& value : *instances) {
			FoliageInstance instance;
			if (value.contains("position")) instance.position = Vector3::FromJson(value.at("position"));
			if (value.contains("rotation")) instance.rotation = Quaternion::FromJson(value.at("rotation"));
			instance.scale = value.value("scale", 1.0f);
			if (!std::isfinite(instance.scale) || instance.scale <= 0.0f) continue;
			layer.instances.push_back(instance);
		}
	}
}

void Engine::to_json(nlohmann::json& out, const FoliageRendererComponent& component) {

	WriteMotion(out, component);
	auto& layers = out["layers"] = nlohmann::json::array();
	for (const auto& layer : component.layers) {
		nlohmann::json instances = nlohmann::json::array();
		for (const auto& instance : layer.instances) {
			instances.push_back({{"position", instance.position.ToJson()}, {"rotation", instance.rotation.ToJson()}, {"scale", instance.scale}});
		}
		layers.push_back({{"foliage", ToAssetReferenceJson(layer.foliage)}, {"instances", std::move(instances)}});
	}
}
