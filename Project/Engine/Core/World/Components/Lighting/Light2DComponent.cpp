#include "Light2DComponent.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>

void Engine::from_json(const nlohmann::json& in, Light2DComponent& light) {

	light.enabled = in.value("enabled", light.enabled);
	light.type = EnumAdapter<Light2DType>::FromString(in.value("type", "")).value_or(light.type);
	if (in.contains("color")) light.color = Color4::FromJson(in["color"]);
	light.intensity = in.value("intensity", light.intensity);
	light.renderingLayerMask = in.value("renderingLayerMask", light.renderingLayerMask);
	light.blend = EnumAdapter<Light2DBlend>::FromString(in.value("blend", "")).value_or(light.blend);
	light.overlap = EnumAdapter<Light2DOverlap>::FromString(in.value("overlap", "")).value_or(light.overlap);
	light.order = in.value("order", light.order);
	light.innerRadius = in.value("innerRadius", light.innerRadius);
	light.outerRadius = in.value("outerRadius", light.outerRadius);
	light.innerAngle = in.value("innerAngle", light.innerAngle);
	light.outerAngle = in.value("outerAngle", light.outerAngle);
	light.falloff = in.value("falloff", light.falloff);
	light.useNormalMap = in.value("useNormalMap", light.useNormalMap);
	light.normalMapDistance = in.value("normalMapDistance", light.normalMapDistance);
	light.spriteTexture = TryParseAssetGUID32Hex(in.value("spriteTexture", "")).value_or(AssetID{});
	if (in.contains("spriteSize")) light.spriteSize = Vector2::FromJson(in["spriteSize"]);
	if (in.contains("shape") && in["shape"].is_array()) {
		light.shape.clear();
		for (const auto& point : in["shape"]) {
			if (light.shape.size() == Light2DComponent::kMaxShapePoints) break;
			light.shape.push_back(Vector2::FromJson(point));
		}
	}
}

void Engine::to_json(nlohmann::json& out, const Light2DComponent& light) {

	out = {
		{"enabled", light.enabled},
		{"type", EnumAdapter<Light2DType>::ToString(light.type)},
		{"color", light.color.ToJson()},
		{"intensity", light.intensity},
		{"renderingLayerMask", light.renderingLayerMask},
		{"blend", EnumAdapter<Light2DBlend>::ToString(light.blend)},
		{"overlap", EnumAdapter<Light2DOverlap>::ToString(light.overlap)},
		{"order", light.order},
		{"innerRadius", light.innerRadius},
		{"outerRadius", light.outerRadius},
		{"innerAngle", light.innerAngle},
		{"outerAngle", light.outerAngle},
		{"falloff", light.falloff},
		{"useNormalMap", light.useNormalMap},
		{"normalMapDistance", light.normalMapDistance},
		{"spriteTexture", ToString(light.spriteTexture)},
		{"spriteSize", light.spriteSize.ToJson()},
		{"shape", nlohmann::json::array()},
	};
	for (const Vector2& point : light.shape) out["shape"].push_back(point.ToJson());
}
