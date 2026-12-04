#include "InputDeviceTool.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Platform/Input/InputSystem.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>

// c++
#include <array>
#include <string>

#include <magic_enum.hpp>
#include <imgui.h>

//============================================================================
//	InputDeviceTool helpers
//============================================================================
namespace {

	// 列挙の名前一覧でコンボを描き、選択値を対応するenum値へ反映する
	template <typename T>
	bool DrawEnumCombo(const char* label, int32_t& code) {

		const std::array<const char*, magic_enum::enum_count<T>()> names = Engine::EnumAdapter<T>::GetEnumArray();
		int current = 0;
		for (size_t i = 0; i < names.size(); ++i) {
			if (static_cast<int32_t>(magic_enum::enum_value<T>(i)) == code) {
				current = static_cast<int>(i);
				break;
			}
		}
		if (ImGui::Combo(label, &current, names.data(), static_cast<int>(names.size()))) {
			code = static_cast<int32_t>(magic_enum::enum_value<T>(current));
			return true;
		}
		return false;
	}

}

//============================================================================
//	InputDeviceTool classMethods
//============================================================================

void Engine::InputDeviceTool::Tick([[maybe_unused]] ToolContext& context) {

	// 入力更新自体はEngineFrameworkで毎フレーム行うためここでは何もしない
}

void Engine::InputDeviceTool::OpenEditorTool() {

	openWindow_ = true;
}

void Engine::InputDeviceTool::DrawEditorTool([[maybe_unused]] const EditorToolContext& context) {

	if (openWindow_) {
		DrawWindow();
	}
}

void Engine::InputDeviceTool::DrawWindow() {

	Input* input = Input::GetInstance();
	if (!input) {
		return;
	}

	if (Engine::EditorWindowPresentation::Begin(MakeWindowName("入力デバイス").c_str(), &openWindow_)) {

		// 設定の保存と読込
		const float buttonWidth = MyGUI::CalcEqualItemWidth(2);
		if (ImGui::Button("Save", ImVec2(buttonWidth, 0.0f))) { input->SaveConfig(); }
		ImGui::SameLine();
		if (ImGui::Button("Reload", ImVec2(buttonWidth, 0.0f))) { input->LoadConfig(); }

		ImGui::SeparatorText("Input Type");
		ImGui::Text("Active Input Type: %s",
			input->GetType() == InputType::GamePad ? "Gamepad" : "Mouse");

		ImGui::SeparatorText("Gamepad");
		float deadZone = input->GetDeadZone();
		if (ImGui::DragFloat("Dead Zone", &deadZone, 100.0f, 0.0f, 32767.0f)) {
			input->SetDeadZone(deadZone);
		}

		bool backgroundInput = input->IsBackgroundInputEnabled();
		if (ImGui::Checkbox("Background Input", &backgroundInput)) {
			input->SetBackgroundInputEnabled(backgroundInput);
		}
		for (uint32_t playerIndex = 0; playerIndex < Input::kMaxPlayers; ++playerIndex) {
			ImGui::PushID(static_cast<int32_t>(playerIndex));
			ImGui::SeparatorText(("Player " + std::to_string(playerIndex)).c_str());
			int32_t gamepadIndex = input->GetPlayerGamepadIndex(playerIndex);
			if (ImGui::SliderInt("Gamepad", &gamepadIndex, -1, 3,
				gamepadIndex < 0 ? "None" : "%d")) {
				input->SetPlayerGamepadIndex(playerIndex, gamepadIndex);
			}
			bool keyboardMouse = input->IsPlayerKeyboardMouseEnabled(playerIndex);
			if (ImGui::Checkbox("Keyboard / Mouse", &keyboardMouse)) {
				input->SetPlayerKeyboardMouseEnabled(playerIndex, keyboardMouse);
			}
			ImGui::PopID();
		}

		ImGui::SeparatorText("Mouse Confinement");
		bool rangeControl = input->GetMouseRangeControl();
		if (ImGui::Checkbox("Confine Mouse", &rangeControl)) {
			input->SetMouseRangeControl(rangeControl);
		}
		Vector2 areaPos = input->GetMouseAreaPos();
		Vector2 areaSize = input->GetMouseAreaSize();
		bool areaEdit = false;
		areaEdit |= ImGui::DragFloat2("Confinement Center (Client Coordinates)", &areaPos.x, 1.0f);
		areaEdit |= ImGui::DragFloat2("Confinement Size", &areaSize.x, 1.0f);
		if (areaEdit) {
			input->SetMouseArea(areaPos, areaSize);
		}
		// 解除ショートカット(DIKコード)
		int modKey = input->GetMouseReleaseModKey();
		int triggerKey = input->GetMouseReleaseTriggerKey();
		bool keyEdit = false;
		keyEdit |= DrawEnumCombo<KeyDIKCode>("Release Modifier", modKey);
		keyEdit |= DrawEnumCombo<KeyDIKCode>("Release Key", triggerKey);
		if (keyEdit) {
			input->SetMouseReleaseShortcut(modKey, triggerKey);
		}
		ImGui::TextDisabled("Press the modifier and key together to release the cursor.");
	}
	ImGui::End();
}
