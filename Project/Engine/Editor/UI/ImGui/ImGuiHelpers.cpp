#include "ImGuiHelpers.h"
#include "ImGuiHelpersInternal.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanel.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Components/Scene/NameComponent.h>
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Textures/TextureUploadService.h>

// c++
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>
// imgui
#include <imgui_internal.h>

//============================================================================
//	MyGUI classMethods
//============================================================================
bool Engine::DrawOverlayButton(const char* id, const ImVec2& position, const ImVec2& size) {

	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (window->SkipItems || size.x <= 0.0f || size.y <= 0.0f) return false;
	const ImGuiID itemID = window->GetID(id);
	const ImRect bounds(position, ImVec2(position.x + size.x, position.y + size.y));
	if (!ImGui::ItemAdd(bounds, itemID, nullptr, ImGuiItemFlags_NoNav)) return false;
	return ImGui::ButtonBehavior(bounds, itemID, nullptr, nullptr, ImGuiButtonFlags_MouseButtonLeft);
}

namespace {

	Engine::ValueEditResult DrawColorValue(const char* id, float* color, ImGuiColorEditFlags flags, bool picker) {

		ImGui::PushID(id);
		ImGuiStorage* storage = ImGui::GetStateStorage();
		const ImGuiID pendingID = ImGui::GetID("##ColorPending");
		const ImGuiID frameID = ImGui::GetID("##ColorFrame");
		const int frame = ImGui::GetFrameCount();
		bool pending = storage->GetInt(frameID, -2) == frame - 1 && storage->GetBool(pendingID);
		Engine::ValueEditResult result{};
		result.valueChanged = picker ? ImGui::ColorPicker4("##Color", color, flags) : ImGui::ColorEdit4("##Color", color, flags);
		result.anyItemActive = ImGui::IsItemActive();
		pending |= result.valueChanged;
		// Popup内の操作も値が変わらないリリースフレームで確定する
		result.editFinished = pending && !result.anyItemActive;
		storage->SetBool(pendingID, pending && !result.editFinished);
		storage->SetInt(frameID, frame);
		ImGui::PopID();
		return result;
	}

	//============================================================================
	//	レイアウト定数
	//============================================================================
	// 左側に表示する文字の幅
	constexpr float kLabelColumnWidth = 168.0f;

	// プロパティグループのラベル幅
	struct PropertyLabelWidthState {

		ImGuiID id = 0;
		float labelWidth = 0.0f;
		float measuredWidth = 0.0f;
	};
	std::vector<PropertyLabelWidthState> propertyLabelWidthStack{};
	std::unordered_map<ImGuiID, float> propertyLabelWidthCache{};
	const std::function<void()>* propertyLabelContextMenu = nullptr;
	const std::array<ImVec4, 3>* headerColors = nullptr;

	// プロパティグループのラベル幅計測を開始する
	void BeginPropertyLabelWidth(const char* id) {

		const ImGuiID scopeID = ImGui::GetID(id);
		const auto it = propertyLabelWidthCache.find(scopeID);
		PropertyLabelWidthState state{};
		state.id = scopeID;
		state.labelWidth = it != propertyLabelWidthCache.end() ? it->second : 0.0f;
		propertyLabelWidthStack.emplace_back(state);
	}

	// プロパティグループのラベル幅計測を終了する
	void EndPropertyLabelWidth() {

		if (propertyLabelWidthStack.empty()) {
			return;
		}
		const PropertyLabelWidthState state = propertyLabelWidthStack.back();
		propertyLabelWidthStack.pop_back();
		propertyLabelWidthCache[state.id] = state.measuredWidth;
	}

	// ラベルを区切り線の内側へ縮小する
	void DrawPropertyLabel(const char* label) {

		const float clipWidth = ImGui::GetCurrentWindow()->ClipRect.Max.x - ImGui::GetCursorScreenPos().x;
		const float availableWidth = (std::max)(0.0f, (std::min)(ImGui::GetContentRegionAvail().x, clipWidth) - 2.0f);
		const float textWidth = ImGui::CalcTextSize(label).x;
		if (textWidth <= availableWidth) {
			ImGui::TextUnformatted(label);
			return;
		}
		if (availableWidth <= 0.0f) {
			ImGui::Dummy(ImVec2(0.0f, ImGui::GetTextLineHeight()));
			return;
		}

		// 縮小サイズを揃え、リサイズ中のフォント生成を抑える
		const float lineHeight = ImGui::GetTextLineHeight();
		const float baseSize = ImGui::GetCurrentContext()->FontSizeBase;
		const float fittedSize = baseSize * availableWidth / textWidth;
		float fontSize = (std::max)(0.25f, std::floor(fittedSize * 4.0f) / 4.0f);
		ImGui::PushFont(nullptr, fontSize);
		while (fontSize > 0.25f && ImGui::CalcTextSize(label).x > availableWidth) {
			ImGui::PopFont();
			fontSize -= 0.25f;
			ImGui::PushFont(nullptr, fontSize);
		}
		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (lineHeight - ImGui::GetTextLineHeight()) * 0.5f);
		ImGui::TextUnformatted(label);
		ImGui::PopFont();
		ImGui::SetItemTooltip("%s", label);
	}

}

Engine::MyGUI::ScopedPropertyLabelWidth::ScopedPropertyLabelWidth(const char* id) {

	BeginPropertyLabelWidth(id);
}

Engine::MyGUI::ScopedPropertyLabelWidth::~ScopedPropertyLabelWidth() {

	EndPropertyLabelWidth();
}

Engine::MyGUI::ScopedPropertyLabelContextMenu::ScopedPropertyLabelContextMenu(std::function<void()> callback)
	: callback_(std::move(callback)), previous_(propertyLabelContextMenu) {

	propertyLabelContextMenu = &callback_;
}

Engine::MyGUI::ScopedPropertyLabelContextMenu::~ScopedPropertyLabelContextMenu() {

	propertyLabelContextMenu = previous_;
}

Engine::MyGUI::ScopedHeaderColors::ScopedHeaderColors(std::array<ImVec4, 3> colors)
	: colors_(colors), previous_(headerColors) {

	headerColors = &colors_;
}

Engine::MyGUI::ScopedHeaderColors::~ScopedHeaderColors() {

	headerColors = previous_;
}

bool Engine::MyGUI::CollapsingHeader(const char* label, bool stratOpen) {

	return DrawCollapsingHeader(label, stratOpen);
}

bool Engine::DrawCollapsingHeader(const char* label, bool startOpen, const char* icon, float iconScale) {

	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 0.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 4.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.0f);

	ImGuiTreeNodeFlags flags = {};
	if (startOpen) {

		flags |= ImGuiTreeNodeFlags_DefaultOpen;
	}
	if (headerColors) {
		ImGui::PushStyleColor(ImGuiCol_Header, (*headerColors)[0]);
		ImGui::PushStyleColor(ImGuiCol_HeaderHovered, (*headerColors)[1]);
		ImGui::PushStyleColor(ImGuiCol_HeaderActive, (*headerColors)[2]);
	}
	bool open = false;
	if (icon) {
		const std::string_view original(label);
		const float fontSize = ImGui::GetFontSize();
		const float iconSize = fontSize * iconScale;
		const float spaceWidth = (std::max)(1.0f, ImGui::CalcTextSize(" ").x);
		const float iconWidth = ImGui::GetFont()->CalcTextSizeA(iconSize, FLT_MAX, 0.0f, icon).x;
		std::string header(static_cast<size_t>(std::ceil(iconWidth / spaceWidth)) + 1, ' ');
		header += original.substr(0, original.find("##"));
		header += "###";
		header += original;
		const float iconX = ImGui::GetCursorScreenPos().x + ImGui::GetTreeNodeToLabelSpacing() +
			ImGui::GetStyle().FramePadding.x;
		open = ImGui::CollapsingHeader(header.c_str(), flags);
		if (ImGui::IsItemVisible()) {
			const float iconY = ImGui::GetItemRectMin().y + ImGui::GetStyle().FramePadding.y + (fontSize - iconSize) * 0.5f;
			ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), iconSize, {iconX, iconY},
				ImGui::GetColorU32(ImGuiCol_Text), icon);
		}
	} else {
		open = ImGui::CollapsingHeader(label, flags);
	}
	if (headerColors) ImGui::PopStyleColor(3);

	ImGui::PopStyleVar(3);

	return open;
}

Engine::TextInputPopupResult Engine::MyGUI::InputTextPopupContent(const char* label, std::string& text, const char* errorText) {

	TextInputPopupResult result{};

	ImGui::TextUnformatted(label);
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);

	const bool submittedByEnter = ImGui::InputText("##InputTextPopupValue", &text, ImGuiInputTextFlags_EnterReturnsTrue);
	if (ImGui::IsWindowAppearing()) {
		ImGui::SetKeyboardFocusHere(-1);
	}

	if (errorText && errorText[0] != '\0') {
		ImGui::TextColored(Engine::EditorPalette::Get("Panels.error"), "%s", errorText);
	} else {
		ImGui::Spacing();
	}

	ImGui::Separator();

	if (ImGui::Button("OK", ImVec2(96.0f, 0.0f)) || submittedByEnter) {
		result.submitted = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Cancel", ImVec2(96.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
		result.canceled = true;
	}
	return result;
}

bool Engine::MyGUI::BeginPropertyRow(const char* label, const PropertyRowSetting& setting) {

	const char* id = setting.id ? setting.id : label;
	float labelWidth = kLabelColumnWidth;
	if (setting.labelWidth.has_value()) {
		labelWidth = setting.labelWidth.value();
	} else if (!propertyLabelWidthStack.empty()) {

		PropertyLabelWidthState& state = propertyLabelWidthStack.back();
		const float measuredWidth = ImGui::CalcTextSize(label).x + 4.0f;
		state.measuredWidth = (std::max)(state.measuredWidth, measuredWidth);
		labelWidth = (std::max)(state.labelWidth, measuredWidth);
	}

	const std::string tableID = std::string("##MyGUI_RowTable_Public_") + id;
	const ImVec2 tableSize = setting.rowWidth.has_value() ? ImVec2(setting.rowWidth.value(), 0.0f) : ImVec2(0.0f, 0.0f);
	if (!ImGui::BeginTable(tableID.c_str(), 2,
			ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_NoSavedSettings, tableSize)) {
		return false;
	}

	ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, labelWidth);
	ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);

	ImGui::TableNextRow();

	ImGui::TableSetColumnIndex(0);
	ImGui::AlignTextToFramePadding();
	DrawPropertyLabel(label);
	if (propertyLabelContextMenu && *propertyLabelContextMenu) {

		ImGui::PushID(id);
		if (ImGui::BeginPopupContextItem("##PropertyLabelContextMenu")) {
			(*propertyLabelContextMenu)();
			ImGui::EndPopup();
		}
		ImGui::PopID();
	}

	ImGui::TableSetColumnIndex(1);
	ImGui::PushID(id);
	return true;
}

void Engine::MyGUI::EndPropertyRow() {

	ImGui::PopID();
	ImGui::EndTable();
}

float Engine::MyGUI::CalcEqualItemWidth(uint32_t itemCount) {

	const uint32_t count = (std::max)(1u, itemCount);
	const float spacing = ImGui::GetStyle().ItemSpacing.x * static_cast<float>(count - 1);
	return (std::max)(1.0f, (ImGui::GetContentRegionAvail().x - spacing) / static_cast<float>(count));
}

Engine::ValueEditResult Engine::MyGUI::DragInt(const char* label, int32_t& value, const IntEditSetting& setting) {

	ValueEditResult result{};

	if (!BeginPropertyRow(label, setting.propertyRow)) {
		return result;
	}

	int32_t v = value;
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	result.valueChanged = ImGui::DragInt("##Value", &v, setting.dragSpeed, setting.minValue, setting.maxValue);
	result.anyItemActive = ImGui::IsItemActive();
	result.editFinished = ImGui::IsItemDeactivatedAfterEdit();

	if (result.valueChanged) {
		value = v;
	}

	EndPropertyRow();
	return result;
}

Engine::ValueEditResult Engine::MyGUI::ColorEdit(const char* label, Color3& value, ImGuiColorEditFlags flags) {

	ValueEditResult result{};

	if (!BeginPropertyRow(label)) {
		return result;
	}

	float color[4] = {value.r, value.g, value.b, 1.0f};
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	result = DrawColorValue("##Value", color, flags | ImGuiColorEditFlags_NoAlpha, false);

	if (result.valueChanged) {
		value.r = color[0];
		value.g = color[1];
		value.b = color[2];
	}

	EndPropertyRow();
	return result;
}

Engine::ValueEditResult Engine::MyGUI::ColorEdit(const char* label, Color4& value, ImGuiColorEditFlags flags) {

	ValueEditResult result{};

	if (!BeginPropertyRow(label)) {
		return result;
	}

	float color[4] = {value.r, value.g, value.b, value.a};
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	result = DrawColorValue("##Value", color, flags, false);

	if (result.valueChanged) {
		value.r = color[0];
		value.g = color[1];
		value.b = color[2];
		value.a = color[3];
	}

	EndPropertyRow();
	return result;
}

Engine::ValueEditResult Engine::MyGUI::ColorPicker(const char* id, Color4& value, ImGuiColorEditFlags flags) {

	float color[4] = {value.r, value.g, value.b, value.a};
	const auto result = DrawColorValue(id, color, flags, true);
	if (result.valueChanged) value = Color4(color[0], color[1], color[2], color[3]);
	return result;
}

Engine::ValueEditResult Engine::MyGUI::CheckboxField(const char* label, bool& value,
	const PropertyRowSetting& setting) {

	ValueEditResult result;
	if (!BeginPropertyRow(label, setting)) return result;
	result.valueChanged = ImGui::Checkbox("##Value", &value);
	result.anyItemActive = ImGui::IsItemActive();
	result.editFinished = result.valueChanged || ImGui::IsItemDeactivatedAfterEdit();
	EndPropertyRow();
	return result;
}

bool Engine::MyGUI::Checkbox(const char* label, bool& value, const PropertyRowSetting& setting) {

	return CheckboxField(label, value, setting).valueChanged;
}

bool Engine::MyGUI::SmallCheckbox(const char* id, bool& value) {

	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f, 1.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.0f);

	const bool changed = ImGui::Checkbox(id, &value);

	ImGui::PopStyleVar(2);
	return changed;
}

Engine::ValueEditResult Engine::MyGUI::InputText(const char* label, std::string& text, const TextEditSetting& setting) {

	ValueEditResult result{};

	if (!BeginPropertyRow(label, setting.propertyRow)) {
		return result;
	}

	bool submittedByEnter = false;
	if (setting.multiLine) {

		ImVec2 inputSize = setting.size;
		if (inputSize.x <= 0.0f) {
			inputSize.x = ImGui::GetContentRegionAvail().x;
		}
		if (inputSize.y <= 0.0f) {
			inputSize.y = ImGui::GetFrameHeightWithSpacing() * 4.0f;
		}
		result.valueChanged = ImGui::InputTextMultiline("##Value", &text, inputSize, setting.flags);
	} else {

		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		submittedByEnter = ImGui::InputText("##Value", &text, setting.flags | ImGuiInputTextFlags_EnterReturnsTrue);
	}

	result.valueChanged |= ImGui::IsItemEdited();
	result.itemActivated = ImGui::IsItemActivated();
	result.anyItemActive = ImGui::IsItemActive();
	result.editFinished = submittedByEnter || ImGui::IsItemDeactivatedAfterEdit();

	EndPropertyRow();
	return result;
}

Engine::ValueEditResult Engine::MyGUI::StringCombo(const char* label, std::string& currentValue,
	std::span<const std::string> items, const char* emptyPreview, bool allowEmptySelection, const ComboEditSetting& setting) {

	ValueEditResult result{};

	if (!BeginPropertyRow(label, setting.propertyRow)) {
		return result;
	}

	const char* preview = currentValue.empty() ? emptyPreview : currentValue.c_str();
	if (items.empty()) {

		ImGui::TextDisabled("%s", emptyPreview);
	} else {

		const float width = ImGui::GetContentRegionAvail().x - setting.reserveRightWidth;
		ImGui::SetNextItemWidth((std::max)(1.0f, width));
	}
	if (!items.empty() && ImGui::BeginCombo("##Value", preview)) {
		// 空選択を許可する場合
		if (allowEmptySelection) {
			const bool selected = currentValue.empty();
			if (ImGui::Selectable(emptyPreview, selected)) {
				if (!currentValue.empty()) {
					currentValue.clear();
					result.valueChanged = true;
				}
			}
			if (selected) {
				ImGui::SetItemDefaultFocus();
			}
		}

		int itemIndex = 0;
		for (const std::string& item : items) {

			ImGui::PushID(itemIndex);
			const bool selected = (currentValue == item);
			const char* itemLabel = item.empty() ? "##empty" : item.c_str();
			if (ImGui::Selectable(itemLabel, selected)) {
				if (currentValue != item) {
					currentValue = item;
					result.valueChanged = true;
				}
			}
			if (selected) {
				ImGui::SetItemDefaultFocus();
			}
			ImGui::PopID();
			++itemIndex;
		}
		ImGui::EndCombo();
	}

	result.anyItemActive = ImGui::IsItemActive();
	result.editFinished = result.valueChanged || ImGui::IsItemDeactivatedAfterEdit();

	EndPropertyRow();
	return result;
}
