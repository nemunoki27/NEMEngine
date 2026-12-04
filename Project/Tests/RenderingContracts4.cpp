#include "TestContracts.h"
#include "TestFixtures.h"
#include "AntialiasingTests.h"
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshBatchResources.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>

#include "ApplicationPlatformTests.h"

//============================================================================
//	include
//============================================================================
#include "FoundationTests.h"
#include "EditorRefactoringTests.h"
#include "GameplayRefactoringTests.h"
#include "SceneStorageTests.h"
#include <Engine/Core/Foundation/Identity/AssetGUID.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/Materials/MaterialParameter.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessAssetGenerator.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureRuntimeOverrides.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileRuntime.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileSerializer.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileValidation.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureHierarchyEditing.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderPassesAsset.h>
#include <Engine/Core/Rendering/Renderer/Views/RenderViewTypes.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/CameraSurfacePipeline.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/RenderFeatureTemporalState.h>
#include <Engine/Core/Rendering/Assets/RenderTextureAsset.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/World/Components/Camera/CameraComponent.h>

// c++
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <initializer_list>
#include <limits>
#include <memory>
#include <utility>

namespace NEMTests {

	bool TestRenderFeatureProfile() {

		if (!TestAntialiasingSettings()) return false;

		auto& profiler = Engine::FrameProfiler::GetInstance();
		const auto previousTimes = profiler.GetGPUPassTimes();
		profiler.SetGPUPassTimes({
			{"Game/Bloom", 1.0f, 4, "Game|A", 11},
			{"Game/Bloom", 2.0f, 4, "Game|B", 11},
			{"Game/Bloom", 4.0f, 4, "Game|A", 12},
		});
		const bool correctTimes = profiler.FindGPUPassMs("Game|A", 11) == 1.0f &&
			profiler.FindGPUPassMs("Game|B", 11) == 2.0f &&
			profiler.FindGPUPassMs("Game|A", 12) == 4.0f &&
			profiler.FindGPUPassMs("Game|B", 12) == 0.0f;
		profiler.SetGPUPassTimes(previousTimes);
		if (!correctTimes) return false;

		// 描画を省いたViewの履歴を進めず、他Cameraの履歴と分ける
		Engine::RenderFeatureTemporalState temporalState;
		if (temporalState.GetHistoryWriteIndex("Game|Reflection") != 0) return false;
		temporalState.MarkWritten("Game|Reflection");
		if (temporalState.GetHistoryWriteIndex("Game|Reflection") != 1 ||
			temporalState.GetHistoryWriteIndex("Scene|Reflection") != 0) return false;
		temporalState.MarkWritten("Game|Reflection");
		temporalState.MarkWritten("Scene|Reflection");
		if (temporalState.GetHistoryWriteIndex("Game|Reflection") != 0 ||
			temporalState.GetHistoryWriteIndex("Scene|Reflection") != 1) return false;
		temporalState.MarkWritten("Game|Reflection");
		temporalState.RetainViews({ "Scene" });
		if (temporalState.GetHistoryWriteIndex("Game|Reflection") != 0 ||
			temporalState.GetHistoryWriteIndex("Scene|Reflection") != 1) return false;

		// 全パス共通の出力設定を保存して復元する
		Engine::RenderFeatureProfileAsset outputSettings{};
		outputSettings.gameView = false;
		outputSettings.sceneView = false;
		const auto outputData = Engine::RenderFeatureProfileSerializer::ToJson(outputSettings);
		const auto outputRestored = Engine::RenderFeatureProfileSerializer::FromJson(outputData);
		if (outputRestored.gameView || outputRestored.sceneView) return false;

		// 固定反射とAOは追加パスなしでも有効な計画になる
		Engine::SurfaceLightingSettings settings{};
		Engine::RenderFeatureProfileRuntime surfaceRuntime{};
		for (int32_t quality = 0; quality <= 2; ++quality) {
			settings.ambientOcclusionQuality = settings.reflectionQuality = quality;
			surfaceRuntime.Rebuild(Engine::BuildCameraAmbientOcclusionProfile(settings));
			const auto aoPlan = surfaceRuntime.BuildPlan(Engine::RenderFeatureAnchor::BeforeLighting, Engine::RenderViewKind::Game);
			if (!aoPlan.IsValid() || aoPlan.nodes.size() != 2 ||
				aoPlan.nodes.back().source.pass != aoPlan.nodes.front().pass->id) return false;
			surfaceRuntime.Rebuild(Engine::BuildCameraReflectionProfile(settings));
			const auto reflectionPlan = surfaceRuntime.BuildPlan(Engine::RenderFeatureAnchor::AfterLighting, Engine::RenderViewKind::Game);
			if (!reflectionPlan.IsValid() || reflectionPlan.nodes.size() != 7 ||
				reflectionPlan.sceneColorOutput.pass != Engine::UUID{0x5254434f4d504f53ull}) return false;
		}

		Engine::RenderFeatureProfileAsset profile{};
		profile.name = "RenderFeatureTest";

		Engine::RenderFeaturePassSettings ao{};
		ao.id = Engine::UUID{11};
		ao.name = "RTAO";
		ao.type = Engine::RenderFeaturePassType::RayTracing;
		ao.anchor = Engine::RenderFeatureAnchor::BeforeLighting;
		ao.material = Engine::AssetID{1, 11};
		ao.materialPass = Engine::MaterialPassKind::RayTracing;
		ao.outputs.emplace_back(Engine::RenderFeatureOutputSettings{
			.name = "AO",
			.shaderResource = "gAmbientOcclusion",
			.format = Engine::RenderFeatureTextureFormat::R16_FLOAT,
			.widthScale = 0.5f,
			.heightScale = 0.5f,
		});

		Engine::RenderFeaturePassSettings reflection{};
		reflection.id = Engine::UUID{12};
		reflection.name = "Reflection";
		reflection.type = Engine::RenderFeaturePassType::RayTracing;
		reflection.anchor = Engine::RenderFeatureAnchor::AfterLighting;
		reflection.material = Engine::AssetID{1, 12};
		reflection.materialPass = Engine::MaterialPassKind::RayTracing;
		reflection.passInputs.emplace("gAmbientOcclusion", Engine::RenderFeatureOutputReference{
															   .pass = ao.id,
															   .output = "AO",
														   });
		reflection.outputs.emplace_back(Engine::RenderFeatureOutputSettings{});

		Engine::RenderFeaturePassSettings composite{};
		composite.id = Engine::UUID{13};
		composite.name = "ReflectionComposite";
		composite.anchor = Engine::RenderFeatureAnchor::AfterLighting;
		composite.material = Engine::AssetID{1, 13};
		composite.sourceKind = Engine::RenderFeatureSourceKind::SceneColor;
		composite.passInputs.emplace("gReflectionColor", Engine::RenderFeatureOutputReference{
															 .pass = reflection.id,
															 .output = "Color",
														 });
		composite.outputs.emplace_back(Engine::RenderFeatureOutputSettings{});
		const Engine::MaterialParameterID thresholdID = Engine::MaterialParameterID::FromUUID(Engine::UUID{31});
		Engine::MaterialParameterValue threshold{};
		threshold.value = 0.25f;
		composite.parameterOverrides.Set(thresholdID, "Threshold", Engine::MaterialParameterSemantic::None, threshold);
		profile.passes = {ao, reflection, composite};
		profile.hierarchy = {
			Engine::RenderFeatureHierarchyItem{
				.type = Engine::RenderFeatureHierarchyItemType::Pass,
				.id = ao.id,
			},
			Engine::RenderFeatureHierarchyItem{
				.type = Engine::RenderFeatureHierarchyItemType::Group,
				.id = Engine::UUID{21},
				.name = "Reflection",
				.children =
					{
						Engine::RenderFeatureHierarchyItem{
							.type = Engine::RenderFeatureHierarchyItemType::Pass,
							.id = reflection.id,
						},
						Engine::RenderFeatureHierarchyItem{
							.type = Engine::RenderFeatureHierarchyItemType::Pass,
							.id = composite.id,
						},
					},
			},
		};

		const nlohmann::json data = Engine::RenderFeatureProfileSerializer::ToJson(profile);
		Engine::RenderFeatureProfileAsset restored = Engine::RenderFeatureProfileSerializer::FromJson(data);
		const Engine::MaterialParameterValue* restoredThreshold =
			restored.passes.size() == 3 ? restored.passes[2].parameterOverrides.Find(thresholdID) : nullptr;
		if (restored.name != profile.name || restored.passes.size() != 3 || restored.hierarchy.size() != 2 ||
			restored.hierarchy[1].children.size() != 2 ||
			restored.passes[0].outputs[0].format != Engine::RenderFeatureTextureFormat::R16_FLOAT ||
			restored.passes[1].passInputs.at("gAmbientOcclusion").pass != ao.id ||
			restored.passes[2].sourceKind != Engine::RenderFeatureSourceKind::SceneColor || !restoredThreshold ||
			!std::holds_alternative<float>(restoredThreshold->value) || std::get<float>(restoredThreshold->value) != 0.25f) {

			return false;
		}

		// 出力倍率の非有限値を保存前に拒否する
		std::string diagnostic;
		if (!Engine::RenderFeatureProfileValidation::Validate(restored, diagnostic)) {
			return false;
		}
		for (float scale : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {

			Engine::RenderFeatureProfileAsset invalid = restored;
			invalid.passes[0].outputs[0].widthScale = scale;
			if (Engine::RenderFeatureProfileValidation::Validate(invalid, diagnostic)) {
				return false;
			}
			invalid.passes[0].outputs[0].widthScale = 0.5f;
			invalid.passes[0].outputs[0].heightScale = scale;
			if (Engine::RenderFeatureProfileValidation::Validate(invalid, diagnostic)) {
				return false;
			}
		}

		// 不正な移動先では階層とPass参照を保持する
		Engine::RenderFeatureProfileAsset edited = restored;
		const nlohmann::json beforeMove = Engine::RenderFeatureProfileSerializer::ToJson(edited);
		using namespace Engine::RenderFeatureHierarchyEditing;
		using ItemType = Engine::RenderFeatureHierarchyItemType;
		if (MoveItemToGroup(edited, ItemType::Pass, ao.id, Engine::UUID{999}) ||
			MoveItemToGroup(edited, ItemType::Group, Engine::UUID{21}, Engine::UUID{21}) ||
			Engine::RenderFeatureProfileSerializer::ToJson(edited) != beforeMove) {

			return false;
		}
		// 移動と解除に合わせて実行順を同期する
		if (!MoveItemToGroup(edited, ItemType::Pass, ao.id, Engine::UUID{21}) || edited.hierarchy.size() != 1 ||
			edited.hierarchy[0].children.size() != 3 || edited.passes[0].id != reflection.id || edited.passes[2].id != ao.id ||
			!UngroupPass(edited, ao.id) || edited.hierarchy.size() != 2 || edited.hierarchy[1].id != ao.id) {

			return false;
		}
		// グループ削除で残るPassの入力参照も解除する
		edited.passes.back().sourceKind = Engine::RenderFeatureSourceKind::PassOutput;
		edited.passes.back().source = {.pass = reflection.id, .output = "Color"};
		edited.passes.back().passInputs.emplace("gDeleted", Engine::RenderFeatureOutputReference{.pass = composite.id});
		if (!DeleteItem(edited, ItemType::Group, Engine::UUID{21}) || edited.passes.size() != 1 ||
			edited.passes[0].id != ao.id || edited.passes[0].source.pass || !edited.passes[0].passInputs.empty() ||
			edited.passes[0].sourceKind != Engine::RenderFeatureSourceKind::PreviousPass) {

			return false;
		}
		// 連続する兄弟だけをグループ化する
		edited = restored;
		if (CanGroupSelection(edited, {ao.id, reflection.id}) || CanGroupSelection(edited, {reflection.id, reflection.id})) {

			return false;
		}
		const Engine::UUID groupID = GroupSelection(edited, {reflection.id, composite.id});
		if (!groupID || MoveItemToGroup(edited, ItemType::Group, Engine::UUID{21}, groupID) ||
			edited.hierarchy[1].children.size() != 1 || edited.hierarchy[1].children[0].children.size() != 2 ||
			edited.passes[1].id != reflection.id) {

			return false;
		}

		Engine::RenderFeatureProfileRuntime runtime{};
		runtime.Rebuild(restored);

		Engine::RenderFeatureProfileAsset destination{};
		destination.guid = Engine::AssetID{91, 92};
		destination.name = "DestinationProfile";
		destination.version = 9u;
		destination.colorPipeline.exposure.manualEV100 = -2.0f;
		Engine::RenderFeatureProfileAsset expectedCopy = restored;
		expectedCopy.guid = destination.guid;
		expectedCopy.name = destination.name;
		expectedCopy.version = destination.version;
		Engine::SynchronizeRenderFeaturePassOrder(expectedCopy);
		Engine::CopyRenderFeatureProfileSettings(destination, restored);
		if (destination.guid != Engine::AssetID{91, 92} || destination.name != "DestinationProfile" ||
			destination.version != 9u ||
			Engine::RenderFeatureProfileSerializer::ToJson(destination) !=
				Engine::RenderFeatureProfileSerializer::ToJson(expectedCopy)) {

			return false;
		}

		const Engine::RenderFeatureExecutionPlan beforeLighting =
			runtime.BuildPlan(Engine::RenderFeatureAnchor::BeforeLighting, Engine::RenderViewKind::Game);
		const Engine::RenderFeatureExecutionPlan afterLighting =
			runtime.BuildPlan(Engine::RenderFeatureAnchor::AfterLighting, Engine::RenderViewKind::Game);
		if (!beforeLighting.IsValid() || beforeLighting.nodes.size() != 1 || !afterLighting.IsValid() ||
			afterLighting.nodes.size() != 2 || afterLighting.nodes.front().selectionGroup ||
			afterLighting.nodes.back().selectionGroup || afterLighting.nodes.front().selectionBegin ||
			afterLighting.nodes.back().selectionEnd || afterLighting.nodes.back().source.pass ||
			afterLighting.sceneColorOutput.pass != composite.id) {

			return false;
		}
		restored.hierarchy[1].enabled = false;
		runtime.Rebuild(restored);
		const Engine::RenderFeatureExecutionPlan disabledHierarchyPlan =
			runtime.BuildPlan(Engine::RenderFeatureAnchor::AfterLighting, Engine::RenderViewKind::Game);
		if (!disabledHierarchyPlan.nodes.empty() || disabledHierarchyPlan.sceneColorOutput.pass) {

			return false;
		}

		profile.hierarchy[1].selection = Engine::RenderFeatureSelectionSettings{
			.mode = Engine::RenderFeatureSelectionMode::MaskedSceneColor,
			.anchor = Engine::RenderFeatureAnchor::AfterLighting,
			.renderingLayerMask = 1u << 3,
			.phaseMask = Engine::MakeRenderFeaturePhaseMask(Engine::RenderPhase::Opaque),
			.rendererMask = Engine::RenderFeatureRendererMask::Mesh,
		};
		const nlohmann::json selectiveData = Engine::RenderFeatureProfileSerializer::ToJson(profile);
		Engine::RenderFeatureProfileAsset selectiveProfile = Engine::RenderFeatureProfileSerializer::FromJson(selectiveData);
		Engine::RenderFeatureProfileAsset postProcessUISource = profile;
		postProcessUISource.passes[0].anchor = Engine::RenderFeatureAnchor::AfterPostProcessUI;
		const nlohmann::json postProcessUIData = Engine::RenderFeatureProfileSerializer::ToJson(postProcessUISource);
		const Engine::RenderFeatureProfileAsset postProcessUIProfile =
			Engine::RenderFeatureProfileSerializer::FromJson(postProcessUIData);
		if (postProcessUIProfile.passes.empty() ||
			postProcessUIProfile.passes[0].anchor != Engine::RenderFeatureAnchor::AfterPostProcessUI ||
			postProcessUIData["passes"][0].value("anchor", std::string{}) != "AfterPostProcessUI") {

			return false;
		}
		// トーンマッピング後の実行位置を保存し、既存の位置から独立して実行する
		Engine::RenderFeatureProfileAsset afterToneMapSource{};
		Engine::RenderFeaturePassSettings afterToneMapPass = profile.passes[0];
		afterToneMapPass.anchor = Engine::RenderFeatureAnchor::AfterToneMap;
		afterToneMapPass.type = Engine::RenderFeaturePassType::Compute;
		afterToneMapPass.materialPass = Engine::MaterialPassKind::PostProcess;
		afterToneMapPass.outputs = {Engine::RenderFeatureOutputSettings{}};
		afterToneMapSource.passes = {afterToneMapPass};
		const nlohmann::json afterToneMapData = Engine::RenderFeatureProfileSerializer::ToJson(afterToneMapSource);
		const Engine::RenderFeatureProfileAsset afterToneMapProfile =
			Engine::RenderFeatureProfileSerializer::FromJson(afterToneMapData);
		if (afterToneMapProfile.passes.size() != 1u ||
			afterToneMapProfile.passes[0].anchor != Engine::RenderFeatureAnchor::AfterToneMap ||
			afterToneMapData["passes"][0].value("anchor", std::string{}) != "AfterToneMap") {
			return false;
		}
		runtime.Rebuild(afterToneMapProfile);
		const Engine::RenderFeatureExecutionPlan afterToneMapPlan =
			runtime.BuildPlan(Engine::RenderFeatureAnchor::AfterToneMap, Engine::RenderViewKind::Game);
		if (!afterToneMapPlan.IsValid() || afterToneMapPlan.nodes.size() != 1u ||
			afterToneMapPlan.sceneColorOutput.pass != afterToneMapPass.id ||
			!runtime.BuildPlan(Engine::RenderFeatureAnchor::BeforeBlit, Engine::RenderViewKind::Game).nodes.empty()) {
			return false;
		}
		runtime.Rebuild(selectiveProfile);
		const Engine::RenderFeatureExecutionPlan selectivePlan =
			runtime.BuildPlan(Engine::RenderFeatureAnchor::AfterLighting, Engine::RenderViewKind::Game);
		Engine::RenderItem selectedItem{};
		selectedItem.backendID = Engine::RenderBackendID::Mesh;
		selectedItem.renderPhase = Engine::RenderPhase::Opaque;
		selectedItem.renderingLayerMask = 1u << 3;
		if (!selectivePlan.IsValid() || selectivePlan.nodes.size() != 2u || !selectivePlan.nodes.front().selectionBegin ||
			!selectivePlan.nodes.back().selectionEnd ||
			!Engine::MatchesRenderFeatureSelection(selectedItem, selectiveProfile.hierarchy[1].selection)) {

			return false;
		}
		selectedItem.renderPhase = Engine::RenderPhase::ScreenUI;
		if (Engine::MatchesRenderFeatureSelection(selectedItem, selectiveProfile.hierarchy[1].selection)) {

			return false;
		}
		const uint32_t opaqueAndTransparent = MakeRenderFeaturePhaseMask(Engine::RenderPhase::Opaque) |
			MakeRenderFeaturePhaseMask(Engine::RenderPhase::Transparent);
		if (Engine::GetRenderFeatureSelectionPhaseMask(Engine::RenderFeatureSelectionMode::MaskedSceneColor,
			Engine::RenderFeatureAnchor::AfterTransparent) != opaqueAndTransparent) return false;
		selectedItem.renderPhase = Engine::RenderPhase::Opaque;
		selectedItem.renderingLayerMask = 0u;
		if (Engine::MatchesRenderFeatureSelection(selectedItem, selectiveProfile.hierarchy[1].selection)) return false;
		auto invalidPhase = selectiveProfile;
		invalidPhase.hierarchy[1].selection.phaseMask = opaqueAndTransparent;
		if (Engine::RenderFeatureProfileValidation::Validate(invalidPhase, diagnostic)) return false;

		Engine::RenderFeatureProfileAsset standaloneProfile = profile;
		standaloneProfile.hierarchy[0].selection = Engine::RenderFeatureSelectionSettings{
			.mode = Engine::RenderFeatureSelectionMode::MaskedSceneColor,
			.anchor = Engine::RenderFeatureAnchor::BeforeLighting,
			.renderingLayerMask = 1u << 4,
			.phaseMask = Engine::MakeRenderFeaturePhaseMask(Engine::RenderPhase::Opaque),
			.rendererMask = Engine::RenderFeatureRendererMask::Mesh,
		};
		standaloneProfile =
			Engine::RenderFeatureProfileSerializer::FromJson(Engine::RenderFeatureProfileSerializer::ToJson(standaloneProfile));
		if (Engine::RenderFeatureProfileValidation::Validate(standaloneProfile, diagnostic)) return false;
		standaloneProfile.passes.resize(1);
		standaloneProfile.hierarchy.resize(1);
		standaloneProfile.passes[0].anchor = Engine::RenderFeatureAnchor::AfterTransparent;
		standaloneProfile.hierarchy[0].selection.anchor = standaloneProfile.passes[0].anchor;
		runtime.Rebuild(standaloneProfile);
		const Engine::RenderFeatureExecutionPlan standalonePlan =
			runtime.BuildPlan(standaloneProfile.passes[0].anchor, Engine::RenderViewKind::Game);
		if (!standalonePlan.IsValid() || standalonePlan.nodes.size() != 1u || !standalonePlan.nodes.front().selectionGroup ||
			standalonePlan.nodes.front().selectionGroup->type != Engine::RenderFeatureHierarchyItemType::Pass ||
			!standalonePlan.nodes.front().selectionBegin || !standalonePlan.nodes.front().selectionEnd ||
			standaloneProfile.hierarchy[0].selection.mode != Engine::RenderFeatureSelectionMode::MaskedSceneColor) {

			return false;
		}

		// 単独Passの選択適用も実行条件を判定
		if (!runtime.IsSelectionEnabled(*standalonePlan.nodes.front().selectionGroup, Engine::RenderViewKind::Game)) {
			return false;
		}
		standaloneProfile.hierarchy[0].selection.mode = Engine::RenderFeatureSelectionMode::IsolatedLayer;
		standaloneProfile.hierarchy[0].selection.phaseMask =
			Engine::MakeRenderFeaturePhaseMask(Engine::RenderPhase::Transparent);
		standaloneProfile.passes[0].enabled = false;
		runtime.Rebuild(standaloneProfile);
		selectedItem.renderPhase = Engine::RenderPhase::Transparent;
		selectedItem.renderingLayerMask = 1u << 4;
		if (runtime.IsItemIsolated(selectedItem)) {
			return false;
		}
		Engine::RenderFeatureRuntimeOverrides::GetInstance().SetEnabled(standaloneProfile.passes[0].id, true);
		runtime.Rebuild(standaloneProfile);
		if (!runtime.IsItemIsolated(selectedItem)) {
			return false;
		}
		Engine::RenderFeatureRuntimeOverrides::GetInstance().SetEnabled(standaloneProfile.passes[0].id, false);
		standaloneProfile.passes[0].enabled = true;
		runtime.Rebuild(standaloneProfile);
		if (runtime.IsItemIsolated(selectedItem)) return false;
		Engine::RenderFeatureRuntimeOverrides::GetInstance().SetEnabled(standaloneProfile.passes[0].id, true);
		// 対象外ViewからRendererを取り除かない
		standaloneProfile.sceneView = false;
		runtime.Rebuild(standaloneProfile);
		if (!runtime.IsItemIsolated(selectedItem, Engine::RenderViewKind::Game) ||
			runtime.IsItemIsolated(selectedItem, Engine::RenderViewKind::Scene)) {
			return false;
		}
		Engine::RenderFeatureRuntimeOverrides::GetInstance().ResetAll();
		selectedItem.renderingLayerMask = 1u << 3;
		selectiveProfile.hierarchy[1].selection.mode = Engine::RenderFeatureSelectionMode::IsolatedLayer;
		selectiveProfile.hierarchy[1].selection.phaseMask =
			Engine::MakeRenderFeaturePhaseMask(Engine::RenderPhase::Transparent);
		selectedItem.renderPhase = Engine::RenderPhase::Transparent;
		runtime.Rebuild(selectiveProfile);
		if (!runtime.IsItemIsolated(selectedItem)) {
			return false;
		}
		Engine::RenderFeatureRuntimeOverrides::GetInstance().SetGroupEnabled("Reflection", false);
		const Engine::RenderFeatureExecutionPlan disabledRuntimePlan =
			runtime.BuildPlan(Engine::RenderFeatureAnchor::AfterLighting, Engine::RenderViewKind::Game);
		if (runtime.IsItemIsolated(selectedItem) || runtime.IsPassHierarchyEnabled(reflection.id) ||
			!disabledRuntimePlan.nodes.empty() || disabledRuntimePlan.sceneColorOutput.pass) {

			return false;
		}
		Engine::RenderFeatureRuntimeOverrides::GetInstance().ResetAll();

		selectiveProfile.sceneView = false;
		runtime.Rebuild(selectiveProfile);
		const Engine::RenderFeatureExecutionPlan disabledSceneViewPlan =
			runtime.BuildPlan(Engine::RenderFeatureAnchor::AfterLighting, Engine::RenderViewKind::Scene);
		if (!disabledSceneViewPlan.nodes.empty() || disabledSceneViewPlan.sceneColorOutput.pass ||
			runtime.IsItemIsolated(selectedItem, Engine::RenderViewKind::Scene) ||
			!runtime.IsItemIsolated(selectedItem, Engine::RenderViewKind::Game)) {

			return false;
		}

		// 再構築前の計画は元のProfileを保持する
		if (!beforeLighting.profileSnapshot || beforeLighting.nodes.front().pass->id != ao.id) {
			return false;
		}

		profile.passes[0].anchor = Engine::RenderFeatureAnchor::AfterTransparent;
		runtime.Rebuild(profile);
		if (runtime.BuildPlan(Engine::RenderFeatureAnchor::AfterLighting, Engine::RenderViewKind::Game).IsValid()) {

			return false;
		}

		// Render Passesの保存値を維持する
		Engine::RenderPassesAsset extension{};
		extension.guid = Engine::AssetID{103, 104};
		extension.name = "ExtensionTest";
		extension.passes = selectiveProfile.passes;
		extension.hierarchy = selectiveProfile.hierarchy;
		Engine::RenderPassesAsset restoredExtension{};
		if (!Engine::FromJson(Engine::ToJson(extension), restoredExtension) || restoredExtension.guid != extension.guid ||
			restoredExtension.passes.size() != selectiveProfile.passes.size()) {

			return false;
		}

		// 未保存構成を公開し、ファイル更新でもプレビューを保つ
		Engine::RenderAssetLibrary library{};
		const uint64_t initialRevision = library.GetRenderPassesRevision();
		library.RegisterPreviewRenderPasses(extension);
		const auto* preview = library.LoadRenderPasses(extension.guid);
		if (!preview || preview->passes.size() != extension.passes.size() ||
			library.GetRenderPassesRevision() == initialRevision) {
			return false;
		}
		library.InvalidateRenderPasses(extension.guid);
		if (!library.LoadRenderPasses(extension.guid)) {
			return false;
		}
		library.DiscardPreviewRenderPasses(extension.guid);
		if (library.LoadRenderPasses(extension.guid)) {
			return false;
		}

		// RenderTexture寸法とCamera出力設定を保存後も維持する
		Engine::RenderTextureAsset renderTexture{};
		renderTexture.guid = Engine::AssetID{105, 106};
		renderTexture.width = 1280;
		renderTexture.height = 720;
		Engine::RenderTextureAsset restoredTexture{};
		if (!Engine::FromJson(Engine::ToJson(renderTexture), restoredTexture) || restoredTexture.width != 1280 ||
			restoredTexture.height != 720) {

			return false;
		}

		Engine::PerspectiveCameraComponent camera{};
		camera.projectionMode = Engine::CameraProjectionMode::Orthographic;
		camera.orthographicSize = 12.0f;
		camera.common.viewportX = 0.5f;
		camera.common.viewportWidth = 0.5f;
		camera.common.targetTexture = renderTexture.guid;
		camera.common.colorPipeline.exposure.manualEV100 = 2.5f;
		camera.common.renderPasses = extension.guid;
		nlohmann::json cameraData = camera;
		if (cameraData.contains("ambientOcclusionEnabled") || cameraData.contains("reflectionIntensity")) return false;
		cameraData["ambientOcclusionEnabled"] = false;
		cameraData["reflectionIntensity"] = 0.4f;
		const Engine::PerspectiveCameraComponent restoredCamera = cameraData.get<Engine::PerspectiveCameraComponent>();
		return restoredCamera.projectionMode == Engine::CameraProjectionMode::Orthographic &&
			   restoredCamera.orthographicSize == 12.0f && restoredCamera.common.viewportX == 0.5f &&
			   restoredCamera.common.viewportWidth == 0.5f && restoredCamera.common.targetTexture == renderTexture.guid &&
			   restoredCamera.common.colorPipeline.exposure.manualEV100 == 2.5f &&
			   restoredCamera.common.renderPasses == extension.guid;
	}

	bool TestPostProcessSourceExtension() {

		return Engine::PostProcessAssetGenerator::IsComputeShaderSourcePath("GameAssets/PostProcess/Test.CS.hlsl") &&
			   Engine::PostProcessAssetGenerator::IsComputeShaderSourcePath("GameAssets/PostProcess/Test.cs.hlsl") &&
			   !Engine::PostProcessAssetGenerator::IsComputeShaderSourcePath("GameAssets/PostProcess/Test.PS.hlsl");
	}
}
