#include "ParticleGUIHelpers.h"
#include <Engine/Editor/UI/Inspectors/Common/InspectorPresentation.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/ImGuiEnum.h>

// c++
#include <algorithm>
#include <string>

//============================================================================
//	ParticleGUI functions
//============================================================================
Engine::FloatEditSetting Engine::ParticleGUI::MakeDragSetting(float minValue, float maxValue, float dragSpeed) {

	FloatEditSetting setting{};
	setting.dragSpeed = dragSpeed;
	setting.minValue = minValue;
	setting.maxValue = maxValue;
	return setting;
}

bool Engine::ParticleGUI::DrawParticleValueFloat(const char* label, ParticleValue<float>& value,
	const FloatEditSetting& setting) {

	bool changed = false;
	ImGui::PushID(label);

	ImGui::SeparatorText(label);

	changed |= MyGUI::EnumCombo<ParticleValueType>("Type", value.type).valueChanged;

	if (value.type == ParticleValueType::Constant) {

		changed |= MyGUI::DragFloat("Constant Value", value.constant, setting).valueChanged;
	} else {

		changed |= MyGUI::DragFloat("Minimum", value.min, setting).valueChanged;
		changed |= MyGUI::DragFloat("Maximum", value.max, setting).valueChanged;
	}
	ImGui::PopID();
	return changed;
}

bool Engine::ParticleGUI::DrawParticleValueUInt(const char* label, ParticleValue<uint32_t>& value) {

	bool changed = false;
	ImGui::PushID(label);

	ImGui::SeparatorText(label);

	changed |= MyGUI::EnumCombo<ParticleValueType>("Type", value.type).valueChanged;

	auto dragUInt = [&](const char* dragLabel, uint32_t& target) {
		int32_t intValue = static_cast<int32_t>(target);
		if (MyGUI::DragInt(dragLabel, intValue).valueChanged) {

			target = static_cast<uint32_t>((std::max)(0, intValue));
			return true;
		}
		return false;
		};
	if (value.type == ParticleValueType::Constant) {
		changed |= dragUInt("Constant Value", value.constant);
	} else {

		changed |= dragUInt("Minimum", value.min);
		changed |= dragUInt("Maximum", value.max);
	}
	ImGui::PopID();
	return changed;
}

bool Engine::ParticleGUI::DrawParticleValueVector3(const char* label, ParticleValue<Vector3>& value,
	const FloatEditSetting& setting) {

	bool changed = false;
	ImGui::PushID(label);

	changed |= MyGUI::EnumCombo<ParticleValueType>("Type", value.type).valueChanged;

	if (value.type == ParticleValueType::Constant) {

		changed |= MyGUI::DragVector3(label, value.constant, setting).valueChanged;
	} else {

		changed |= MyGUI::DragVector3((std::string(label) + " Min").c_str(), value.min, setting).valueChanged;
		changed |= MyGUI::DragVector3((std::string(label) + " Max").c_str(), value.max, setting).valueChanged;
	}
	ImGui::PopID();
	return changed;
}

bool Engine::ParticleGUI::DrawLoopSettings(ParticleLoopSettings& loop) {

	bool changed = false;
	ImGui::SeparatorText(Engine::GetInspectorLabel(Engine::InspectorFieldID::Loop));
	int32_t loopCount = loop.loopCount;
	if (MyGUI::DragInt("Loop Count", loopCount).valueChanged) {

		loop.loopCount = std::clamp(loopCount, 1, 64);
		changed = true;
	}
	changed |= MyGUI::EnumCombo<ParticleLoopType>("Loop Type", loop.type).valueChanged;
	return changed;
}

bool Engine::ParticleGUI::DrawInterpolationEasing(EasingType& easing) {

	if (!MyGUI::BeginPropertyRow("Easing")) {
		return false;
	}

	const EasingType previous = easing;
	const float width = ImGui::GetContentRegionAvail().x;
	Easing::SelectEasingType(easing, "Value", width <= 1.0f ? 1.0f : width);
	MyGUI::EndPropertyRow();
	ImGui::Separator();
	return easing != previous;
}

bool Engine::ParticleGUI::DragJsonFloat(const char* label, nlohmann::json& params, const char* key,
	float defaultValue, const FloatEditSetting& setting) {

	float value = params.value(key, defaultValue);
	if (MyGUI::DragFloat(label, value, setting).valueChanged) {

		params[key] = value;
		return true;
	}
	return false;
}
