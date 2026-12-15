#include "ManagedScriptRuntime.h"

//============================================================================
//	include
//============================================================================
#include "ManagedScriptUtility.h"
#include "ManagedMaterialConversion.h"
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/Materials/MaterialResolver.h>
#include <Engine/Core/World/ECS/Systems/Context/SystemContext.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterHash.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/World/Components/Rendering/TrailRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/BeamRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/LineRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/DecalProjectorComponent.h>
#include <Engine/Core/World/Components/Rendering/SkyboxRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/ParticleSystemComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>
#include <Engine/Core/World/Components/Rendering/SpriteRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/TextRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>

// c++
#include <cstring>
#include <span>
#include <string_view>
#include <variant>

using namespace Engine::ManagedMaterialConversion;

namespace Engine {

	namespace {

		// Instanceの上書きがない値は描画に使うMaterialから取得する
		const MaterialAsset* ResolveRendererMaterial(AssetID id, ManagedRendererMaterialTarget target) {

			const auto* context = ManagedScriptRuntime::GetCurrentContext();
			if (!context || !context->renderAssetLibrary || !context->assetDatabase) return nullptr;
			auto& library = *context->renderAssetLibrary;
			library.Init(context->assetDatabase);
			if (target == ManagedRendererMaterialTarget::Beam) return library.LoadMaterial(id ? id : BuiltinAssets::Materials::DefaultBeam);
			if (target == ManagedRendererMaterialTarget::Skybox) return library.LoadMaterial(id);
			if (target == ManagedRendererMaterialTarget::Particle) return library.LoadMaterial(id ? id : BuiltinAssets::Materials::DefaultParticle);
			if (target == ManagedRendererMaterialTarget::Trail) return library.LoadMaterial(id ? id : BuiltinAssets::Materials::DefaultTrail);
			DefaultMaterialSlot slot = DefaultMaterialSlot::Mesh;
			if (target == ManagedRendererMaterialTarget::Decal) slot = DefaultMaterialSlot::Decal;
			else if (target == ManagedRendererMaterialTarget::Sprite) slot = DefaultMaterialSlot::Sprite;
			else if (target == ManagedRendererMaterialTarget::Text) slot = DefaultMaterialSlot::Text;
			else if (target == ManagedRendererMaterialTarget::Primitive) slot = DefaultMaterialSlot::Primitive;
			else if (target == ManagedRendererMaterialTarget::Line) slot = DefaultMaterialSlot::Line;
			return library.LoadMaterial(MaterialResolver{}.ResolveORDefault(*context->assetDatabase, id, slot));
		}

		struct RendererMaterialSlot {

			AssetID* material = nullptr;
			MaterialParameterSet* instance = nullptr;
			MaterialParameterSet* block = nullptr;
			AssetID fallback{};
		};

		RendererMaterialSlot FindRendererMaterialSlot(ECSWorld& world, Entity entity, ManagedRendererMaterialTarget target) {

			const auto slot = [](auto* renderer) -> RendererMaterialSlot {
				if (!renderer) return {};
				return {&renderer->material, &renderer->materialInstance, &renderer->propertyBlock.values};
			};
			switch (target) {
			case ManagedRendererMaterialTarget::Sprite: return slot(world.TryGetComponentForBinding<SpriteRendererComponent>(entity));
			case ManagedRendererMaterialTarget::Text: return slot(world.TryGetComponentForBinding<TextRendererComponent>(entity));
			case ManagedRendererMaterialTarget::Primitive: {
				auto* renderer = world.TryGetComponentForBinding<PrimitiveRendererComponent>(entity);
				auto result = slot(renderer);
				const auto* context = ManagedScriptRuntime::GetCurrentContext();
				if (renderer && !renderer->material && IsPrimitiveScreen2D(*renderer) && context && context->assetDatabase) {
					result.fallback = MaterialResolver{}.ResolveORDefault(*context->assetDatabase, {}, DefaultMaterialSlot::Primitive2D);
				}
				return result;
			}
			case ManagedRendererMaterialTarget::Skybox: return slot(world.TryGetComponentForBinding<SkyboxRendererComponent>(entity));
			case ManagedRendererMaterialTarget::Decal: return slot(world.TryGetComponentForBinding<DecalProjectorComponent>(entity));
			case ManagedRendererMaterialTarget::Line: return slot(world.TryGetComponentForBinding<LineRendererComponent>(entity));
			case ManagedRendererMaterialTarget::Trail:
				if (auto* record = TryGetTrailRenderer(world, entity)) {
					return {&record->settings.material, &record->settings.materialInstance, &record->propertyBlock.values};
				}
				break;
			case ManagedRendererMaterialTarget::Beam:
				if (auto* record = TryGetBeamRenderer(world, entity)) {
					return {&record->settings.material, &record->settings.materialInstance, &record->propertyBlock.values};
				}
				break;
			default: break;
			}
			return {};
		}

		bool HasMaterialTextureDifference(const MaterialParameterSet& before, const MaterialParameterSet& after) {

			const auto differs = [](const auto& first, const auto& second) {
				for (const auto& entry : first.GetRecords()) {
					const auto* asset = std::get_if<AssetID>(&entry.namedValue.second.value);
					if (!asset) continue;
					const auto* record = second.Find(entry.id);
					const auto* other = record ? std::get_if<AssetID>(&record->value) : nullptr;
					if (!other || *other != *asset) return true;
				}
				return false;
			};
			return differs(before, after) || differs(after, before);
		}

		void NotifyRendererMaterial(ECSWorld& world, const Entity& entity, ManagedRendererMaterialTarget target,
			bool textureChanged) {

			if (target == ManagedRendererMaterialTarget::Mesh && !textureChanged) world.MarkMeshMaterialModified(entity);
			else if (target != ManagedRendererMaterialTarget::Decal) world.MarkRenderDataModified(entity);
		}

		template<typename Function>
		int32_t VisitRendererMaterialInstances(ECSWorld& world, Entity entity, ManagedRendererMaterialTarget target,
			int32_t slot, Function&& function, bool propertyBlock = false) {

			if (target != ManagedRendererMaterialTarget::Mesh) {
				if (slot > 0) return 0;
				if (target == ManagedRendererMaterialTarget::Particle) {
					auto* runtime = TryGetParticleSystemRuntime(world, entity);
					const auto settings = GetParticleSystemSettings(world, entity);
					if (!propertyBlock || !runtime || !settings) return 0;
					function(runtime->materialPropertyBlock, settings->material);
				} else {
					const auto source = FindRendererMaterialSlot(world, entity, target);
					if (!source.material) return 0;
					function(propertyBlock ? *source.block : *source.instance, *source.material ? *source.material : source.fallback);
				}
				return 1;
			}

			auto* renderer = world.TryGetComponentForBinding<MeshRendererComponent>(entity);
			if (!renderer) return 0;
			const bool shared = renderer->HasSharedMaterial();
			if (slot < 0 && (propertyBlock || shared)) {
				function(renderer->propertyBlock, shared ? renderer->sharedMaterial : renderer->material);
				return 1;
			}
			const auto subMeshes = GetMeshSubMeshesForBinding(world, entity, *renderer);
			if (slot < 0) {
				for (auto& subMesh : subMeshes) {
					function(subMesh.materialInstance, subMesh.material ? subMesh.material : renderer->material);
				}
				return static_cast<int32_t>(subMeshes.size());
			}
			if (static_cast<size_t>(slot) >= subMeshes.size()) return 0;
			auto& subMesh = subMeshes[slot];
			const auto material = shared ? renderer->sharedMaterial : subMesh.material ? subMesh.material : renderer->material;
			function(propertyBlock || shared ? subMesh.propertyBlock : subMesh.materialInstance, material);
			return 1;
		}
	}

	int32_t ManagedScriptRuntime::TransferRendererPropertyBlockCallback(ManagedNativeEntity entity, int32_t target,
		int32_t slot, int32_t operation, char* data, int32_t capacity) {

		try {
			auto* world = ResolveWorld(entity);
			const auto resolved = ResolveEntity(entity);
			if (!world || !world->IsAlive(resolved)) return -1;
			const auto rendererTarget = static_cast<ManagedRendererMaterialTarget>(target);
			if (operation == 0) {
				nlohmann::json values;
				const auto count = VisitRendererMaterialInstances(*world, resolved, rendererTarget, slot,
					[&](const auto& parameters, AssetID) { values = WriteMaterialInstance(parameters); }, true);
				if (count == 0) return -1;
				const std::string encoded = values.dump();
				if (data && capacity >= 0 && static_cast<size_t>(capacity) >= encoded.size()) {
					std::memcpy(data, encoded.data(), encoded.size());
				}
				return static_cast<int32_t>(encoded.size());
			}
			if (operation != 1 || capacity < 0 || (capacity && !data)) return -1;
			nlohmann::json values;
			if (capacity > 0) {
				values = nlohmann::json::parse(data, data + capacity);
				if (!values.is_array()) return -1;
			}
			bool changed = false;
			bool textureChanged = false;
			const auto count = VisitRendererMaterialInstances(*world, resolved, rendererTarget, slot,
				[&](MaterialParameterSet& parameters, AssetID materialID) {
					MaterialParameterSet resolvedValues;
					const auto* material = values.empty() ? nullptr : ResolveRendererMaterial(materialID, rendererTarget);
					for (const auto& entry : values) {
						const auto& name = entry.at("name").get_ref<const std::string&>();
						MaterialParameterValue value;
						if (name.empty() || !ParseMaterialParameterValue(entry.at("value"), value)) continue;
						const auto key = MaterialParameterID::FromName(name);
						const auto id = material ? ResolveParameterID(material->parameters, key) : key;
						if (material && !IsParameterTypeCompatible(material->parameters.Find(id), value)) continue;
						resolvedValues.Set(id, name, ResolveMaterialParameterSemantic(name), value);
					}
					if (parameters.GetContentHash() == resolvedValues.GetContentHash()) return;
					textureChanged |= HasMaterialTextureDifference(parameters, resolvedValues);
					parameters = std::move(resolvedValues);
					changed = true;
				}, true);
			if (changed) NotifyRendererMaterial(*world, resolved, rendererTarget, textureChanged);
			return count;
		} catch (...) {
			return -1;
		}
	}

	int32_t ManagedScriptRuntime::ManageRendererMaterialAssetCallback(ManagedNativeEntity entity, int32_t target, int32_t slot,
		int32_t operation, ManagedAssetGUID* materialID) {

		if (!materialID && operation != 3) return 0;
		try {
			auto* world = ResolveWorld(entity);
			const auto* context = GetCurrentContext();
			if (!world || !context || !context->renderAssetLibrary || !context->assetDatabase) return 0;
			const auto resolved = ResolveEntity(entity);
			if (!world->IsAlive(resolved)) return 0;
			auto& library = *context->renderAssetLibrary;
			library.Init(context->assetDatabase);
			const auto rendererTarget = static_cast<ManagedRendererMaterialTarget>(target);
			if (operation == 3) {
				if (rendererTarget == ManagedRendererMaterialTarget::Particle) {
					return world->TryGetComponentForBinding<ParticleSystemComponent>(resolved) ? 1 : 0;
				}
				if (rendererTarget == ManagedRendererMaterialTarget::Mesh) {
					const auto* renderer = world->TryGetComponentForBinding<MeshRendererComponent>(resolved);
					if (!renderer) return 0;
					const auto slots = GetMeshSubMeshesForBinding(*world, resolved, *renderer);
					return (std::max)(1, static_cast<int32_t>(slots.size()));
				}
				return FindRendererMaterialSlot(*world, resolved, rendererTarget).material ? 1 : 0;
			}
			if (rendererTarget == ManagedRendererMaterialTarget::Particle) {
				const auto settings = GetParticleSystemSettings(*world, resolved);
				if (!settings || slot != 0) return 0;
				const auto replace = [&](AssetID id) {
					if (id != settings->material) {
						auto edited = *settings;
						edited.material = id;
						SetParticleSystemSettings(*world, resolved, edited);
					}
				};
				if (operation == 1) {
					const auto next = ToAssetID(*materialID);
					if (next && !library.LoadMaterial(next)) return 0;
					replace(next);
					return 1;
				}
				if (operation != 0 && operation != 2) return 0;
				const auto* source = ResolveRendererMaterial(settings->material, rendererTarget);
				if (!source) return 0;
				auto id = source->guid;
				if (operation == 2 && !library.IsMaterialInstance(id)) {
					id = library.InstantiateMaterial(*source);
					replace(id);
				}
				*materialID = ToManagedAssetGUID(id);
				return 1;
			}
			auto* renderer = rendererTarget == ManagedRendererMaterialTarget::Mesh ?
				world->TryGetComponentForBinding<MeshRendererComponent>(resolved) : nullptr;
			const auto subMeshes = renderer ? GetMeshSubMeshesForBinding(*world, resolved, *renderer) : std::span<SubMeshMaterial>{};
			const auto count = (std::max)(1, static_cast<int32_t>(subMeshes.size()));
			// 配列操作は共通マテリアルを維持して各スロットをまとめて更新する
			const bool batch = operation >= 4;
			if (batch) {
				if (!renderer || slot != count) return 0;
				operation -= 4;
			} else if (slot < 0 || slot >= count) return 0;
			if (operation < 0 || operation > 2) return 0;
			const auto length = batch ? count : 1;
			const auto single = renderer ? RendererMaterialSlot{} : FindRendererMaterialSlot(*world, resolved, rendererTarget);
			if (!renderer && !single.material) return 0;

			if (operation == 1) {
				for (int32_t i = 0; i < length; ++i) {
					const auto next = ToAssetID(materialID[i]);
					if (!next || library.IsMaterialInstance(next)) continue;
					const auto* meta = context->assetDatabase->Find(next);
					if (!meta || meta->type != AssetType::Material) return 0;
				}
				if (rendererTarget == ManagedRendererMaterialTarget::Skybox || rendererTarget == ManagedRendererMaterialTarget::Decal) {
					const auto next = ToAssetID(*materialID);
					const auto* material = next ? library.LoadMaterial(next) : nullptr;
					const auto expected = rendererTarget == ManagedRendererMaterialTarget::Skybox ? MaterialDomain::Skybox : MaterialDomain::Decal;
					if (next && (!material || material->domain != expected)) return 0;
				}
			}

			bool changed = false;
			for (int32_t i = 0; i < length; ++i) {
				const auto index = batch ? i : slot;
				const bool shared = renderer && !batch && renderer->HasSharedMaterial();
				auto* subMesh = !shared && !subMeshes.empty() ? &subMeshes[index] : nullptr;
				auto& assigned = shared ? renderer->sharedMaterial : subMesh ? subMesh->material :
					renderer ? renderer->material : *single.material;
				const auto fallback = subMesh ? renderer->material : single.fallback;
				const auto imported = [&]() {
					const auto* filter = world->TryGetComponentForBinding<MeshFilterComponent>(resolved);
					const auto model = filter ? filter->sharedMesh : renderer->mesh;
					if (filter && filter->procedural) return static_cast<const MaterialAsset*>(nullptr);
					return library.LoadImportedMeshMaterial(model, static_cast<uint32_t>(index));
				};
				AssetID next;
				if (operation == 1) {
					next = ToAssetID(materialID[i]);
				} else {
					const auto* source = renderer && !assigned && !fallback ? imported() : nullptr;
					if (!source) source = ResolveRendererMaterial(assigned ? assigned : fallback, rendererTarget);
					if (!source) {
						materialID[i] = {};
						if (!batch) return 0;
						continue;
					}
					next = source->guid;
					if (operation == 2 && !library.IsMaterialInstance(next)) next = library.InstantiateMaterial(*source);
					materialID[i] = ToManagedAssetGUID(next);
					if (operation == 0 || !next) continue;
				}
				if (assigned == next) continue;
				assigned = next;
				changed = true;
				if (subMesh) {
					subMesh->materialInstance.clear();
					if (!next && !fallback) {
						if (const auto* source = imported()) subMesh->materialInstance = source->parameters;
					}
				}
			}
			if (changed) world->MarkRenderDataModified(resolved);
			return 1;
		} catch (...) {
			return 0;
		}
	}

	int32_t ManagedScriptRuntime::SetRendererMaterialParameterCallback(
		ManagedNativeEntity entity, int32_t target, int32_t subMeshIndex,
		uint64_t parameterID, const char* name,
		const ManagedMaterialParameterValue* value) {

		ECSWorld* world = ResolveWorld(entity);
		if (!world || !value || !name || name[0] == '\0') {
			return 0;
		}
		const Entity resolved = ResolveEntity(entity);
		if (!world->IsAlive(resolved)) {
			return 0;
		}

		MaterialParameterValue decoded{};
		if (!DecodeMaterialParameterValue(*value, decoded)) {
			return 0;
		}
		const std::string_view parameterName(name);
		const MaterialParameterID id{
			parameterID != 0 ?
			parameterID : MaterialParameterID::FromName(parameterName).value
		};
		bool changed = false;
		bool textureChanged = false;
		bool rejected = false;
		const int32_t updated = VisitRendererMaterialInstances(
			*world, resolved,
			static_cast<ManagedRendererMaterialTarget>(target), subMeshIndex,
			[&](MaterialParameterSet& materialInstance, AssetID materialID) {
				const auto* material = ResolveRendererMaterial(materialID, static_cast<ManagedRendererMaterialTarget>(target));
				const auto resolvedID = material ? ResolveParameterID(material->parameters, id) : ResolveParameterID(materialInstance, id);
				const auto* local = FindParameter(materialInstance, resolvedID);
				const auto* previous = local;
				if (!previous && material) previous = FindParameter(material->parameters, resolvedID);
				if (!IsParameterTypeCompatible(previous, decoded)) { rejected = true; return; }
				if (local && MaterialParameterHash::HashValue(*local) == MaterialParameterHash::HashValue(decoded)) return;
				const bool changesTexture = std::holds_alternative<AssetID>(decoded.value) ||
					(local && std::holds_alternative<AssetID>(local->value));
				materialInstance.Set(resolvedID, parameterName, ResolveMaterialParameterSemantic(parameterName), decoded);
				textureChanged |= changesTexture;
				changed = true;
			});
		if (changed) NotifyRendererMaterial(*world, resolved, static_cast<ManagedRendererMaterialTarget>(target), textureChanged);
		return rejected ? 0 : updated;
	}

	int32_t ManagedScriptRuntime::GetRendererMaterialParameterCallback(
		ManagedNativeEntity entity, int32_t target, int32_t subMeshIndex,
		uint64_t parameterID, ManagedMaterialParameterValue* outValue) {

		if (!outValue || parameterID == 0) {
			return 0;
		}
		ECSWorld* world = ResolveWorld(entity);
		if (!world) {
			return 0;
		}
		const Entity resolved = ResolveEntity(entity);
		if (!world->IsAlive(resolved)) {
			return 0;
		}

		bool found = false;
		VisitRendererMaterialInstances(
			*world, resolved,
			static_cast<ManagedRendererMaterialTarget>(target),
			subMeshIndex < 0 ? 0 : subMeshIndex,
			[&](MaterialParameterSet& materialInstance, AssetID materialID) {
				if (found) {
					return;
				}
				const MaterialParameterSet& readOnly = materialInstance;
				const MaterialParameterValue* value = FindParameter(readOnly, MaterialParameterID{parameterID});
				if (!value) {
					const auto* material = ResolveRendererMaterial(materialID, static_cast<ManagedRendererMaterialTarget>(target));
					value = material ? FindParameter(material->parameters, MaterialParameterID{parameterID}) : nullptr;
				}
				found = value && EncodeMaterialParameterValue(*value, *outValue);
			});
		return found ? 1 : 0;
	}

	int32_t ManagedScriptRuntime::ClearRendererMaterialParameterCallback(
		ManagedNativeEntity entity, int32_t target, int32_t subMeshIndex,
		uint64_t parameterID) {

		ECSWorld* world = ResolveWorld(entity);
		if (!world || parameterID == 0) {
			return 0;
		}
		const Entity resolved = ResolveEntity(entity);
		if (!world->IsAlive(resolved)) {
			return 0;
		}

		int32_t removed = 0;
		bool textureChanged = false;
		VisitRendererMaterialInstances(
			*world, resolved,
			static_cast<ManagedRendererMaterialTarget>(target), subMeshIndex,
			[&](MaterialParameterSet& materialInstance, [[maybe_unused]] AssetID materialID) {
				const auto id = ResolveParameterID(materialInstance, MaterialParameterID{parameterID});
				const auto* value = materialInstance.Find(id);
				textureChanged |= value && std::holds_alternative<AssetID>(value->value);
				removed += static_cast<int32_t>(materialInstance.erase(id));
			});
		if (removed != 0) NotifyRendererMaterial(*world, resolved, static_cast<ManagedRendererMaterialTarget>(target), textureChanged);
		return removed;
	}
}
