#include "MeshRenderItemExtractor.h"
#include <Engine/Core/World/Components/Physics/ClothComponent.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshDrawPathCommon.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>

#include <Engine/Core/Rendering/Foliage/FoliageAsset.h>
#include <Engine/Core/Rendering/Meshes/MeshSubMeshAuthoring.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>

#include <cmath>
#include <unordered_map>

//============================================================================
//	MeshRenderItemExtractor internal
//============================================================================
namespace {

	constexpr uint32_t kSparseGroupMaxCount = 8;
	constexpr uint32_t kSparseGroupOptimizationMaxGroups = 4;

	std::vector<Engine::SubMeshMaterial> GetModelSlots(Engine::AssetDatabase* database, Engine::AssetID model) {

		std::vector<Engine::MeshSubMeshLayoutItem> layout;
		std::vector<Engine::SubMeshMaterial> result;
		if (Engine::MeshSubMeshAuthoring::TryBuildLayout(database, model, layout)) {
			result.resize(layout.size());
			for (size_t index = 0; index < layout.size(); ++index) {
				result[index].sourceSubMeshIndex = layout[index].sourceSubMeshIndex;
				result[index].sourceSurfaceMode = layout[index].sourceSurfaceMode;
			}
		}
		return result;
	}

}

//============================================================================
//	MeshRenderItemExtractor classMethods
//============================================================================
void Engine::MeshRenderItemExtractor::Extract(ECSWorld& world, RenderSceneBatch& batch) {

	auto* database = assets_ ? assets_->GetDatabase() : nullptr;
	world.ForEach<MeshRendererComponent>([&](const Entity& entity, MeshRendererComponent& renderer) {

		// 描画可能か
		if (!RenderItemExtract::IsVisible(world, entity, renderer.visible)) {
			return;
		}

		const AssetID mesh = ResolveMeshAsset(world, entity, renderer);
		if (!mesh) return;

		const auto* foliage = world.TryGetComponent<FoliageMotionComponent>(entity);
		const auto* profile = foliage && foliage->enabled ? MeshDrawPathCommon::FindFoliageProfile(database, foliage->foliage) : nullptr;
		const Matrix4x4 entityWorldMatrix = RenderItemExtract::GetWorldMatrix(world, entity);

		std::span<const SubMeshMaterial> subMeshes = GetMeshSubMeshes(std::as_const(world), entity);
		std::vector<SubMeshMaterial> modelSlots;
		if (profile && subMeshes.empty()) {
			modelSlots = GetModelSlots(database, mesh);
			subMeshes = modelSlots;
		}
		auto addItem = [&](uint32_t subMeshIndex,
			uint32_t subMeshGroupIndex,
			const SubMeshMaterial* subMesh,
			const MeshSubMeshRenderState* renderState) {

			MeshRenderPayload payload{};
			payload.mesh = mesh;
			payload.subMeshIndex = subMeshIndex;
			payload.subMeshGroupIndex = subMeshGroupIndex;
			payload.enableZPrepass = renderer.enableZPrepass;

			RenderItem item{};
			RenderItemExtract::FillCommonFields(
				item, world, entity, renderer, entityWorldMatrix);
			if (foliage && foliage->enabled) item.foliageProfile = foliage->foliage;
			item.backendID = RenderBackendID::Mesh;
			item.material = renderState ?
				renderState->material : renderer.material;
			if (!item.material && !renderState && profile) item.material = profile->material;
			item.castShadows = HasMeshRenderFlag(
				renderer.renderFlags, MeshRenderFlags::CastShadow);
			item.receiveShadows = HasMeshRenderFlag(
				renderer.renderFlags, MeshRenderFlags::ReceiveShadow);
			item.cameraDomain = RenderCameraDomain::Perspective;

			if (renderState) {
				item.surfaceModeOverridden = renderState->surfaceModeOverridden;
				item.surfaceMode = renderState->surfaceMode;
			}
			if (subMesh) {
				const Matrix4x4 subMeshWorld =
					MeshSubMeshRuntime::BuildRenderLocalMatrix(*subMesh) *
					entityWorldMatrix;
				item.sortPosition = Vector3::Transform(
					subMesh->sourcePivot, subMeshWorld);
			}
			item.renderPhase = ResolveMaterialRenderPhase(
				item.surfaceMode, item.renderPhase);
			item.blendMode = ResolveMaterialBlendMode(
				item.surfaceMode, item.blendMode);

			uint64_t batchKey = std::hash<AssetID>{}(mesh);
			Algorithm::HashCombine(batchKey,
				static_cast<uint64_t>(subMeshIndex));
			Algorithm::HashCombine(batchKey,
				static_cast<uint64_t>(subMeshGroupIndex));
			if (IsProceduralMeshID(mesh) && world.HasComponent<ClothComponent>(entity)) {
				Algorithm::HashCombine(batchKey, entity.index);
				Algorithm::HashCombine(batchKey, entity.generation);
			}
			item.batchKey = batchKey;
			item.payload = batch.PushPayload(payload);
			batch.Add(std::move(item));
			};

		// Material Slotごとに別の描画パスへ振り分ける
		if (subMeshes.empty()) {
			addItem(kAllMeshSubMeshes, UINT32_MAX, nullptr, nullptr);
		} else {
			std::vector<MeshSubMeshRenderState> groups;
			std::vector<uint32_t> groupIndices;
			MeshDrawPathCommon::BuildSubMeshRenderGroups(
				renderer, subMeshes, groups, groupIndices, profile);
			const bool hasHiddenSubMesh = std::any_of(
				subMeshes.begin(), subMeshes.end(),
				[](const SubMeshMaterial& subMesh) {
					return !subMesh.visible;
				});
			if (hasHiddenSubMesh) {
				// 非表示を除外する場合は対象範囲だけを個別描画する
				for (uint32_t subMeshIndex = 0;
					subMeshIndex < static_cast<uint32_t>(subMeshes.size());
					++subMeshIndex) {

					if (!subMeshes[subMeshIndex].visible ||
						groupIndices.size() <= subMeshIndex) {
						continue;
					}
					const uint32_t groupIndex = groupIndices[subMeshIndex];
					if (groups.size() <= groupIndex) {
						continue;
					}
					addItem(subMeshIndex, UINT32_MAX,
						&subMeshes[subMeshIndex], &groups[groupIndex]);
				}
				return;
			}

			// 同じ描画状態のモデルは従来の一括バッチを使いスキニングと転送の重複を避ける
			if (groups.size() == 1) {
				addItem(kAllMeshSubMeshes, UINT32_MAX, nullptr, &groups.front());
			} else {
				std::vector<uint32_t> groupCounts(groups.size(), 0);
				for (const uint32_t groupIndex : groupIndices) {
					++groupCounts[groupIndex];
				}

				for (uint32_t groupIndex = 0;
					groupIndex < static_cast<uint32_t>(groups.size());
					++groupIndex) {

					// 少数側だけ実範囲で描画して全Meshletをグループ数分走査しない
					const bool useExactSubMeshes =
						groups.size() <= kSparseGroupOptimizationMaxGroups &&
						groupCounts[groupIndex] <= kSparseGroupMaxCount &&
						groupCounts[groupIndex] * 4 <= subMeshes.size();
					if (!useExactSubMeshes) {
						addItem(kAllMeshSubMeshes, groupIndex,
							nullptr, &groups[groupIndex]);
						continue;
					}

					for (uint32_t subMeshIndex = 0;
						subMeshIndex < static_cast<uint32_t>(subMeshes.size());
						++subMeshIndex) {

						if (groupIndices[subMeshIndex] != groupIndex) {
							continue;
						}
						addItem(subMeshIndex, UINT32_MAX,
							&subMeshes[subMeshIndex], &groups[groupIndex]);
					}
				}
			}
		}
		});

	world.ForEach<FoliageRendererComponent>([&](Entity entity, const FoliageRendererComponent& foliage) {
		if (!RenderItemExtract::IsVisible(world, entity, foliage.enabled)) return;
		const Matrix4x4 parent = RenderItemExtract::GetWorldMatrix(world, entity);
		const MeshRendererComponent defaults{};
		float parentScaleSquared = 0.0f;
		for (int row = 0; row < 3; ++row)
			for (int col = 0; col < 3; ++col) parentScaleSquared += parent.m[row][col] * parent.m[row][col];
		const float parentScale = std::sqrt(parentScaleSquared);
		uint32_t firstInstance = 0;
		for (uint32_t layerIndex = 0; layerIndex < foliage.layers.size(); ++layerIndex) {
			const auto& layer = foliage.layers[layerIndex];
			if (layer.resolvedModel) {
				MeshRenderPayload payload{};
				payload.mesh = layer.resolvedModel;
				payload.subMeshIndex = kAllMeshSubMeshes;
				payload.subMeshGroupIndex = UINT32_MAX;
				payload.enableZPrepass = defaults.enableZPrepass;
				payload.foliageLayer = layerIndex;
				const auto* profile = MeshDrawPathCommon::FindFoliageProfile(database, layer.foliage);
				std::vector<MeshSubMeshRenderState> groups;
				if (profile && database) {
					const auto slots = GetModelSlots(database, layer.resolvedModel);
					if (!slots.empty()) {
						std::vector<uint32_t> indices;
						MeshDrawPathCommon::BuildSubMeshRenderGroups(defaults, slots, groups, indices, profile);
					}
				}
				if (groups.empty()) groups.push_back({ profile ? profile->material : AssetID{} });
				struct Chunk {
					Vector3 min{}, max{};
					float scale = 0.0f;
					std::vector<uint32_t> indices;
				};
				std::unordered_map<uint64_t, Chunk> chunks;
				const auto cell = [](float v) {
					return static_cast<uint32_t>(static_cast<int32_t>(std::clamp(
						std::floor(static_cast<double>(v) / 8.0), -2147483648.0, 2147483647.0)));
				};
				for (uint32_t i = 0; i < layer.instances.size(); ++i) {
					const auto& placement = layer.instances[i];
					const auto& pos = placement.position;
					const uint64_t key = (static_cast<uint64_t>(cell(pos.x)) << 32) | cell(pos.z);
					auto& chunk = chunks[key];
					if (chunk.indices.empty()) chunk.min = chunk.max = pos;
					else {
						chunk.min = Vector3((std::min)(chunk.min.x, pos.x), (std::min)(chunk.min.y, pos.y), (std::min)(chunk.min.z, pos.z));
						chunk.max = Vector3((std::max)(chunk.max.x, pos.x), (std::max)(chunk.max.y, pos.y), (std::max)(chunk.max.z, pos.z));
					}
					chunk.scale = (std::max)(chunk.scale, std::abs(placement.scale));
					chunk.indices.push_back(i);
				}
				RenderItem base{};
				RenderItemExtract::FillCommonFields(base, world, entity, defaults, parent);
				base.backendID = RenderBackendID::Mesh;
				base.cameraDomain = RenderCameraDomain::Perspective;
				base.canRefreshTransform = false;
				base.foliageProfile = layer.foliage;
				for (const auto& [key, chunk] : chunks) {
					payload.chunkCenter = Vector3::Transform((chunk.min + chunk.max) * 0.5f, parent);
					payload.chunkRadius = (chunk.max - chunk.min).Length() * 0.5f * parentScale;
					payload.maxScale = chunk.scale * parentScale;
					for (uint32_t group = 0; group < groups.size(); ++group) {
						payload.subMeshGroupIndex = groups.size() == 1 ? UINT32_MAX : group;
						base.material = groups[group].material;
						base.surfaceMode = groups[group].surfaceMode;
						base.surfaceModeOverridden = groups[group].surfaceModeOverridden;
						base.renderPhase = ResolveMaterialRenderPhase(base.surfaceMode, defaults.queue);
						base.blendMode = ResolveMaterialBlendMode(base.surfaceMode, defaults.blendMode);
						base.payload = batch.PushPayload(payload);
						base.batchKey = std::hash<AssetID>{}(payload.mesh);
						Algorithm::HashCombine(base.batchKey, entity.index);
						Algorithm::HashCombine(base.batchKey, layerIndex);
						Algorithm::HashCombine(base.batchKey, key);
						Algorithm::HashCombine(base.batchKey, group);
						for (uint32_t index : chunk.indices) {
							const auto& placement = layer.instances[index];
							RenderItem item = base;
							item.foliageInstance = firstInstance + index;
							item.worldMatrix = Matrix4x4::MakeAffineMatrix(Vector3::AnyInit(placement.scale),
								placement.rotation, placement.position) * parent;
							item.previousWorldMatrix = item.worldMatrix;
							item.sortPosition = item.worldMatrix.GetTranslationValue();
							batch.Add(std::move(item));
						}
					}
				}
			}
			firstInstance += static_cast<uint32_t>(layer.instances.size());
		}
	});
}
