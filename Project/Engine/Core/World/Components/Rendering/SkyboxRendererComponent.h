#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/ECS/Components/Registry/ComponentTypeRegistry.h>
#include <Engine/Core/Assets/AssetTypes.h>
#include <Engine/Core/Assets/RenderComponentTypes.h>
#include <Engine/Core/Foundation/Math/Color.h>

namespace Engine {

	//============================================================================
	//	SkyboxRendererComponent struct
	//	シーンの背景cubemapを描画する
	//============================================================================
	struct SkyboxRendererComponent {

		// 背景と環境光に使う素材
		AssetID material{};
		MaterialInstanceParameters materialInstance{};
		RendererPropertyBlock propertyBlock{};
		// cubemapから作る拡散IBL環境光の強さ
		float iblIntensity = 1.0f;
		// GGX環境光と金属の拡散抑制を使う
		bool physicalEnvironmentEnabled = false;
		// Cameraの描画対象レイヤー
		uint32_t renderingLayerMask = 1u;
		// 表示フラグ
		bool visible = true;
	};

	// json変換
	void from_json(const nlohmann::json& in, SkyboxRendererComponent& component);
	void to_json(nlohmann::json& out, const SkyboxRendererComponent& component);

} // Engine
