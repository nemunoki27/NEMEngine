#include "SkyboxRendererComponent.h"

//============================================================================
//	SkyboxRendererComponent classMethods
//============================================================================
void Engine::from_json(const nlohmann::json& in, SkyboxRendererComponent& component) {

	component.material = ParseAssetID(in, "material");
	component.iblIntensity = in.value("iblIntensity", component.iblIntensity);
	component.physicalEnvironmentEnabled = in.value("physicalEnvironmentEnabled", component.physicalEnvironmentEnabled);
	component.visible = in.value("visible", component.visible);
	component.renderingLayerMask = in.value("renderingLayerMask", component.renderingLayerMask) & kRenderingLayerMaskBits;
}

void Engine::to_json(nlohmann::json& out, const SkyboxRendererComponent& component) {

	out["material"] = ToAssetReferenceJson(component.material);
	out["iblIntensity"] = component.iblIntensity;
	out["physicalEnvironmentEnabled"] = component.physicalEnvironmentEnabled;
	out["visible"] = component.visible;
	out["renderingLayerMask"] = component.renderingLayerMask & kRenderingLayerMaskBits;
}
