-- RuntimeとEditorが共有するエンジンCore
project "NEMCore"
    location (path.join(NEM_PROJECT_ROOT, "Engine/Core"))
    kind "StaticLib"

    NEM_ApplyDefaultCppSettings()
    NEM_AddCoreProjectFiles()
    files { path.join(NEM_PROJECT_ROOT, "Externals/xatlas/xatlas.cpp") }
    NEM_AddEngineIncludeSettings()
    NEM_ApplyDefaultConfigFilters()

    filter "files:**.hlsl"
        buildaction "None"
    filter "files:**.fx"
        buildaction "None"
    filter "files:**.hlsli"
        buildaction "None"
    filter {}

-- ゲーム向け公開C ABIだけを持つRuntime DLL
project "NEMRuntime"
    location (path.join(NEM_PROJECT_ROOT, "Engine"))
    kind "SharedLib"

    NEM_ApplyDefaultCppSettings()
    NEM_AddRuntimeProjectFiles()
    NEM_AddEngineIncludeSettings()
    NEM_AddEngineDllLinkSettings()
    NEM_ApplyDefaultConfigFilters()
    links { "NEMCore" }
    dependson { "NEMCore" }

    -- 公開ABIをdllexportする、利用側ではこのマクロ未定義のためdllimportになる
    defines { "NEMENGINE_BUILD_DLL" }
    includedirs { path.join(NEM_PROJECT_ROOT, "Engine/Public") }

    filter {}

    -- 実行フォルダ(Sandbox出力)へDLL/PDBを必ず配置する
    -- エンジン実装のみ変更した場合、import libのexportが変わらず利用側(Sandbox)のリンクがスキップされ、
    -- DLL自身のpostbuildにすることで、エンジンを変更した時は必ず最新DLLが配置される。
    local engineBinDir = path.translate(path.join(NEM_OUTPUT_ROOT, "Bin/%{cfg.buildcfg}/NEMRuntime"), "\\")
    local sandboxRuntimeDir = path.translate(path.join(NEM_OUTPUT_ROOT, "Output/%{cfg.buildcfg}/Sandbox"), "\\")
    local runtimeDeployScript = path.translate(
        path.join(NEMENGINE_ROOT, "Tools/DeployRuntimeDependencies.ps1"), "\\")
    postbuildcommands {
        'powershell -NoProfile -ExecutionPolicy Bypass -File "' .. runtimeDeployScript ..
        '" -TargetDirectory "' .. sandboxRuntimeDir .. '" -Configuration "$(Configuration)"' ..
        ' -WindowsSdkBinaryDirectory "$(WindowsSdkDir)bin\\$(TargetPlatformVersion)\\x64"' ..
        ' -RuntimeDllPath "' .. engineBinDir .. '\\NEMRuntime.dll"',
        'if exist "' .. engineBinDir .. '\\NEMRuntime.pdb" copy /Y "' .. engineBinDir .. '\\NEMRuntime.pdb" "' .. sandboxRuntimeDir .. '\\" >nul',
    }

    filter "files:**.hlsl"
        buildaction "None"
    filter "files:**.fx"
        buildaction "None"
    filter "files:**.hlsli"
        buildaction "None"
    filter {}

-- 配布版ゲームは共通の起動EXEを使用する
project "NEMPlayer"
    location (path.join(NEM_PROJECT_ROOT, "Tools/NEM.Player"))
    kind "WindowedApp"
    NEM_ApplyDefaultCppSettings()
    files { path.join(NEM_PROJECT_ROOT, "Tools/NEM.Player/**.cpp") }
    includedirs { path.join(NEM_PROJECT_ROOT, "Engine/Public") }
    NEM_ApplyDefaultConfigFilters()
    links { "NEMRuntime" }
    dependson { "NEMRuntime" }
    local playerDirectory = path.translate(path.join(NEM_OUTPUT_ROOT, "Output/%{cfg.buildcfg}/NEMPlayer"), "\\")
    local runtimeLibrary = path.translate(path.join(NEM_OUTPUT_ROOT, "Bin/%{cfg.buildcfg}/NEMRuntime/NEMRuntime.dll"), "\\")
    postbuildcommands {
        'powershell -NoProfile -ExecutionPolicy Bypass -File "' .. path.translate(path.join(NEMENGINE_ROOT, "Tools/DeployRuntimeDependencies.ps1"), "\\") ..
        '" -TargetDirectory "' .. playerDirectory .. '" -Configuration "$(Configuration)"' ..
        ' -WindowsSdkBinaryDirectory "$(WindowsSdkDir)bin\\$(TargetPlatformVersion)\\x64" -RuntimeDllPath "' .. runtimeLibrary .. '"',
    }

-- Editorは独立した実行ファイルとしてCoreへリンクする
project "NEMEditor"
    location (path.join(NEM_PROJECT_ROOT, "Engine/Editor"))
    kind "WindowedApp"

    NEM_ApplyDefaultCppSettings()
    NEM_AddEditorProjectFiles()
    NEM_AddEngineIncludeSettings()
    NEM_AddEngineDllLinkSettings()
    NEM_ApplyDefaultConfigFilters()
    defines { "NEM_EDITOR_UI_ENABLED" }
    includedirs {
        path.join(NEM_OUTPUT_ROOT, "BuildInfo/%{cfg.buildcfg}"),
    }
    links {
        "NEMCore",
        "imgui",
        "imgui-node-editor",
    }
    dependson { "NEMCore", "imgui-node-editor" }
    debugdir (path.join(NEM_PROJECT_ROOT, "Sandbox"))

    -- Editor固有のビルド情報を構成ごとに生成する
    local buildInfoScript = path.translate(path.join(
        NEMENGINE_ROOT, "Tools/GenerateEditorBuildInfo.ps1"), "\\")
    local buildInfoOutput = path.translate(path.join(
        NEM_OUTPUT_ROOT, "BuildInfo/$(Configuration)/EditorBuildInfo.generated.h"), "\\")
    -- Native Callback ABIとManaged側のテーブルを同じ構成で揃える
    local scriptCoreProject = path.translate(path.join(
        NEM_PROJECT_ROOT, "Engine/Managed/NEM.ScriptCore/NEM.ScriptCore.csproj"), "\\")
    prebuildcommands {
        'powershell -NoProfile -ExecutionPolicy Bypass -File "' .. buildInfoScript ..
        '" -OutputPath "' .. buildInfoOutput .. '" -Configuration "$(Configuration)"',
        "set DOTNET_CLI_UI_LANGUAGE=en",
        'dotnet build "' .. scriptCoreProject .. '" -c "$(Configuration)"',
    }

    filter "configurations:Release"
        symbols "On"

    filter "files:**.hlsl"
        buildaction "None"
    filter "files:**.fx"
        buildaction "None"
    filter "files:**.hlsli"
        buildaction "None"

    filter {}

-- Cookや検証をヘッドレスで実行するCLI
project "NEMBuildTool"
    location (path.join(NEM_PROJECT_ROOT, "Tools/NEM.BuildTool"))
    kind "ConsoleApp"

    NEM_ApplyDefaultCppSettings()
    files {
        path.join(NEM_PROJECT_ROOT, "Tools/NEM.BuildTool/**.h"),
        path.join(NEM_PROJECT_ROOT, "Tools/NEM.BuildTool/**.cpp"),
    }
    NEM_AddEngineIncludeSettings()
    NEM_AddEngineDllLinkSettings()
    NEM_ApplyDefaultConfigFilters()
    links { "NEMCore" }
    dependson { "NEMCore" }

-- Coreの高速な単体・契約テスト
project "NEMTests"
    prebuildcommands {
        'dotnet build "' .. path.translate(path.join(NEM_PROJECT_ROOT, "Tests/Managed/RuntimeFixtures.csproj"), "\\") .. '" -c "%{cfg.buildcfg}" -m:1 -nodeReuse:false -v:minimal',
    }
    location (path.join(NEM_PROJECT_ROOT, "Tests"))
    kind "ConsoleApp"

    NEM_ApplyDefaultCppSettings()
    files {
        path.join(NEM_PROJECT_ROOT, "Tests/**.h"),
        path.join(NEM_PROJECT_ROOT, "Tests/**.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Animation/AnimationClipEditSession.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Animation/AnimationClipAssetSession.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Animation/AnimationClipPreviewSession.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/Animation/AnimationClipDocument.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/Animation/AnimationPropertyEditCapture.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/Animation/AnimationKeyRecording.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/Animation/AnimationRecordingValue.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Core/EditorToolContext.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Inspectors/Core/EditorInspectionTarget.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Timeline/TimelineEditOperations.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Timeline/TimelineEditorSession.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Timeline/TimelineEditorTransport.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Timeline/TimelineEditorPreview.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/Utility/CollisionDebugDraw.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Preview/AudioPreviewSession.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Preview/ModelPreviewUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Importer/Font/FontCharacterUpdates.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Importer/Font/MSDFFontGenerator.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Importer/Font/MSDFAtlasGeneration.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Importer/Font/MSDFAtlasDocument.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectAssetCopyTransaction.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectGitIgnoreDocument.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectGitIgnoreService.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectDirectoryCopyTransaction.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectModelImportPlan.cpp"),
		path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectExternalDirectoryImport.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectAssetCopyUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectAssetMoveUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectAssetMoveTransaction.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectAssetDocumentPatch.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectAssetDocumentFactory.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/EditorSceneDefaults.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Templates/EditorTemplateSnapshot.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Templates/EditorTemplateStorage.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Utility/EditorSourceProject.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectAssetFileUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectAssetCreationPath.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Utility/EditorManualNavigation.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Utility/EditorShell.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectAssetOperations.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectAssetPath.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Assets/Project/ProjectAssetIndex.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Material/MaterialCreationSession.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Inspectors/Common/MaterialReflectionCache.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Material/MaterialCreationPublication.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphPublication.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphPreviewFingerprint.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphPreviewDependencies.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphAssetAuthoring.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphCanvasContext.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphCanvasID.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphCanvasMenu.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphEditOperations.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphEditSession.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphHistory.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphGroupEditor.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphNodeCreation.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphNodeTransfer.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphNodeDrawer.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphNodeValueEditor.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphNodePreviews.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphNodePreviewUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphPreviewEvaluator.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphPreviewPipeline.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Core/EditorToolRenderResources.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Core/EditorToolRenderTypes.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Common/TextSearchFilter.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Material/MaterialCreationDocument.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Material/MaterialCreationImportUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Camera/SceneViewCameraSettings.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Camera/SceneViewCameraNavigation.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Camera/SceneViewCameraNavigationMotion.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Camera/SceneViewCameraOrientation.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/RenderFeatures/RenderFeatureEditSession.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Animation/AnimationClipEditorUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Tools/Builtin/Animation/AnimationClipQuaternionUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Animation/Curves/CurveEditorState.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiDisplayOutput.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiCurveViewGeometry.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiCurveKeyUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiCurveSelection.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Core/EditorShortcutState.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Panels/Builtin/EditorGPUPassTooltip.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Core/EditorSceneDirtyState.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Core/EditorRequestSession.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiHelpersPopup.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiHelpers.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Inspectors/Common/InspectorPresentation.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Common/EditorIconButton.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Inspectors/Common/InspectorCommonBindings.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Inspectors/Core/ComponentEditorRegistry.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Inspectors/Core/IInspectorComponentDrawer.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Components/RemoveComponentCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Components/SetSerializedComponentCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Common/SceneEntityReferenceFields.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiHelpersReference.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiHelpersInternal.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiNumericDisplay.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/EditorWindowPresentation.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/EditorWindowFont.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiAppearance.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/EditorPalette.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiHelpersTransform.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Inspectors/Builtin/Script/ScriptFieldDisplay.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Inspectors/Builtin/Script/ScriptFieldSchema.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Inspectors/Builtin/Script/ScriptFieldValues.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Inspectors/Builtin/Script/ScriptFieldCollections.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Inspectors/Builtin/Script/ScriptFieldReferences.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiEnum.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/ImGui/ImGuiTypedEnum.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Core/EditorSceneEditScope.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Core/EditorState.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Core/EditorViewportSizing.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Core/CompositeEditorCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Core/EditorCommandExecution.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Assets/EditAssetDocumentCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Core/EditorSelectionSnapshot.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Core/EditorCommandContext.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/EditorEntitySnapshot.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/CreateEntityCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/EntityPropertyCommands.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/PlaceObjectsCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Utility/LogicPlacementSource.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Utility/LogicPlacementSpline.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Utility/LogicPlacementPreview.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Common/LogicPlacementFields.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/ReparentEntityCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/ReparentEntitiesCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/ReorderEntityCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/EditorHierarchyPolicy.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Transform/TransformEditUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Utility/JointAttachmentEditor.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Utility/EditorEntityPreview.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Utility/EditorTransformPreview.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Panels/Builtin/ViewportTransformUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/UI/Panels/Builtin/ViewportOrientationGizmo.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Transform/SetTransformCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/InstantiatePrefabCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/DeleteEntityCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/CloneEntityTreesCommand.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Commands/Entity/EditorEntityDuplicateUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Utility/PrefabInstanceEditUtility.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Core/Layout/EditorLayoutSerialization.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Settings/ProjectTagSettings.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Settings/ProjectRenderingLayerSettings.cpp"),
        path.join(NEM_PROJECT_ROOT, "Engine/Editor/Settings/ProjectSettingsStorage.cpp"),
    }
    NEM_AddEngineIncludeSettings()
    NEM_AddEngineDllLinkSettings()
    NEM_ApplyDefaultConfigFilters()
    links { "NEMCore", "d3d12", "imgui", "imgui-node-editor" }
    dependson { "NEMCore", "imgui-node-editor" }
