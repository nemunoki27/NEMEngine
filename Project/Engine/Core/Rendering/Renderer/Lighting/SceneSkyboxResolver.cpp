#include "SceneSkyboxResolver.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Renderer/Backends/Core/IRenderItemExtractor.h>
#include <Engine/Core/Rendering/Textures/RuntimeTextureResolver.h>
#include <Engine/Core/Rendering/Textures/GPUTextureResource.h>
#include <Engine/Core/Rendering/Renderer/Lighting/EnvironmentSpecularMap.h>
#include <Engine/Core/Rendering/Renderer/Lighting/AtmosphereEnvironment.h>
#include <Engine/Core/World/Components/Rendering/SkyboxRendererComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Scene/Utility/SceneObjectUtility.h>

//============================================================================
//	SceneSkyboxResolver classMethods
//============================================================================
Engine::SceneSkyboxInfo Engine::SceneSkyboxResolver::Resolve(
	GraphicsCore& graphicsCore, AssetDatabase* assetDatabase, RenderAssetLibrary* assets,
	ECSWorld* world, uint32_t cullingMask, bool environment, UUID sceneInstance) {

	SceneSkyboxInfo info{};
	if (!world || !assetDatabase) {
		return info;
	}
	if (environment) {
		info = graphicsCore.GetAtmosphereEnvironment().Resolve(graphicsCore, *world, cullingMask, sceneInstance);
		if (info.found) return info;
	}
	if (!assets) return info;

	// 背景と環境光で同じSkyboxを選ぶ
	const SkyboxRendererComponent* skybox = Find(*world, cullingMask, sceneInstance);
	if (!skybox) {
		return info;
	}

	const auto* material = assets->LoadMaterial(skybox->material);
	if (!material || material->domain != MaterialDomain::Skybox) return info;
	const auto& instance = skybox->propertyBlock.Resolve(skybox->materialInstance);
	const auto* cubemapValue = instance.FindByName("cubemapTexture");
	if (!cubemapValue) cubemapValue = material->parameters.FindByName("cubemapTexture");
	const auto* cubemapID = cubemapValue ? std::get_if<AssetID>(&cubemapValue->value) : nullptr;
	if (!cubemapID || !*cubemapID) return info;
	const GPUTextureResource* cubemap = RuntimeTextureResolver::Resolve(graphicsCore, assetDatabase, *cubemapID, TextureColorSpace::Linear);
	if (!cubemap || !cubemap->resource || cubemap->srvIndex == UINT32_MAX ||
		cubemap->resource->GetDesc().DepthOrArraySize != 6) {
		return info;
	}

	info.cubemapIndex = cubemap->srvIndex;
	info.cubemapAssetID = *cubemapID;
	const auto* color = instance.Find(MaterialParameterSemantic::BaseColor);
	if (!color) color = material->parameters.Find(MaterialParameterSemantic::BaseColor);
	if (color) {
		if (const auto* value = std::get_if<Color4>(&color->value)) info.color = *value;
	}
	info.iblIntensity = skybox->iblIntensity;
	info.physicalEnvironmentEnabled = skybox->physicalEnvironmentEnabled;
	if (environment && info.physicalEnvironmentEnabled && graphicsCore.GetDXObject().GetDxCommand()->IsRecording()) {
		// RTと通常描画で同じ生成世代を参照する
		auto& specular = graphicsCore.GetEnvironmentSpecularMap();
		specular.Update(graphicsCore, info.cubemapAssetID, info.cubemapIndex, cubemap->ownership);
		info.specularIndex = specular.GetCubemapIndex();
		info.brdfIndex = specular.GetBRDFIndex();
		info.irradianceIndex = specular.GetIrradianceIndex();
	}
	info.found = true;
	return info;
}

const Engine::SkyboxRendererComponent* Engine::SceneSkyboxResolver::Find(ECSWorld& world, uint32_t cullingMask, UUID sceneInstance) {

	const SkyboxRendererComponent* skybox = nullptr;
	const auto scenes = SceneVisibility::Resolve(world).ForScene(sceneInstance);
	int priority = 0;
	world.ForEach<SkyboxRendererComponent>([&](const Entity& entity, const SkyboxRendererComponent& component) {

		// 他のRendererと同じ可視レイヤーで選別する
		const int candidate = scenes.Priority(SceneObjectUtility::GetSceneInstanceID(world, entity));
		if (candidate <= priority || !component.material ||
			!RenderItemExtract::IsVisible(world, entity, component.visible) ||
			(RenderItemExtract::GetVisibilityLayerMask(world, entity) & cullingMask) == 0) {
			return;
		}
		priority = candidate;
		skybox = &component;
	});
	return skybox;
}
