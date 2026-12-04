#include "EditorGameBuildMenu.h"

#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>

#include <algorithm>

void Engine::EditorGameBuildMenu::DrawMenu(const EditorPanelContext& context, EditorGameBuildSession& session) {

	if (!ImGui::BeginMenu("Build")) {
		return;
	}

	ImGui::SetWindowFontScale(0.72f);
	const bool canBuild = context.editorContext && context.editorContext->assetDatabase &&
		!context.IsPlaying() && !session.IsPreparingBuild() && !session.GetService().IsBuilding();
	if (ImGui::MenuItem("Build Game", nullptr, false, canBuild)) {

		session.Prepare(context);
	}
	ImGui::SetWindowFontScale(1.0f);
	ImGui::EndMenu();
}

void Engine::EditorGameBuildMenu::DrawPopup(const EditorPanelContext& context, EditorGameBuildSession& session) {

	constexpr const char* popupName = "Build Game###ゲームのビルド";
	if (session.ConsumeOpenPopup()) {

		ImGui::OpenPopup(popupName);
	}

	ImGui::SetNextWindowSizeConstraints(ImVec2(1000.0f, 0.0f), ImVec2(1000.0f, FLT_MAX));
	if (!MyGUI::BeginPopupModal(popupName, nullptr, ImGuiWindowFlags_AlwaysAutoResize, 1000.0f)) {
		return;
	}
	session.AdvanceBuildRequest(context);

	const bool isBuilding = session.IsPreparingBuild() || session.GetService().IsBuilding();
	const bool waitingForSave = session.IsWaitingForSceneSave();
	ImGui::BeginDisabled(isBuilding || waitingForSave);
	{
		MyGUI::ScopedPropertyLabelWidth labelWidth("GameBuildSettings");
		MyGUI::StringCombo("Startup Scene", session.GetDraft().sceneName, session.GetSceneNames(), "<No Scenes>");
		MyGUI::InputText("Executable Name", session.GetDraft().executableName);

		if (MyGUI::BeginPropertyRow("Output Directory")) {

			const float buttonWidth = ImGui::CalcTextSize("Browse").x + ImGui::GetStyle().FramePadding.x * 2.0f;
			const float inputWidth = (std::max)(80.0f,
				ImGui::GetContentRegionAvail().x - buttonWidth - ImGui::GetStyle().ItemSpacing.x);
			ImGui::SetNextItemWidth(inputWidth);
			ImGui::InputText("##GameBuildOutputPath", &session.GetDraft().outputPath, ImGuiInputTextFlags_ReadOnly);
			ImGui::SameLine();
			ImGui::BeginDisabled(session.IsDirectoryDialogOpen());
			if (ImGui::Button("Browse")) {
				session.RequestDirectory();
			}
			ImGui::EndDisabled();
			MyGUI::EndPropertyRow();
		}
		if (MyGUI::BeginPropertyRow("Additional Assets")) {
			ImGui::BeginDisabled(session.IsDirectoryDialogOpen());
			if (ImGui::Button("Add File")) session.RequestAdditionalAsset(false);
			ImGui::SameLine();
			if (ImGui::Button("Add Folder")) session.RequestAdditionalAsset(true);
			ImGui::EndDisabled();
			const auto& paths = session.GetDraft().additionalAssets;
			for (size_t i = 0; i < paths.size(); ++i) {
				ImGui::PushID(static_cast<int>(i));
				const bool remove = ImGui::SmallButton("Delete");
				ImGui::SameLine();
				ImGui::TextWrapped("%s", paths[i].c_str());
				ImGui::PopID();
				if (remove) {
					session.RemoveAdditionalAsset(i);
					break;
				}
			}
			MyGUI::EndPropertyRow();
		}
		MyGUI::Checkbox("Start in Fullscreen", session.GetDraft().startupFullscreen);
		const ValueEditResult widthResult = MyGUI::DragInt("Game Width", session.GetDraft().gameWidth);
		const ValueEditResult heightResult = MyGUI::DragInt("Game Height", session.GetDraft().gameHeight);
		if (!widthResult.anyItemActive && !heightResult.anyItemActive) {
			session.SetGameSize(session.GetDraft().gameWidth, session.GetDraft().gameHeight);
		}
	}
	ImGui::EndDisabled();

	ImGui::Separator();
	if (waitingForSave) { ImGui::TextWrapped("Waiting for scenes to save..."); }
	if (session.IsSceneSaveChoiceOpen()) {
		ImGui::TextWrapped("Some scenes have unsaved changes. Save them before building or build with the last saved version.");
		const float choiceWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
		if (ImGui::Button("Save and Build", ImVec2(choiceWidth, 0.0f))) { session.RequestSceneSave(); }
		ImGui::SameLine();
		if (ImGui::Button("Build Saved Version", ImVec2(choiceWidth, 0.0f))) { session.Start(context, false, true); }
	}
	const GameBuildState state = session.GetService().GetState();
	if (isBuilding) {
		ImGui::TextDisabled("Building...");
		ImGui::ProgressBar(session.IsPreparingBuild() ? 0.0f : session.GetService().GetProgress(), ImVec2(-1.0f, 0.0f));
		ImGui::TextWrapped("%s", session.IsPreparingBuild() ? "Checking asset references and build inputs..." :
			session.GetService().GetStatusMessage().c_str());
	} else if (state == GameBuildState::AwaitingConfirmation) {
		ImGui::TextWrapped("Some asset references are missing. Continuing will build the game with missing assets.");
		ImGui::BeginChild("BuildWarnings", ImVec2(0.0f, 160.0f));
		for (const GameBuildWarning& warning : session.GetService().GetWarnings()) {
			ImGui::TextWrapped("File: %s\n%s", warning.assetPath.c_str(), warning.detail.c_str());
			ImGui::Separator();
		}
		ImGui::EndChild();
		ImGui::BeginDisabled(waitingForSave || session.IsSceneSaveChoiceOpen());
		if (ImGui::Button("Acknowledge Missing Assets and Continue", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {
			session.Start(context, true);
		}
		ImGui::EndDisabled();

	} else if (state == GameBuildState::Completed) {
		ImGui::TextColored(Engine::EditorPalette::Get("Panels.success"), "Completed");
		const std::string outputDirectory =
			Algorithm::PathToUTF8(session.GetService().GetOutputDirectory());
		ImGui::TextWrapped("%s", outputDirectory.c_str());
		const auto& report = session.GetService().GetSizeReport();
		if (!report.empty()) {
			ImGui::BeginChild("BuildSizeReport", ImVec2(0.0f, 180.0f));
			ImGui::TextWrapped("%s", report.c_str());
			ImGui::EndChild();
		}
	} else if (state == GameBuildState::Failed) {
		ImGui::TextColored(Engine::EditorPalette::Get("Panels.error"), "Failed");
		if (!session.GetService().GetFailureDetail().empty()) {
			ImGui::TextWrapped("%s", session.GetService().GetFailureDetail().c_str());
		}
	} else if (!session.GetError().empty()) {
		ImGui::TextColored(Engine::EditorPalette::Get("Panels.error"), "%s", session.GetError().c_str());
	}

	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const float buttonWidth = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;
	ImGui::BeginDisabled(isBuilding || waitingForSave || session.IsSceneSaveChoiceOpen() || session.GetSceneNames().empty());
	if (ImGui::Button("Build", ImVec2(buttonWidth, 0.0f))) {

		session.Start(context);
	}
	ImGui::EndDisabled();

	ImGui::SameLine();
	ImGui::BeginDisabled(isBuilding || waitingForSave);
	if (ImGui::Button("Cancel", ImVec2(buttonWidth, 0.0f))) {

		session.ResetStatus();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndDisabled();

	ImGui::EndPopup();
}
