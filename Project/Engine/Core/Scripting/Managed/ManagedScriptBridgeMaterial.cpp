#include "ManagedScriptRuntime.h"

//============================================================================
//	include
//============================================================================
#include "ManagedScriptUtility.h"
#include "ManagedMaterialConversion.h"
#include <Engine/Core/Rendering/Materials/MaterialParameterLookup.h>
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
#include <array>
#include <cmath>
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
			RendererMaterialOverrides* overrides = nullptr;
			AssetID fallback{};
		};

		RendererMaterialSlot FindRendererMaterialSlot(ECSWorld& world, Entity entity, ManagedRendererMaterialTarget target) {

			const auto slot = [](auto* renderer) -> RendererMaterialSlot {
				if (!renderer) return {};
				return {&renderer->material, &renderer->materialInstance, &renderer->propertyBlock.values, &renderer->materialOverrides};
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
			case ManagedRendererMaterialTarget::Skybox:
				if (auto* renderer = world.TryGetComponentForBinding<SkyboxRendererComponent>(entity)) {
					return {&renderer->material, &renderer->materialInstance, &renderer->propertyBlock.values};
				}
				break;
			case ManagedRendererMaterialTarget::Decal: return slot(world.TryGetComponentForBinding<DecalProjectorComponent>(entity));
			case ManagedRendererMaterialTarget::Line: return slot(world.TryGetComponentForBinding<LineRendererComponent>(entity));
			case ManagedRendererMaterialTarget::Trail:
				if (auto* record = TryGetTrailRenderer(world, entity)) {
					return {&record->settings.material, &record->settings.materialInstance, &record->propertyBlock.values, &record->settings.materialOverrides};
				}
				break;
			case ManagedRendererMaterialTarget::Beam:
				if (auto* record = TryGetBeamRenderer(world, entity)) {
					return {&record->settings.material, &record->settings.materialInstance, &record->propertyBlock.values, &record->settings.materialOverrides};
				}
				break;
			default: break;
			}
			return {};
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

		// RendererMaterialAccessと共通。0と1は旧JSON形式。
		enum class RendererTransfer : int32_t {
			ReadBlock = 2, WriteBlock, ReadColorMode, WriteColorMode, ReadColor, WriteColor
		};

		constexpr size_t MaxBlockBytes = 16u * 1024u * 1024u;

		int32_t ReadPropertyBlock(const MaterialParameterSet& parameters, char* data, size_t capacity) {

			size_t offset = 0;
			for (const auto& [name, value] : parameters) {
				ManagedMaterialParameterValue packed{};
				if (name.empty() || name.size() > MaxBlockBytes - sizeof(packed) ||
					!EncodeMaterialParameterValue(value, packed)) return -1;
				packed.reserved = static_cast<int32_t>(name.size());
				const auto end = offset + sizeof(packed) + name.size();
				if (end > MaxBlockBytes) return -1;
				if (end <= capacity) {
					std::memcpy(data + offset, &packed, sizeof(packed));
					std::memcpy(data + offset + sizeof(packed), name.data(), name.size());
				}
				offset = end;
			}
			return static_cast<int32_t>(offset);
		}

		bool WritePropertyBlock(MaterialParameterSet& parameters, const MaterialAsset* material,
			const char* data, size_t capacity, bool& changed, bool& textureChanged) {

			// 少数のパラメータは全項目の検証後に既存の格納先を更新する
			struct Entry {
				MaterialParameterID id;
				std::string_view name;
				MaterialParameterValue value;
			};
			constexpr size_t MaxPending = 8;
			std::array<Entry, MaxPending> pending;
			size_t count = 0;
			MaterialParameterSet next;
			auto flush = [&]() {
				for (size_t i = 0; i < count; ++i) {
					const auto& entry = pending[i];
					next.Set(entry.id, entry.name, ResolveMaterialParameterSemantic(entry.name), entry.value);
				}
				count = 0;
			};
			size_t offset = 0;
			while (offset < capacity) {
				ManagedMaterialParameterValue packed{};
				if (capacity - offset < sizeof(packed)) return false;
				std::memcpy(&packed, data + offset, sizeof(packed));
				offset += sizeof(packed);
				if (packed.reserved <= 0 || static_cast<size_t>(packed.reserved) > capacity - offset) return false;
				const std::string_view name(data + offset, static_cast<size_t>(packed.reserved));
				offset += name.size();
				MaterialParameterValue value{};
				if (!DecodeMaterialParameterValue(packed, value)) return false;
				const auto key = MaterialParameterID::FromName(name);
				const auto id = material ? ResolveParameterID(material->parameters, key) : key;
				if (material && !IsParameterTypeCompatible(material->parameters.Find(id), value)) continue;

				if (count == pending.size()) flush();
				pending[count++] = {id, name, value};
			}

			const auto records = parameters.GetRecords();
			if (next.empty() && count == records.size()) {
				uint32_t matched = 0;
				std::array<size_t, MaxPending> indices{};
				for (size_t i = 0; i < count; ++i) {
					for (size_t j = 0; j < count; ++j) {
						if (records[j].id != pending[i].id || records[j].namedValue.first != pending[i].name) continue;
						indices[i] = j;
						matched |= 1u << j;
						break;
					}
				}
				if (matched == (1u << count) - 1u) {
					for (size_t i = 0; i < count; ++i) {
						const auto& record = records[indices[i]];
						const auto& previous = record.namedValue.second;
						const auto& value = pending[i].value;
						if (MaterialParameterHash::HashValue(previous) == MaterialParameterHash::HashValue(value)) continue;
						textureChanged |= std::holds_alternative<AssetID>(previous.value) || std::holds_alternative<AssetID>(value.value);
						parameters.Set(record.id, pending[i].name, record.semantic, value);
						changed = true;
					}
					return true;
				}
			}
			flush();
			if (parameters.GetContentHash() != next.GetContentHash()) {
				textureChanged = !MaterialParameterLookup::HasSameTextures(parameters, next);
				parameters = std::move(next);
				changed = true;
			}
			return true;
		}

		int32_t TransferRendererColor(ECSWorld& world, Entity entity, ManagedRendererMaterialTarget target,
			RendererTransfer operation, char* data, int32_t capacity) {

			const bool mode = operation == RendererTransfer::ReadColorMode || operation == RendererTransfer::WriteColorMode;
			const bool write = operation == RendererTransfer::WriteColorMode || operation == RendererTransfer::WriteColor;
			if (!data || capacity != static_cast<int32_t>(mode ? sizeof(int32_t) : sizeof(Color4))) return -1;

			auto transfer = [&](const RendererMaterialOverrides& source, RendererMaterialOverrides* destination,
				AssetID materialID, const MaterialParameterSet* instance, MeshRendererComponent* mesh) {
				auto inherited = [&]() {
					if (mesh && !mesh->HasSharedMaterial()) {
						const auto subMeshes = GetMeshSubMeshesForBinding(world, entity, *mesh);
						if (!subMeshes.empty()) {
							const auto& first = subMeshes.front();
							if (first.material) materialID = first.material;
							instance = &first.materialInstance;
						}
					}
					const auto* material = ResolveRendererMaterial(materialID, target);
					const MaterialParameterSet empty;
					return ResolveRendererBaseColor(material ? material->parameters : empty, instance ? *instance : empty);
				};
				auto colorMode = source.colorMode;
				auto color = source.color;
				if (!write) {
					if (mode) {
						const auto value = static_cast<int32_t>(colorMode);
						std::memcpy(data, &value, sizeof(value));
					} else {
						if (colorMode == RendererColorMode::Inherit) color = inherited();
						std::memcpy(data, &color, sizeof(color));
					}
					return 1;
				}

				if (mode) {
					int32_t value = 0;
					std::memcpy(&value, data, sizeof(value));
					if (value < 0 || value > static_cast<int32_t>(RendererColorMode::Override)) return -1;
					colorMode = static_cast<RendererColorMode>(value);
					if (colorMode == source.colorMode) return 1;
					color = colorMode == RendererColorMode::Override ? inherited() : Color4::White();
				} else {
					std::memcpy(&color, data, sizeof(color));
					if (!std::isfinite(color.r) || !std::isfinite(color.g) ||
						!std::isfinite(color.b) || !std::isfinite(color.a)) return -1;
					if (colorMode == RendererColorMode::Inherit) colorMode = RendererColorMode::Override;
					if (source.colorMode == colorMode && source.color == color) return 1;
				}
				destination->colorMode = colorMode;
				destination->color = color;
				destination->colorID = {};
				NotifyRendererMaterial(world, entity, target, false);
				return 1;
			};

			if (target == ManagedRendererMaterialTarget::Mesh) {
				auto* mesh = world.TryGetComponentForBinding<MeshRendererComponent>(entity);
				if (!mesh) return -1;
				return transfer(mesh->materialOverrides, &mesh->materialOverrides,
					mesh->HasSharedMaterial() ? mesh->sharedMaterial : mesh->material, nullptr, mesh);
			}
			if (target == ManagedRendererMaterialTarget::Particle) {
				auto* runtime = TryGetParticleSystemRuntime(world, entity);
				const auto settings = GetParticleSystemSettings(world, entity);
				if (!runtime || !settings) return -1;
				auto& overrides = runtime->materialOverrides;
				if (write && !overrides) overrides.emplace(settings->materialOverrides);
				return transfer(overrides ? *overrides : settings->materialOverrides,
					overrides ? &*overrides : nullptr, settings->material, nullptr, nullptr);
			}
			const auto source = FindRendererMaterialSlot(world, entity, target);
			if (!source.overrides) return -1;
			return transfer(*source.overrides, source.overrides,
				*source.material ? *source.material : source.fallback, source.instance, nullptr);
		}
	}

	int32_t ManagedScriptRuntime::TransferRendererPropertyBlockCallback(ManagedNativeEntity entity, int32_t target,
		int32_t slot, int32_t operation, char* data, int32_t capacity) {

		try {
			if (capacity < 0 || static_cast<size_t>(capacity) > MaxBlockBytes || (capacity && !data) || slot < -1) return -1;
			auto* world = ResolveWorld(entity);
			const auto resolved = ResolveEntity(entity);
			if (!world || !world->IsAlive(resolved)) return -1;
			const auto rendererTarget = static_cast<ManagedRendererMaterialTarget>(target);
			const auto request = static_cast<RendererTransfer>(operation);
			if (request >= RendererTransfer::ReadColorMode && request <= RendererTransfer::WriteColor && slot == -1)
				return TransferRendererColor(*world, resolved, rendererTarget, request, data, capacity);
			if (request != RendererTransfer::ReadBlock && request != RendererTransfer::WriteBlock) return -1;

			int32_t result = -1;
			bool changed = false;
			bool textureChanged = false;
			VisitRendererMaterialInstances(*world, resolved, rendererTarget, slot,
				[&](MaterialParameterSet& parameters, AssetID materialID) {
					if (request == RendererTransfer::ReadBlock) {
						result = ReadPropertyBlock(parameters, data, capacity);
						return;
					}
					const auto* material = capacity ? ResolveRendererMaterial(materialID, rendererTarget) : nullptr;
					if (WritePropertyBlock(parameters, material, data, capacity, changed, textureChanged)) result = 1;
				}, true);
			if (changed) NotifyRendererMaterial(*world, resolved, rendererTarget, textureChanged);
			return result;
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
