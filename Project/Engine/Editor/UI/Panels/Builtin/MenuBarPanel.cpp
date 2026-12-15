#include "MenuBarPanel.h"
#include "EditorGraphicsMenu.h"
#include <Engine/Editor/Build/EditorGameBuildMenu.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <Engine/Editor/Scripting/ManagedIDELauncher.h>
#include <Engine/Core/Scripting/Managed/ManagedScriptBuildService.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/Tools/Core/EditorToolUI.h>
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>

// c++
#include <chrono>
#include <ctime>

namespace {

	std::string EditorVersion() {

		using namespace Engine;
		if (RuntimePaths::IsInstalledEngine()) return RuntimePaths::GetEngineVersion();

		std::error_code error;
		const auto modified = std::filesystem::last_write_time(Algorithm::GetExecutablePath(), error);
		if (error) return "Unknown";

		const auto time = std::chrono::system_clock::to_time_t(std::chrono::clock_cast<std::chrono::system_clock>(modified));
		std::tm local{};
		char buffer[32]{};
		if (localtime_s(&local, &time) || !std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &local)) return "Unknown";
		return buffer;
	}
}

//============================================================================
//	MenuBarPanel classMethods
//============================================================================
void Engine::MenuBarPanel::Draw(const EditorPanelContext& context) {

	if (!ImGui::BeginMainMenuBar()) {
		return;
	}

	ImGui::SetWindowFontScale(0.8f);

	//============================================================================
	//	製品ビルド
	//============================================================================
	EditorGameBuildMenu::DrawMenu(context, *context.gameBuildSession);

	//============================================================================
	//	編集操作
	//============================================================================
	if (ImGui::BeginMenu("Edit")) {

		ImGui::SetWindowFontScale(0.8f);

		// それぞれの操作の実行可能かどうかを判定する
		const bool canUndo = !context.IsPlaying() && context.editorState && context.editorState->commandHistory.CanUndo();
		const bool canRedo = !context.IsPlaying() && context.editorState && context.editorState->commandHistory.CanRedo();
		const bool canMutateSelection =
			context.editorState && context.editorState->HasValidSelection(context.GetWorld()) && context.CanEditScene();
		const bool canPaste = context.editorState && context.editorState->HasClipboard() && context.CanEditScene();

		// 操作を戻す
		if (ImGui::MenuItem("Undo", "Ctrl+Z", false, canUndo)) {
			context.host->UndoEditorCommand();
		}
		// 操作をやり直す
		if (ImGui::MenuItem("Redo", "Ctrl+Y", false, canRedo)) {
			context.host->RedoEditorCommand();
		}

		ImGui::Separator();

		// 選択しているエンティティを複製する
		if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, canMutateSelection)) {
			context.host->DuplicateSelection();
		}
		// 選択しているエンティティをクリップボードにコピーする
		if (ImGui::MenuItem("Copy", "Ctrl+C", false, canMutateSelection)) {
			context.host->CopySelectionToClipboard();
		}
		// クリップボードの内容をシーンに貼り付ける
		if (ImGui::MenuItem("Paste", "Ctrl+V", false, canPaste)) {
			context.host->PasteClipboard();
		}

		ImGui::Separator();

		// 選択しているエンティティを削除する
		if (ImGui::MenuItem("Delete", "Del", false, canMutateSelection)) {
			context.host->DeleteSelection();
		}
		ImGui::Separator();

		// 複数選択
		ImGui::MenuItem("Multi-Select", "Shift+Left Click", false, false);

		ImGui::Separator();
		if (ImGui::MenuItem("Open C# Project")) {
			ManagedIDELauncher::OpenProject();
		}

		ImGui::SetWindowFontScale(1.0f);

		ImGui::EndMenu();
	}

	EditorToolUI::DrawProjectSettingsMenu(context);

	//============================================================================
	//	エディタウィンドウ表示設定
	//============================================================================
	if (ImGui::BeginMenu("Window")) {

		ImGui::SetWindowFontScale(0.8f);

		ImGui::MenuItem("Hide All Panels", "Tab+Esc", &context.layoutState->hidePanels);
		ImGui::MenuItem("Save Scenes on Play", nullptr, &context.layoutState->autoSaveScenesOnPlay);
		ImGui::MenuItem("Pause on Script Error", nullptr, &context.layoutState->pauseOnScriptError);
		if (context.editorContext && context.editorContext->scriptBuildService && ImGui::BeginMenu("C# Reload During Play")) {

			auto* service = context.editorContext->scriptBuildService;
			const ManagedPlayReloadMode mode = service->GetPlayReloadMode();
			if (ImGui::MenuItem("Recompile and Continue", nullptr, mode == ManagedPlayReloadMode::RecompileAndContinue)) {
				service->SetPlayReloadMode(ManagedPlayReloadMode::RecompileAndContinue);
			}
			if (ImGui::MenuItem("Recompile After Stop", nullptr, mode == ManagedPlayReloadMode::RecompileAfterStop)) {
				service->SetPlayReloadMode(ManagedPlayReloadMode::RecompileAfterStop);
			}
			if (ImGui::MenuItem("Stop and Recompile", nullptr, mode == ManagedPlayReloadMode::StopAndRecompile)) {
				service->SetPlayReloadMode(ManagedPlayReloadMode::StopAndRecompile);
			}
			ImGui::EndMenu();
		}
		ImGui::Separator();

		ImGui::MenuItem("Toolbar", nullptr, &context.layoutState->showToolbar);
		ImGui::MenuItem("Hierarchy", nullptr, &context.layoutState->showHierarchy);
		ImGui::MenuItem("Inspector", nullptr, &context.layoutState->showInspector);
		ImGui::MenuItem("Project", nullptr, &context.layoutState->showProject);
		ImGui::MenuItem("Console", nullptr, &context.layoutState->showConsole);
		ImGui::MenuItem("Git", nullptr, &context.layoutState->showGit);
		ImGui::MenuItem("SceneView", nullptr, &context.layoutState->showSceneView);
		ImGui::MenuItem("GameView", nullptr, &context.layoutState->showGameView);

		ImGui::SetWindowFontScale(1.0f);

		ImGui::EndMenu();
	}

	//============================================================================
	//	グラフィックス機能表示/切り替え
	//============================================================================
	EditorGraphicsMenu::Draw(context);

	// グラフィックス設定の右隣にツール起動メニューを置く
	EditorToolUI::DrawMenu(context);

	//============================================================================
	//	エディターレイアウト設定
	//============================================================================
	layoutSession_.DrawMenu(context);

	// 使用中のSDK情報を表示
	static const std::string version = EditorVersion();
	ImGui::TextDisabled("Engine: %s / %s", version.c_str(), _PROFILE);
	developerLauncher_.DrawButton();

	ImGui::SetWindowFontScale(1.0f);

	ImGui::EndMainMenuBar();
	EditorGameBuildMenu::DrawPopup(context, *context.gameBuildSession);
	layoutSession_.DrawPopup(context);
}
