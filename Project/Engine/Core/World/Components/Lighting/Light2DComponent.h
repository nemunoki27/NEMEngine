#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/ECS/Components/Registry/ComponentTypeRegistry.h>
#include <Engine/Core/Assets/AssetTypes.h>
#include <Engine/Core/Foundation/Math/Color.h>
#include <Engine/Core/Foundation/Math/Vector2.h>

// c++
#include <cstddef>
#include <vector>

namespace Engine {

	enum class Light2DType : uint8_t { Global, Spot, Freeform, Sprite };
	enum class Light2DBlend : uint8_t { Multiply, Additive };
	enum class Light2DOverlap : uint8_t { Additive, AlphaBlend };

	struct Light2DComponent {

		static constexpr ComponentChangeChannel kChangeChannels = ComponentChangeChannel::Lighting;
		static constexpr ComponentChangeChannel kTransformChannels = ComponentChangeChannel::Lighting;
		static constexpr size_t kMaxShapePoints = 16;

		bool enabled = true;
		Light2DType type = Light2DType::Global;
		Color4 color = Color4::White();
		float intensity = 1.0f;
		uint32_t renderingLayerMask = 1u;
		Light2DBlend blend = Light2DBlend::Multiply;
		Light2DOverlap overlap = Light2DOverlap::Additive;
		int32_t order = 0;
		float innerRadius = 0.0f;
		float outerRadius = 5.0f;
		float innerAngle = 360.0f;
		float outerAngle = 360.0f;
		float falloff = 0.5f;
		bool useNormalMap = false;
		float normalMapDistance = 3.0f;
		AssetID spriteTexture{};
		Vector2 spriteSize{ 5.0f, 5.0f };
		std::vector<Vector2> shape{
			{ -2.5f, -2.5f }, { 2.5f, -2.5f }, { 2.5f, 2.5f }, { -2.5f, 2.5f },
		};
	};

	void from_json(const nlohmann::json& in, Light2DComponent& light);
	void to_json(nlohmann::json& out, const Light2DComponent& light);
} // Engine
