#include "Light2DDrawBindings.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Math/Math.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/DxObject/Buffers/FrameConstantBufferAllocator.h>
#include <Engine/Core/Rendering/Renderer/Backends/Core/IRenderBackend.h>
#include <Engine/Core/Rendering/Renderer/Lighting/Interface/ILightExtractor.h>
#include <Engine/Core/Rendering/Textures/RuntimeTextureResolver.h>
#include <Engine/Core/World/Components/Lighting/Light2DComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Scene/Utility/SceneObjectUtility.h>

// c++
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>

namespace {

	using namespace Engine;

	constexpr size_t kMaxLights = 64;

	struct GPU2DLight {

		Vector4 color{};
		Vector4 originAndRadius{};
		Vector4 worldToLocal{};
		Vector4 angleAndFalloff{};
		Vector4 cookieAndNormal{};
		std::array<uint32_t, 4> options{};
		std::array<Vector4, Light2DComponent::kMaxShapePoints / 2> points{};
	};

	struct GPU2DLights {

		uint32_t count = 0;
		std::array<uint32_t, 3> padding{};
		std::array<GPU2DLight, kMaxLights> lights{};
	};

	static_assert(sizeof(GPU2DLight) == 224);
	static_assert(offsetof(GPU2DLights, lights) == 16);

	struct Candidate {

		const Light2DComponent* light;
		Entity entity;
	};

	bool TryMakeLight(const RenderDrawContext& context, ECSWorld& world, const Candidate& candidate, GPU2DLight& data) {

		const auto& light = *candidate.light;
		const Matrix4x4 transform = LightExtract::GetWorldMatrix(world, candidate.entity);
		const Vector3 origin = transform.GetTranslationValue();
		const Vector3 axisX = Vector3::TransferNormal({1.0f, 0.0f, 0.0f}, transform);
		const Vector3 axisY = Vector3::TransferNormal({0.0f, 1.0f, 0.0f}, transform);
		const float determinant = axisX.x * axisY.y - axisX.y * axisY.x;
		if (light.type != Light2DType::Global && std::abs(determinant) < 1e-6f) return false;

		const float outer = (std::max)(0.001f, light.outerRadius);
		const float inner = std::clamp(light.innerRadius, 0.0f, outer);
		const float outerAngle = std::clamp(light.outerAngle, 0.0f, 360.0f);
		const float innerAngle = std::clamp(light.innerAngle, 0.0f, outerAngle);
		const float colorScale = (std::max)(0.0f, light.intensity);

		data.color = {light.color.r * colorScale, light.color.g * colorScale, light.color.b * colorScale, light.color.a};
		data.originAndRadius = {origin.x, origin.y, inner, outer};
		if (light.type != Light2DType::Global) {
			data.worldToLocal = {axisY.y / determinant, -axisY.x / determinant, -axisX.y / determinant, axisX.x / determinant};
		}
		data.angleAndFalloff = {std::cos(outerAngle * Math::pi / 360.0f), std::cos(innerAngle * Math::pi / 360.0f),
			(std::max)(0.0f, light.falloff), 359.99f < outerAngle && 359.99f < innerAngle ? 1.0f : 0.0f};
		data.cookieAndNormal = {(std::max)(0.001f, light.spriteSize.x), (std::max)(0.001f, light.spriteSize.y),
			light.useNormalMap ? (std::max)(0.001f, light.normalMapDistance) : 0.0f, 0.0f};
		data.options = {static_cast<uint32_t>(light.type), static_cast<uint32_t>(light.blend),
			static_cast<uint32_t>(light.overlap), 0u};

		if (light.type == Light2DType::Freeform) {
			const size_t count = (std::min)(Light2DComponent::kMaxShapePoints, light.shape.size());
			if (count < 3) return false;
			data.options[3] = static_cast<uint32_t>(count);
			for (size_t i = 0; i < count; ++i) {
				auto& point = data.points[i / 2];
				const Vector2 position = light.shape[i];
				if (i % 2 == 0) { point.x = position.x; point.y = position.y; }
				else { point.z = position.x; point.w = position.y; }
			}
		} else if (light.type == Light2DType::Sprite) {
			if (!light.spriteTexture) return false;
			const auto cookie = RuntimeTextureResolver::ResolveBindless(*context.graphicsCore, context.assetDatabase,
				light.spriteTexture);
			if (!cookie.ownership || cookie.retry) return false;
			data.options[3] = cookie.srvIndex;
		}
		return true;
	}
}

void Engine::Light2DDrawBindings::BeginFrame() {

	cache_.clear();
}

D3D12_GPU_VIRTUAL_ADDRESS Engine::Light2DDrawBindings::GetAddress(const RenderDrawContext& context,
	const RenderItem& item, FrameConstantBufferAllocator& allocator) {

	const auto scenes = context.view && context.view->scenes.active ?
		context.view->scenes : SceneVisibility{ item.sceneInstanceID };
	const auto cached = std::find_if(cache_.begin(), cache_.end(), [&](const Entry& entry) {
		return entry.world == item.world && entry.scene == scenes.active &&
			entry.persistent == scenes.persistent && entry.layerMask == item.renderingLayerMask;
	});
	if (cached != cache_.end()) return cached->address;

	GPU2DLights data{};
	if (item.world) {
		std::vector<Candidate> candidates;
		item.world->ForEach<Light2DComponent>([&](const Entity& entity, const Light2DComponent& light) {
			if ((light.renderingLayerMask & item.renderingLayerMask) == 0 ||
				!LightExtract::IsVisible(*item.world, entity, light.enabled)) return;
			if (!scenes.Contains(SceneObjectUtility::GetSceneInstanceID(*item.world, entity))) return;
			candidates.push_back({&light, entity});
		});
		std::sort(candidates.begin(), candidates.end(), [](const Candidate& lhs, const Candidate& rhs) {
			const auto& a = *lhs.light;
			const auto& b = *rhs.light;
			const bool aGlobal = a.type == Light2DType::Global;
			const bool bGlobal = b.type == Light2DType::Global;
			if (aGlobal != bGlobal) return aGlobal;
			if (a.order != b.order) return a.order < b.order;
			return lhs.entity.index < rhs.entity.index;
		});
		for (const Candidate& candidate : candidates) {
			if (data.count == data.lights.size()) break;
			if (TryMakeLight(context, *item.world, candidate, data.lights[data.count])) ++data.count;
		}
	}

	auto& graphics = context.graphicsCore->GetDXObject();
	const std::span bytes{reinterpret_cast<const uint8_t*>(&data), sizeof(data)};
	const auto size = offsetof(GPU2DLights, lights) + sizeof(GPU2DLight) * data.count;
	const auto buffer = allocator.AllocateAndUploadBytes(graphics.GetResourceRetirement(), graphics.GetDevice(), bytes.first(size));
	cache_.push_back({item.world, scenes.active, scenes.persistent, item.renderingLayerMask, buffer.gpuAddress});
	return buffer.gpuAddress;
}
