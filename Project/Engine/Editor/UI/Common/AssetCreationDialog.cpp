#include "AssetCreationDialog.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Assets/Project/ProjectAssetFileUtility.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

//============================================================================
//	AssetCreationDialog methods
//============================================================================
void Engine::AssetCreationDialog::Open() {

	openRequested_ = true;
	diagnostic_.clear();
}

void Engine::AssetCreationDialog::Draw(const char* title, ProjectAssetFileKind kind,
	const std::function<bool(const std::string&, std::string&)>& create) {

	if (openRequested_) {
		if (name_.empty()) name_ = ProjectAssetFileUtility::GetDefaultName(kind);
		ImGui::OpenPopup(title);
		openRequested_ = false;
	}
	float buttonWidth = 240.0f;
	const auto& style = ImGui::GetStyle();
	const float popupWidth = buttonWidth * 2.0f + style.ItemSpacing.x + style.WindowPadding.x * 2.0f;
	if (!MyGUI::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize, popupWidth)) return;
	const auto before = ProjectAssetFileUtility::PlanToolAsset(kind, name_);
	ImGui::TextWrapped("Save To: %s", before.assetPath.empty() ? "GameAssets/" : before.assetPath.c_str());
	const auto edit = MyGUI::InputText("Name", name_, { .propertyRow = {.labelWidth = ImGui::CalcTextSize("Name ").x, .rowWidth = ImGui::GetContentRegionAvail().x} });
	if (edit.valueChanged) diagnostic_.clear();
	const auto plan = ProjectAssetFileUtility::PlanToolAsset(kind, name_);
	ImGui::BeginDisabled(!plan.success);
	if (ImGui::Button("Create", ImVec2(buttonWidth, 0.0f))) {
		if (create(plan.assetPath, diagnostic_)) ImGui::CloseCurrentPopup();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel", ImVec2(buttonWidth, 0.0f))) ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
}
