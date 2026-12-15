#include "GitProjectSetup.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>

// c++
#include <algorithm>
#include <fstream>
#include <set>
#include <Windows.h>
#include <imgui.h>
#include <imgui_stdlib.h>

namespace {

	using namespace Engine;
	namespace fs = std::filesystem;
	constexpr const char* kIgnoreRules[] = {
		"/Generated/", "/ProjectSettings/Recovery/", "/Library/", "/Saved/", "/UserSettings/", "/Managed/", "/Build/", "/.vs/", "/Scripts/bin/", "/Scripts/obj/"
	};

	GitResult Initialize(const fs::path& project, bool addIgnore) {
		if (!RuntimePaths::CanWritePath(project)) return {-1, {}, "The project folder is read-only."};
		auto result = GitCommand::Run(project, {"init"});
		if (result.exitCode || !addIgnore) return result;
		const auto path = project / ".gitignore";
		std::set<std::string> existing;
		if (fs::exists(path) || fs::is_symlink(path)) {
			const DWORD attributes = ::GetFileAttributesW(path.c_str());
			if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT) || !fs::is_regular_file(path))
				return {-1, {}, "Repository initialized. The .gitignore path is not a regular file."};
			std::ifstream input(path);
			std::string line;
			while (std::getline(input, line)) existing.insert(line);
			if (!input.eof()) return {-1, {}, "Repository initialized. Could not read .gitignore."};
		}
		std::string additions;
		for (const char* rule : kIgnoreRules) {
			if (!existing.contains(rule)) additions += std::string(rule) + '\n';
		}
		if (!additions.empty()) {
			std::ofstream output(path, std::ios::app);
			if (!existing.empty()) output << '\n';
			output << additions;
			output.close();
			if (!output) return {-1, {}, "Repository initialized. Could not update .gitignore."};
		}
		return result;
	}

	bool OpenProject(const fs::path& project) {
		const auto exe = Algorithm::GetExecutablePath();
		std::wstring command = L"\"" + exe.wstring() + L"\" --project \"" + project.wstring() + L"\"";
		const auto engine = RuntimePaths::GetEngineProjectRoot();
		if (RuntimePaths::IsInstalledEngine()) {
			command += L" --engine-root \"" + engine.wstring() + L"\" --toolchain-root \"" +
				RuntimePaths::GetToolchainRoot().wstring() + L"\"";
		}
		STARTUPINFOW startup{sizeof(startup)};
		PROCESS_INFORMATION child{};
		if (!::CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
			engine.c_str(), &startup, &child)) return false;
		::CloseHandle(child.hProcess);
		::CloseHandle(child.hThread);
		return true;
	}
}

void Engine::GitProjectSetup::SetIdentity(const std::string& name, const std::string& email) {
	author_ = name;
	email_ = email;
}

void Engine::GitProjectSetup::Draw(const std::filesystem::path& projectRoot, Dialog dialog,
	const std::function<void(std::function<GitResult()>)>& submit) {

	if (dialog == Dialog::Initialize) ImGui::OpenPopup("Initialize Git");
	if (dialog == Dialog::Clone) ImGui::OpenPopup("Clone Repository");
	if (dialog == Dialog::Identity) ImGui::OpenPopup("Repository Commit Identity");
	if (ImGui::BeginPopupModal("Repository Commit Identity", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::TextUnformatted("New commits record this name and email. Save applies to this clone only.");
		ImGui::InputText("Name", &author_);
		ImGui::InputText("Email", &email_);
		ImGui::BeginDisabled(author_.empty() || email_.empty());
		if (ImGui::Button("Save")) {
			submit([projectRoot, name = author_, email = email_] {
				auto result = GitCommand::Run(projectRoot, {"config", "--local", "user.name", name});
				if (result.exitCode) return result;
				return GitCommand::Run(projectRoot, {"config", "--local", "user.email", email});
			});
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopupModal("Initialize Git", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::TextUnformatted(Algorithm::PathToUTF8(projectRoot).c_str());
		ImGui::Checkbox("Append missing NEMEngine rules to .gitignore", &addIgnore_);
		if (addIgnore_) for (const char* rule : kIgnoreRules) ImGui::BulletText("%s", rule);
		if (ImGui::Button("Initialize")) {
			submit([projectRoot, ignore = addIgnore_] { return Initialize(projectRoot, ignore); });
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopupModal("Clone Repository", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::InputText("Repository URL", &url_);
		ImGui::InputText("Destination folder", &destination_);
		ImGui::SameLine();
		if (ImGui::Button("Browse...")) directoryDialog_.Open(projectRoot.parent_path());
		std::optional<std::filesystem::path> selected;
		if (directoryDialog_.Poll(selected) && selected) destination_ = Algorithm::PathToUTF8(*selected);
		ImGui::BeginDisabled(url_.empty() || destination_.empty());
		if (ImGui::Button("Clone")) {
			submit([projectRoot, shared = clone_, url = url_, folder = destination_]() -> GitResult {
				const auto path = Algorithm::PathFromUTF8(folder);
				if (!path.is_absolute()) return {-1, {}, "Enter an absolute destination path."};
				const auto destination = std::filesystem::weakly_canonical(path);
				if (!RuntimePaths::CanWritePath(destination)) return {-1, {}, "The destination folder is read-only."};
				const auto relative = destination.lexically_relative(std::filesystem::weakly_canonical(projectRoot));
				if (!relative.empty() && *relative.begin() != "..")
					return {-1, {}, "Choose a destination outside the open project."};
				if (std::filesystem::exists(destination) && !std::filesystem::is_empty(destination))
					return {-1, {}, "Choose a new or empty destination folder."};
				auto result = GitCommand::Run(projectRoot, {"clone", "--", url, Algorithm::PathToUTF8(destination)});
				if (result.exitCode) return result;
				auto files = GitCommand::Run(destination, {"ls-files", "-z"});
				if (files.exitCode) return files;
				std::vector<std::filesystem::path> projects;
				for (size_t begin = 0, end; (end = files.output.find('\0', begin)) != std::string::npos; begin = end + 1) {
					const auto name = files.output.substr(begin, end - begin);
					if (name.ends_with(".nemproject")) projects.push_back(destination / Algorithm::PathFromUTF8(name));
				}
				std::lock_guard lock(shared->mutex);
				shared->projects = std::move(projects);
				shared->ready = true;
				return result;
			});
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	{
		std::lock_guard lock(clone_->mutex);
		if (clone_->ready) {
			projects_ = std::move(clone_->projects);
			clone_->ready = false;
			error_.clear();
			ImGui::OpenPopup("Open Cloned Project");
		}
	}
	if (ImGui::BeginPopupModal("Open Cloned Project", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		if (projects_.empty()) ImGui::TextUnformatted("Clone complete. No tracked .nemproject file found.");
		for (const auto& project : projects_) {
			if (ImGui::Selectable(Algorithm::PathToUTF8(project).c_str(), false, ImGuiSelectableFlags_NoAutoClosePopups)) {
				if (OpenProject(project)) ImGui::CloseCurrentPopup();
				else error_ = "Could not launch the project.";
			}
		}
		if (!error_.empty()) ImGui::TextUnformatted(error_.c_str());
		if (ImGui::Button("Close")) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}
