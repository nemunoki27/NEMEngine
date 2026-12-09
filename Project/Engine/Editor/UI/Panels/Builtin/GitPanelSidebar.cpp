#include "GitPanel.h"

//============================================================================
//	include
//============================================================================
#include <algorithm>

using namespace Engine;

void GitPanel::Draw(const EditorPanelContext& context) {
	if (!context.layoutState || !context.layoutState->showGit) {
		expanded_ = wasOpen_ = focused_ = false;
		return;
	}
	auto& layout = *context.layoutState;
	auto* viewport = static_cast<ImGuiViewportP*>(ImGui::GetMainViewport());
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
		ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
		ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoFocusOnAppearing;
	bool hoverTab = false;
	if (!layout.gitPinned) {
		const float tabWidth = ImGui::GetFrameHeight();
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		const bool visible = ImGui::BeginViewportSideBar("##GitRail", viewport, ImGuiDir_Right, tabWidth, flags);
		ImGui::PopStyleVar();
		if (visible) {
			if (EditorWindowPresentation::DrawVerticalTab("Git", tabWidth, expanded_, true)) expanded_ = true;
			hoverTab = ImGui::IsItemHovered();
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) expanded_ = true;
		}
		ImGui::End();
		if (!expanded_) { wasOpen_ = focused_ = false; return; }
	}
	const ImRect area = viewport->GetBuildWorkRect();
	const float maxWidth = (std::max)(1.0f, area.GetWidth() * 0.8f);
	const float minWidth = (std::min)(ImGui::GetFontSize() * 16.0f, maxWidth);
	float width = std::clamp(layout.gitWidth, minWidth, maxWidth);
	const char* window = "Git###GitSidebar";
	bool visible;
	if (layout.gitPinned) visible = ImGui::BeginViewportSideBar(window, viewport, ImGuiDir_Right, width, flags);
	else {
		ImGui::SetNextWindowViewport(viewport->ID);
		ImGui::SetNextWindowPos({area.Max.x - width, area.Min.y});
		ImGui::SetNextWindowSize({width, area.GetHeight()});
		visible = ImGui::Begin(window, nullptr, flags);
	}
	if (visible) {
		if (!wasOpen_) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
		ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.7f);
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("Git");
		const float buttons = ImGui::GetFrameHeight() * 2 + ImGui::GetStyle().ItemSpacing.x;
		ImGui::SameLine((std::max)(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - buttons - ImGui::GetStyle().WindowPadding.x));
		if (IconButton("\xef\x82\x8d", "P", layout.gitPinned ? "Auto Hide" : "Pin")) {
			layout.gitPinned = !layout.gitPinned;
			expanded_ = true;
		}
		ImGui::SameLine();
		if (IconButton("\xef\x80\x8d", "x", "Close Git")) layout.showGit = false;
		ImGui::PopFont();

		auto* sidebar = ImGui::GetCurrentWindow();
		const ImGuiID gripID = sidebar->GetID("##GitResize");
		const ImRect grip(sidebar->Pos, {sidebar->Pos.x + ImGui::GetStyle().WindowPadding.x + 2.0f, sidebar->Rect().Max.y});
		bool hovered = false, held = false;
		ImGui::PushClipRect(sidebar->Pos, sidebar->Rect().Max, false);
		if (ImGui::ItemAdd(grip, gripID, nullptr, ImGuiItemFlags_NoNav)) {
			ImGui::ButtonBehavior(grip, gripID, &hovered, &held, ImGuiButtonFlags_FlattenChildren);
			if (ImGui::IsItemActivated()) resizeStartWidth_ = width;
			if (held || ImGui::IsItemDeactivated()) {
				const float delta = ImGui::GetMousePos().x - ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Left].x;
				layout.gitWidth = std::clamp(resizeStartWidth_ - delta, minWidth, maxWidth);
			}
			if (hovered || held) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
			const ImGuiCol color = held ? ImGuiCol_SeparatorActive : hovered ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator;
			sidebar->DrawList->AddRectFilled(grip.Min, {grip.Min.x + 2.0f, grip.Max.y}, ImGui::GetColorU32(color));
		}
		ImGui::PopClipRect();

		auto* hit = ImGui::GetCurrentContext()->HoveredWindow;
		const bool inside = sidebar->Rect().Contains(ImGui::GetMousePos()) ||
			(hit && ImGui::IsWindowWithinBeginStackOf(hit, sidebar));
		DrawContent(context);
		if (!layout.gitPinned && !hoverTab && !inside && !held && !ImGui::GetTopMostPopupModal() &&
			ImGui::IsMouseClicked(ImGuiMouseButton_Left)) expanded_ = false;
	}
	ImGui::End();
}
