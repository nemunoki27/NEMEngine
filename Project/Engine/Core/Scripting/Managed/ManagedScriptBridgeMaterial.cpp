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

		// 先頭スロットが未登録のMeshはRendererの既定参照を使う
		AssetID* FindRendererMaterialSlot(ECSWorld& world, const Entity& entity, ManagedRendererMaterialTarget target,
			int32_t slot, AssetID& fallback) {

			if (slot < 0 || (slot != 0 && target != ManagedRendererMaterialTarget::Mesh)) return nullptr;
			switch (target) {
			case ManagedRendererMaterialTarget::Mesh:
				if (auto* renderer = world.TryGetComponentForBinding<MeshRendererComponent>(entity)) {
					const auto subMeshes = GetMeshSubMeshes(world, entity);
					if (renderer->HasSharedMaterial() && (slot == 0 || static_cast<size_t>(slot) < subMeshes.size())) {
						return &renderer->sharedMaterial;
					}
					fallback = renderer->material;
					if (static_cast<size_t>(slot) < subMeshes.size()) return &subMeshes[slot].material;
					if (slot == 0 && subMeshes.empty()) return &renderer->material;
				}
				break;
			case ManagedRendererMaterialTarget::Sprite:
				if (auto* renderer = world.TryGetComponentForBinding<SpriteRendererComponent>(entity)) return &renderer->material;
				break;
			case ManagedRendererMaterialTarget::Text:
				if (auto* renderer = world.TryGetComponentForBinding<TextRendererComponent>(entity)) return &renderer->material;
				break;
			case ManagedRendererMaterialTarget::Primitive:
				if (auto* renderer = world.TryGetComponentForBinding<PrimitiveRendererComponent>(entity)) {
					const auto* context = ManagedScriptRuntime::GetCurrentContext();
					if (IsPrimitiveScreen2D(*renderer) && context && context->assetDatabase) {
						fallback = MaterialResolver{}.ResolveORDefault(*context->assetDatabase, {}, DefaultMaterialSlot::Primitive2D);
					}
					return &renderer->material;
				}
				break;
			case ManagedRendererMaterialTarget::Skybox:
				if (auto* skybox = world.TryGetComponentForBinding<SkyboxRendererComponent>(entity)) return &skybox->material;
				break;
			case ManagedRendererMaterialTarget::Particle:
				break;
			case ManagedRendererMaterialTarget::Decal:
				if (auto* renderer = world.TryGetComponentForBinding<DecalProjectorComponent>(entity)) return &renderer->material;
				break;
			case ManagedRendererMaterialTarget::Trail:
				if (auto* renderer = TryGetTrailRenderer(world, entity)) return &renderer->settings.material;
				break;
			case ManagedRendererMaterialTarget::Beam:
				if (auto* renderer = TryGetBeamRenderer(world, entity)) return &renderer->settings.material;
				break;
			case ManagedRendererMaterialTarget::Line:
				if (auto* renderer = world.TryGetComponentForBinding<LineRendererComponent>(entity)) return &renderer->material;
				break;
			}
			return nullptr;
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

		// Renderer種別に応じてInstance値を操作
		template<typename Function>
		int32_t VisitRendererMaterialInstances(
			Engine::ECSWorld& world, const Engine::Entity& entity,
			Engine::ManagedRendererMaterialTarget target,
			int32_t subMeshIndex, Function&& function) {

			int32_t count = 0;
			auto visit = [&](Engine::MaterialParameterSet& materialInstance, AssetID material) {
				function(materialInstance, material);
				++count;
			};

			switch (target) {
			case Engine::ManagedRendererMaterialTarget::Mesh: {
				auto* renderer = world.TryGetComponentForBinding<Engine::MeshRendererComponent>(entity);
				if (!renderer) {
					break;
				}
				if (renderer->HasSharedMaterial()) {
					if (subMeshIndex <= 0 || static_cast<size_t>(subMeshIndex) < GetMeshSubMeshes(world, entity).size()) {
						visit(renderer->propertyBlock, renderer->sharedMaterial);
					}
					break;
				}
				if (const std::span<Engine::SubMeshMaterial> subMeshes =
					Engine::GetMeshSubMeshes(world, entity);
					subMeshIndex < 0) {

					for (Engine::SubMeshMaterial& subMesh : subMeshes) {
						visit(subMesh.materialInstance, subMesh.material ? subMesh.material : renderer->material);
					}
				} else if (static_cast<size_t>(subMeshIndex) < subMeshes.size()) {
					auto& subMesh = subMeshes[static_cast<size_t>(subMeshIndex)];
					visit(subMesh.materialInstance, subMesh.material ? subMesh.material : renderer->material);
				}
				break;
			}
			case Engine::ManagedRendererMaterialTarget::Sprite:
				if (Engine::SpriteRendererComponent* renderer =
					world.TryGetComponentForBinding<Engine::SpriteRendererComponent>(entity)) {

					visit(renderer->materialInstance, renderer->material);
				}
				break;
			case Engine::ManagedRendererMaterialTarget::Text:
				if (Engine::TextRendererComponent* renderer =
					world.TryGetComponentForBinding<Engine::TextRendererComponent>(entity)) {

					visit(renderer->materialInstance, renderer->material);
				}
				break;
			case Engine::ManagedRendererMaterialTarget::Primitive:
				if (Engine::PrimitiveRendererComponent* renderer =
					world.TryGetComponentForBinding<Engine::PrimitiveRendererComponent>(entity)) {

					auto material = renderer->material;
					const auto* context = ManagedScriptRuntime::GetCurrentContext();
					if (!material && IsPrimitiveScreen2D(*renderer) && context && context->assetDatabase) {
						material = MaterialResolver{}.ResolveORDefault(*context->assetDatabase, material, DefaultMaterialSlot::Primitive2D);
					}
					visit(renderer->materialInstance, material);
				}
				break;
			case ManagedRendererMaterialTarget::Skybox:
				if (auto* skybox = world.TryGetComponentForBinding<SkyboxRendererComponent>(entity)) {
					visit(skybox->materialInstance, skybox->material);
				}
				break;
			case ManagedRendererMaterialTarget::Particle:
				break;
			case Engine::ManagedRendererMaterialTarget::Decal:
				if (auto* projector = world.TryGetComponentForBinding<DecalProjectorComponent>(entity)) {
					visit(projector->materialInstance, projector->material);
				}
				break;
			case Engine::ManagedRendererMaterialTarget::Trail:
				if (auto* record = TryGetTrailRenderer(world, entity)) visit(record->settings.materialInstance, record->settings.material);
				break;
			case Engine::ManagedRendererMaterialTarget::Beam:
				if (auto* record = TryGetBeamRenderer(world, entity)) visit(record->settings.materialInstance, record->settings.material);
				break;
			case Engine::ManagedRendererMaterialTarget::Line:
				if (Engine::LineRendererComponent* renderer =
					world.TryGetComponentForBinding<Engine::LineRendererComponent>(entity)) {

					visit(renderer->materialInstance, renderer->material);
				}
				break;
			}
			return count;
		}

	}

	namespace {

		template<typename Function>
		int32_t VisitRendererPropertyBlock(ECSWorld& world, const Entity& entity, ManagedRendererMaterialTarget target,
			int32_t slot, Function&& function) {

			if (target == ManagedRendererMaterialTarget::Mesh) {
				auto* renderer = world.TryGetComponentForBinding<MeshRendererComponent>(entity);
				if (!renderer) return 0;
				if (slot < 0) {
					function(renderer->propertyBlock, renderer->HasSharedMaterial() ? renderer->sharedMaterial : renderer->material);
					return 1;
				}
				const auto subMeshes = GetMeshSubMeshes(world, entity);
				if (subMeshes.size() <= static_cast<size_t>(slot)) return 0;
				auto& subMesh = subMeshes[slot];
				function(subMesh.propertyBlock, subMesh.material ? subMesh.material : renderer->material);
				return 1;
			}
			if (0 < slot) return 0;
			if (target == ManagedRendererMaterialTarget::Particle) {
				auto* runtime = TryGetParticleSystemRuntime(world, entity);
				const auto settings = GetParticleSystemSettings(world, entity);
				if (!runtime || !settings) return 0;
				function(runtime->materialPropertyBlock, settings->material);
				return 1;
			}
			return VisitRendererMaterialInstances(world, entity, target, slot, std::forward<Function>(function));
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
				const auto count = VisitRendererPropertyBlock(*world, resolved, rendererTarget, slot,
					[&](const auto& parameters, AssetID) { values = WriteMaterialInstance(parameters); });
				if (count == 0) return -1;
				const std::string encoded = values.dump();
				if (data) {
					if (capacity < 0 || static_cast<size_t>(capacity) < encoded.size()) return -1;
					std::memcpy(data, encoded.data(), encoded.size());
				}
				return static_cast<int32_t>(encoded.size());
			}
			if (operation != 1) return -1;
			MaterialParameterSet next;
			if (data && 0 < capacity) {
				const auto values = nlohmann::json::parse(data, data + capacity);
				if (!values.is_array()) return -1;
				ReadMaterialInstance(values, next);
			}
			bool changed = false;
			bool textureChanged = false;
			const auto count = VisitRendererPropertyBlock(*world, resolved, rendererTarget, slot,
				[&](MaterialParameterSet& parameters, AssetID materialID) {
					MaterialParameterSet resolvedValues;
					const auto* material = next.empty() ? nullptr : ResolveRendererMaterial(materialID, rendererTarget);
					for (const auto& entry : next.GetRecords()) {
						const auto id = material ? ResolveParameterID(material->parameters, entry.id) : entry.id;
						const auto* previous = material ? material->parameters.Find(id) : nullptr;
						if (!IsParameterTypeCompatible(previous, entry.namedValue.second)) continue;
						resolvedValues.Set(id, entry.namedValue.first, ResolveMaterialParameterSemantic(entry.namedValue.first),
							entry.namedValue.second);
					}
					if (parameters.GetContentHash() == resolvedValues.GetContentHash()) return;
					textureChanged |= HasMaterialTextureDifference(parameters, resolvedValues);
					parameters = std::move(resolvedValues);
					changed = true;
				});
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
				if (rendererTarget == ManagedRendererMaterialTarget::Particle) return world->HasComponent<ParticleSystemComponent>(resolved) ? 1 : 0;
				if (rendererTarget == ManagedRendererMaterialTarget::Mesh) {
					return world->HasComponent<MeshRendererComponent>(resolved) ?
						(std::max)(1, static_cast<int32_t>(GetMeshSubMeshes(*world, resolved).size())) : 0;
				}
				AssetID unused;
				return FindRendererMaterialSlot(*world, resolved, rendererTarget, 0, unused) ? 1 : 0;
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
			AssetID fallback;
			auto* assigned = FindRendererMaterialSlot(*world, resolved, rendererTarget, slot, fallback);
			if (!assigned) return 0;
			const auto* meshRenderer = rendererTarget == ManagedRendererMaterialTarget::Mesh ?
				world->TryGetComponentForBinding<MeshRendererComponent>(resolved) : nullptr;
			const bool sharedSlot = meshRenderer && assigned == &meshRenderer->sharedMaterial;
			if (operation == 1) {
				const AssetID next = ToAssetID(*materialID);
				const auto* meta = context->assetDatabase->Find(next);
				if (next && !library.IsMaterialInstance(next) && (!meta || meta->type != AssetType::Material)) return 0;
				if (next && (rendererTarget == ManagedRendererMaterialTarget::Skybox || rendererTarget == ManagedRendererMaterialTarget::Decal)) {
					const auto* material = library.LoadMaterial(next);
					const auto expected = rendererTarget == ManagedRendererMaterialTarget::Skybox ? MaterialDomain::Skybox : MaterialDomain::Decal;
					if (!material || material->domain != expected) return 0;
				}
				if (*assigned != next) {
					*assigned = next;
					if (meshRenderer && !sharedSlot) {
						const auto subMeshes = GetMeshSubMeshes(*world, resolved);
						if (static_cast<size_t>(slot) < subMeshes.size()) {
							auto& subMesh = subMeshes[slot];
							subMesh.materialInstance.clear();
							if (!next && !fallback) {
								const auto& renderer = world->GetComponent<MeshRendererComponent>(resolved);
								if (const auto* source = library.LoadImportedMeshMaterial(ResolveMeshAsset(*world, resolved, renderer), static_cast<uint32_t>(slot))) {
									subMesh.materialInstance = source->parameters;
								}
							}
						}
					}
					world->MarkRenderDataModified(resolved);
				}
				return 1;
			}
			if (operation != 0 && operation != 2) return 0;
			auto* source = static_cast<const MaterialAsset*>(nullptr);
			if (!*assigned && !fallback && rendererTarget == ManagedRendererMaterialTarget::Mesh) {
				const auto& renderer = world->GetComponent<MeshRendererComponent>(resolved);
				source = library.LoadImportedMeshMaterial(ResolveMeshAsset(*world, resolved, renderer), static_cast<uint32_t>(slot));
			}
			if (!source) source = ResolveRendererMaterial(*assigned ? *assigned : fallback, rendererTarget);
			if (!source) return 0;
			AssetID result = source->guid;
			if (operation == 2 && !library.IsMaterialInstance(result)) {
				result = library.InstantiateMaterial(*source);
				*assigned = result;
				if (meshRenderer && !sharedSlot) {
					const auto subMeshes = GetMeshSubMeshes(*world, resolved);
					if (static_cast<size_t>(slot) < subMeshes.size()) subMeshes[slot].materialInstance.clear();
				}
				world->MarkRenderDataModified(resolved);
			}
			*materialID = ToManagedAssetGUID(result);
			return static_cast<bool>(result);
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
