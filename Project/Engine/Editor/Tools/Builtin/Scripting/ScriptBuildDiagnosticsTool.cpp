#include "ScriptBuildDiagnosticsTool.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Editor/Tools/Core/EditorToolContext.h>
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/Core/EditorContext.h>
#include <Engine/Editor/Scripting/ManagedIDELauncher.h>
#include <Engine/Core/Scripting/Managed/ManagedScriptBuildService.h>
#include <Engine/Core/Scripting/Managed/Diagnostics/ManagedBuildDiagnosticStore.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Editor/UI/ImGui/ImGuiEnum.h>

// c++
#include <fstream>
#include <string>

namespace {

	using State = Engine::ManagedScriptBuildService::State;

	// ビルド状態を表示名へ変換
	const char* BuildStateLabel(State state) {

		switch (state) {
		case State::Idle: return Engine::ImGuiUtility::GetDisplayName("Idle");
		case State::Debouncing: return Engine::ImGuiUtility::GetDisplayName("Debouncing");
		case State::MetadataSyncing: return Engine::ImGuiUtility::GetDisplayName("MetadataSyncing");
		case State::Building: return Engine::ImGuiUtility::GetDisplayName("Building");
		case State::BuildSucceeded: return Engine::ImGuiUtility::GetDisplayName("BuildSucceeded");
		case State::BuildFailed: return Engine::ImGuiUtility::GetDisplayName("BuildFailed");
		case State::Staging: return Engine::ImGuiUtility::GetDisplayName("Staging");
		case State::ReloadPending: return Engine::ImGuiUtility::GetDisplayName("ReloadPending");
		case State::Reloading: return Engine::ImGuiUtility::GetDisplayName("Reloading");
		case State::ReloadSucceeded: return Engine::ImGuiUtility::GetDisplayName("ReloadSucceeded");
		case State::ReloadFailed: return Engine::ImGuiUtility::GetDisplayName("ReloadFailed");
		case State::FallbackLoading: return Engine::ImGuiUtility::GetDisplayName("FallbackLoading");
		case State::FallbackSucceeded: return Engine::ImGuiUtility::GetDisplayName("FallbackSucceeded");
		case State::FallbackFailed: return Engine::ImGuiUtility::GetDisplayName("FallbackFailed");
		default: return Engine::ImGuiUtility::GetDisplayName("Unknown");
		}
	}

	// 診断元の工程を表示名へ変換
	const char* ProcessKindLabel(Engine::ManagedBuildProcessKind kind) {

		switch (kind) {
		case Engine::ManagedBuildProcessKind::MetadataSync: return Engine::ImGuiUtility::GetDisplayName("MetadataSync");
		case Engine::ManagedBuildProcessKind::Build: return Engine::ImGuiUtility::GetDisplayName("Build");
		case Engine::ManagedBuildProcessKind::ProjectRefresh: return Engine::ImGuiUtility::GetDisplayName("ProjectRefresh");
		case Engine::ManagedBuildProcessKind::IDELaunch: return Engine::ImGuiUtility::GetDisplayName("IDELaunch");
		default: return Engine::ImGuiUtility::GetDisplayName("Other");
		}
	}

	// Assembly解放の結果を表示名へ変換
	const char* ALCStatusLabel(Engine::ALCUnloadStatus status) {

		switch (status) {
		case Engine::ALCUnloadStatus::UnloadSucceeded: return Engine::ImGuiUtility::GetDisplayName("UnloadSucceeded");
		case Engine::ALCUnloadStatus::LeakSuspected: return Engine::ImGuiUtility::GetDisplayName("LeakSuspected");
		default: return Engine::ImGuiUtility::GetDisplayName("Unknown");
		}
	}

	// IDEのプロジェクトに必要な参照を確認
	void RefreshIDEProject() {

		const std::filesystem::path csproj =
			(Engine::RuntimePaths::GetGameRoot() / Engine::ManagedIDELauncher::GetSettings().project).lexically_normal();
		std::error_code ec{};
		if (!std::filesystem::exists(csproj, ec)) {
			Engine::Logger::Output(Engine::LogType::Engine, spdlog::level::err,
				"RefreshIDEProject: csprojが見つかりません: {}", csproj.string());
			return;
		}
		// 保存済みのプロジェクト設定を読む
		std::ifstream file(csproj);
		std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

		struct Check { const char* needle; const char* label; bool required; };
		const Check checks[] = {
			{ "GameAssets", "GameAssets compile glob", true },
			{ ".cs.meta", ".cs.meta AdditionalFiles", true },
			{ "NEM.ScriptCore", "ScriptCore reference", true },
			{ "NEM.ScriptCodeGen", "NEM.ScriptCodeGen analyzer reference", true },
			{ "NEM.ScriptAnalyzers", "NEM.ScriptAnalyzers analyzer reference", true },
		};
		// 必須参照の不足を診断へ出力
		bool allOk = true;
		for (const Check& check : checks) {
			if (text.find(check.needle) == std::string::npos) {
				if (check.required) {
					allOk = false;
				}
				Engine::Logger::Output(Engine::LogType::Engine,
					check.required ? spdlog::level::err : spdlog::level::warn,
					"RefreshIDEProject: {}に{}がありません 種別={}",
					csproj.filename().string(), check.label, check.required ? "Required" : "Optional or Reserved");
			}
		}
		if (allOk) {
			Engine::Logger::Output(Engine::LogType::Engine, spdlog::level::info,
				"RefreshIDEProject: {}の必須参照を確認しました", csproj.filename().string());
		}
	}
}

void Engine::ScriptBuildDiagnosticsTool::OpenEditorTool() {

	// 表示要求を有効にする
	openWindow_ = true;
}

void Engine::ScriptBuildDiagnosticsTool::DrawEditorTool(const EditorToolContext& context) {

	// 開いている間だけ診断画面を描画
	if (openWindow_) {
		DrawWindow(context);
	}
}

void Engine::ScriptBuildDiagnosticsTool::DrawWindow(const EditorToolContext& context) {

	if (!Engine::EditorWindowPresentation::Begin(MakeWindowName("Compiler Error List").c_str(), &openWindow_)) {
		ImGui::End();
		return;
	}

	// Editorが所有するビルドサービスを取得
	ManagedScriptBuildService* service = nullptr;
	if (context.panelContext && context.panelContext->editorContext) {
		service = context.panelContext->editorContext->scriptBuildService;
	}

	// ビルド状態と再実行操作を表示
	if (service) {
		const ManagedScriptBuildService::Snapshot snapshot = service->GetSnapshot();
		ImGui::Text("Status: %s  | Build #%llu  Reload #%llu",
			BuildStateLabel(snapshot.state),
			static_cast<unsigned long long>(snapshot.buildID),
			static_cast<unsigned long long>(snapshot.reloadID));
		ImGui::Text("Pending Changes: %s | Apply After Play: %s | Last Good Build Available: %s | Backup Failed: %s",
			snapshot.hasPendingSourceChanges ? "Yes" : "None",
			snapshot.reloadDeferredByPlayMode ? "Yes" : "None",
			snapshot.hasUsableLastKnownGood ? "Yes" : "None",
			snapshot.lastKnownGoodUpdateFailed ? "Yes" : "None");
		ImGui::Text("Assembly Unload: %s | Last Success: %s",
			ALCStatusLabel(snapshot.alcUnloadStatus),
			snapshot.lastSuccessfulBuildTime.empty() ? "None" : snapshot.lastSuccessfulBuildTime.c_str());
		if (!snapshot.lastFailureSummary.empty()) {
			ImGui::TextColored(Engine::EditorPalette::Get("Panels.error"), "Last Failure: %s", snapshot.lastFailureSummary.c_str());
		}

		if (ImGui::Button("Rebuild")) { service->RequestRebuild(); }
		ImGui::SameLine();
		if (ImGui::Button("Retry")) { service->RequestRetry(); }
		ImGui::SameLine();
		if (ImGui::Button("Sync Metadata")) { service->RequestMetadataSync(); }
		ImGui::SameLine();
		if (ImGui::Button("Refresh IDE Project")) { RefreshIDEProject(); }
	} else {
		ImGui::TextDisabled("Build service unavailable");
	}
	ImGui::Separator();

	// 診断の表示条件とクリア操作を表示
	ManagedBuildDiagnosticStore& store = ManagedBuildDiagnosticStore::GetInstance();
	ImGui::Checkbox("Error", &showErrors_);
	ImGui::SameLine();
	ImGui::Checkbox("Warning", &showWarnings_);
	ImGui::SameLine();
	ImGui::Checkbox("Latest Build Only", &latestBuildOnly_);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(180.0f);
	ImGui::InputTextWithHint("##diagFilter", "Search by message or file...", textFilter_, sizeof(textFilter_));
	ImGui::SameLine();
	if (ImGui::Button("Clear")) { store.Clear(); }
	ImGui::SameLine();
	ImGui::TextDisabled("Errors: %llu  Warnings: %llu (limit: %llu)",
		static_cast<unsigned long long>(store.ErrorCount()),
		static_cast<unsigned long long>(store.WarningCount()),
		static_cast<unsigned long long>(ManagedBuildDiagnosticStore::kMaxEntries));

	// 最後の診断から表示対象のビルドIDを取得
	uint64_t latestBuildID = 0;
	if (!store.Entries().empty()) {
		latestBuildID = store.Entries().back().buildID;
	}

	// 条件に合う診断を一覧表示
	const ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg
		| ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable;
	if (ImGui::BeginTable("##diagTable", 5, tableFlags)) {

		ImGui::TableSetupColumn("Stage", ImGuiTableColumnFlags_WidthFixed, 90.0f);
		ImGui::TableSetupColumn("Code", ImGuiTableColumnFlags_WidthFixed, 70.0f);
		ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Line", ImGuiTableColumnFlags_WidthFixed, 50.0f);
		ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableHeadersRow();

		int rowID = 0;
		for (const ManagedBuildDiagnostic& d : store.Entries()) {

			if (d.severity == DiagnosticSeverity::Error && !showErrors_) { continue; }
			if (d.severity == DiagnosticSeverity::Warning && !showWarnings_) { continue; }
			if (d.severity == DiagnosticSeverity::Info) { continue; }
			if (latestBuildOnly_ && latestBuildID != 0 && d.buildID != latestBuildID) { continue; }
			if (!Algorithm::ContainsCaseInsensitive(d.message, textFilter_) && !Algorithm::ContainsCaseInsensitive(d.file, textFilter_)) {
				continue;
			}

			ImGui::TableNextRow();
			ImGui::PushID(rowID++);

			const ImVec4 color = (d.severity == DiagnosticSeverity::Error)
				? Engine::EditorPalette::Get("Panels.error") : Engine::EditorPalette::Get("Panels.warning");

			ImGui::TableSetColumnIndex(0);
			ImGui::TextColored(color, "%s", ProcessKindLabel(d.processKind));

			ImGui::TableSetColumnIndex(1);
			ImGui::TextUnformatted(d.code.c_str());

			ImGui::TableSetColumnIndex(2);
			// ダブルクリックで診断位置をIDEへ渡す
			const std::string fileLabel = d.file.empty() ? "(global)" : d.file;
			ImGui::Selectable(fileLabel.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick);
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !d.file.empty()) {
				ManagedIDELauncher::OpenFile(d.file, d.line, d.column);
			}

			ImGui::TableSetColumnIndex(3);
			ImGui::Text("%d:%d", d.line, d.column);

			ImGui::TableSetColumnIndex(4);
			ImGui::TextUnformatted(d.message.c_str());
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("%s", d.rawLine.c_str());
			}

			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	ImGui::End();
}
