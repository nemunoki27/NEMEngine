#include "ManagedScriptRuntime.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Scripting/Managed/Generated/ManagedComponentBindings.generated.h>
#include <Engine/Core/Scripting/Managed/Diagnostics/ScriptProfiler.h>

Engine::ManagedNativeAPITable Engine::ManagedScriptRuntime::CreateNativeCallbacks() {

	ManagedNativeAPITable callbacks{};
	// 計測接続とABIの識別情報を設定する
	callbacks.beginScriptSample = [](ManagedNativeEntity entity, uint64_t slotID, const char* name) -> uint64_t {
		return ScriptProfiler::GetInstance().BeginDetail(entity, slotID, name);
	};
	callbacks.endScriptSample = [](uint64_t token) { ScriptProfiler::GetInstance().End(token, true); };
	callbacks.header.abiVersion = kManagedABIVersion;
	callbacks.header.structSize = static_cast<uint32_t>(sizeof(ManagedNativeAPITable));
	callbacks.header.capabilities = kManagedCapabilitiesAll;
	callbacks.header.bindingFingerprint = ManagedNativeAPITable::kBindingFingerprint;
	callbacks.log = &ManagedScriptRuntime::LogCallback;
	callbacks.getDeltaTime = &ManagedScriptRuntime::GetDeltaTimeCallback;
	callbacks.getLocalDeltaTime = &ManagedScriptRuntime::GetLocalDeltaTimeCallback;
	callbacks.getLocalTimeScale = &ManagedScriptRuntime::GetLocalTimeScaleCallback;
	callbacks.getFixedDeltaTime = &ManagedScriptRuntime::GetFixedDeltaTimeCallback;
	callbacks.getKey = &ManagedScriptRuntime::GetKeyCallback;
	callbacks.getKeyDown = &ManagedScriptRuntime::GetKeyDownCallback;
	callbacks.getKeyUp = &ManagedScriptRuntime::GetKeyUpCallback;
	callbacks.getMouseButton = &ManagedScriptRuntime::GetMouseButtonCallback;
	callbacks.getMouseButtonDown = &ManagedScriptRuntime::GetMouseButtonDownCallback;
	callbacks.getMouseButtonUp = &ManagedScriptRuntime::GetMouseButtonUpCallback;
	callbacks.getMousePosition = &ManagedScriptRuntime::GetMousePositionCallback;
	callbacks.getMouseDelta = &ManagedScriptRuntime::GetMouseDeltaCallback;
	callbacks.getMouseWheel = &ManagedScriptRuntime::GetMouseWheelCallback;
	callbacks.getGamepadButton = &ManagedScriptRuntime::GetGamepadButtonCallback;
	callbacks.getGamepadButtonDown = &ManagedScriptRuntime::GetGamepadButtonDownCallback;
	callbacks.isGamepadConnected = &ManagedScriptRuntime::IsGamepadConnectedCallback;
	callbacks.getLeftStick = &ManagedScriptRuntime::GetLeftStickCallback;
	callbacks.getRightStick = &ManagedScriptRuntime::GetRightStickCallback;
	callbacks.getLeftTrigger = &ManagedScriptRuntime::GetLeftTriggerCallback;
	callbacks.getRightTrigger = &ManagedScriptRuntime::GetRightTriggerCallback;
	callbacks.isAlive = &ManagedScriptRuntime::IsAliveCallback;
	callbacks.copyName = &ManagedScriptRuntime::CopyNameCallback;
	callbacks.setName = &ManagedScriptRuntime::SetNameCallback;
	callbacks.getActiveSelf = &ManagedScriptRuntime::GetActiveSelfCallback;
	callbacks.setActiveSelf = &ManagedScriptRuntime::SetActiveSelfCallback;
	callbacks.getActiveInHierarchy = &ManagedScriptRuntime::GetActiveInHierarchyCallback;
	callbacks.getParent = &ManagedScriptRuntime::GetParentCallback;
	callbacks.getFirstChild = &ManagedScriptRuntime::GetFirstChildCallback;
	callbacks.getNextSibling = &ManagedScriptRuntime::GetNextSiblingCallback;
	callbacks.setParent = &ManagedScriptRuntime::SetParentCallback;
	callbacks.getPosition = &ManagedScriptRuntime::GetPositionCallback;
	callbacks.setPosition = &ManagedScriptRuntime::SetPositionCallback;
	callbacks.getLocalPosition = &ManagedScriptRuntime::GetLocalPositionCallback;
	callbacks.setLocalPosition = &ManagedScriptRuntime::SetLocalPositionCallback;
	callbacks.getLocalScale = &ManagedScriptRuntime::GetLocalScaleCallback;
	callbacks.setLocalScale = &ManagedScriptRuntime::SetLocalScaleCallback;
	callbacks.getLocalRotation = &ManagedScriptRuntime::GetLocalRotationCallback;
	callbacks.setLocalRotation = &ManagedScriptRuntime::SetLocalRotationCallback;
	callbacks.getRotation = &ManagedScriptRuntime::GetRotationCallback;
	callbacks.setRotation = &ManagedScriptRuntime::SetRotationCallback;
	callbacks.getLossyScale = &ManagedScriptRuntime::GetLossyScaleCallback;
	callbacks.hasComponent = &ManagedScriptRuntime::HasComponentCallback;
	callbacks.getComponentInstanceID = &ManagedScriptRuntime::GetComponentInstanceIDCallback;
	callbacks.addComponent = &ManagedScriptRuntime::AddComponentCallback;
	callbacks.removeComponent = &ManagedScriptRuntime::RemoveComponentCallback;
	callbacks.dynamicBufferLength = &ManagedScriptRuntime::DynamicBufferLengthCallback;
	callbacks.dynamicBufferCopy = &ManagedScriptRuntime::DynamicBufferCopyCallback;
	callbacks.dynamicBufferMutate = &ManagedScriptRuntime::DynamicBufferMutateCallback;
	callbacks.destroyEntity = &ManagedScriptRuntime::DestroyEntityCallback;
	callbacks.getScriptEnabled = &ManagedScriptRuntime::GetScriptEnabledCallback;
	callbacks.setScriptEnabled = &ManagedScriptRuntime::SetScriptEnabledCallback;
	callbacks.getScriptInstance = &ManagedScriptRuntime::GetScriptInstanceCallback;
	callbacks.attachScript = &ManagedScriptRuntime::AttachScriptCallback;
	callbacks.removeScript = &ManagedScriptRuntime::RemoveScriptCallback;
	// 自動生成のComponent接続を使う
	callbacks.getComponentProperty = &GeneratedComponentBindings::GetComponentProperty;
	callbacks.setComponentProperty = &GeneratedComponentBindings::SetComponentProperty;
	callbacks.getComponentStringProperty = &GeneratedComponentBindings::GetComponentStringProperty;
	callbacks.setComponentStringProperty = &GeneratedComponentBindings::SetComponentStringProperty;
	// 時刻と入力と描画の操作を接続する
	callbacks.getUnscaledDeltaTime = &ManagedScriptRuntime::GetUnscaledDeltaTimeCallback;
	callbacks.getUnscaledFixedDeltaTime = &ManagedScriptRuntime::GetUnscaledFixedDeltaTimeCallback;
	callbacks.getTimeSinceStartup = &ManagedScriptRuntime::GetTimeSinceStartupCallback;
	callbacks.getUnscaledTime = &ManagedScriptRuntime::GetUnscaledTimeCallback;
	callbacks.getTimeScale = &ManagedScriptRuntime::GetTimeScaleCallback;
	callbacks.setTimeScale = &ManagedScriptRuntime::SetTimeScaleCallback;
	callbacks.getInputType = &ManagedScriptRuntime::GetInputTypeCallback;
	callbacks.getMouseRangeControl = &ManagedScriptRuntime::GetMouseRangeControlCallback;
	callbacks.setMouseRangeControl = &ManagedScriptRuntime::SetMouseRangeControlCallback;
	callbacks.setRendererMaterialParameter = &ManagedScriptRuntime::SetRendererMaterialParameterCallback;
	callbacks.getRendererMaterialParameter = &ManagedScriptRuntime::GetRendererMaterialParameterCallback;
	callbacks.clearRendererMaterialParameter = &ManagedScriptRuntime::ClearRendererMaterialParameterCallback;
	callbacks.isRayTracingSupported = &ManagedScriptRuntime::IsRayTracingSupportedCallback;
	callbacks.isRayTracingActive = &ManagedScriptRuntime::IsRayTracingActiveCallback;
	callbacks.resolveRenderFeaturePass = &ManagedScriptRuntime::ResolveRenderFeaturePassCallback;
	callbacks.validateRenderFeaturePass = &ManagedScriptRuntime::ValidateRenderFeaturePassCallback;
	callbacks.setRenderFeaturePassEnabled = &ManagedScriptRuntime::SetRenderFeaturePassEnabledCallback;
	callbacks.setRenderFeatureGroupEnabled = &ManagedScriptRuntime::SetRenderFeatureGroupEnabledCallback;
	callbacks.setRenderFeaturePassParameter = &ManagedScriptRuntime::SetRenderFeaturePassParameterCallback;
	callbacks.getRenderFeaturePassParameter = &ManagedScriptRuntime::GetRenderFeaturePassParameterCallback;
	callbacks.clearRenderFeaturePassParameter = &ManagedScriptRuntime::ClearRenderFeaturePassParameterCallback;
	callbacks.resetRenderFeaturePass = &ManagedScriptRuntime::ResetRenderFeaturePassCallback;
	callbacks.resetRenderFeatureOverrides = &ManagedScriptRuntime::ResetRenderFeatureOverridesCallback;
	callbacks.collisionGetShapeProperty = &ManagedScriptRuntime::CollisionGetShapePropertyCallback;
	callbacks.collisionSetShapeProperty = &ManagedScriptRuntime::CollisionSetShapePropertyCallback;
	callbacks.splineGetProperty = &ManagedScriptRuntime::SplineGetPropertyCallback;
	callbacks.splineSetProperty = &ManagedScriptRuntime::SplineSetPropertyCallback;
	callbacks.splineEvaluate = &ManagedScriptRuntime::SplineEvaluateCallback;
	callbacks.copyParticleSystemSettings = &ManagedScriptRuntime::CopyParticleSystemSettingsCallback;
	callbacks.setParticleSystemSettings = &ManagedScriptRuntime::SetParticleSystemSettingsCallback;
	callbacks.clearParticlePaint = &ManagedScriptRuntime::ClearParticlePaintCallback;
	callbacks.getSkinnedAnimationDuration = &ManagedScriptRuntime::GetSkinnedAnimationDurationCallback;
	callbacks.playSkinnedAnimation = &ManagedScriptRuntime::PlaySkinnedAnimationCallback;
	callbacks.copySkinnedAnimationCurrentClip = &ManagedScriptRuntime::CopySkinnedAnimationCurrentClipCallback;
	callbacks.getSkinnedAnimationRuntimeState = &ManagedScriptRuntime::GetSkinnedAnimationRuntimeStateCallback;
	callbacks.particleSystemControl = &ManagedScriptRuntime::ParticleSystemControlCallback;
	callbacks.particleSystemState = &ManagedScriptRuntime::ParticleSystemStateCallback;
	callbacks.getUIBlocksGameplayInput = &ManagedScriptRuntime::GetUIBlocksGameplayInputCallback;
	callbacks.getUISelectableRuntimeState = &ManagedScriptRuntime::GetUISelectableRuntimeStateCallback;
	callbacks.getUIProgressRuntimeState = &ManagedScriptRuntime::GetUIProgressRuntimeStateCallback;
	callbacks.getCanvasInputLocked = &ManagedScriptRuntime::GetCanvasInputLockedCallback;
	callbacks.getUIButtonClicked = &ManagedScriptRuntime::GetUIButtonClickedCallback;
	callbacks.canvasCopyInputBindings = &ManagedScriptRuntime::CanvasCopyInputBindingsCallback;
	callbacks.canvasSetInputBindings = &ManagedScriptRuntime::CanvasSetInputBindingsCallback;
	callbacks.canvasGetNavigationTableSize = &ManagedScriptRuntime::CanvasGetNavigationTableSizeCallback;
	callbacks.canvasResizeNavigationTable = &ManagedScriptRuntime::CanvasResizeNavigationTableCallback;
	callbacks.canvasGetNavigationCell = &ManagedScriptRuntime::CanvasGetNavigationCellCallback;
	callbacks.canvasSetNavigationCell = &ManagedScriptRuntime::CanvasSetNavigationCellCallback;
	callbacks.requestApplicationQuit = &ManagedScriptRuntime::RequestApplicationQuitCallback;
	callbacks.worldToScreenPoint = &ManagedScriptRuntime::WorldToScreenPointCallback;
	callbacks.canvasScreenToLocalPoint = &ManagedScriptRuntime::CanvasScreenToLocalPointCallback;
	callbacks.audioPlayOneShot = &ManagedScriptRuntime::AudioPlayOneShotCallback;
	callbacks.audioUnPause = &ManagedScriptRuntime::AudioUnPauseCallback;
	callbacks.getEntityReferenceIdentity = &ManagedScriptRuntime::GetEntityReferenceIdentityCallback;
	// 形状QueryとCamera座標変換を接続する
	callbacks.physicsRaycast = &ManagedScriptRuntime::PhysicsRaycastCallback;
	callbacks.physicsRaycastAll = &ManagedScriptRuntime::PhysicsRaycastAllCallback;
	callbacks.getQueriesHitTriggers = &ManagedScriptRuntime::GetQueriesHitTriggersCallback;
	callbacks.setQueriesHitTriggers = &ManagedScriptRuntime::SetQueriesHitTriggersCallback;
	callbacks.screenPointToRay = &ManagedScriptRuntime::ScreenPointToRayCallback;
	callbacks.getMousePositionInView = &ManagedScriptRuntime::GetMousePositionInViewCallback;
	callbacks.getCollisionTypeMaskByName = &ManagedScriptRuntime::GetCollisionTypeMaskByNameCallback;
	callbacks.easedValue = &ManagedScriptRuntime::EasedValueCallback;
	callbacks.getFrameCount = &ManagedScriptRuntime::GetFrameCountCallback;
	// Asset参照の検索を接続する
	callbacks.assetExists = &ManagedScriptRuntime::AssetExistsCallback;
	callbacks.copyAssetDisplayName = &ManagedScriptRuntime::CopyAssetDisplayNameCallback;
	// EntityとSceneの操作を接続する
	callbacks.createEntity = &ManagedScriptRuntime::CreateEntityCallback;
	callbacks.instantiatePrefab = &ManagedScriptRuntime::InstantiatePrefabCallback;
	callbacks.instantiateEntity = &ManagedScriptRuntime::InstantiateEntityCallback;
	callbacks.loadSceneAdditive = &ManagedScriptRuntime::LoadSceneAdditiveCallback;
	callbacks.preloadScene = &ManagedScriptRuntime::PreloadSceneCallback;
	callbacks.loadSceneSingle = &ManagedScriptRuntime::LoadSceneSingleCallback;
	callbacks.reloadActiveScene = &ManagedScriptRuntime::ReloadActiveSceneCallback;
	callbacks.dontDestroyOnLoad = &ManagedScriptRuntime::DontDestroyOnLoadCallback;
	callbacks.resolveEntityRef = &ManagedScriptRuntime::ResolveEntityRefCallback;
	// Lineの点列と即時描画を接続する
	callbacks.lineSetPoints = &ManagedScriptRuntime::LineSetPointsCallback;
	callbacks.lineDrawImmediate = &ManagedScriptRuntime::LineDrawImmediateCallback;
	callbacks.lineDrawSphereImmediate = &ManagedScriptRuntime::LineDrawSphereImmediateCallback;
	callbacks.lineAddPoint = &ManagedScriptRuntime::LineAddPointCallback;
	callbacks.lineUpdatePoint = &ManagedScriptRuntime::LineUpdatePointCallback;
	callbacks.unloadScene = &ManagedScriptRuntime::UnloadSceneCallback;
	callbacks.isSceneInstanceAlive = &ManagedScriptRuntime::IsSceneInstanceAliveCallback;
	callbacks.setParentKeepWorld = &ManagedScriptRuntime::SetParentKeepWorldCallback;
	// Player別の入力と振動を接続する
	callbacks.getGamepadButtonIndexed = &ManagedScriptRuntime::GetGamepadButtonIndexedCallback;
	callbacks.getGamepadButtonDownIndexed = &ManagedScriptRuntime::GetGamepadButtonDownIndexedCallback;
	callbacks.getGamepadButtonUpIndexed = &ManagedScriptRuntime::GetGamepadButtonUpIndexedCallback;
	callbacks.getGamepadAxis = &ManagedScriptRuntime::GetGamepadAxisCallback;
	callbacks.isGamepadConnectedIndexed = &ManagedScriptRuntime::IsGamepadConnectedIndexedCallback;
	callbacks.getConnectedGamepadCount = &ManagedScriptRuntime::GetConnectedGamepadCountCallback;
	callbacks.getPlayerGamepadIndex = &ManagedScriptRuntime::GetPlayerGamepadIndexCallback;
	callbacks.getPlayerKeyboardMouseEnabled = &ManagedScriptRuntime::GetPlayerKeyboardMouseEnabledCallback;
	callbacks.getPlayerInputAvailable = &ManagedScriptRuntime::GetPlayerInputAvailableCallback;
	callbacks.playPlayerVibration = &ManagedScriptRuntime::PlayPlayerVibrationCallback;
	callbacks.stopPlayerVibration = &ManagedScriptRuntime::StopPlayerVibrationCallback;
	callbacks.getHasFocus = &ManagedScriptRuntime::GetHasFocusCallback;
	callbacks.copyTextInput = &ManagedScriptRuntime::CopyTextInputCallback;
	callbacks.copyProjectRoot = &ManagedScriptRuntime::CopyProjectRootCallback;
	callbacks.copyUserSettingsRoot = &ManagedScriptRuntime::CopyUserSettingsRootCallback;
	// 音声の操作を接続する
	callbacks.audioPlay = &ManagedScriptRuntime::AudioPlayCallback;
	callbacks.audioPause = &ManagedScriptRuntime::AudioPauseCallback;
	callbacks.audioStop = &ManagedScriptRuntime::AudioStopCallback;
	callbacks.audioIsPlaying = &ManagedScriptRuntime::AudioIsPlayingCallback;
	callbacks.reportScriptException = &ManagedScriptRuntime::ReportScriptExceptionCallback;
	callbacks.isUpdateInterrupted = &ManagedScriptRuntime::IsUpdateInterruptedCallback;
	// TagとLayerとEntity検索を接続する
	callbacks.copyTag = &ManagedScriptRuntime::CopyTagCallback;
	callbacks.setTag = &ManagedScriptRuntime::SetTagCallback;
	callbacks.getVisibilityLayerMask = &ManagedScriptRuntime::GetVisibilityLayerMaskCallback;
	callbacks.setVisibilityLayerMask = &ManagedScriptRuntime::SetVisibilityLayerMaskCallback;
	callbacks.getCollisionTypeMask = &ManagedScriptRuntime::GetCollisionTypeMaskCallback;
	callbacks.getCollisionRuntimeState = &ManagedScriptRuntime::GetCollisionRuntimeStateCallback;
	callbacks.setCollisionTypeMask = &ManagedScriptRuntime::SetCollisionTypeMaskCallback;
	callbacks.findEntityByName = &ManagedScriptRuntime::FindEntityByNameCallback;
	callbacks.findEntityByTag = &ManagedScriptRuntime::FindEntityByTagCallback;
	callbacks.findEntitiesByTag = &ManagedScriptRuntime::FindEntitiesByTagCallback;
	callbacks.findEntityByComponent = &ManagedScriptRuntime::FindEntityByComponentCallback;
	callbacks.findEntitiesByComponent = &ManagedScriptRuntime::FindEntitiesByComponentCallback;
	callbacks.lineDrawShape = &ManagedScriptRuntime::LineDrawShapeCallback;
	// 親座標の継承設定を接続する
	callbacks.getIgnoreParentRotation = &ManagedScriptRuntime::GetIgnoreParentRotationCallback;
	callbacks.setIgnoreParentRotation = &ManagedScriptRuntime::SetIgnoreParentRotationCallback;
	callbacks.getIgnoreParentScale = &ManagedScriptRuntime::GetIgnoreParentScaleCallback;
	callbacks.setIgnoreParentScale = &ManagedScriptRuntime::SetIgnoreParentScaleCallback;

	callbacks.copyRuntimeSettings = &ManagedScriptRuntime::CopyRuntimeSettingsCallback;
	callbacks.changeRuntimeSettings = &ManagedScriptRuntime::ChangeRuntimeSettingsCallback;
	callbacks.copyTextAssetBytes = &ManagedScriptRuntime::CopyTextAssetBytesCallback;
	callbacks.resolveCameraRenderPass = &ManagedScriptRuntime::ResolveCameraRenderPassCallback;
	callbacks.getCameraRenderPassParameter = &ManagedScriptRuntime::GetCameraRenderPassParameterCallback;
	callbacks.setCameraRenderPassParameter = &ManagedScriptRuntime::SetCameraRenderPassParameterCallback;
	callbacks.cameraRenderPassAction = &ManagedScriptRuntime::CameraRenderPassActionCallback;
	callbacks.copyComponentSettings = &ManagedScriptRuntime::CopyComponentSettingsCallback;
	callbacks.applyComponentSettings = &ManagedScriptRuntime::ApplyComponentSettingsCallback;
	callbacks.findMaterialShader = &ManagedScriptRuntime::FindMaterialShaderCallback;
	callbacks.getAssetRuntimeParameter = &ManagedScriptRuntime::GetAssetRuntimeParameterCallback;
	callbacks.setAssetRuntimeParameter = &ManagedScriptRuntime::SetAssetRuntimeParameterCallback;
	callbacks.transferRendererPropertyBlock = &ManagedScriptRuntime::TransferRendererPropertyBlockCallback;
	callbacks.manageRendererMaterialAsset = &ManagedScriptRuntime::ManageRendererMaterialAssetCallback;
	callbacks.clearAssetRuntimeParameter = &ManagedScriptRuntime::ClearAssetRuntimeParameterCallback;
	callbacks.copyParticleModuleDefaults = &ManagedScriptRuntime::CopyParticleModuleDefaultsCallback;
	callbacks.timelineCommand = &ManagedScriptRuntime::TimelineCommandCallback;
	callbacks.getTimelineState = &ManagedScriptRuntime::GetTimelineStateCallback;
	callbacks.trailCommand = &ManagedScriptRuntime::TrailCommandCallback;
	callbacks.getTrailEndpoint = &ManagedScriptRuntime::GetTrailEndpointCallback;
	callbacks.setTrailEndpoint = &ManagedScriptRuntime::SetTrailEndpointCallback;
	callbacks.beamCommand = &ManagedScriptRuntime::BeamCommandCallback;
	callbacks.readBeamEndpoint = &ManagedScriptRuntime::ReadBeamEndpointCallback;
	callbacks.writeBeamEndpoint = &ManagedScriptRuntime::WriteBeamEndpointCallback;
	callbacks.editBeamWaypoints = &ManagedScriptRuntime::EditBeamWaypointsCallback;
	callbacks.getBeamHit = &ManagedScriptRuntime::GetBeamHitCallback;
	callbacks.getTimelineBinding = &ManagedScriptRuntime::GetTimelineBindingCallback;
	callbacks.setTimelineBinding = &ManagedScriptRuntime::SetTimelineBindingCallback;
	callbacks.getTimelineParameter = &ManagedScriptRuntime::GetTimelineParameterCallback;
	callbacks.setTimelineParameter = &ManagedScriptRuntime::SetTimelineParameterCallback;
	callbacks.isTimelineWindowOpen = &ManagedScriptRuntime::IsTimelineWindowOpenCallback;
	callbacks.copyTimelineStringParameter = &ManagedScriptRuntime::CopyTimelineStringParameterCallback;
	callbacks.setTimelineStringParameter = &ManagedScriptRuntime::SetTimelineStringParameterCallback;
	return callbacks;
}
