#include "TestContracts.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/Systems/Effect/ParticleDefinitionCompiler.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshRenderItemExtractor.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Primitive/PrimitiveRenderItemExtractor.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Sprite/SpriteRenderItemExtractor.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Text/TextRenderItemExtractor.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Line/LineRenderItemExtractor.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Particle/ParticleRenderItemExtractor.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/SpriteRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/TextRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/LineRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/ParticleSystemComponent.h>
#include <Engine/Core/World/Components/Rendering/SkyboxRendererComponent.h>
#include <Engine/Core/Rendering/Renderer/Queues/RenderPassItemCollector.h>
#include <Engine/Core/Rendering/Renderer/Lighting/SceneSkyboxResolver.h>
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>
#include <Engine/Core/Rendering/Foliage/FoliageAsset.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshDrawPathCommon.h>
#include <algorithm>

namespace NEMTests {

	bool TestRendererLayerCulling() {

		using namespace Engine;
		ECSWorld world(ECSWorldKind::Runtime);
		const Entity entity = world.CreateEntity();
		world.AddComponent<SceneObjectComponent>(entity).layer = 3;
		world.AddComponent<MeshRendererComponent>(entity).mesh = AssetID{ 20, 1 };
		world.AddComponent<PrimitiveRendererComponent>(entity).renderSpace = PrimitiveRenderSpace::World3D;
		world.AddComponent<SpriteRendererComponent>(entity);
		world.AddComponent<TextRendererComponent>(entity);
		world.AddComponent<LineRendererComponent>(entity);
		world.AddComponent<ParticleSystemComponent>(entity);
		world.GetComponent<MeshRendererComponent>(entity).renderingLayerMask = 4;
		world.GetComponent<PrimitiveRendererComponent>(entity).renderingLayerMask = 4;
		world.GetComponent<SpriteRendererComponent>(entity).renderingLayerMask = 4;
		world.GetComponent<TextRendererComponent>(entity).renderingLayerMask = 4;
		world.GetComponent<LineRendererComponent>(entity).renderingLayerMask = 4;
		world.GetComponent<ParticleSystemComponent>(entity).renderingLayerMask = 4;
		const std::vector<LinePoint> points = { { Vector3(0, 0, 0), Color4::White() },
			{ Vector3(1, 0, 0), Color4::White() } };
		SetLinePoints(world, entity, points);
		ParticleDefinitionCompiler compiler;
		TryGetParticleSystemRuntime(world, entity)->instance.definition = compiler.Resolve(GetParticleSystemSettings(world, entity));

		ResolvedRenderView left{};
		left.valid = true;
		left.perspective.valid = true;
		left.perspective.cullingMask = 1 | 4;
		left.orthographic.valid = true;
		left.orthographic.cullingMask = 1 | 4;
		left.screen.valid = true;
		ResolvedRenderView right = left;
		right.perspective.cullingMask = 1 | 8;
		right.orthographic.cullingMask = 1 | 8;
		RenderSceneBatch batch;
		MeshRenderItemExtractor{}.Extract(world, batch);
		PrimitiveRenderItemExtractor{}.Extract(world, batch);
		SpriteRenderItemExtractor{}.Extract(world, batch);
		TextRenderItemExtractor{}.Extract(world, batch);
		LineRenderItemExtractor{}.Extract(world, batch);
		ParticleRenderItemExtractor{}.Extract(world, batch);

		// 全Rendererの抽出結果を左右のCameraで選別する
		if (batch.GetItems().size() != 6) return false;
		RenderPassItemList leftItems;
		RenderPassItemList rightItems;
		for (const RenderItem& item : batch.GetItems()) {

			// 粒子の描画レイヤーもComponentの表示設定に揃える
			if (item.renderingLayerMask != 4) return false;
			RenderPassItemCollector::CollectForView(batch, item.renderPhase, left, leftItems);
			RenderPassItemCollector::CollectForView(batch, item.renderPhase, right, rightItems);
			if (item.visibilityLayerMask != 8 || !leftItems.IsEmpty() ||
				std::find(rightItems.items.begin(), rightItems.items.end(), &item) == rightItems.items.end()) return false;
		}
		// 画面UIも出力先Cameraのカリングマスクを使う
		RenderItem screen{};
		screen.cameraDomain = RenderCameraDomain::Screen;
		screen.visibilityLayerMask = 8;
		screen.renderingLayerMask = 0;
		RenderSceneBatch screenBatch;
		screenBatch.Add(RenderItem(screen));
		RenderPassItemCollector::CollectForView(screenBatch, screen.renderPhase, left, leftItems);
		RenderPassItemCollector::CollectForView(screenBatch, screen.renderPhase, right, rightItems);
		if (!leftItems.IsEmpty() || rightItems.items.size() != 1 || rightItems.items.front()->renderingLayerMask != 0u) return false;
		right.kind = RenderViewKind::Scene;
		RenderPassItemCollector::CollectForView(screenBatch, screen.renderPhase, right, rightItems);
		if (rightItems.items.size() != 1) return false;

		// Scene側で非表示のレイヤーはRendererから復活させない
		world.GetComponent<SceneObjectComponent>(entity).layer = 2;
		batch.Clear();
		PrimitiveRenderItemExtractor{}.Extract(world, batch);
		if (batch.GetItems().size() != 1) return false;
		RenderPassItemCollector::CollectForView(batch, batch.GetItems().front().renderPhase, right, rightItems);
		if (!rightItems.IsEmpty()) return false;

		// 背景と反射で同じレイヤーのSkyboxを選ぶ
		const Entity leftSky = world.CreateEntity();
		world.AddComponent<SceneObjectComponent>(leftSky).layer = 2;
		world.AddComponent<SkyboxRendererComponent>(leftSky);
		world.GetComponent<SkyboxRendererComponent>(leftSky).material = AssetID{ 1, 2 };
		world.GetComponent<SkyboxRendererComponent>(leftSky).renderingLayerMask = 4;
		const Entity rightSky = world.CreateEntity();
		world.AddComponent<SceneObjectComponent>(rightSky).layer = 3;
		world.AddComponent<SkyboxRendererComponent>(rightSky);
		world.GetComponent<SkyboxRendererComponent>(rightSky).material = AssetID{ 3, 4 };
		world.GetComponent<SkyboxRendererComponent>(rightSky).renderingLayerMask = 4;
		const auto* selectedLeft = SceneSkyboxResolver::Find(world, 1 | 4);
		const auto* selectedRight = SceneSkyboxResolver::Find(world, 1 | 8);
		if (!selectedLeft || !selectedRight || selectedLeft->material != AssetID{ 1, 2 } ||
			selectedRight->material != AssetID{ 3, 4 } || SceneSkyboxResolver::Find(world, 1)) return false;
		// 植生の共通材質を継承し、明示した部位だけを別バッチへ送る
		FoliageAsset profile{};
		profile.material = AssetID{12, 3};
		profile.subMeshes.push_back({4, FoliageRole::Leaf, AssetID{12, 4}});
		std::array<SubMeshMaterial, 2> slots{};
		slots[0].sourceSubMeshIndex = 4;
		slots[1].sourceSubMeshIndex = 7;
		MeshRendererComponent renderer{};
		std::vector<MeshSubMeshRenderState> groups;
		std::vector<uint32_t> indices;
		MeshDrawPathCommon::BuildSubMeshRenderGroups(renderer, slots, groups, indices, &profile);
		if (groups.size() != 2 || indices.size() != slots.size() ||
			groups[indices[0]].material != profile.subMeshes[0].material ||
			groups[indices[1]].material != profile.material) return false;
		renderer.material = AssetID{12, 5};
		MeshDrawPathCommon::BuildSubMeshRenderGroups(renderer, slots, groups, indices, &profile);
		if (groups.size() != 1 || groups.front().material != renderer.material ||
			!MeshDrawPathCommon::UsesFoliageMaterial(&profile, &renderer, slots[0])) return false;
		slots[0].material = AssetID{12, 6};
		if (MeshDrawPathCommon::ResolveSubMeshRenderState(renderer, slots[0], &profile).material != slots[0].material) return false;
		// 植生の所有者が同じでも配置行列を維持し、近い配置だけをまとめる
		const Entity grass = world.CreateEntity();
		world.AddComponent<SceneObjectComponent>(grass);
		auto& foliage = world.AddComponent<FoliageRendererComponent>(grass);
		auto& layer = foliage.layers.emplace_back();
		layer.foliage = AssetID{ 12, 1 };
		layer.resolvedModel = AssetID{ 12, 2 };
		for (float x : {0.0f, 1.0f, 16.0f}) layer.instances.emplace_back().position.x = x;
		batch.Clear();
		MeshRenderItemExtractor{}.Extract(world, batch);
		std::array<uint64_t, 3> chunkKeys{};
		uint32_t grassInstances = 0;
		for (const auto& item : batch.GetItems()) {
			if (item.entity != grass) continue;
			const auto* payload = batch.GetPayload<MeshRenderPayload>(item);
			if (!payload || payload->mesh != layer.resolvedModel || item.foliageInstance >= layer.instances.size() ||
				item.worldMatrix.GetTranslationValue() != layer.instances[item.foliageInstance].position) return false;
			chunkKeys[item.foliageInstance] = item.batchKey;
			++grassInstances;
		}
		if (grassInstances != 3 || chunkKeys[0] != chunkKeys[1] || chunkKeys[1] == chunkKeys[2]) return false;
		// 草と地面が同じ所有者でも、ブラシが参照するのは地面の描画だけ
		RenderItem ground{};
		ground.entity = grass;
		ground.backendID = RenderBackendID::Primitive;
		const std::array groundOnly{grass};
		const std::array otherOnly{entity};
		for (bool placement : {false, true}) {
			if (!RenderPassItemCollector::IsBrushSurface(ground, world, groundOnly, placement) ||
				RenderPassItemCollector::IsBrushSurface(ground, world, otherOnly, placement)) return false;
			for (const auto& item : batch.GetItems()) {
				if (item.entity == grass && RenderPassItemCollector::IsBrushSurface(item, world, groundOnly, placement)) return false;
			}
		}
		if (!RenderPassItemCollector::IsBrushSurface(ground, world, {}, true) ||
			RenderPassItemCollector::IsBrushSurface(ground, world, {}, false)) return false;
		world.AddComponent<FoliageMotionComponent>(grass);
		if (RenderPassItemCollector::IsBrushSurface(ground, world, {}, true)) return false;
		const nlohmann::json particleData = world.GetComponent<ParticleSystemComponent>(entity);
		const nlohmann::json skyData = world.GetComponent<SkyboxRendererComponent>(rightSky);
		return particleData.get<ParticleSystemComponent>().renderingLayerMask == 4 &&
			skyData.get<SkyboxRendererComponent>().renderingLayerMask == 4;
	}
} // NEMTests
