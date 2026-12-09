#include "GitWorkspaceGuard.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/Core/EditorManager.h>
#include <Engine/Editor/Build/EditorGameBuildSession.h>
#include <Engine/Editor/Assets/Project/ProjectAssetOperations.h>
#include <Engine/Editor/Runtime/Application/SceneSaveController.h>
#include <Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphEditorTool.h>
#include <Engine/Core/Tools/Registry/ToolRegistry.h>
#include <Engine/Core/Scripting/Managed/ManagedScriptBuildService.h>
#include <Engine/Core/World/Scene/Runtime/SceneInstanceManager.h>

using namespace Engine;

namespace {

	auto GraphTool() {
		return std::dynamic_pointer_cast<ShaderGraphEditorTool>(ToolRegistry::GetInstance().Acquire("engine.shader_graph"));
	}
}

std::string GitWorkspaceGuard::BlockReason(const EditorPanelContext& context) {
	const auto* editor = context.editorContext;
	if (!editor || !editor->assetDatabase || !editor->sceneSaveController) return "The project is unavailable.";
	if (IsWriting()) return "Another Git operation is changing project files.";
	if (editor->isPlaying) return "Stop Play before changing the working tree.";
	if (editor->isPrefabEditing) return "Save and close the Prefab editing session first.";
	if (editor->projectFiles && editor->projectFiles->IsBusy()) return "Wait for the Project file operation to finish.";
	if (editor->gitWorkspaceBusy || editor->sceneSaveController->IsSaving()) return "Wait for the scene or asset operation to finish.";
	if (context.gameBuildSession && (context.gameBuildSession->IsPreparingBuild() ||
		context.gameBuildSession->IsWaitingForSceneSave() || context.gameBuildSession->GetService().IsBuilding()))
		return "Wait for the game build to finish.";
	if (editor->scriptBuildService) {
		using State = ManagedScriptBuildService::State;
		const auto state = editor->scriptBuildService->GetState();
		if (editor->scriptBuildService->IsPlayBuildRequested() ||
			(State::MetadataSyncing <= state && state <= State::Reloading) || state == State::FallbackLoading)
			return "Wait for script compilation or reload to finish.";
	}
	return {};
}

std::vector<std::string> GitWorkspaceGuard::Unsaved(const EditorPanelContext& context) {
	std::vector<std::string> result;
	const auto* editor = context.editorContext;
	const auto* manager = dynamic_cast<const EditorManager*>(context.host);
	if (!editor || !manager || !editor->assetDatabase) return result;
	for (const AssetID asset : manager->GetDirtySceneAssets()) {
		if (const auto* meta = editor->assetDatabase->Find(asset)) result.push_back(meta->assetPath);
		else result.push_back("Scene " + ToString(asset));
	}
	const auto graph = GraphTool();
	if (graph && graph->HasPendingEdits()) {
		const auto* meta = editor->assetDatabase->Find(graph->GetOpenAsset());
		result.push_back(meta ? meta->assetPath : "Shader Graph");
	}
	if (result.empty() && manager->HasPendingPanelEdits()) result.emplace_back("Pending Inspector or tool edits");
	return result;
}

bool GitWorkspaceGuard::Save(const EditorPanelContext& context, std::string& error) {
	error = BlockReason(context);
	if (!error.empty()) return false;
	const auto graph = GraphTool();
	if (graph && graph->HasPendingEdits() && !graph->SaveForWorkspace(MakeEditorToolContext(context))) {
		error = "Could not save the Shader Graph.";
		return false;
	}
	auto* manager = dynamic_cast<EditorManager*>(context.host);
	if (manager && manager->HasPendingPanelEdits()) {
		manager->RequestResolvePendingPanelEdits();
		error = "Resolve the open Inspector or tool edits, then retry.";
		return false;
	}
	if (manager && manager->HasDirtyScenes()) {
		if (!context.editorContext->sceneSaveController->SaveDirtyScenesForWorkspace()) {
			error = "Save the listed scenes before continuing. Multiple edited instances may require a save-source choice.";
			return false;
		}
	}
	return true;
}

bool GitWorkspaceGuard::Begin(const EditorPanelContext& context, std::string& error) {
	error = BlockReason(context);
	if (!error.empty()) return false;
	if (!Unsaved(context).empty()) {
		error = "Save the open edits before continuing.";
		return false;
	}
	const auto& editor = *context.editorContext;
	const auto& database = *editor.assetDatabase;
	StartCapture();
	if (editor.sceneInstances) {
		for (const auto& scene : editor.sceneInstances->GetAll()) {
			if (!scene.sceneAsset || scene.persistent) continue;
			TrackDocument(database, scene.sceneAsset, scene.sceneAsset);
			for (const auto dep : database.FindDependencies(scene.sceneAsset)) {
				const auto* meta = database.Find(dep);
				if (meta && meta->type == AssetType::Prefab) TrackDocument(database, scene.sceneAsset, dep);
			}
		}
	}
	const auto graph = GraphTool();
	if (graph && graph->GetOpenAsset()) TrackDocument(database, graph->GetOpenAsset(), graph->GetOpenAsset());
	return true;
}
