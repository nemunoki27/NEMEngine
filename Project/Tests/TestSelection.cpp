#include "TextCharAnimationTests.h"
#include "TextCharAnimationSamplerTests.h"
#include "TestSelection.h"
#include "TimelineTests.h"
#include "TrailRendererTests.h"
#include "BeamRendererTests.h"
#include "HexTilingTests.h"
#include "ShineHighlightTests.h"
#include "TimelineEditorTests.h"
#include "TimelineEditorIntegrationTests.h"
#include "TimelineRuntimeEditingTests.h"
#include "AnimationRecordingTests.h"
#include "TimelineBuiltinTests.h"
#include "TimelineGateTests.h"
#include "TimelineManagedTests.h"
#include "ClothManagedTests.h"
#include "HeightFogGPUTests.h"
#include "RendererRenderSettingsGPUTests.h"
#include "EditorWindowTests.h"
#include "InputConfigurationTests.h"
#include "InspectorPresentationTests.h"
#include "TimerTests.h"
#include "DayNightCycleTests.h"
#include "LocalTimeTests.h"
#include "MotionAnimationTests.h"
#include "ParticleWorldTests.h"
#include "ShaderCookInputTests.h"
#include "ShaderCookDependencyTests.h"
#include "RuntimeAPITests.h"
#include "BloomTests.h"
#include "DisplayOutputTests.h"
#include "FrameBufferingTests.h"
#include "GPUFilterTestFixture.h"
#include "RectLightTests.h"
#include "LightInfluenceTests.h"
#include "LogicPlacementTests.h"
#include "DecalTests.h"
#include "ParticleSystemRuntimeTests.h"
#include "ShaderGraphNodePreviewCases.h"
#include "ShaderGraphEditorUITests.h"

//============================================================================
//	include
//============================================================================
#include "TestRunner.h"
#include "GPUCompatibilityTests.h"
#include "TestContracts.h"
#include "ApplicationPlatformTests.h"
#include "FoundationTests.h"
#include "EditorRefactoringTests.h"
#include "GameplayRefactoringTests.h"
#include "AudioHardwareTests.h"
#include "SceneStorageTests.h"
#include "FBXImportTests.h"
#include "SkeletonAnimationTests.h"
#include "SimpleAnimationTests.h"
#include "EditorAssetWorkflowTests.h"
#include "EditorTemplateTests.h"
#include "ProjectGitIgnoreTests.h"
#include "GitPanelTests.h"
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>
#include <Engine/Core/World/Prefab/Override/PrefabOverrideUtility.h>
#include <Engine/Core/World/Prefab/Serialization/PrefabReferenceRemapper.h>

// c++
#include <fstream>
#include <iostream>
#include <string_view>

using namespace NEMTests;

// 引数で指定された検証だけを実行する
std::optional<int> NEMTests::RunSelectedTests(int argc, char* argv[]) {

	// 製品パックはプロセス単位でマウントするため単独で実行する
	if (1 < argc && std::string_view(argv[1]) == "--product-pack-read") {
		return RunTest("TestProductPackRead", TestProductPackRead) ? 0 : 1;
	}

	if (1 < argc && std::string_view(argv[1]) == "--git-panel") {
		return RunTest("TestGitPanelWorkflow", TestGitPanelWorkflow) ? 0 : 1;
	}

	if (1 < argc && std::string_view(argv[1]) == "--material-preview-gpu") {
		return RunTest("TestMaterialPreviewGPU", TestMaterialPreviewGPU) ? 0 : 1;
	}

	if (1 < argc && std::string_view(argv[1]) == "--logic-placement") {
		return RunTest("TestLogicPlacement", TestLogicPlacement) ? 0 : 95;
	}

	if (1 < argc && std::string_view(argv[1]) == "--scene-view") {
		return RunTest("TestSceneViewCameraSettings", TestSceneViewCameraSettings) &&
			RunTest("TestSceneViewCameraNavigation", TestSceneViewCameraNavigation) &&
			RunTest("TestSceneGridProjection", TestSceneGridProjection) &&
			RunTest("TestRenderCameraHistory", TestRenderCameraHistory) &&
			RunTest("TestEditorWindows", TestEditorWindows) ? 0 : 92;
	}

	if (1 < argc && std::string_view(argv[1]) == "--shine-highlight") {
		return RunTest("TestShineHighlight", TestShineHighlight) && RunTest("TestShineHighlightManaged", TestShineHighlightManaged) ? 0 : 1;
	}
	if (1 < argc && std::string_view(argv[1]) == "--hex-tiling") {
		return RunTest("TestHexTiling", TestHexTiling) && RunTest("TestHexTilingManaged", TestHexTilingManaged) ? 0 : 1;
	}

	if (1 < argc && std::string_view(argv[1]) == "--beam-managed") {
		return RunTest("TestBeamRendererManaged", TestBeamRendererManaged) ? 0 : 1;
	}
	if (1 < argc && std::string_view(argv[1]) == "--beam") {
		return RunTest("TestBeamRenderer", TestBeamRenderer) ? 0 : 1;
	}
	if (1 < argc && std::string_view(argv[1]) == "--trail") {
		return RunTest("TestTrailRenderer", TestTrailRenderer) ? 0 : 1;
	}
	if (1 < argc && std::string_view(argv[1]) == "--timeline") {
		return RunTest("TestTimeline", TestTimeline) && RunTest("TestTimelineBuiltins", TestTimelineBuiltins) &&
			RunTest("TestTimelineCollisionGates", TestTimelineCollisionGates) &&
			RunTest("TestTimelineEditor", TestTimelineEditor) && RunTest("TestAnimationRecording", TestAnimationRecording) &&
			RunTest("TestTimelineRuntimeEditing", TestTimelineRuntimeEditing) &&
			RunTest("TestTimelineEditorIntegration", TestTimelineEditorIntegration) ? 0 : 90;
	}

	if (1 < argc && std::string_view(argv[1]) == "--timeline-managed") {
		return RunTest("TestTimelineManagedIntegration", TestTimelineManagedIntegration) ? 0 : 91;
	}

	if (1 < argc && std::string_view(argv[1]) == "--editor-templates") {
		return RunTest("TestEditorTemplates", TestEditorTemplates) ? 0 : 89;
	}

	if (1 < argc && std::string_view(argv[1]) == "--renderer-render-settings-gpu") {
		return RunTest("TestRendererRenderSettingsGPU", TestRendererRenderSettingsGPU) ? 0 : 87;
	}

	if (1 < argc && std::string_view(argv[1]) == "--mesh-rendering") {
		return RunTest("TestBuiltinShaderSources", TestBuiltinShaderSources) &&
			RunTest("TestMeshShaderConstantLayout", TestMeshShaderConstantLayout) &&
			RunTest("TestMeshletGeneration", TestMeshletGeneration) &&
			RunTest("TestGraphicsFeatureSelection", TestGraphicsFeatureSelection) &&
			RunTest("TestAssetDatabaseTransactions", TestAssetDatabaseTransactions) &&
			RunTest("TestAssetDependencyCandidates", TestAssetDependencyCandidates) ? 0 : 86;
	}
	if (1 < argc && std::string_view(argv[1]) == "--editor-palette") {
		return RunTest("TestEditorPalette", TestEditorPalette) ? 0 : 1;
	}
	if (1 < argc && std::string_view(argv[1]) == "--region-picking") return RunTest("TestRegionPicking", TestRegionPicking) ? 0 : 1;
	if (1 < argc && std::string_view(argv[1]) == "--editor-windows") {
		return RunTest("TestEditorWindows", TestEditorWindows) && RunTest("TestInputConfiguration", TestInputConfiguration) ? 0 : 85;
	}

	if (1 < argc && std::string_view(argv[1]) == "--local-time") {
		return RunTest("TestLocalTime", TestLocalTime) ? 0 : 83;
	}
	if (1 < argc && std::string_view(argv[1]) == "--motion-animation") {
		return RunTest("TestMotionAnimation", TestMotionAnimation) ? 0 : 84;
	}
	if (1 < argc && std::string_view(argv[1]) == "--timer") {
		return RunTest("TestTimer", TestTimer) ? 0 : 81;
	}
	if (1 < argc && std::string_view(argv[1]) == "--day-night") {
		return RunTest("TestDayNightCycle", TestDayNightCycle) ? 0 : 88;
	}
	if (1 < argc && std::string_view(argv[1]) == "--spline") {
		return RunTest("TestParticleWorldData", TestParticleWorldData) ? 0 : 82;
	}
	if (1 < argc && std::string_view(argv[1]) == "--inspector-ui") {
		return RunTest("TestInspectorPresentation", TestInspectorPresentation) ? 0 : 80;
	}

	if (1 < argc && std::string_view(argv[1]) == "--text-char-animation") {
		return RunTest("TestTextCharAnimation", TestTextCharAnimation) &&
			RunTest("TestTextCharAnimationSampler", TestTextCharAnimationSampler) &&
			RunTest("TestTextCharAnimationManaged", TestTextCharAnimationManaged) ? 0 : 98;
	}
	if (1 < argc && std::string_view(argv[1]) == "--simple-animation") {
		return RunTest("TestSimpleAnimation", TestSimpleAnimation) ? 0 : 79;
	}

	if (1 < argc && std::string_view(argv[1]) == "--shader-cook-inputs") {
		return RunTest("TestShaderCookInputs", TestShaderCookInputs) &&
			RunTest("TestShaderCookDependencies", TestShaderCookDependencies) ? 0 : 77;
	}
	if (2 < argc && std::string_view(argv[1]) == "--shader-cache") {
		return RunTest("TestShaderCache", [&] { return TestShaderCache(std::stoul(argv[2])); }) ? 0 : 77;
	}
	if (1 < argc && std::string_view(argv[1]) == "--shader-graph-cache") {
		return RunTest("TestShaderGraphCache", TestShaderGraphCache) ? 0 : 77;
	}

	if (1 < argc && std::string_view(argv[1]) == "--font-generation") {
		return RunTest("TestFontGenerationContracts", TestFontGenerationContracts) ? 0 : 76;
	}
	if (1 < argc && std::string_view(argv[1]) == "--skeleton-animation") {
		return RunTest("TestSkeletonAnimation", TestSkeletonAnimation) ? 0 : 78;
	}

	if (1 < argc && std::string_view(argv[1]) == "--scene-camera") {
		return RunTest("TestSceneViewCameraSettings", TestSceneViewCameraSettings) &&
			RunTest("TestSceneViewCameraNavigation", TestSceneViewCameraNavigation) ? 0 : 75;
	}

	if (1 < argc && std::string_view(argv[1]) == "--runtime-api") {
		return RunTest("TestRuntimeAPIContracts", TestRuntimeAPIContracts) ? 0 : 74;
	}

	if (1 < argc && std::string_view(argv[1]) == "--display-output") {
		return RunTest("TestDisplayOutputSettings", TestDisplayOutputSettings) &&
			RunTest("TestDisplayOutputGPU", TestDisplayOutputGPU) &&
			RunTest("TestDisplayOutputImGuiGPU", TestDisplayOutputImGuiGPU) ? 0 : 72;
	}
	if (1 < argc && std::string_view(argv[1]) == "--particles") {
		return RunTest("TestParticleSystemRuntime", TestParticleSystemRuntime) ? 0 : 70;
	}
	if (1 < argc && std::string_view(argv[1]) == "--particles-hardware") {
		return RunTest("TestParticleGPUHardware", TestParticleGPUHardware) ? 0 : 71;
	}
	if (1 < argc && std::string_view(argv[1]) == "--gpu-filter-equivalence") {
		return RunTest("TestGPUFilterEquivalence", TestGPUFilterEquivalence) ? 0 : 69;
	}
	if (1 < argc && std::string_view(argv[1]) == "--decals") {
		return RunTest("TestDecals", TestDecals) && RunTest("TestDecalGPU", TestDecalGPU) ? 0 : 68;
	}

	if (1 < argc && std::string_view(argv[1]) == "--light-influence") {
		return RunTest("TestLightInfluence", TestLightInfluence) && RunTest("TestLightInfluenceShaders", TestLightInfluenceShaders) &&
			RunTest("TestLightInfluenceManaged", TestLightInfluenceManaged) ? 0 : 67;
	}
	if (1 < argc && std::string_view(argv[1]) == "--rect-light") {
		return RunTest("TestRectLightCPU", TestRectLightCPU) && RunTest("TestRectLightGPU", TestRectLightGPU) ? 0 : 67;
	}
	if (1 < argc && std::string_view(argv[1]) == "--bloom") {
		return RunTest("TestBloomSettings", TestBloomSettings) && RunTest("TestBloomGPU", TestBloomGPU) ? 0 : 66;
	}

	if (1 < argc && std::string_view(argv[1]) == "--scene-transactions") {
		return RunTest("TestSceneSnapshotTransactions", TestSceneSnapshotTransactions) ? 0 : 56;
	}
	if (1 < argc && std::string_view(argv[1]) == "--project-git-ignore") {
		return RunTest("TestProjectGitIgnoreDocument", TestProjectGitIgnoreDocument) ? 0 : 54;
	}
	if (1 < argc && std::string_view(argv[1]) == "--project-git-status") {
		return RunTest("TestProjectGitIgnoreReadOnly", TestProjectGitIgnoreReadOnly) ? 0 : 54;
	}
	if (1 < argc && std::string_view(argv[1]) == "--bistro-normals") {
		return RunTest("TestBistroNormalTextures", TestBistroNormalTextures) ? 0 : 53;
	}
	if (1 < argc && std::string_view(argv[1]) == "--material-paint") {
		return RunTest("TestMaterialPaint", TestMaterialPaint) ? 0 : 53;
	}
	if (1 < argc && std::string_view(argv[1]) == "--exr-textures") {
		return RunTest("TestEXRTextures", TestEXRTextures) ? 0 : 53;
	}
	if (1 < argc && std::string_view(argv[1]) == "--height-fog-gpu") {
		return RunTest("TestHeightFogGPU", TestHeightFogGPU) ? 0 : 75;
	}
	if (1 < argc && std::string_view(argv[1]) == "--editor-asset-workflow") {
		return RunTest("TestEditorAssetWorkflow", TestEditorAssetWorkflow) ? 0 : 53;
	}
	if (1 < argc && std::string_view(argv[1]) == "--project-asset-copy") {
		return RunTest("TestProjectAssetCopyTransaction", TestProjectAssetCopyTransaction) &&
			RunTest("TestModelImportBundle", TestModelImportBundle) ? 0 : 53;
	}
	if (1 < argc && std::string_view(argv[1]) == "--fbx-import") {
		return RunTest("TestFBXImport", TestFBXImport) ? 0 : 52;
	}
	if (1 < argc && std::string_view(argv[1]) == "--gpu-compatible-hardware") {
		return RunTest("TestGPUCompatibility", TestGPUCompatibility) ? 0 : 47;
	}
	if (1 < argc && std::string_view(argv[1]) == "--audio-hardware") {
		return RunTest("TestAudioHardware", TestAudioHardware) ? 0 : 46;
	}

	if (1 < argc && std::string_view(argv[1]) == "--managed-build-diagnostics") {
		return RunTest("TestManagedBuildDiagnostics", TestManagedBuildDiagnostics) ? 0 : 51;
	}

	if (1 < argc && std::string_view(argv[1]) == "--managed-lifecycle") {
		return RunTest("TestManagedLifecycleIntegration", TestManagedLifecycleIntegration) ? 0 : 45;
	}

	if (1 < argc && (std::string_view(argv[1]) == "--frame-buffering" ||
		std::string_view(argv[1]) == "--frame-buffering-hardware")) {
		return RunTest("TestFrameBufferingContracts", TestFrameBufferingContracts) &&
			RunTest("TestFrameBufferingGPU", [&] { return TestFrameBufferingGPU(
				std::string_view(argv[1]) == "--frame-buffering-hardware"); }) ? 0 : 52;
	}

	if (1 < argc &&
		(std::string_view(argv[1]) == "--gpu-retirement" || std::string_view(argv[1]) == "--gpu-retirement-hardware")) {
		if (!TestGPURetirement(std::string_view(argv[1]) == "--gpu-retirement-hardware")) {
			return 44;
		}
		std::cout << "GPU retirement tests passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--editor") {
		if (!RunTest("TestEditorContracts", TestEditorContracts)) {
			return 43;
		}
		std::cout << "Editor tests passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--gameplay") {
		if (!RunTest("TestGameplayContracts", TestGameplayContracts)) {
			return 42;
		}
		std::cout << "Gameplay tests passed\n";
		return 0;
	}

	if (1 < argc && std::string_view(argv[1]) == "--foundation") {
		if (!RunTest("TestFoundationContracts", TestFoundationContracts) ||
			!RunTest("TestProfilerContracts", TestProfilerContracts) ||
			!RunTest("TestFrameBufferingContracts", TestFrameBufferingContracts)) {
			return 41;
		}
		std::cout << "Foundation tests passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--content-hash") {
		return RunTest("TestContentHash", TestContentHash) ? 0 : 48;
	}
	if (1 < argc && std::string_view(argv[1]) == "--ecs-structure") {
		return RunTest("TestECSStructureSafety", TestECSStructureSafety) ? 0 : 49;
	}
	if (1 < argc && std::string_view(argv[1]) == "--asset-watcher") {
		return RunTest("TestAssetWatcherLifetime", TestAssetWatcherLifetime) ? 0 : 50;
	}

	if (1 < argc && std::string_view(argv[1]) == "--scene-storage") {
		if (!RunTest("TestSceneAssetStorage", TestSceneAssetStorage)) {
			return 40;
		}
		std::cout << "Scene storage tests passed\n";
		return 0;
	}

	// 実シーンの互換復旧をファイル変更なしで検証する
	if (2 < argc && std::string_view(argv[1]) == "--prefab-recovery") {
		std::ifstream file(Engine::Algorithm::PathFromUTF8(argv[2]));
		auto scene = nlohmann::json::parse(file, nullptr, false);
		std::string diagnostic;
		if (!scene.is_object() || !Engine::PrefabReferenceRemapper::NormalizeLegacySceneInstances(scene, {}, diagnostic)) {
			std::cerr << "Prefab recovery failed: " << diagnostic << '\n';
			return 39;
		}
		for (const auto& instance : scene.value("PrefabInstances", nlohmann::json::array())) {
			Engine::PrefabInstanceData validated;
			if (!Engine::FromJson(instance, validated)) {
				return 39;
			}
		}
		std::cout << "Prefab recovery passed\n" << diagnostic;
		return 0;
	}

	if (1 < argc && std::string_view(argv[1]) == "--scene-single-load") {

		if (!RunTest("TestSingleSceneLoadReservation", TestSingleSceneLoadReservation)) {
			std::cerr << "Single scene load reservation test failed\n";
			return 38;
		}
		std::cout << "Single scene load reservation test passed\n";
		return 0;
	}

	if (1 < argc && std::string_view(argv[1]) == "--scene-copy") {

		if (!RunTest("TestSceneAssetStorage", TestSceneAssetStorage) || !RunTest("TestSceneAssetCopy", TestSceneAssetCopy) ||
			!RunTest("TestExternalActors", TestExternalActors) ||
			!RunTest("TestPrefabPropagationAndNestedInstances", TestPrefabPropagationAndNestedInstances)) {
			std::cerr << "Scene asset copy test failed\n";
			return 37;
		}
		std::cout << "Scene asset copy test passed\n";
		return 0;
	}

	if (1 < argc && std::string_view(argv[1]) == "--scene-lifecycle") {
		if (!RunTest("TestSceneLifecycleContext", TestSceneLifecycleContext)) {
			std::cerr << "Scene lifecycle context test failed\n";
			return 36;
		}
		std::cout << "Scene lifecycle context test passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--canvas-ui") {
		if (!RunTest("TestCanvasNavigationTable", TestCanvasNavigationTable)) {
			std::cerr << "Canvas UI test failed\n";
			return 35;
		}
		std::cout << "Canvas UI test passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--prefab-immediate") {
		return TestPrefabImmediateHierarchy() ? 0 : 33;
	}
	if (1 < argc && std::string_view(argv[1]) == "--prefab-nested") {
		return TestPrefabPropagationAndNestedInstances() ? 0 : 34;
	}
	if (1 < argc && std::string_view(argv[1]) == "--prefab") {
		if (!RunTest("TestPrefabImmediateHierarchy", TestPrefabImmediateHierarchy) ||
			!RunTest("TestPrefabPropagationAndNestedInstances", TestPrefabPropagationAndNestedInstances)) {
			std::cerr << "Prefab test failed\n";
			return 34;
		}
		std::cout << "Prefab test passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--foliage") {
		return RunTest("TestFoliage", TestFoliage) && RunTest("TestFoliageManaged", TestFoliageManaged) &&
			RunTest("TestRendererLayerCulling", TestRendererLayerCulling) ? 0 : 1;
	}
	if (1 < argc && std::string_view(argv[1]) == "--deformed-meshlet-bounds") {
		return RunTest("TestDeformedMeshletBounds", TestDeformedMeshletBounds) ? 0 : 1;
	}
	if (1 < argc && std::string_view(argv[1]) == "--cloth") {
		return RunTest("TestCloth", TestCloth) && RunTest("TestClothManaged", TestClothManaged) ? 0 : 27;
	}
	if (1 < argc && std::string_view(argv[1]) == "--physics") {
		if (!RunTest("TestBeamSegmentQueries", TestBeamSegmentQueries) ||
			!RunTest("TestBoxInternalFaces", TestBoxInternalFaces) ||
			!RunTest("TestRigidbodyBoxSeams", TestRigidbodyBoxSeams) ||
			!RunTest("TestBoxSeamNeighborState", TestBoxSeamNeighborState) ||
			!RunTest("TestBoxSeamLanding", TestBoxSeamLanding) ||
			!RunTest("TestRigidbody2DRestingContact", TestRigidbody2DRestingContact) ||
			!RunTest("TestInactivePhysicsSystems", TestInactivePhysicsSystems) ||
			!RunTest("TestCollisionParentCoordinates", TestCollisionParentCoordinates) ||
			!RunTest("TestCollisionWorldShapes", TestCollisionWorldShapes) ||
			!RunTest("TestCollisionSettingsPersistence", TestCollisionSettingsPersistence) ||
			!RunTest("TestEditCollisionState", TestEditCollisionState) ||
			!RunTest("TestCapsuleCollisions", TestCapsuleCollisions) ||
			!RunTest("TestCloth", TestCloth)) {
			std::cerr << "Physics collision test failed\n";
			return 27;
		}
		std::cout << "Physics collision test passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--paths") {
		if (!RunTest("TestUTF8Path", TestUTF8Path)) {
			std::cerr << "UTF-8 path failed\n";
			return 24;
		}
		std::cout << "UTF-8 path passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--texture-import") {
		if (!RunTest("TestTextureImportSettings", TestTextureImportSettings)) {
			std::cerr << "Texture import settings failed\n";
			return 25;
		}
		std::cout << "Texture import settings passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--screen-space-outline") {
		if (!RunTest("TestScreenSpaceOutlineSerialization", TestScreenSpaceOutlineSerialization) ||
			!RunTest("TestScreenSpaceOutlineBinding", TestScreenSpaceOutlineBinding)) {
			std::cerr << "Screen space outline binding failed\n";
			return 10;
		}
		std::cout << "Screen space outline binding passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--ecs") {
		if ((!RunTest("TestECSChunkStorage", TestECSChunkStorage) ||
				!RunTest("TestECSStructureSafety", TestECSStructureSafety)) ||
			!RunTest("TestECSExternalStorage", TestECSExternalStorage) || !RunTest("TestECSRuntimeData", TestECSRuntimeData) ||
			!RunTest("TestNonTrivialDynamicBuffer", TestNonTrivialDynamicBuffer) ||
			!RunTest("TestPrefabImmediateHierarchy", TestPrefabImmediateHierarchy) ||
			!RunTest("TestPrefabPropagationAndNestedInstances", TestPrefabPropagationAndNestedInstances) ||
			!RunTest("TestTransformDirtyHierarchy", TestTransformDirtyHierarchy) ||
			!RunTest("TestTransformDimensionSerialization", TestTransformDimensionSerialization) ||
			!RunTest("TestScreenSpaceOutlineSerialization", TestScreenSpaceOutlineSerialization) ||
			!RunTest("TestScreenSpaceOutlineBinding", TestScreenSpaceOutlineBinding) ||
			!RunTest("TestScriptExecutionOrderSettings", TestScriptExecutionOrderSettings) ||
			!RunTest("TestScriptProfiler", TestScriptProfiler) || !RunTest("TestScriptFieldStorage", TestScriptFieldStorage) ||
			!RunTest("TestCanvasNavigationTable", TestCanvasNavigationTable)) {
			std::cerr << "ECS chunk storage failed\n";
			return 10;
		}
		std::cout << "ECS chunk storage passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--shader-graph-ui") {
		return RunTest("TestShaderGraphEditorUI", TestShaderGraphEditorUI) ? 0 : 18;
	}
	if (1 < argc && std::string_view(argv[1]) == "--shader-graph-preview-images") {
		return RunTest("WriteShaderGraphNodePreviewImages", WriteShaderGraphNodePreviewImages) ? 0 : 18;
	}
	if (1 < argc && std::string_view(argv[1]) == "--shader-graph-preview") {
		return RunTest("TestShaderGraphNodePreviews", TestShaderGraphNodePreviews) ? 0 : 18;
	}
	if (1 < argc && std::string_view(argv[1]) == "--shader-graph-preview-fixtures") {
		return RunTest("WriteShaderGraphNodePreviewFixtures", WriteShaderGraphNodePreviewFixtures) ? 0 : 18;
	}
	if (1 < argc && std::string_view(argv[1]) == "--shader-graph") {

		if (!RunTest("TestShaderGraphCompile", TestShaderGraphCompile) ||
			!RunTest("TestRenderFeatureRuntimeOverrides", TestRenderFeatureRuntimeOverrides) ||
			!RunTest("TestRayTracingPipelineSerialization", TestRayTracingPipelineSerialization)) {
			std::cerr << "Shader Graph compilation failed\n";
			return 18;
		}
		std::cout << "Shader Graph compilation passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--cloth-gpu") {
		return RunTest("TestClothGeometryGPU", TestClothGeometryGPU) && RunTest("TestClothEnvironmentGPU", TestClothEnvironmentGPU) &&
			RunTest("TestClothSimulationGPU", TestClothSimulationGPU) ? 0 : 27;
	}
	if (1 < argc && std::string_view(argv[1]) == "--gi-probe-surfaces") {
		return RunTest("GIProbeSurfaceMask", TestGIProbeSurfaceMask) ? 0 : 1;
	}
	if (1 < argc && std::string_view(argv[1]) == "--materials") {

		if (!RunTest("TestBlendStates", TestBlendStates) || !RunTest("TestMeshBatchInvalidation", TestMeshBatchInvalidation) ||
			!RunTest("TestMaterialParameters", TestMaterialParameters) ||
			!RunTest("TestMaterialParameterHash", TestMaterialParameterHash) ||
			!RunTest("TestMaterialReflectionCache", TestMaterialReflectionCache) ||
			!RunTest("TestMaterialCreationFailures", TestMaterialCreationFailures) ||
			!RunTest("TestShaderGraphPublication", TestShaderGraphPublication) ||
			!RunTest("TestMaterialAssetHistory", TestMaterialAssetHistory) ||
			!RunTest("TestMaterialResolverIndexChanges", TestMaterialResolverIndexChanges) ||
			!RunTest("TestMeshAuthoringCache", TestMeshAuthoringCache) ||
			!RunTest("TestPrimitiveTangents", TestPrimitiveTangents) ||
			!RunTest("TestShaderReflectionMerge", TestShaderReflectionMerge) ||
			!RunTest("TestRootSignaturePlanning", TestRootSignaturePlanning)) {
			std::cerr << "Material parameter storage failed\n";
			return 17;
		}
		std::cout << "Material parameter storage passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--render-features") {

		if (!RunTest("TestRenderTargetSizing", TestRenderTargetSizing) ||
			!RunTest("TestRenderBufferLayout", TestRenderBufferLayout) ||
			!RunTest("TestRenderCameraHistory", TestRenderCameraHistory) ||
			!RunTest("TestRenderPassesSelectionRequests", TestRenderPassesSelectionRequests) ||
			!RunTest("TestRenderFeatureRuntimeOverrides", TestRenderFeatureRuntimeOverrides) ||
			!RunTest("TestShaderPathDependencies", TestShaderPathDependencies) ||
			!RunTest("TestRenderFeatureProfile", TestRenderFeatureProfile) ||
			!RunTest("TestPostProcessSourceExtension", TestPostProcessSourceExtension) ||
			!RunTest("TestPostProcessPublication", TestPostProcessPublication) ||
			!RunTest("TestPostProcessLivePreview", TestPostProcessLivePreview)) {
			std::cerr << "Render Feature test failed\n";
			return 22;
		}
		std::cout << "Render Feature test passed\n";
		return 0;
	}
	if (1 < argc && std::string_view(argv[1]) == "--render-feature-profile") {

		if (!RunTest("TestRenderFeatureProfile", TestRenderFeatureProfile)) {
			std::cerr << "Render Feature profile test failed\n";
			return 28;
		}
		std::cout << "Render Feature profile test passed\n";
		return 0;
	}

	return std::nullopt;
}
