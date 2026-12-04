#include "EditorLayoutMenuSession.h"
#include <Engine/Editor/UI/ImGui/EditorPalette.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

//============================================================================
//	EditorLayoutMenuSession classMethods
//============================================================================

void Engine::EditorLayoutMenuSession::DrawMenu(const EditorPanelContext& context) {

	if (!ImGui::BeginMenu("Editor Layout")) {
		return;
	}

	ImGui::SetWindowFontScale(0.8f);
	if (ImGui::MenuItem("Color Settings")) colorSettingsOpen_ = true;
	ImGui::Separator();
	// 保存名の入力を開始
	if (ImGui::MenuItem("Save Current Layout")) {

		layoutNameBuffer_.clear();
		layoutSaveError_.clear();
		requestOpenLayoutSavePopup_ = true;
	}
	if (!context.host->IsEngineLayoutSaveAvailable() && ImGui::MenuItem("Import Layout")) {
		context.host->RequestImportEditorLayouts();
	}
	if (context.host->IsEngineLayoutSaveAvailable() && ImGui::MenuItem("Save Engine Layout")) {
		context.host->RequestSaveAllEngineLayouts();
	}

	ImGui::Separator();
	// 保存済みのレイアウトを列挙
	const std::string activeLayoutID = context.host->GetActiveEditorLayoutID();
	std::string deleteLayoutID;
	for (const EditorLayoutMenuEntry& entry : context.host->GetEditorLayoutEntries()) {

		ImGui::PushID(entry.layoutID.c_str());
		const bool selected = activeLayoutID == entry.layoutID;
		if (ImGui::MenuItem(entry.displayName.c_str(), nullptr, selected)) {
			context.host->RequestApplyEditorLayout(entry.layoutID);
		}

		if (!entry.defaultLayout && ImGui::BeginPopupContextItem("##LayoutContext", ImGuiPopupFlags_MouseButtonRight)) {

			if (ImGui::MenuItem("Delete")) {
				deleteLayoutID = entry.layoutID;
			}
			ImGui::EndPopup();
		}
		ImGui::PopID();
	}
	// 候補の走査後に削除を要求
	if (!deleteLayoutID.empty()) {
		context.host->RequestDeleteEditorLayout(deleteLayoutID);
	}

	ImGui::SetWindowFontScale(1.0f);
	ImGui::EndMenu();
}

void Engine::EditorLayoutMenuSession::DrawPopup(const EditorPanelContext& context) {

	EditorPalette::DrawSettings(colorSettingsOpen_);
	constexpr const char* popupName = "Save Editor Layout###エディターレイアウトの保存";
	// メニュー終了後に保存画面を開く
	if (requestOpenLayoutSavePopup_) {

		ImGui::OpenPopup(popupName);
		requestOpenLayoutSavePopup_ = false;
	}
	if (!MyGUI::BeginPopupModal(popupName, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}

	ImGui::SetWindowFontScale(0.8f);

	ImGui::Text("Layout Name");
	ImGui::Separator();
	TextInputPopupResult inputResult =
		MyGUI::InputTextPopupContent("Name", layoutNameBuffer_, layoutSaveError_.empty() ? nullptr : layoutSaveError_.c_str());
	// 保存に成功した場合だけ画面を閉じる
	if (inputResult.submitted) {

		layoutSaveError_.clear();
		if (context.host->RequestSaveEditorLayout(layoutNameBuffer_, layoutSaveError_)) {
			ImGui::CloseCurrentPopup();
		}
	}
	if (inputResult.canceled) {

		layoutSaveError_.clear();
		ImGui::CloseCurrentPopup();
	}
	ImGui::SetWindowFontScale(1.0f);
	ImGui::EndPopup();
}
