#include "ProjectPanel.h"

void Engine::ProjectPanel::DrawGitContextMenu(const std::filesystem::path& path, bool directory) {

	const auto* state = gitIgnore_.Request(path, directory);
	if (!state) {
		ImGui::TextDisabled("Checking Git status...");
		return;
	}
	if (!state->valid) {
		ImGui::TextDisabled("%s", state->message.c_str());
		return;
	}
	// 親の除外を個別のアセットから解除しない
	const bool include = state->excluded;
	const bool enabled = !gitIgnore_.IsBusy() && !(include && state->parentExcluded);
	if (ImGui::MenuItem(include ? "Include in Git" : "Exclude from Git", nullptr, false, enabled)) {
		gitIgnore_.SetIncluded(include);
	}
	if (state->parentExcluded) {
		ImGui::TextDisabled("The parent folder is excluded from Git.");
	}
	if (!state->message.empty()) { ImGui::TextDisabled("%s", state->message.c_str()); }
	ImGui::Separator();
}
