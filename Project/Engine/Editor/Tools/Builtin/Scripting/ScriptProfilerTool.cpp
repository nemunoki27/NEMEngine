#include "ScriptProfilerTool.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Tools/Core/EditorToolContext.h>

// c++
#include <algorithm>
#include <set>

// imgui
#include <imgui.h>

namespace Engine {

	void ScriptProfilerTool::OpenEditorTool() {
		openWindow_ = true;
	}

	void ScriptProfilerTool::Configure(bool enabled, const std::string& typeName, uint64_t ownerID) {
		ScriptProfiler::GetInstance().Configure(enabled, typeName, ownerID);
		rows_.clear();
		lastRefresh_ = -1;
	}

	void ScriptProfilerTool::RefreshRows() {

		const auto& profiler = ScriptProfiler::GetInstance();
		rows_ = SummarizeScriptProfile(profiler.Rows(), profiler.LastFrame(), profiler.FrameCount(), sort_);
		detailChildren_.clear();
		for (size_t i = 0; i < rows_.size(); ++i) {
			if (rows_[i].detail) {
				detailChildren_[rows_[i].parent].push_back(i);
			}
		}
	}

	void ScriptProfilerTool::DrawRows(bool detail, int32_t parent) {
		const auto found = detailChildren_.find(parent);
		if (detail && found == detailChildren_.end()) { return; }
		const size_t count = detail ? found->second.size() : rows_.size();
		for (size_t i = 0; i < count; ++i) {
			const auto& row = rows_[detail ? found->second[i] : i];
			if (row.detail != detail || (detail && row.parent != parent) ||
				(!detail && row.grouped == instances_)) {
				continue;
			}
			if (!detail && filter_[0] && row.owner.typeName.find(filter_) == std::string::npos) {
				continue;
			}
			ImGui::PushID(row.id);
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			bool opened = false;
			if (detail) {
				const bool hasChildren = detailChildren_.contains(row.id);
				ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
				if (!hasChildren) { flags |= ImGuiTreeNodeFlags_Leaf; }
				opened = ImGui::TreeNodeEx(row.name.c_str(), flags);
			} else {
				ImGui::TextUnformatted(row.owner.typeName.c_str());
				ImGui::TableSetColumnIndex(1);
				ImGui::TextUnformatted(row.name.c_str());
				if (instances_) {
					ImGui::TextDisabled("World %u:%u / Object %u:%u / Slot %llu",
						row.owner.entity.world.index, row.owner.entity.world.generation,
						row.owner.entity.index, row.owner.entity.generation,
						static_cast<unsigned long long>(row.owner.slotID));
				}
			}
			ImGui::TableSetColumnIndex(2); ImGui::Text("%.4f", row.latest);
			ImGui::TableSetColumnIndex(3); ImGui::Text("%.4f", row.average);
			ImGui::TableSetColumnIndex(4); ImGui::Text("%.4f", row.maximum);
			ImGui::TableSetColumnIndex(5); ImGui::Text("%.4f", row.self);
			ImGui::TableSetColumnIndex(6); ImGui::Text("%u / %.2f", row.calls, row.averageCalls);
			if (opened) {
				ImGui::TableSetColumnIndex(0);
				DrawRows(true, row.id);
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
	}

	void ScriptProfilerTool::DrawEditorTool([[maybe_unused]] const EditorToolContext& context) {
		if (!openWindow_) {
			return;
		}
		const std::string windowName = MakeWindowName("Script Profiler", "スクリプトプロファイラー");
		if (!Engine::EditorWindowPresentation::Begin(windowName.c_str(), &openWindow_)) {
			ImGui::End();
			return;
		}
		auto& profiler = ScriptProfiler::GetInstance();
		if (ImGui::Button(profiler.IsEnabled() ? "Stop Profiling" : "Start Profiling")) {
			Configure(!profiler.IsEnabled(), profiler.DetailType(), profiler.DetailOwner());
		}
		ImGui::SameLine();
		if (ImGui::Button("Clear")) {
			profiler.Clear();
			rows_.clear();
			lastRefresh_ = -1;
		}
		ImGui::SameLine();
		ImGui::TextDisabled("Latest %u / 300 Frames", profiler.FrameCount());
		ImGui::TextWrapped("CPU time in ms, including native calls. Command execution, rendering, and GPU time are measured separately.");
		ImGui::TextWrapped("Rain updates are included in RainBlockManagerScript.LateUpdate. Select a controller to inspect its profiled regions.");

		std::set<std::string> types;
		for (const auto& [id, owner] : profiler.Owners()) {
			types.insert(owner.typeName);
		}
		if (ImGui::BeginCombo("Detailed Profiling Target", profiler.DetailType().empty() ? "Disabled" : profiler.DetailType().c_str())) {
			if (ImGui::Selectable("Disabled", profiler.DetailType().empty())) {
				Configure(profiler.IsEnabled(), {}, 0);
			}
			for (const auto& type : types) {
				if (ImGui::Selectable(type.c_str(), profiler.DetailType() == type)) {
					Configure(profiler.IsEnabled(), type, 0);
				}
			}
			ImGui::EndCombo();
		}
		if (!profiler.DetailType().empty()) {
			if (ImGui::BeginCombo("Instance", profiler.DetailOwner() ? "Selected Instance" : "All of This Type")) {
				if (ImGui::Selectable("All of This Type", profiler.DetailOwner() == 0)) {
					Configure(profiler.IsEnabled(), profiler.DetailType(), 0);
				}
				for (const auto& [id, owner] : profiler.Owners()) {
					if (owner.typeName != profiler.DetailType()) { continue; }
					const std::string label = "World " + std::to_string(owner.entity.world.index) +
						":" + std::to_string(owner.entity.world.generation) +
						" / Object " + std::to_string(owner.entity.index) + ":" + std::to_string(owner.entity.generation) +
						" / Slot " + std::to_string(owner.slotID);
					if (ImGui::Selectable(label.c_str(), profiler.DetailOwner() == id)) {
						Configure(profiler.IsEnabled(), profiler.DetailType(), id);
					}
				}
				ImGui::EndCombo();
			}
		}
		ImGui::InputTextWithHint("##profileFilter", "Search by type...", filter_, sizeof(filter_));
		ImGui::Checkbox("Group by Object", &instances_);
		if (ImGui::Combo("Descending", &sort_, "Latest Time\0Average Time\0Max Time\0Call Count\0")) {
			lastRefresh_ = -1;
		}
		if (lastRefresh_ < 0 || ImGui::GetTime() - lastRefresh_ >= 0.25) {
			RefreshRows();
			lastRefresh_ = ImGui::GetTime();
		}
		if (profiler.IsOverflowed()) {
			ImGui::TextWrapped("Recording limit reached: 4,096 rows and 128 nesting levels. Narrow the selection and clear the results.");
		}
		for (bool detail : { false, true }) {
			ImGui::SeparatorText(detail ? "Selected Script Regions" : "Callbacks");
			if (detail) {
				ImGui::TextWrapped("Inclusive and exclusive times are shown. Only instrumented functions are classified. Summary and detail times overlap.");
			}
			if (ImGui::BeginTable(detail ? "Details" : "Invocation", 7,
				ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable)) {
				for (const char* column : { "Type / Region", "Call / Object", "Latest (ms)", "Average (ms)", "Max (ms)", "Latest Self Time (ms)", "Calls (Latest / Avg)" }) {
					ImGui::TableSetupColumn(column);
				}
				ImGui::TableHeadersRow();
				DrawRows(detail);
				ImGui::EndTable();
			}
		}
		ImGui::End();
	}
}
