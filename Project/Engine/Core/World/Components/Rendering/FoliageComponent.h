#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/AssetTypes.h>
#include <Engine/Core/Foundation/Math/Quaternion.h>
#include <Engine/Core/Foundation/Math/Vector3.h>
#include <Engine/Core/World/ECS/Components/Registry/ComponentTypeRegistry.h>

#include <vector>

namespace Engine {

	struct FoliageInstance {
		Vector3 position{};
		Quaternion rotation = Quaternion::Identity();
		float scale = 1.0f;
	};

	struct FoliageLayer {
		AssetID foliage{};
		std::vector<FoliageInstance> instances;
		AssetID resolvedModel{};
		float maxContactOffset = 0.0f;
	};

	struct FoliageBendState {
		Vector3 wind{}, contact{};
		float time = 0.0f;
	};

	struct FoliageImpulse {
		Vector3 position{}, direction{};
		float radius = 1.0f, strength = 1.0f;
	};

	struct FoliageMotionComponent {
		static constexpr ComponentChangeChannel kChangeChannels = ComponentChangeChannel::Render;
		static constexpr ComponentChangeChannel kTransformChannels = ComponentChangeChannel::Render;
		bool enabled = true;
		AssetID foliage{};
		float windMultiplier = 1.0f;
		bool contactEnabled = true;
		uint32_t collisionMask = UINT32_MAX, windCollisionMask = UINT32_MAX;
		bool deformRaytracing = false;
		FoliageBendState bend{};
		std::vector<FoliageImpulse> impulses;
	};

	struct FoliageRendererComponent {
		static constexpr ComponentChangeChannel kChangeChannels = ComponentChangeChannel::Render;
		static constexpr ComponentChangeChannel kTransformChannels = ComponentChangeChannel::Render;
		bool enabled = true;
		float windMultiplier = 1.0f;
		bool contactEnabled = true;
		uint32_t collisionMask = UINT32_MAX, windCollisionMask = UINT32_MAX;
		std::vector<FoliageLayer> layers;
		std::vector<FoliageBendState> bends;
		std::vector<FoliageImpulse> impulses;
	};

	void from_json(const nlohmann::json& in, FoliageMotionComponent& component);
	void to_json(nlohmann::json& out, const FoliageMotionComponent& component);
	void from_json(const nlohmann::json& in, FoliageRendererComponent& component);
	void to_json(nlohmann::json& out, const FoliageRendererComponent& component);
}
