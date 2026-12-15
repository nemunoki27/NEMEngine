#include "TestContracts.h"
#include "TestFixtures.h"
#include <Engine/Core/Rendering/Renderer/Backends/Common/BackendDrawCommon.h>
#include <Engine/Core/Rendering/Pipelines/ShaderSourcePathResolver.h>
#include <Engine/Core/Rendering/Pipelines/Stage/BlendState.h>
#include <Engine/Core/Rendering/Core/GraphicsFeatureSelection.h>
#include <Engine/Core/Rendering/DxObject/Core/DxShaderCompiler.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshBatchViewResources.h>
#include <Engine/Core/Rendering/Renderer/Lighting/FrameLightBatch.h>
#include <Engine/Core/Rendering/Renderer/Queues/RenderPassItemCollector.h>
#include <Engine/Core/Rendering/Renderer/Backends/Registry/RenderExtractorRegistry.h>
#include <Engine/Core/Rendering/Renderer/Lighting/Registry/LightExtractorRegistry.h>
#include <Engine/Core/Rendering/Raytracing/RaytracingSceneGeometryUtility.h>
#include <Engine/Core/World/UI/UIRuntimeService.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Sprite/SpriteRenderItemExtractor.h>
#include <Engine/Core/World/Components/Rendering/SpriteRendererComponent.h>
#include <Engine/Core/World/Components/UI/CanvasComponent.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Line/LineImmediateBuffer.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Line/LineRenderItemExtractor.h>
#include <Engine/Core/World/Components/Rendering/LineRendererComponent.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Primitive/PrimitiveRenderItemExtractor.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/FlipbookAnimationComponent.h>
#include <Engine/Core/World/Components/Rendering/UVTransformComponent.h>
#include <Engine/Core/World/Components/Time/TimeScaleComponent.h>
#include <Engine/Core/World/Systems/Rendering/FlipbookAnimationSystem.h>
#include <Engine/Core/World/Systems/Rendering/UVTransformSystem.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Identity/AssetGUID.h>
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshletBuilder.h>
#include <Engine/Core/Rendering/Pipelines/BuiltinShaderSource.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshBatchResources.h>
#include <Engine/Core/World/Scene/Authoring/SceneAuthoring.h>
#include <Engine/Core/World/ECS/Storage/ECSStorage.h>

// c++
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <unordered_map>

namespace {

	// 同距離の順序とカメラ移動後の再ソートを確認する
	bool TestTransparentSortReuse() {

		using namespace Engine;
		RenderSceneBatch batch;
		ResolvedRenderView view{};
		view.valid = true;
		view.perspective.valid = true;
		view.perspective.cullingMask = 1;
		RenderPassPhaseBuckets buckets;
		for (float x : {1.0f, 2.0f, 2.0f}) {
			RenderItem item{};
			item.renderPhase = RenderPhase::Transparent;
			item.cameraDomain = RenderCameraDomain::Perspective;
			item.sortPosition = {x, 0.0f, 0.0f};
			batch.Add(std::move(item));
		}
		const auto check = [&](size_t first, size_t second, size_t third) {
			RenderPassItemCollector::BuildBucketsForViewAndScene(batch, view, {}, buckets);
			const auto& sorted = buckets.Get(RenderPhase::Transparent).items;
			const auto& items = batch.GetItems();
			return sorted.size() == 3 && sorted[0] == &items[first] &&
				sorted[1] == &items[second] && sorted[2] == &items[third];
		};
		if (!check(1, 2, 0) || !check(1, 2, 0)) return false;
		view.perspective.cameraPos.x = 3.0f;
		return check(0, 1, 2);
	}

	// 設定変更の再抽出とステンシル参照値ごとのバッチ分離を確認する
	bool TestRendererSettingsBatchInvalidation() {

		using namespace Engine;
		ECSWorld world(ECSWorldKind::Runtime);
		const Entity entity = SceneAuthoring::CreateGameObject(world, "RendererSettings");
		world.AddComponent<PrimitiveRendererComponent>(entity).renderSpace = PrimitiveRenderSpace::World3D;
		RenderExtractorRegistry extractors;
		extractors.Register(std::make_unique<PrimitiveRenderItemExtractor>());
		RenderSceneBatch batch;
		extractors.BuildBatch(world, batch);
		if (batch.GetItems().size() != 1 || !batch.GetItems().front().renderSettings.inheritMaterial) return false;
		auto& settings = world.GetComponent<PrimitiveRendererComponent>(entity).renderSettings;
		settings.inheritMaterial = false;
		settings.fillMode = RendererFillMode::WireFrame;
		settings.stencilEnabled = true;
		settings.stencilReference = 17;
		world.MarkComponentModified<PrimitiveRendererComponent>(entity);
		extractors.BuildBatch(world, batch);
		if (batch.GetItems().size() != 1 || batch.GetItems().front().renderSettings != settings) return false;
		const RenderItem first = batch.GetItems().front();
		RenderItem second = first;
		if (!BackendDrawCommon::CanBatchBasic(first, second)) return false;
		second.renderSettings.stencilReference = 18;
		if (BackendDrawCommon::CanBatchBasic(first, second)) return false;
		RenderItem inherited = first;
		inherited.renderSettings.inheritMaterial = second.renderSettings.inheritMaterial = true;
		if (!BackendDrawCommon::CanBatchBasic(inherited, second)) return false;
		RenderDrawContext context;
		if (!BackendDrawCommon::UsesRendererSettings(context)) return false;
		context.passKind = MaterialPassKind::OutlineStencilTest;
		if (BackendDrawCommon::UsesRendererSettings(context)) return false;
		context.passKind = MaterialPassKind::ZPrepass;
		context.forceTwoSidedRasterizer = true;
		return !BackendDrawCommon::UsesRendererSettings(context);
	}

	// UVの変更だけで実際の描画キャッシュが更新されることを確認する
	bool TestAnimatedUVBatchInvalidation() {

		using namespace Engine;
		struct CountingPrimitiveExtractor final : PrimitiveRenderItemExtractor {
			int count = 0;
			void Extract(ECSWorld& world, RenderSceneBatch& batch) override {
				++count;
				PrimitiveRenderItemExtractor::Extract(world, batch);
			}
		};
		ECSWorld world(ECSWorldKind::Runtime);
		const Entity entity = SceneAuthoring::CreateGameObject(world, "Flipbook");
		world.AddComponent<PrimitiveRendererComponent>(entity).renderSpace = PrimitiveRenderSpace::World3D;
		world.AddComponent<UVTransformComponent>(entity);
		world.AddComponent<FlipbookAnimationComponent>(entity);
		world.AddComponent<TimeScaleComponent>(entity);
		auto& flipbook = world.GetComponent<FlipbookAnimationComponent>(entity);
		flipbook.duration = 2.0f;
		flipbook.tilesY = 1;
		flipbook.easingType = EasingType::Linear;
		const std::array<int32_t, 1> columns{4};
		SetFlipbookTileColumns(world, entity, columns);
		RenderExtractorRegistry extractors;
		auto extractor = std::make_unique<CountingPrimitiveExtractor>();
		auto* counter = extractor.get();
		extractors.Register(std::move(extractor));
		RenderSceneBatch batch;
		extractors.BuildBatch(world, batch);
		if (batch.GetItems().size() != 1) return false;
		SystemContext context;
		context.mode = WorldMode::Play;
		context.deltaTime = context.unscaledDeltaTime = 0.5f;
		FlipbookAnimationSystem flipbookSystem;
		UVTransformSystem uvSystem;
		for (int frame = 1; frame <= 2; ++frame) {
			flipbookSystem.Update(world, context);
			uvSystem.LateUpdate(world, context);
			extractors.BuildBatch(world, batch);
			const auto* payload = batch.GetPayload<PrimitiveRenderPayload>(batch.GetItems().front());
			if (!payload || payload->uvMatrix.m[0][0] != 0.25f || payload->uvMatrix.m[3][0] != frame * 0.25f ||
				counter->count != frame + 1) return false;
			// 同じ値のLateUpdateでは再抽出せずキャッシュを再利用する
			const uint64_t revision = world.GetRenderDataRevision();
			uvSystem.LateUpdate(world, context);
			extractors.BuildBatch(world, batch);
			if (world.GetRenderDataRevision() != revision || counter->count != frame + 1) return false;
		}
		world.GetComponent<TimeScaleComponent>(entity).timeScale = 0;
		const uint64_t revision = world.GetRenderDataRevision();
		flipbookSystem.Update(world, context);
		uvSystem.LateUpdate(world, context);
		extractors.BuildBatch(world, batch);
		const auto* payload = batch.GetPayload<PrimitiveRenderPayload>(batch.GetItems().front());
		return payload && payload->uvMatrix.m[3][0] == 0.5f && world.GetRenderDataRevision() == revision && counter->count == 3;
	}
}

namespace NEMTests {

	bool TestMeshBatchInvalidation() {

		if (!TestTransparentSortReuse()) return false;

		using namespace Engine;
		if (!TestRendererSettingsBatchInvalidation()) {
			std::cerr << "Renderer settings batch update failed\n";
			return false;
		}
		if (!TestAnimatedUVBatchInvalidation()) {
			std::cerr << "Flipbook UV cache update failed\n";
			return false;
		}
		// 検索キーで別WorldとEntityの世代を区別
		ECSWorld keyWorld(ECSWorldKind::Runtime);
		ECSWorld otherKeyWorld(ECSWorldKind::Runtime);
		const WorldEntityKey key{ &keyWorld, Entity{ 1, 2 } };
		const WorldEntityKey otherWorldKey{ &otherKeyWorld, key.entity };
		const WorldEntityKey otherIndex{ &keyWorld, Entity{ 2, 2 } };
		const WorldEntityKey otherGeneration{ &keyWorld, Entity{ 1, 3 } };
		std::unordered_map<WorldEntityKey, int, WorldEntityKeyHash> keys;
		keys[key] = 1;
		keys[otherWorldKey] = 2;
		keys[otherIndex] = 3;
		keys[otherGeneration] = 4;
		if (keys.size() != 4 || keys.at(WorldEntityKey{ &keyWorld, Entity{ 1, 2 } }) != 1 ||
			keys.at(otherWorldKey) != 2 || keys.at(otherIndex) != 3 || keys.at(otherGeneration) != 4) return false;

		// 同じポーズでもPSO更新と計算失敗で結果を失効させる
		MeshBatchResources skinning;
		if (skinning.CanReuseSkinningOutput(1) || skinning.IsSkinningDispatched()) return false;
		skinning.MarkSkinningDispatched(1);
		if (!skinning.CanReuseSkinningOutput(1) || skinning.CanReuseSkinningOutput(2) ||
			skinning.CanReuseSkinningOutput(0) || skinning.GetSkinningResultGeneration() != 1) return false;
		skinning.SetSkinningAvailable(false);
		if (skinning.CanReuseSkinningOutput(1) || skinning.IsSkinningDispatched()) return false;
		skinning.MarkSkinningDispatched(2);
		if (!skinning.CanReuseSkinningOutput(2) || skinning.GetSkinningResultGeneration() != 2) return false;
		skinning.Finalize();
		if (skinning.CanReuseSkinningOutput(2) || skinning.IsSkinningDispatched()) return false;
		// Worldを変更せず登録内容だけを入れ替える
		struct CountingRenderExtractor final : IRenderItemExtractor {
			int* count;
			explicit CountingRenderExtractor(int& value) : count(&value) {}
			void Extract(ECSWorld&, RenderSceneBatch&) override { ++*count; }
		};
		struct CountingLightExtractor final : ILightExtractor {
			int* count;
			explicit CountingLightExtractor(int& value) : count(&value) {}
			void Extract(ECSWorld&, FrameLightBatch&) override { ++*count; }
		};
		ECSWorld registryWorld(ECSWorldKind::Runtime);
		RenderSceneBatch registryBatch;
		FrameLightBatch registryLights;
		RenderExtractorRegistry renderExtractors;
		LightExtractorRegistry lightExtractors;
		int renderCount = 0;
		int lightCount = 0;
		for (int generation = 1; generation <= 2; ++generation) {
			renderExtractors.Register(std::make_unique<CountingRenderExtractor>(renderCount));
			lightExtractors.Register(std::make_unique<CountingLightExtractor>(lightCount));
			for (int repeat = 0; repeat < 2; ++repeat) {
				renderExtractors.BuildBatch(registryWorld, registryBatch);
				lightExtractors.BuildBatch(registryWorld, registryLights);
			}
			if (renderCount != generation || lightCount != generation) return false;
			renderExtractors.Clear();
			lightExtractors.Clear();
		}
		// 別Registryの同じ件数を旧登録とみなさない
		RenderExtractorRegistry otherRenderExtractors;
		LightExtractorRegistry otherLightExtractors;
		otherRenderExtractors.Register(std::make_unique<CountingRenderExtractor>(renderCount));
		otherLightExtractors.Register(std::make_unique<CountingLightExtractor>(lightCount));
		otherRenderExtractors.BuildBatch(registryWorld, registryBatch);
		otherLightExtractors.BuildBatch(registryWorld, registryLights);
		if (renderCount != 3 || lightCount != 3) return false;
		// 再抽出と同frameの追加移動でも前frameの行列を維持する
		struct MotionExtractor final : IRenderItemExtractor {
			Entity entity;
			explicit MotionExtractor(Entity value) : entity(value) {}
			void Extract(ECSWorld& world, RenderSceneBatch& batch) override {
				RenderItem item;
				item.world = &world;
				item.entity = entity;
				item.worldMatrix = world.GetComponent<TransformComponent>(entity).worldMatrix;
				batch.Add(std::move(item));
			}
		};
		const Entity moving = SceneAuthoring::CreateGameObject(registryWorld, "Motion");
		RenderExtractorRegistry motionExtractor;
		motionExtractor.Register(std::make_unique<MotionExtractor>(moving));
		RenderSceneBatch motionBatch;
		GraphicsFrameState::BeginFrame(0);
		motionExtractor.BuildBatch(registryWorld, motionBatch);
		GraphicsFrameState::BeginFrame(0);
		for (float x : { 4.0f, 6.0f }) {
			registryWorld.GetComponent<TransformComponent>(moving).worldMatrix.m[3][0] = x;
			registryWorld.MarkRenderDataModified();
			motionExtractor.BuildBatch(registryWorld, motionBatch);
			const auto& item = motionBatch.GetItems().front();
			if (item.worldMatrix.m[3][0] != x || item.previousWorldMatrix.m[3][0] != 0.0f ||
				item.motionFrameSerial != GraphicsFrameState::GetFrameSerial()) {
				std::cerr << "Motion re-extraction: current=" << item.worldMatrix.m[3][0] << " previous=" <<
					item.previousWorldMatrix.m[3][0] << " serial=" << item.motionFrameSerial << " frame=" << GraphicsFrameState::GetFrameSerial() << '\n';
				return false;
			}
		}
		registryWorld.GetComponent<TransformComponent>(moving).worldMatrix.m[3][0] = 8.0f;
		const std::array<Entity, 1> movingEntities{ moving };
		motionBatch.RefreshTransforms(registryWorld, movingEntities);
		if (motionBatch.GetItems().front().previousWorldMatrix.m[3][0] != 0.0f) {
			std::cerr << "Motion changed twice in one frame\n";
			return false;
		}
		GraphicsFrameState::BeginFrame(0);
		registryWorld.GetComponent<TransformComponent>(moving).worldMatrix.m[3][0] = 10.0f;
		motionBatch.RefreshAllTransforms();
		if (motionBatch.GetItems().front().previousWorldMatrix.m[3][0] != 8.0f) {
			std::cerr << "Motion previous frame=" << motionBatch.GetItems().front().previousWorldMatrix.m[3][0] << '\n';
			return false;
		}
		// Canvasの描画行列変更を抽出へ伝え、通常Transformで上書きしない
		auto& uiRuntime = UIRuntimeService::GetInstance();
		registryWorld.AddComponent<SpriteRendererComponent>(moving);
		registryWorld.AddComponent<CanvasComponent>(moving);
		uiRuntime.Build(registryWorld, Vector2(640.0f, 360.0f));
		RenderExtractorRegistry uiExtractors;
		RenderSceneBatch uiBatch;
		int uiExtractions = 0;
		uiExtractors.Register(std::make_unique<CountingRenderExtractor>(uiExtractions));
		uiExtractors.Register(std::make_unique<SpriteRenderItemExtractor>());
		uiExtractors.BuildBatch(registryWorld, uiBatch);
		const uint64_t uiRevision = registryWorld.GetRenderDataRevision();
		const uint64_t previousUI = uiBatch.GetSourceRevision();
		uiRuntime.Build(registryWorld, Vector2(640.0f, 360.0f));
		uiExtractors.BuildBatch(registryWorld, uiBatch);
		if (uiBatch.GetSourceRevision() != previousUI || uiBatch.GetItems().size() != 1) return false;
		auto& canvas = registryWorld.GetComponent<CanvasComponent>(moving);
		canvas.scaleFactor = 2.0f;
		canvas.order = 3;
		uiRuntime.Build(registryWorld, Vector2(640.0f, 360.0f));
		uiExtractors.BuildBatch(registryWorld, uiBatch);
		const auto* uiElement = uiRuntime.Find(registryWorld, moving);
		if (!uiElement || registryWorld.GetRenderDataRevision() != uiRevision || uiExtractions != 1 ||
			uiBatch.GetItems().front().sortingOrder != 3 || uiBatch.GetSourceRevision() == previousUI) return false;
		const Matrix4x4 screenMatrix = uiElement->screenMatrix;
		uiBatch.RefreshTransforms(registryWorld, movingEntities);
		uiBatch.RefreshAllTransforms();
		if (uiBatch.GetItems().front().worldMatrix != screenMatrix) return false;

		// 複数回の配置変更を読み飛ばした場合は再抽出に戻す
		for (int order : { 5, 7 }) {
			canvas.order = order;
			uiRuntime.Build(registryWorld, Vector2(640.0f, 360.0f));
		}
		uiExtractors.BuildBatch(registryWorld, uiBatch);
		if (uiExtractions != 2 || uiBatch.GetItems().front().sortingOrder != 7) return false;
		canvas.enabled = false;
		uiRuntime.Build(registryWorld, Vector2(640.0f, 360.0f));
		uiExtractors.BuildBatch(registryWorld, uiBatch);
		if (uiExtractions != 3 || uiBatch.GetItems().front().orderedUI) return false;
		uiRuntime.Clear(registryWorld);
		// 同一番号でも異なる世代は別の変更として扱う
		const auto oldest = registryWorld.GetRenderTransformRevision();
		const std::array<Entity, 3> duplicates{ Entity{ 2, 3 }, Entity{ 2, 1 }, Entity{ 2, 3 } };
		for (int index = 0; index < 10; ++index) {
			registryWorld.MarkTransformConsumersModified(ComponentChangeChannel::Render, duplicates);
		}
		std::vector<Entity> collected;
		if (registryWorld.CollectRenderTransformChanges(oldest, collected) ||
			!registryWorld.CollectRenderTransformChanges(oldest + 2, collected) || collected.size() != 2 ||
			collected.front() != duplicates[1] || collected.back() != duplicates[0]) return false;
		// Worldに変更がなくても即時Lineの追加と破棄を反映する
		auto& immediateLines = LineImmediateBuffer::GetInstance();
		immediateLines.BeginFrame();
		RenderExtractorRegistry lineExtractors;
		lineExtractors.Register(std::make_unique<LineRenderItemExtractor>());
		RenderSceneBatch lineBatch;
		lineExtractors.BuildBatch(registryWorld, lineBatch);
		if (!lineBatch.GetItems().empty()) return false;
		std::array<LinePoint, 2> linePoints{};
		linePoints[1].position = Vector3(1.0f, 0.0f, 0.0f);
		immediateLines.AddPolyline(linePoints.data(), 2, true, false, false, {});
		lineExtractors.BuildBatch(registryWorld, lineBatch);
		if (lineBatch.GetItems().size() != 1) return false;
		immediateLines.BeginFrame();
		lineExtractors.BuildBatch(registryWorld, lineBatch);
		if (!lineBatch.GetItems().empty()) return false;
		// Lineが別Entityへ追従する行列もTransform更新後に再抽出する
		const Entity line = SceneAuthoring::CreateGameObject(registryWorld, "FollowingLine");
		registryWorld.AddComponent<LineRendererComponent>(line);
		SetLinePoints(registryWorld, line, linePoints);
		auto& lineRenderer = registryWorld.GetComponent<LineRendererComponent>(line);
		lineRenderer.useWorldSpace = false;
		lineRenderer.parentLocalFileID = registryWorld.GetComponent<SceneObjectComponent>(moving).localFileID;
		lineExtractors.BuildBatch(registryWorld, lineBatch);
		if (lineBatch.GetItems().size() != 1 || lineBatch.CanRefreshTransforms()) return false;
		registryWorld.GetComponent<TransformComponent>(moving).worldMatrix.m[3][0] = 20.0f;
		registryWorld.MarkTransformConsumersModified(ComponentChangeChannel::Render, movingEntities);
		lineExtractors.BuildBatch(registryWorld, lineBatch);
		if (lineBatch.GetItems().front().worldMatrix.m[3][0] != 20.0f) return false;
		// UIのcacheもWorldの同一アドレス再利用を区別する
		std::optional<ECSWorld> uiWorld;
		uiWorld.emplace(ECSWorldKind::Runtime);
		const Entity oldCanvas = SceneAuthoring::CreateGameObject(*uiWorld, "OldCanvas");
		uiWorld->AddComponent<CanvasComponent>(oldCanvas);
		uiRuntime.Build(*uiWorld, Vector2(640.0f, 360.0f));
		uiWorld.reset();
		uiWorld.emplace(ECSWorldKind::Runtime);
		if (uiRuntime.Find(*uiWorld, oldCanvas) || !uiRuntime.GetElements(*uiWorld).empty()) return false;
		// 同じアドレスへ作り直したWorldの旧cacheを拒否する
		std::optional<ECSWorld> reusedWorld;
		reusedWorld.emplace(ECSWorldKind::Runtime);
		RenderSceneBatch reusedBatch;
		FrameLightBatch reusedLights;
		auto oldLifetime = reusedWorld->GetLifetime();
		reusedBatch.SetSource(&*reusedWorld, reusedWorld->GetRenderDataRevision(), reusedWorld->GetRenderTransformRevision());
		reusedLights.SetSource(&*reusedWorld, reusedWorld->GetRenderDataRevision());
		if (!reusedLights.MatchesSource(&*reusedWorld, reusedWorld->GetRenderDataRevision())) return false;
		if (!reusedBatch.MatchesStructure(&*reusedWorld, reusedWorld->GetRenderDataRevision())) return false;
		reusedWorld.reset();
		reusedWorld.emplace(ECSWorldKind::Runtime);
		if (oldLifetime->IsAlive() || reusedBatch.MatchesStructure(&*reusedWorld, reusedWorld->GetRenderDataRevision())) return false;
		if (reusedLights.MatchesSource(&*reusedWorld, reusedWorld->GetRenderDataRevision())) return false;
		// Mesh側のcacheもWorldの個体を区別する
		MeshGPUResource reusedMesh;
		MeshBatchIdentityCache reusedCache;
		RenderItem reusedItem;
		reusedItem.world = &*reusedWorld;
		reusedItem.entity = SceneAuthoring::CreateGameObject(*reusedWorld, "Reused");
		reusedItem.payload = reusedBatch.PushPayload(MeshRenderPayload{});
		const std::array<const RenderItem*, 1> reusedItems{ &reusedItem };
		reusedCache.Capture(reusedBatch, reusedItems, reusedMesh);
		reusedWorld.reset();
		reusedWorld.emplace(ECSWorldKind::Runtime);
		reusedItem.entity = SceneAuthoring::CreateGameObject(*reusedWorld, "Reused");
		if (reusedCache.Matches(reusedBatch, reusedItems, reusedMesh)) return false;
		ECSWorld world(ECSWorldKind::Runtime);
		const Entity rain = SceneAuthoring::CreateGameObject(world, "Rain");
		const Entity stage = SceneAuthoring::CreateGameObject(world, "Stage");
		const Entity middle = SceneAuthoring::CreateGameObject(world, "Middle");
		const Entity other = SceneAuthoring::CreateGameObject(world, "Other");
		RenderSceneBatch batch;
		MeshRenderPayload payload{};
		RenderItem a{}, b{}, c{}, d{};
		a.world = b.world = c.world = d.world = &world;
		a.entity = rain; b.entity = middle; c.entity = stage; d.entity = other;
		a.payload = b.payload = c.payload = d.payload = batch.PushPayload(payload);
		std::array<const RenderItem*, 3> items{ &a, &b, &c };
		std::array<const RenderItem*, 1> stageItems{ &c };
		MeshGPUResource mesh;
		MeshBatchIdentityCache rainCache, stageCache;
		rainCache.Capture(batch, items, mesh);
		stageCache.Capture(batch, stageItems, mesh);
		const uint64_t renderRevision = world.GetRenderDataRevision();
		world.MarkMeshMaterialModified(rain);
		const uint64_t materialParameterRevision = world.GetMeshMaterialRevision(rain);
		world.MarkMeshMaterialModified(rain);
		if (world.GetRenderDataRevision() != renderRevision || world.GetMeshMaterialRevision(rain) <= materialParameterRevision ||
			world.GetMeshMaterialRevision(stage) != 0 || !rainCache.Matches(batch, items, mesh) ||
			!stageCache.Matches(batch, stageItems, mesh)) {
			return false;
		}
		// 先頭と末尾が同じでも中央のEntityやサブメッシュが異なれば再構築する
		items[1] = &d;
		if (rainCache.Matches(batch, items, mesh)) { return false; }
		items[1] = &b;
		payload.subMeshIndex = 1;
		b.payload = batch.PushPayload(payload);
		if (rainCache.Matches(batch, items, mesh)) { return false; }
		b.payload = a.payload;
		// 描画設定、順序、Worldの違いも同じバッチとして扱わない
		b.material = AssetGUID::New();
		if (rainCache.Matches(batch, items, mesh)) { return false; }
		b.material = {};
		b.receiveShadows = false;
		if (rainCache.Matches(batch, items, mesh)) { return false; }
		b.receiveShadows = true;
		b.surfaceMode = MaterialSurfaceMode::Transparent;
		if (rainCache.Matches(batch, items, mesh)) { return false; }
		b.surfaceMode = MaterialSurfaceMode::Opaque;
		std::swap(items[0], items[1]);
		if (rainCache.Matches(batch, items, mesh)) { return false; }
		std::swap(items[0], items[1]);
		ECSWorld otherWorld(ECSWorldKind::Runtime);
		b.world = &otherWorld;
		if (rainCache.Matches(batch, items, mesh)) { return false; }
		b.world = &world;
		if (!rainCache.Matches(batch, items, mesh)) { return false; }
		world.MarkRenderDataModified(rain);
		if (rainCache.Matches(batch, items, mesh) || !stageCache.Matches(batch, stageItems, mesh)) {
			return false;
		}
		// 全体通知とMeshの再読み込みは確実にキャッシュを無効化する
		rainCache.Capture(batch, items, mesh);
		world.MarkRenderDataModified();
		if (rainCache.Matches(batch, items, mesh) || stageCache.Matches(batch, stageItems, mesh)) {
			return false;
		}
		rainCache.Capture(batch, items, mesh);
		++mesh.reloadGeneration;
		if (rainCache.Matches(batch, items, mesh)) { return false; }
		--mesh.reloadGeneration;
		// 値だけの更新もRaytracingが参照する内容世代へ伝える
		batch.SetMaterialSource(world.GetMeshMaterialRevision());
		const uint64_t contents = batch.GetSourceRevision();
		world.MarkMeshMaterialModified(rain);
		batch.SetMaterialSource(world.GetMeshMaterialRevision());
		if (batch.GetSourceRevision() == contents) { return false; }
		const uint64_t unchanged = batch.GetSourceRevision();
		batch.SetMaterialSource(world.GetMeshMaterialRevision());
		if (batch.GetSourceRevision() != unchanged) { return false; }
		// スロットの値変更と形状側の変更を区別する
		world.AddComponent<MeshRendererComponent>(other);
		SubMeshMaterial slot;
		auto& renderer = world.GetComponent<MeshRendererComponent>(other);
		renderer.enableSharedMaterial = true;
		renderer.sharedMaterial = AssetID::New();
		renderer.propertyBlock.Set("roughness", {0.5f});
		slot.propertyBlock.Set("roughness", {0.2f});
		if (ResolveMeshMaterialParameters(&renderer, slot).GetContentHash() != slot.propertyBlock.GetContentHash()) return false;
		slot.propertyBlock.clear();
		if (ResolveMeshMaterialParameters(&renderer, slot).GetContentHash() != renderer.propertyBlock.GetContentHash()) return false;
		renderer.enableSharedMaterial = false;
		renderer.propertyBlock.clear();

		SpriteRendererComponent sprite;
		sprite.materialInstance.Set("roughness", {0.7f});
		sprite.propertyBlock.values.Set("roughness", {0.1f});
		if (sprite.propertyBlock.Resolve(sprite.materialInstance).GetContentHash() != sprite.propertyBlock.values.GetContentHash()) return false;
		sprite.propertyBlock.values.clear();
		if (sprite.propertyBlock.Resolve(sprite.materialInstance).GetContentHash() != sprite.materialInstance.GetContentHash()) return false;
		SetMeshSubMeshes(world, other, std::span(&slot, 1));
		const auto layoutRevision = world.GetEntityRenderRevision(other);
		slot.materialInstance.Set(MaterialParameterIDs::Roughness, MaterialParameterNames::Roughness,
			MaterialParameterSemantic::Roughness, {0.25f});
		if (!SetMeshSubMesh(world, other, 0, slot) || world.GetEntityRenderRevision(other) != layoutRevision ||
			world.GetMeshMaterialRevision(other) == 0) return false;
		const auto valueRevision = world.GetMeshMaterialRevision(other);
		if (!SetMeshSubMesh(world, other, 0, slot) || world.GetMeshMaterialRevision(other) != valueRevision) return false;
		slot.materialInstance.Set(MaterialParameterIDs::BaseColorTexture, MaterialParameterNames::BaseColorTexture,
			MaterialParameterSemantic::BaseColorTexture, {AssetID::New()});
		if (!SetMeshSubMesh(world, other, 0, slot) || world.GetEntityRenderRevision(other) == layoutRevision) return false;
		// 解除後は古い構成を使わず再登録する
		rainCache.Clear();
		if (rainCache.Matches(batch, items, mesh)) return false;
		rainCache.Capture(batch, items, mesh);
		if (!rainCache.Matches(batch, items, mesh)) return false;
		world.DestroyEntity(rain);
		world.FlushPendingDestroyEntities();
		return world.GetMeshMaterialRevision(rain) == 0 && world.GetEntityRenderRevision(rain) == 0;
	}
}
