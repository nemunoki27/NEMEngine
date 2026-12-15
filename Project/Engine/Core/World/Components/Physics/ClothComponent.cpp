#include "ClothComponent.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/ECS/World/PendingStorageCleanup.h>

// c++
#include <algorithm>
#include <cmath>

using namespace Engine;

namespace {

	ClothRecord& EnsureCloth(ECSWorld& world, Entity entity, ClothComponent& component) {

		auto& storage = world.GetStorage().Get<ClothStorage>();
		const auto owner = world.GetUUID(entity);
		auto* record = storage.TryGet(component.handle);
		if (record && record->owner == owner) return *record;
		component.handle = storage.Emplace(ClothRecord{record ? record->settings : ClothSettings{}, {}, owner});
		return *storage.TryGet(component.handle);
	}

	void ClearSimulation(ClothRuntime& runtime) {

		const auto revision = runtime.revision;
		runtime = {};
		runtime.revision = revision + 1;
	}

	void ApplySettings(ClothRecord& record, ClothSettings next) {

		const auto previous = record.GetSettingsState();
		record.settings = std::move(next);
		record.OnSettingsChanged(previous);
	}
}

void ClothRecord::OnSettingsChanged(const ClothSettings& previous) {

	settings.fasteners = std::clamp(settings.fasteners, 2, kMaxPrimitiveDivide + 1);
	const ClothSettings defaults;
	auto bounded = [](float value, float fallback, float lo, float hi) {
		return std::isfinite(value) ? std::clamp(value, lo, hi) : fallback;
	};
	settings.foldDepth = bounded(settings.foldDepth, defaults.foldDepth, 0.0f, 1000.0f);
	settings.stretchCompliance = bounded(settings.stretchCompliance, defaults.stretchCompliance, 0.0f, 1.0f);
	settings.shearCompliance = bounded(settings.shearCompliance, defaults.shearCompliance, 0.0f, 1.0f);
	settings.bendCompliance = bounded(settings.bendCompliance, defaults.bendCompliance, 0.0f, 1.0f);
	settings.damping = bounded(settings.damping, defaults.damping, 0.0f, 100.0f);
	settings.gravityScale = bounded(settings.gravityScale, defaults.gravityScale, -100.0f, 100.0f);
	settings.windStrength = bounded(settings.windStrength, defaults.windStrength, 0.0f, 100.0f);
	settings.gustStrength = bounded(settings.gustStrength, defaults.gustStrength, 0.0f, 100.0f);
	settings.gustFrequency = bounded(settings.gustFrequency, defaults.gustFrequency, 0.0f, 100.0f);
	settings.thickness = bounded(settings.thickness, defaults.thickness, 0.0f, 10.0f);
	if (!std::isfinite(settings.windDirection.x) || !std::isfinite(settings.windDirection.y) ||
		!std::isfinite(settings.windDirection.z)) settings.windDirection = defaults.windDirection;
	if (previous.pinMode != settings.pinMode || previous.edge != settings.edge || previous.foldDepth != settings.foldDepth ||
		previous.fasteners != settings.fasteners || previous.enabled != settings.enabled ||
		previous.playInEditMode != settings.playInEditMode) ClearSimulation(runtime);
}

bool Engine::IsClothPlane(const PrimitiveRendererComponent* renderer) {

	return renderer && renderer->renderSpace == PrimitiveRenderSpace::World3D && renderer->type == PrimitiveType::Plane;
}

const Engine::PrimitiveMeshShape* Engine::FindClothShape(const ECSWorld& world, Entity owner) {

	const auto* filter = world.TryGetComponentForBinding<MeshFilterComponent>(owner);
	if (filter && filter->procedural && filter->shape.type == PrimitiveType::Plane &&
		world.TryGetComponentForBinding<MeshRendererComponent>(owner)) {
		return &filter->shape;
	}
	const auto* renderer = world.TryGetComponentForBinding<PrimitiveRendererComponent>(owner);
	return IsClothPlane(renderer) ? renderer : nullptr;
}

void Engine::to_json(nlohmann::json& out, const ClothSettings& s) {

	out = {{"pinMode", EnumAdapter<ClothPinMode>::ToString(s.pinMode)}, {"edge", EnumAdapter<ClothEdge>::ToString(s.edge)},
		{"enabled", s.enabled}, {"playInEditMode", s.playInEditMode}, {"windDirection", s.windDirection.ToJson()},
		{"fasteners", s.fasteners}, {"foldDepth", s.foldDepth}, {"stretchCompliance", s.stretchCompliance},
		{"shearCompliance", s.shearCompliance},
		{"bendCompliance", s.bendCompliance}, {"damping", s.damping}, {"gravityScale", s.gravityScale},
		{"windEnabled", s.windEnabled}, {"receiveSceneWind", s.receiveSceneWind}, {"windCollisionMask", s.windCollisionMask},
		{"windStrength", s.windStrength}, {"gustStrength", s.gustStrength}, {"gustFrequency", s.gustFrequency},
		{"thickness", s.thickness}, {"collisionMask", s.collisionMask}};
}

void Engine::from_json(const nlohmann::json& in, ClothSettings& s) {

	s.pinMode = EnumAdapter<ClothPinMode>::FromString(in.value("pinMode", "")).value_or(s.pinMode);
	s.edge = EnumAdapter<ClothEdge>::FromString(in.value("edge", "")).value_or(s.edge);
	if (in.contains("windDirection")) s.windDirection = Vector3::FromJson(in.at("windDirection"));
	s.enabled = in.value("enabled", s.enabled);
	s.playInEditMode = in.value("playInEditMode", s.playInEditMode);
	s.fasteners = in.value("fasteners", s.fasteners);
	s.foldDepth = in.value("foldDepth", s.foldDepth);
	s.stretchCompliance = in.value("stretchCompliance", s.stretchCompliance);
	s.shearCompliance = in.value("shearCompliance", s.shearCompliance);
	s.bendCompliance = in.value("bendCompliance", s.bendCompliance);
	s.damping = in.value("damping", s.damping);
	s.gravityScale = in.value("gravityScale", s.gravityScale);
	s.windEnabled = in.value("windEnabled", s.windEnabled);
	s.receiveSceneWind = in.value("receiveSceneWind", s.receiveSceneWind);
	s.windCollisionMask = in.value("windCollisionMask", s.windCollisionMask);
	s.windStrength = in.value("windStrength", s.windStrength);
	s.gustStrength = in.value("gustStrength", s.gustStrength);
	s.gustFrequency = in.value("gustFrequency", s.gustFrequency);
	s.thickness = in.value("thickness", s.thickness);
	s.collisionMask = in.value("collisionMask", s.collisionMask);
}

void ClothComponent::InitializeStorage(ECSWorld& world, const Entity& owner, ClothComponent& component) {

	EnsureCloth(world, owner, component);
}

void ClothComponent::OnAdded(ECSWorld& world, const Entity& owner, ClothComponent& component) {

	InitializeStorage(world, owner, component);
}

void ClothComponent::OnRemoved(ECSWorld&, const Entity&) {}

void ClothComponent::ReleaseStorage(ECSWorld& world, const Entity& owner, ClothComponent& component) {

	auto& storage = world.GetStorage().Get<ClothStorage>();
	const auto* record = storage.TryGet(component.handle);
	if (record && record->owner == world.GetUUID(owner)) storage.Release(component.handle);
	component.handle = {};
}

void ClothComponent::CloneStorage(const ECSWorld& sourceWorld, ECSWorld& destinationWorld, const Entity& owner,
	const ClothComponent& source, ClothComponent& destination) {

	const auto* storage = sourceWorld.GetStorage().TryGet<ClothStorage>();
	const auto* record = storage ? storage->TryGet(source.handle) : nullptr;
	destination.handle = destinationWorld.GetStorage().Get<ClothStorage>().Emplace(
		ClothRecord{record ? record->settings : ClothSettings{}, {}, destinationWorld.GetUUID(owner)});
}


void ClothComponent::DeserializeECS(ECSWorld& world, const Entity& owner, const nlohmann::json& in, ClothComponent& component) {

	ApplySettings(EnsureCloth(world, owner, component), in.get<ClothSettings>());
}

void ClothComponent::SerializeECS(const ECSWorld& world, const Entity&, const ClothComponent& component, nlohmann::json& out) {

	const auto* storage = world.GetStorage().TryGet<ClothStorage>();
	const auto* record = storage ? storage->TryGet(component.handle) : nullptr;
	to_json(out, record ? record->settings : ClothSettings{});
}

const ClothRecord* Engine::TryGetCloth(const ECSWorld& world, Entity owner) {

	const auto* component = world.TryGetComponentForBinding<ClothComponent>(owner);
	const auto* storage = world.GetStorage().TryGet<ClothStorage>();
	return component && storage ? storage->TryGet(component->handle) : nullptr;
}

ClothRecord* Engine::TryGetCloth(ECSWorld& world, Entity owner) {

	auto* component = world.TryGetComponentForBinding<ClothComponent>(owner);
	if (!component) return nullptr;
	auto& record = EnsureCloth(world, owner, *component);
	TrackPendingStorage<ClothComponent, ClothStorage>(world, owner, &ClothComponent::handle);
	return &record;
}


void Engine::SetClothSettings(ECSWorld& world, Entity owner, const ClothSettings& settings) {

	if (auto* record = TryGetCloth(world, owner)) {
		ApplySettings(*record, settings);
		world.MarkComponentModified<ClothComponent>(owner);
	}
}

void Engine::ResetCloth(ECSWorld& world, Entity owner) {

	if (auto* record = TryGetCloth(world, owner)) {
		ClearSimulation(record->runtime);
		world.MarkRenderDataModified(owner);
	}
}
