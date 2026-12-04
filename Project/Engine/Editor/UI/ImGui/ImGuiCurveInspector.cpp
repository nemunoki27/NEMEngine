#include "ImGuiCurveEditorInternal.h"

//============================================================================
//	include
//============================================================================
#include "ImGuiEnum.h"
#include <Engine/Core/Animation/Curves/QuaternionAxisKeyUtility.h>

// c++
#include <algorithm>
#include <cmath>

namespace Engine::CurveEditorUtility {

	bool DrawInterpolationCombo(const char* label, CurveInterpolationMode& interpolation, bool quaternion) {

		if (quaternion) return ImGuiUtility::EnumCombo(label, &interpolation);
		const auto current = interpolation == CurveInterpolationMode::Squad ? CurveInterpolationMode::Spline : interpolation;
		if (!ImGui::BeginCombo(label, EnumAdapter<CurveInterpolationMode>::ToString(current))) return false;
		bool changed = false;
		for (auto mode : {CurveInterpolationMode::Constant, CurveInterpolationMode::Linear, CurveInterpolationMode::Bezier, CurveInterpolationMode::Spline}) {
			const bool selected = current == mode;
			if (ImGui::Selectable(EnumAdapter<CurveInterpolationMode>::ToString(mode), selected) && !selected) {
				interpolation = mode;
				changed = true;
			}
			if (selected) ImGui::SetItemDefaultFocus();
		}
		ImGui::EndCombo();
		return changed;
	}

	// 選択キーの時刻と値を編集する
	void DrawInspector(std::span<Engine::CurveChannel> channels, Engine::CurveEditorState& state,
		Engine::CurveEditResult& result, float height, std::vector<Engine::CurveQuaternionAxisKey>* quaternionAxisKeys) {

		ImGui::BeginChild("##CurveInspector", ImVec2(kCurveInspectorWidth, height), true);
		const float previousFontScale = ImGui::GetCurrentWindow()->FontWindowScale;
		ImGui::SetWindowFontScale(kCurveEditorFontScale);

		ImGui::TextUnformatted("Key");
		ImGui::Separator();
		if (state.selectedKeys.empty()) {
			ImGui::TextDisabled("Select a key.");
			ImGui::SetWindowFontScale(previousFontScale);
			ImGui::EndChild();
			return;
		}

		Engine::CurveKeySelection selection = state.selectedKeys.front();
		const auto editFloat = [&](const char* label, float* value, float speed, float min, float max, const char* format) {
			const bool changed = ImGui::DragFloat(label, value, speed, min, max, format);
			result.anyItemActive |= ImGui::IsItemActive();
			result.editFinished |= ImGui::IsItemDeactivatedAfterEdit();
			return changed;
		};

		if (IsColorCurveSet(channels) && IsRGBSelection(channels, selection)) {
			Engine::CurveKey& keyR = channels[0].keys[selection.keyIndex];
			Engine::CurveKey& keyG = channels[1].keys[selection.keyIndex];
			Engine::CurveKey& keyB = channels[2].keys[selection.keyIndex];
			ImGui::TextUnformatted("RGB");
			ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
			float time = keyR.time;
			if (editFloat("Time", &time, 0.01f, -10000.0f, 10000.0f, "%.3f")) {
				time = ClampKeyTime(state, time);
				keyR.time = time;
				keyG.time = time;
				keyB.time = time;
				result.valueChanged = true;
			}
			MyGUI::ScopedPropertyLabelWidth colorLabel("CurveKeyColor");
			Color3 color(keyR.value, keyG.value, keyB.value);
			const auto colorEdit = MyGUI::ColorEdit("Color", color, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_PickerHueWheel);
			result.anyItemActive |= colorEdit.anyItemActive;
			result.editFinished |= colorEdit.editFinished;
			if (colorEdit.valueChanged) {
				keyR.value = color.r;
				keyG.value = color.g;
				keyB.value = color.b;
				result.valueChanged = true;
			}
			ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
			if (DrawInterpolationCombo("Interpolation", keyR.interpolation, false)) {
				result.editFinished = true;
				keyG.interpolation = keyR.interpolation;
				keyB.interpolation = keyR.interpolation;
				result.valueChanged = true;
			}
			if (result.valueChanged) {
				SortColorRGBKeys(channels);
				result.editFinished |= ImGui::IsItemDeactivatedAfterEdit();
			}
			ImGui::SetWindowFontScale(previousFontScale);
			ImGui::EndChild();
			return;
		}

		if (IsColorCurveSet(channels) && IsAlphaSelection(channels, selection)) {
			Engine::CurveChannel& channel = channels[3];
			Engine::CurveKey& key = channel.keys[selection.keyIndex];
			ImGui::TextUnformatted("Alpha");
			ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
			if (editFloat("Time", &key.time, 0.01f, -10000.0f, 10000.0f, "%.3f")) {
				key.time = ClampKeyTime(state, key.time);
				result.valueChanged = true;
			}
			ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
			if (editFloat("Value", &key.value, 0.01f, 0.0f, 1.0f, "%.3f")) {
				result.valueChanged = true;
			}
			ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
			if (DrawInterpolationCombo("Interpolation", key.interpolation, false)) {
				result.editFinished = true;
				result.valueChanged = true;
			}
			if (result.valueChanged) {
				key.value = (std::clamp)(key.value, 0.0f, 1.0f);
				channel.SortKeys();
				result.editFinished |= ImGui::IsItemDeactivatedAfterEdit();
			}
			ImGui::SetWindowFontScale(previousFontScale);
			ImGui::EndChild();
			return;
		}

		if (IsQuaternionAxisSelection(channels, selection)) {
			Engine::CurveKey& axisKey = channels[0].keys[selection.keyIndex];
			Engine::CurveQuaternionAxisKey fallbackAxisKey =
				GetQuaternionAxisKey(channels, ToAxisKeySpan(quaternionAxisKeys), selection.keyIndex);
			Engine::CurveQuaternionAxisKey* axisSetting = &fallbackAxisKey;
			if (quaternionAxisKeys && selection.keyIndex < quaternionAxisKeys->size()) {
				axisSetting = &(*quaternionAxisKeys)[selection.keyIndex];
			}
			ImGui::TextUnformatted("Axis");
			ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
			if (editFloat("Time", &axisKey.time, 0.01f, -10000.0f, 10000.0f, "%.3f")) {
				axisKey.time = ClampKeyTime(state, axisKey.time);
				result.valueChanged = true;
			}

			ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
			if (ImGui::Checkbox("Custom Axis", &axisSetting->useCustomAxis)) {
				result.valueChanged = true;
			}
			if (axisSetting->useCustomAxis) {
				ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
				if (editFloat("X Axis", &axisSetting->customAxis.x, 0.01f, -1.0f, 1.0f, "%.3f")) {
					result.valueChanged = true;
				}
				ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
				if (editFloat("Y Axis", &axisSetting->customAxis.y, 0.01f, -1.0f, 1.0f, "%.3f")) {
					result.valueChanged = true;
				}
				ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
				if (editFloat("Z Axis", &axisSetting->customAxis.z, 0.01f, -1.0f, 1.0f, "%.3f")) {
					result.valueChanged = true;
				}
			} else {
				if (axisSetting->axes.empty()) {
					axisSetting->axes.emplace_back(Engine::Axis::X);
				}
				for (uint32_t axisIndex = 0; axisIndex < axisSetting->axes.size(); ++axisIndex) {
					ImGui::PushID(static_cast<int>(axisIndex));
					ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
					if (Engine::ImGuiUtility::EnumCombo<Engine::Axis>("Axis", &axisSetting->axes[axisIndex])) {
						result.valueChanged = true;
					}
					ImGui::SameLine();
					if (ImGui::Button("Delete")) {
						axisSetting->axes.erase(axisSetting->axes.begin() + axisIndex);
						if (axisSetting->axes.empty()) {
							axisSetting->axes.emplace_back(Engine::Axis::X);
						}
						result.valueChanged = true;
						ImGui::PopID();
						break;
					}
					ImGui::PopID();
				}
				if (ImGui::Button("Add Axis")) {
					axisSetting->axes.emplace_back(Engine::Axis::X);
					result.valueChanged = true;
				}
			}

			if (result.valueChanged) {
				axisKey.value = GetPrimaryAxisValue(*axisSetting);
				axisKey.interpolation = Engine::CurveInterpolationMode::Constant;
				SortQuaternionKeys(channels, quaternionAxisKeys);
				result.editFinished |= ImGui::IsItemDeactivatedAfterEdit();
			}
			ImGui::SetWindowFontScale(previousFontScale);
			ImGui::EndChild();
			return;
		}

		if (IsQuaternionAngleSelection(channels, selection)) {
			Engine::CurveChannel& channel = channels[1];
			Engine::CurveKey& key = channel.keys[selection.keyIndex];
			ImGui::TextUnformatted("Angle");
			ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
			if (editFloat("Time", &key.time, 0.01f, -10000.0f, 10000.0f, "%.3f")) {
				key.time = ClampKeyTime(state, key.time);
				result.valueChanged = true;
			}
			ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
			if (editFloat("Angle", &key.value, 0.1f, -36000.0f, 36000.0f, "%.3f")) {
				result.valueChanged = true;
			}
			ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
			if (DrawInterpolationCombo("Interpolation", key.interpolation, true)) {
				result.editFinished = true;
				result.valueChanged = true;
			}
			if (result.valueChanged) {
				channel.SortKeys();
				result.editFinished |= ImGui::IsItemDeactivatedAfterEdit();
			}
			ImGui::SetWindowFontScale(previousFontScale);
			ImGui::EndChild();
			return;
		}

		if (channels.size() <= selection.channelIndex || channels[selection.channelIndex].keys.size() <= selection.keyIndex) {
			ImGui::TextDisabled("Invalid selection");
			ImGui::SetWindowFontScale(previousFontScale);
			ImGui::EndChild();
			return;
		}

		Engine::CurveChannel& channel = channels[selection.channelIndex];
		Engine::CurveKey& key = channel.keys[selection.keyIndex];
		ImGui::TextUnformatted(ImGuiUtility::GetDisplayName(channel.name.c_str()));
		ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
		if (editFloat("Time", &key.time, 0.01f, -10000.0f, 10000.0f, "%.3f")) {
			key.time = ClampKeyTime(state, key.time);
			result.valueChanged = true;
		}
		ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
		if (editFloat("Value", &key.value, 0.01f, state.visibleValueMin, state.visibleValueMax, "%.3f")) {
			result.valueChanged = true;
		}
		ImGui::SetNextItemWidth(kCurveInspectorItemWidth);
		if (DrawInterpolationCombo("Interpolation", key.interpolation, IsQuaternionCurveSet(channels))) {
			result.editFinished = true;
			result.valueChanged = true;
		}
		if (result.valueChanged) {
			key.value = ClampKeyValueToVisibleRange(state, key.value);
			channel.SortKeys();
			result.editFinished |= ImGui::IsItemDeactivatedAfterEdit();
		}
		ImGui::SetWindowFontScale(previousFontScale);
		ImGui::EndChild();
	}
} // Engine::CurveEditorUtility
