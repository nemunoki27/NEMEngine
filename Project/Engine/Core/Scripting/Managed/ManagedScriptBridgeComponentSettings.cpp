#include "ManagedScriptRuntime.h"

//============================================================================
//	include
//============================================================================
#include "ManagedScriptUtility.h"
#include "ManagedCameraSettings.h"
#include "ManagedMotionAnimationSettings.h"
#include "ManagedTimelineSettings.h"
#include "ManagedRendererSettings.h"
#include "ManagedLightSettings.h"
#include <Engine/Core/Animation/Clips/AnimationClipAsset.h>
#include <Engine/Core/World/Components/Physics/ClothComponent.h>
#include <Engine/Core/World/Components/Physics/CollisionComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Core/Physics/Collision/CollisionDetection.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/World/Components/Rendering/TrailRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/BeamRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/HexTilingComponent.h>
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>
#include <Engine/Core/World/Components/Rendering/MaterialPaintComponent.h>
#include <Engine/Core/World/Components/Rendering/ParticleSystemComponent.h>
#include <Engine/Core/World/Components/Rendering/FlipbookAnimationComponent.h>
#include <Engine/Core/World/Components/Animation/SkinnedAnimationComponent.h>
#include <Engine/Core/World/Components/Animation/MotionAnimationComponent.h>
#include <Engine/Core/World/Components/Animation/TimelinePlayerComponent.h>
#include <Engine/Core/World/Components/Time/TimerComponent.h>
#include <Engine/Core/World/Components/Lighting/DayNightCycleComponent.h>
#include <Engine/Core/World/Components/Lighting/Light2DComponent.h>
#include <Engine/Core/World/Components/Animation/SimpleAnimationComponent.h>
#include <Engine/Core/World/Components/UI/UISelectableComponent.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/World/ECS/Systems/Context/SystemContext.h>
#include <Engine/Core/World/Components/Animation/TextCharAnimationComponent.h>
#include <Engine/Core/World/Components/Animation/AnimationClipPlayerComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>

// c++
#include <cmath>
#include <algorithm>
#include <limits>
#include <unordered_set>

using namespace Engine;
using namespace Engine::ManagedCameraSettings;

namespace {

	nlohmann::json WriteNativeReference(const ManagedNativeEntity& reference) {

		return {{"world", {{"index", reference.world.index}, {"generation", reference.world.generation}}},
			{"index", reference.index}, {"generation", reference.generation}};
	}

	ManagedNativeEntity ReadNativeReference(const nlohmann::json& value) {

		ManagedNativeEntity reference{};
		reference.world.index = value.at("world").at("index").get<uint32_t>();
		reference.world.generation = value.at("world").at("generation").get<uint32_t>();
		reference.index = value.at("index").get<uint32_t>();
		reference.generation = value.at("generation").get<uint32_t>();
		return reference;
	}

	TimeSourceSettings* ResolveComponentTimeSource(ECSWorld& world, Entity entity, int32_t type) {
		switch (type) {
		case 0: if (auto* component = world.TryGetComponentForBinding<AnimationClipPlayerComponent>(entity)) return &component->timeSource; break;
		case 8: return TryGetParticleSystemTimeSource(world, entity);
		case 9: if (auto* component = world.TryGetComponentForBinding<FlipbookAnimationComponent>(entity)) return &component->timeSource; break;
		case 26: if (auto* component = world.TryGetComponentForBinding<SkinnedAnimationComponent>(entity)) return &component->timeSource; break;
		case 81: if (auto* component = world.TryGetComponentForBinding<TextCharAnimationComponent>(entity)) return &component->timeSource; break;
		case 70: if (auto* component = world.TryGetComponentForBinding<SimpleAnimationComponent>(entity)) return &component->timeSource; break;
		case 71: if (auto* component = world.TryGetComponentForBinding<TimerComponent>(entity)) return &component->timeSource; break;
		case 75: if (auto* component = world.TryGetComponentForBinding<DayNightCycleComponent>(entity)) return &component->timeSource; break;
		case 72: if (auto* record = TryGetMotionAnimation(world, entity)) return &record->settings.timeSource; break;
		case 77: if (auto* record = TryGetTrailRenderer(world, entity)) return &record->settings.timeSource; break;
		case 78: if (auto* record = TryGetBeamRenderer(world, entity)) return &record->settings.timeSource; break;
		case 76: if (auto* record = TryGetTimelinePlayer(world, entity)) return &record->settings.timeSource; break;
		}
		return nullptr;
	}

	void ClearLegacyUnscaledTime(ECSWorld& world, Entity entity, int32_t type) {
		if (type == 0) {
			if (auto* component = world.TryGetComponentForBinding<AnimationClipPlayerComponent>(entity)) component->unscaledTime = false;
		}
		if (type == 8) {
			if (auto* component = world.TryGetComponentForBinding<ParticleSystemComponent>(entity)) component->useUnscaledTime = false;
		}
		if (type == 70) {
			if (auto* component = world.TryGetComponentForBinding<SimpleAnimationComponent>(entity)) component->settings.unscaledTime = false;
		}
	}
}


//============================================================================
//	ManagedScriptRuntime componentSettingsMethods
//============================================================================
int32_t ManagedScriptRuntime::CopyComponentSettingsCallback(ManagedNativeEntity entity, int32_t type,
	char* buffer, int32_t capacity) {

	try {
		auto* world = ResolveWorld(entity);
		const auto target = ResolveEntity(entity);
		if (!world || !world->IsAlive(target)) return -1;
		nlohmann::json data;
		if (const auto* lightSettings = ResolveLightInfluenceSettings(*world, target, type)) {
			data = *lightSettings;
			data["shadowExclusionTargets"] = nlohmann::json::array();
			for (const auto& exclusion : lightSettings->shadowExclusions) {
				const auto reference = MakeNativeEntity(*world, ResolveLightShadowExclusion(*world, target, exclusion));
				data["shadowExclusionTargets"].push_back(WriteNativeReference(reference));
			}
		} else if (type == 0) {
			const auto* component = world->TryGetComponentForBinding<AnimationClipPlayerComponent>(target);
			if (!component) return -1;
			data = *component;
		} else if (type == 14) {
			const auto* component = world->TryGetComponentForBinding<MeshRendererComponent>(target);
			if (!component) return -1;
			SerializeMeshRenderer(*component, GetMeshSubMeshesForBinding(*world, target, *component), data);
			data["renderSettings"] = component->renderSettings;
		} else if (type == 83) {
			auto* component = world->TryGetComponentForBinding<MaterialPaintComponent>(target);
			if (!component) return -1;
			data = *component;
		} else if (type == 82) {
			const auto* record = TryGetCloth(*world, target);
			if (!record) return -1;
			data = record->settings;
		} else if (type == 79) {
			const auto* component = world->TryGetComponentForBinding<HexTilingComponent>(target);
			if (!component) return -1;
			auto& enabled = data["subMeshEnabled"] = nlohmann::json::array();
			const auto* mesh = world->TryGetComponentForBinding<MeshRendererComponent>(target);
			const auto subMeshes = mesh ? GetMeshSubMeshesForBinding(*world, target, *mesh) : std::span<SubMeshMaterial>{};
			for (uint32_t index = 0; index < subMeshes.size(); ++index) {
				enabled.push_back(IsHexTilingSubMeshEnabled(*component, subMeshes[index], index));
			}
		} else if (type == 77) {
			const auto* record = TryGetTrailRenderer(*world, target);
			if (!record) return -1;
			data = {{"widthCurve", record->settings.widthCurve.channel}, {"colorGradient", record->settings.colorGradient.channels},
				{"renderSettings", record->settings.renderSettings}};
		} else if (type == 78) {
			const auto* record = TryGetBeamRenderer(*world, target);
			if (!record) return -1;
			data = {{"widthCurve", record->settings.widthCurve.channel}, {"renderSettings", record->settings.renderSettings}};
		} else if (const auto* settings = ResolveRendererSettings(*world, target, type)) {
			data = {{"renderSettings", *settings}};
		} else if (type == 16 || type == 17) {
			const auto* camera = ResolveCamera(*world, target, type);
			const auto* context = GetCurrentContext();
			if (!camera || !context || !context->renderAssetLibrary || !context->assetDatabase) return -1;
			auto& library = *context->renderAssetLibrary;
			library.Init(context->assetDatabase);
			data = nlohmann::json::object();
			data["cameraInstanceID"] = world->GetBindingComponentInstanceID(target, type);
			data["renderPassesAsset"] = ToString(camera->renderPasses);
			data["renderPassesRevision"] = library.GetRenderPassesRevision(camera->renderPasses);
			if (const auto* passes = ResolvePasses(*camera, library)) data["renderPasses"] = ToJson(*passes);
		} else if (type == 70) {
			const auto* component = world->TryGetComponentForBinding<SimpleAnimationComponent>(target);
			if (!component) return -1;
			data = *component;
		} else if (type == 35) {
			const auto* component = world->TryGetComponentForBinding<UISelectableComponent>(target);
			if (!component) return -1;
			data = *component;
		} else if (type == 71) {
			const auto* component = world->TryGetComponentForBinding<TimerComponent>(target);
			if (!component) return -1;
			data = *component;
		} else if (type == 76) {
			if (!ReadTimelinePlayerSettings(*world, target, data)) return -1;
		} else if (type == 75) {
			const auto* component = world->TryGetComponentForBinding<DayNightCycleComponent>(target);
			if (!component) return -1;
			data = *component;
		} else if (type == 72) {
			if (!ReadMotionAnimationSettings(*world, target, data)) return -1;
		} else if (type == 87) {
			const auto* component = world->TryGetComponentForBinding<Light2DComponent>(target);
			if (!component) return -1;
			data = *component;
		} else if (type == 8 || type == 9 || type == 26 || type == 81) {
			if (!ResolveComponentTimeSource(*world, target, type)) return -1;
			data = nlohmann::json::object();
		} else return -1;
		if (const auto* source = ResolveComponentTimeSource(*world, target, type)) {
			data["timeSource"] = *source;
			const auto reference = MakeNativeEntity(*world, ResolveTimeSourceEntity(*world, target, *source));
			data["timeSourceNative"] = WriteNativeReference(reference);
		}
		const auto text = data.dump();
		if (text.size() > 16 * 1024 * 1024) return -1;
		if (capacity <= static_cast<int32_t>(text.size())) return static_cast<int32_t>(text.size());
		return CopyStringToBuffer(text, buffer, capacity);
	} catch (...) { return -1; }
}

int32_t ManagedScriptRuntime::ApplyComponentSettingsCallback(ManagedNativeEntity entity, int32_t type,
	const char* buffer, int32_t size) {

	if (!buffer || size <= 0 || size > 16 * 1024 * 1024) return 0;
	try {
		auto* world = ResolveWorld(entity);
		const auto target = ResolveEntity(entity);
		if (!world || !world->IsAlive(target)) return 0;
		const auto data = nlohmann::json::parse(buffer, buffer + size);
		if (type == 83) {
			auto* paint = world->TryGetComponentForBinding<MaterialPaintComponent>(target);
			if (!paint) return 0;
			const auto* context = GetCurrentContext();
			const auto validAsset = [&](AssetID id, AssetType kind) {
				if (!id) return true;
				const auto* meta = context && context->assetDatabase ? context->assetDatabase->Find(id) : nullptr;
				return meta && meta->type == kind;
			};
			if (data.contains("maskTexture")) {
				const AssetID id = ParseAssetID(data, "maskTexture");
				if (!validAsset(id, AssetType::Texture)) return 0;
				paint->mask = id;
			} else {
				const auto index = data.at("index").get<size_t>();
				if (paint->layers.size() <= index) return 0;
				auto& layer = paint->layers[index];
				const auto& value = data.at("value");
				if (layer.channel != value.at("channel").get<uint32_t>()) return 0;
				const auto id = ParseAssetID(value, "paintMaterial");
				if (id != layer.material && !validAsset(id, AssetType::PaintMaterial)) return 0;
				const auto contrast = value.at("heightContrast").get<float>();
				if (!std::isfinite(contrast) || contrast < 0.0f || 32.0f < contrast) return 0;
				layer = {id, layer.channel, value.at("visible").get<bool>(), value.at("heightBlend").get<bool>(), contrast};
			}
			world->MarkComponentModified<MaterialPaintComponent>(target);
			return 1;
		}
		if ((type == 84 || type == 85) && data.contains("push")) {
			const auto& push = data.at("push");
			FoliageImpulse impulse;
			impulse.position = Vector3::FromJson(push.at("position"));
			impulse.direction = Vector3::FromJson(push.at("direction"));
			impulse.radius = push.at("radius").get<float>();
			impulse.strength = push.at("strength").get<float>();
			if (!std::isfinite(impulse.position.Length()) || !std::isfinite(impulse.direction.Length()) ||
				!std::isfinite(impulse.radius) || !std::isfinite(impulse.strength) || impulse.radius <= 0.0f) return 0;
			if (type == 84) {
				auto* motion = world->TryGetComponentForBinding<FoliageMotionComponent>(target);
				if (!motion) return 0;
				motion->impulses.push_back(impulse);
			} else {
				auto* renderer = world->TryGetComponentForBinding<FoliageRendererComponent>(target);
				if (!renderer) return 0;
				renderer->impulses.push_back(impulse);
			}
			return 1;
		}
		if (type == 87) {
			auto* light = world->TryGetComponentForBinding<Light2DComponent>(target);
			if (!light) return 0;
			const auto& shape = data.at("shape");
			if (!shape.is_array() || shape.size() < 3 || Light2DComponent::kMaxShapePoints < shape.size()) return 0;
			std::vector<Vector2> points;
			points.reserve(shape.size());
			for (const auto& value : shape) {
				const Vector2 point = Vector2::FromJson(value);
				if (!std::isfinite(point.x) || !std::isfinite(point.y)) return 0;
				points.push_back(point);
			}
			light->shape = std::move(points);
			world->MarkComponentModified(target, type);
			return 1;
		}
		if (type == 82) {
			const auto* record = TryGetCloth(*world, target);
			if (!record) return 0;
			if (data.contains("reset")) {
				ResetCloth(*world, target);
				return 1;
			}
			auto candidate = record->settings;
			from_json(data, candidate);
			SetClothSettings(*world, target, candidate);
			return 1;
		}
		if (type == 79) {
			auto* component = world->TryGetComponentForBinding<HexTilingComponent>(target);
			if (!component) return 0;
			const auto index = data.at("subMeshIndex").get<uint32_t>();
			const auto* mesh = world->TryGetComponentForBinding<MeshRendererComponent>(target);
			const auto subMeshes = mesh ? GetMeshSubMeshesForBinding(*world, target, *mesh) : std::span<SubMeshMaterial>{};
			if (subMeshes.size() <= index) return 0;
			const bool enabled = data.at("subMeshEnabled").get<bool>();
			if (IsHexTilingSubMeshEnabled(*component, subMeshes[index], index) == enabled) return 1;
			SetHexTilingSubMeshEnabled(*component, subMeshes[index], index, enabled);
			world->MarkComponentModified(target, type);
			return 1;
		}
		if (auto* settings = ResolveLightInfluenceSettings(*world, target, type)) {
			const auto operation = data.value("lightShadowExclusionPatch", std::string{});
			if (operation == "Clear") {
				if (settings->shadowExclusions.empty()) return 1;
				settings->shadowExclusions.clear();
			}
			else {
				if (operation != "Set" && operation != "Remove") return 0;
				const auto& value = data.at("targetNative");
				const auto reference = ReadNativeReference(value);
				const Entity excluded = ResolveEntity(reference);
				if (ResolveWorld(reference) != world || !world->IsAlive(excluded)) return 0;
				auto& values = settings->shadowExclusions;
				const auto matches = [&](const auto& entry) { return ResolveLightShadowExclusion(*world, target, entry) == excluded; };
				if (operation == "Remove") {
					if (std::erase_if(values, matches) == 0) return 1;
				}
				else {
					const bool includeChildren = data.value("includeChildren", false);
					auto found = std::find_if(values.begin(), values.end(), matches);
					if (found != values.end() && found->includeChildren == includeChildren) return 1;
					if (found == values.end()) found = values.insert(values.end(), LightShadowExclusion{});
					found->target = SceneEntityReference::FromEntity(*world, excluded);
					found->runtimeTargetID = world->GetUUID(excluded);
					found->includeChildren = includeChildren;
				}
			}
			world->MarkComponentModified(target, type);
			return 1;
		}
		auto restoreTimeSource = [&] {
			auto* source = ResolveComponentTimeSource(*world, target, type);
			if (!source || !data.contains("timeSourceNative") || source->mode != TimeSourceMode::Explicit) return;
			const auto& value = data.at("timeSourceNative");
			const auto reference = ReadNativeReference(value);
			if (!reference.IsValid() || ResolveWorld(reference) != world || !world->IsAlive(ResolveEntity(reference))) return;
			const auto persisted = SceneEntityReference::FromEntity(*world, ResolveEntity(reference));
			if (persisted.sourceAsset == source->source.sourceAsset && persisted.localFileID == source->source.localFileID)
				source->runtimeSourceID = world->GetUUID(ResolveEntity(reference));
		};
		if (data.value("renderSettingsPatch", false)) {
			auto* settings = ResolveRendererSettings(*world, target, type);
			if (!settings) return 0;
			auto candidate = *settings;
			from_json(data.at("renderSettings"), candidate);
			if (candidate != *settings) {
				*settings = candidate;
				world->MarkComponentModified(target, type);
			}
			return 1;
		}
		if (data.value("timeSourcePatch", false)) {
			auto* source = ResolveComponentTimeSource(*world, target, type);
			if (!source) return 0;
			auto candidate = data.at("timeSource").get<TimeSourceSettings>();
			const auto& value = data.at("timeSourceNative");
			ManagedNativeEntity reference{};
			reference.world.index = value.at("world").at("index").get<uint32_t>();
			reference.world.generation = value.at("world").at("generation").get<uint32_t>();
			reference.index = value.at("index").get<uint32_t>();
			reference.generation = value.at("generation").get<uint32_t>();
			if (reference.IsValid()) {
				if (ResolveWorld(reference) != world || !world->IsAlive(ResolveEntity(reference))) return 0;
				candidate.source = SceneEntityReference::FromEntity(*world, ResolveEntity(reference));
				candidate.runtimeSourceID = world->GetUUID(ResolveEntity(reference));
			} else candidate.source = {};
			*source = candidate;
			ClearLegacyUnscaledTime(*world, target, type);
			world->MarkComponentModified(target, type);
			return 1;
		}
		if (type == 77 || type == 78) {
			auto* trail = type == 77 ? TryGetTrailRenderer(*world, target) : nullptr;
			auto* beam = type == 78 ? TryGetBeamRenderer(*world, target) : nullptr;
			if (!trail && !beam) return 0;
			auto& width = trail ? trail->settings.widthCurve.channel : beam->settings.widthCurve.channel;
			auto next = width;
			ReadCurveChannel(data.at("widthCurve"), next, true);
			if (trail) {
				const auto& colors = data.at("colorGradient");
				auto gradient = trail->settings.colorGradient;
				if (!colors.is_array() || colors.size() != gradient.channels.size()) return 0;
				for (size_t i = 0; i < colors.size(); ++i) ReadCurveChannel(colors.at(i), gradient.channels[i], true);
				trail->settings.colorGradient = std::move(gradient);
			}
			width = std::move(next);
			world->MarkComponentModified(target, type);
			return 1;
		}
		if (type == 76) {
			if (!ApplyTimelinePlayerSettings(*world, target, data)) return 0;
			restoreTimeSource();
			return 1;
		}
		if (type == 75) {
			auto* component = world->TryGetComponentForBinding<DayNightCycleComponent>(target);
			if (!component) return 0;
			from_json(data, *component);
			restoreTimeSource();
			world->MarkComponentModified<DayNightCycleComponent>(target);
			return 1;
		}
		if (type == 72) {
			if (!ApplyMotionAnimationSettings(*world, target, data)) return 0;
			restoreTimeSource();
			return 1;
		}
		if (type == 71) {
			auto* component = world->TryGetComponentForBinding<TimerComponent>(target);
			if (!component) return 0;
			auto candidate = *component;
			from_json(data, candidate);
			ApplyTimerSettings(candidate, *component);
			restoreTimeSource();
			world->MarkComponentModified<TimerComponent>(target);
			return 1;
		}
		if (type == 70) {
			auto* component = world->TryGetComponentForBinding<SimpleAnimationComponent>(target);
			if (!component) return 0;
			auto candidate = *component;
			if (data.contains("targetNative")) {
				const auto& value = data.at("targetNative");
				ManagedNativeEntity reference{};
				reference.world.index = value.at("world").at("index").get<uint32_t>();
				reference.world.generation = value.at("world").at("generation").get<uint32_t>();
				reference.index = value.at("index").get<uint32_t>();
				reference.generation = value.at("generation").get<uint32_t>();
				if (reference.IsValid()) {
					if (ResolveWorld(reference) != world || !world->IsAlive(ResolveEntity(reference))) return 0;
					candidate.runtimeTarget = ResolveEntity(reference);
					candidate.runtimeTargetOverride = true;
					candidate.target = SceneEntityReference::FromEntity(*world, candidate.runtimeTarget);
				} else {
					candidate.target = {}; candidate.runtimeTargetOverride = false;
				}
				candidate.binding = data.at("binding").get<AnimationPropertyBinding>();
			} else {
				from_json(data, candidate);
			}
			*component = std::move(candidate);
			restoreTimeSource();
			world->MarkComponentModified<SimpleAnimationComponent>(target);
			return 1;
		}
		if (type == 35) {
			auto* component = world->TryGetComponentForBinding<UISelectableComponent>(target);
			if (!component) return 0;
			auto candidate = *component;
			from_json(data, candidate);
			ApplyUISelectableAuthoring(candidate, *component);
			world->MarkComponentModified<UISelectableComponent>(target);
			return 1;
		}
		if (type == 0) {
			auto* component = world->TryGetComponentForBinding<AnimationClipPlayerComponent>(target);
			if (!component) return 0;
			auto candidate = *component;
			from_json(data, candidate);
			ApplyAnimationClipPlayerSettings(candidate, *component);
			restoreTimeSource();
			world->MarkComponentModified<AnimationClipPlayerComponent>(target);
			return 1;
		}
		if (type == 16 || type == 17) {
			auto* camera = ResolveCamera(*world, target, type);
			const auto* context = GetCurrentContext();
			if (!camera || !context || !context->renderAssetLibrary) return 0;
			// 別のCameraや再読込前のSnapshotを適用しない
			if (data.value("cameraInstanceID", uint64_t(0)) != world->GetBindingComponentInstanceID(target, type) ||
				ParseAssetID(data, "renderPassesAsset") != camera->renderPasses ||
				data.value("renderPassesRevision", uint64_t(0)) !=
				context->renderAssetLibrary->GetRenderPassesRevision(camera->renderPasses)) return 0;
			std::shared_ptr<const RenderPassesAsset> passes = camera->runtimeRenderPasses;
			if (data.contains("renderPasses")) {
				RenderPassesAsset candidate;
				if (!FromJson(data.at("renderPasses"), candidate)) return 0;
				std::unordered_set<uint64_t> ids;
				for (const auto& pass : candidate.passes) {
					if (!pass.id.value || !ids.insert(pass.id.value).second) return 0;
				}
				candidate.guid = camera->renderPasses;
				if (!candidate.guid) return 0;
				passes = std::make_shared<const RenderPassesAsset>(std::move(candidate));
			}
			// 全項目の変換成功後にCamera固有の設定を公開する
			camera->runtimeRenderPasses = std::move(passes);
			camera->runtimeRenderPassesSourceRevision = context->renderAssetLibrary->GetRenderPassesRevision(camera->renderPasses);
			world->MarkComponentModified(target, type);
			return 1;
		}
		if (type == 14) {
			const auto* component = world->TryGetComponentForBinding<MeshRendererComponent>(target);
			if (!component) return 0;
			const auto subMeshes = GetMeshSubMeshesForBinding(*world, target, *component);
			const auto index = data.at("index").get<uint32_t>();
			if (index >= subMeshes.size()) return 0;
			SubMeshMaterial candidate = data.at("value").get<SubMeshMaterial>();
			if (candidate.stableID != subMeshes[index].stableID) return 0;
			// 読取専用のモデル由来情報は現在の値を維持する
			candidate.sourceSubMeshIndex = subMeshes[index].sourceSubMeshIndex;
			candidate.sourceSurfaceMode = subMeshes[index].sourceSurfaceMode;
			candidate.sourcePivot = subMeshes[index].sourcePivot;
			candidate.propertyBlock = subMeshes[index].propertyBlock;
			candidate.materialOverrides = subMeshes[index].materialOverrides;
			if (candidate.material == subMeshes[index].material) candidate.materialInstance = subMeshes[index].materialInstance;
			else candidate.materialInstance.clear();
			return SetMeshSubMesh(*world, target, index, candidate);
		}
		return 0;
	} catch (...) { return 0; }
}

int32_t ManagedScriptRuntime::FoliageLayerCallback(ManagedNativeEntity entity, int32_t action, int32_t index, ManagedAssetGUID* asset) {

	auto* world = ResolveWorld(entity);
	const Entity target = ResolveEntity(entity);
	auto* renderer = world ? world->TryGetComponentForBinding<FoliageRendererComponent>(target) : nullptr;
	if (!renderer) return -1;
	auto& layers = renderer->layers;
	if (action == 0) return static_cast<int32_t>(layers.size());
	if (action != 2 && (index < 0 || static_cast<size_t>(index) >= layers.size())) return -1;

	if (action == 1 && asset) {
		*asset = ToManagedAssetGUID(layers[index].foliage);
		return static_cast<int32_t>(layers[index].instances.size());
	}
	if ((action == 2 || action == 3) && asset) {
		const AssetID id = ToAssetID(*asset);
		const auto* context = GetCurrentContext();
		const auto* meta = context && context->assetDatabase ? context->assetDatabase->Find(id) : nullptr;
		if (!meta || meta->type != AssetType::Foliage) return -1;
		if (action == 2) {
			index = static_cast<int32_t>(layers.size());
			layers.emplace_back();
		}
		auto& layer = layers[index];
		layer.foliage = id;
		layer.resolvedModel = {};
		layer.maxContactOffset = 0.0f;
	} else if (action == 4) {
		layers.erase(layers.begin() + index);
	} else return -1;
	renderer->bends.clear();
	world->MarkComponentModified<FoliageRendererComponent>(target);
	return index;
}

int32_t ManagedScriptRuntime::FoliageInstanceCallback(ManagedNativeEntity entity, int32_t action, int32_t layer, int32_t index,
	ManagedVector3* position, ManagedQuaternion* rotation, float* scale) {

	auto* world = ResolveWorld(entity);
	const Entity target = ResolveEntity(entity);
	auto* renderer = world ? world->TryGetComponentForBinding<FoliageRendererComponent>(target) : nullptr;
	if (!renderer || layer < 0 || static_cast<size_t>(layer) >= renderer->layers.size()) return -1;
	auto& instances = renderer->layers[layer].instances;
	if (action != 2 && (index < 0 || static_cast<size_t>(index) >= instances.size())) return -1;
	if (!position || !rotation || !scale) return -1;

	if (action == 1) {
		const auto& instance = instances[index];
		*position = ToManagedVector3(instance.position);
		*rotation = ToManagedQuaternion(instance.rotation);
		*scale = instance.scale;
		return index;
	}
	if (action == 2 || action == 3) {
		const auto orientation = ToQuaternion(*rotation);
		const float length = orientation.Length();
		if (!std::isfinite(length) || length <= 1.0e-6f || !std::isfinite(*scale) || *scale <= 0.0f ||
			!std::isfinite(position->x) || !std::isfinite(position->y) || !std::isfinite(position->z)) return -1;
		if (action == 2) {
			index = static_cast<int32_t>(instances.size());
			instances.emplace_back();
		}
		instances[index] = {ToVector3(*position), orientation.Normalize(), *scale};
	} else if (action == 4) {
		instances.erase(instances.begin() + index);
	} else return -1;
	if (action != 3) renderer->bends.clear();
	world->MarkComponentModified<FoliageRendererComponent>(target);
	return index;
}
