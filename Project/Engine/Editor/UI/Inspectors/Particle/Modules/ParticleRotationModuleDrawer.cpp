#include "ParticleRotationModuleDrawer.h"

#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>
#include <Engine/Core/Animation/Curves/QuaternionAxisKeyUtility.h>

#include <algorithm>
#include <span>

using namespace Engine;

namespace {

	// 回転モードを日本語で選択する
	bool DrawRotationMode(Engine::ParticleRotationMode& mode) {

		const char* labels[] = { "Fixed Angle", "Add Angle", "Interpolate Angle" };
		int32_t current = static_cast<int32_t>(mode);
		if (!Engine::MyGUI::BeginPropertyRow("Rotation Mode")) {
			return false;
		}
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		const bool changed = ImGui::Combo("##Value", &current, labels, IM_ARRAYSIZE(labels));
		Engine::MyGUI::EndPropertyRow();
		if (changed) {
			mode = static_cast<Engine::ParticleRotationMode>(current);
		}
		return changed;
	}

	// 回転速度モードを日本語で選択する
	bool DrawRotationSpeedMode(Engine::ParticleRotationSpeedMode& mode) {

		const char* labels[] = { "Constant", "Over Lifetime" };
		int32_t current = static_cast<int32_t>(mode);
		if (!Engine::MyGUI::BeginPropertyRow("Rotation Speed")) {
			return false;
		}
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		const bool changed = ImGui::Combo("##Value", &current, labels, IM_ARRAYSIZE(labels));
		Engine::MyGUI::EndPropertyRow();
		if (changed) {
			mode = static_cast<Engine::ParticleRotationSpeedMode>(current);
		}
		return changed;
	}

	// 角度の入力形式を日本語で選択する
	bool DrawRotationValueType(Engine::ParticleRotationValueType& type) {

		const char* labels[] = { "Euler Angles", "Quaternion" };
		int32_t current = static_cast<int32_t>(type);
		if (!Engine::MyGUI::BeginPropertyRow("Angle Format")) {
			return false;
		}
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		const bool changed = ImGui::Combo("##Value", &current, labels, IM_ARRAYSIZE(labels));
		Engine::MyGUI::EndPropertyRow();
		if (changed) {
			type = static_cast<Engine::ParticleRotationValueType>(current);
		}
		return changed;
	}

	// ランダム範囲を持つAxisとAngleを編集する
	bool DrawAxisAngleValue(const char* label, Engine::Vector3& axis,
		Engine::ParticleValue<float>& angle) {

		ImGui::PushID(label);
		ImGui::SeparatorText(label);
		bool changed = Engine::MyGUI::DragVector3("Axis", axis,
			Engine::ParticleGUI::MakeDragSetting(-1.0f, 1.0f)).valueChanged;
		changed |= Engine::ParticleGUI::DrawParticleValueFloat("Angle", angle,
			Engine::ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f, 0.5f));
		ImGui::PopID();
		return changed;
	}

	// AxisとAngleを編集する
	bool DrawAxisAngle(const char* label, Engine::Vector3& axis, float& angle) {

		ImGui::PushID(label);
		ImGui::SeparatorText(label);
		bool changed = Engine::MyGUI::DragVector3("Axis", axis,
			Engine::ParticleGUI::MakeDragSetting(-1.0f, 1.0f)).valueChanged;
		changed |= Engine::MyGUI::DragFloat("Angle", angle,
			Engine::ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f, 0.5f)).valueChanged;
		ImGui::PopID();
		return changed;
	}
}

bool ParticleRotationModuleDrawer::Draw(IParticleModule& module) {

	auto* concrete = dynamic_cast<ParticleRotationModule*>(&module);
	if (!concrete) {
		return false;
	}
	auto settings = concrete->GetSettings();

	bool changed = DrawRotationMode(settings.mode);
	changed |= DrawRotationValueType(settings.valueType);
	if (settings.mode == ParticleRotationMode::Fixed) {

		if (settings.valueType == ParticleRotationValueType::Euler) {
			changed |= ParticleGUI::DrawParticleValueVector3("Fixed Angle", settings.fixedAngle,
				ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f, 0.5f));
		} else {
			changed |= DrawAxisAngleValue("Fixed Angle", settings.fixedAxis, settings.fixedQuaternionAngle);
		}
	} else if (settings.mode == ParticleRotationMode::Additive) {
		changed |= DrawAdditiveSettings(settings);
	} else {
		changed |= DrawInterpolationSettings(settings);
	}
	if (changed) {
		concrete->SetSettings(settings);
	}
	return changed;

}

bool ParticleRotationModuleDrawer::DrawAdditiveSettings(ParticleRotationModule::Settings& settings) {

	bool changed = false;
	if (settings.valueType == ParticleRotationValueType::Euler) {
		changed |= ParticleGUI::DrawParticleValueVector3("Angle Offset", settings.addAngle,
			ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f, 0.5f));
	} else {
		changed |= DrawAxisAngleValue("Angle Offset", settings.addAxis, settings.addQuaternionAngle);
	}
	changed |= DrawRotationSpeedMode(settings.speedMode);
	if (settings.speedMode == ParticleRotationSpeedMode::Constant) {

		if (settings.valueType == ParticleRotationValueType::Euler) {
			changed |= ParticleGUI::DrawParticleValueVector3("Rotation Speed", settings.rotationSpeed,
				ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f, 0.5f));
		} else {
			changed |= DrawAxisAngleValue(
				"Rotation Speed", settings.rotationSpeedAxis, settings.rotationQuaternionSpeed);
		}
		return changed;
	}

	if (settings.valueType == ParticleRotationValueType::Euler) {

		changed |= MyGUI::DragVector3("Start Rotation Speed", settings.startSpeed,
			ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f, 0.5f)).valueChanged;
		changed |= MyGUI::DragVector3("End Rotation Speed", settings.endSpeed,
			ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f, 0.5f)).valueChanged;
	} else {

		changed |= DrawAxisAngle("Start Rotation Speed", settings.startSpeedAxis, settings.startQuaternionSpeed);
		changed |= DrawAxisAngle("End Rotation Speed", settings.endSpeedAxis, settings.endQuaternionSpeed);
	}
	changed |= ParticleGUI::DrawInterpolationEasing(settings.speedEasingType);
	changed |= MyGUI::Checkbox("Use Curve", settings.useSpeedCurve);
	if (settings.useSpeedCurve) {

		CurveEditSetting setting{};
		setting.size = ImVec2(0.0f, 260.0f);
		setting.fixedTimeRange = true;
		if (settings.valueType == ParticleRotationValueType::Euler) {
			changed |= MyGUI::CurveEditor("RotationSpeedCurve", settings.speedCurve, speedCurveState_, setting).valueChanged;
		} else {
			changed |= MyGUI::CurveEditor("RotationSpeedQuaternionCurve",
				settings.speedQuaternionCurve, speedQuaternionCurveState_, setting).valueChanged;
		}

		if (MyGUI::CollapsingHeader("Generate Curve", false)) {

			ImGui::Indent();
			if (settings.valueType == ParticleRotationValueType::Euler) {

				static const CurveBakeTarget targets[] = {
					{ "XYZ", { 0u, 1u, 2u } }, { "X", { 0u } }, { "Y", { 1u } }, { "Z", { 2u } } };
				changed |= DrawCurveGenerator(speedGeneratorState_, settings.speedCurve.channels, targets);
			} else {

				static const CurveBakeTarget targets[] = { { "Angle", { 1u } } };
				changed |= DrawCurveGenerator(speedQuaternionGeneratorState_,
					settings.speedQuaternionCurve.channels, targets);
			}
			ImGui::Unindent();
		}
	}
	changed |= ParticleGUI::DrawLoopSettings(settings.speedLoop);
	return changed;
}

bool ParticleRotationModuleDrawer::DrawInterpolationSettings(ParticleRotationModule::Settings& settings) {

	bool changed = false;
	if (settings.valueType == ParticleRotationValueType::Euler) {

		changed |= MyGUI::DragVector3("Start Angle", settings.startAngle,
			ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f, 0.5f)).valueChanged;
		changed |= MyGUI::DragVector3("End Angle", settings.endAngle,
			ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f, 0.5f)).valueChanged;
	} else {

		changed |= DrawAxisAngle("Start Angle", settings.startAxis, settings.startQuaternionAngle);
		changed |= DrawAxisAngle("End Angle", settings.endAxis, settings.endQuaternionAngle);
	}
	changed |= ParticleGUI::DrawInterpolationEasing(settings.angleEasingType);
	changed |= MyGUI::Checkbox("Use Curve", settings.useAngleCurve);
	if (settings.useAngleCurve) {

		CurveEditSetting setting{};
		setting.size = ImVec2(0.0f, 260.0f);
		setting.fixedTimeRange = true;
		if (settings.valueType == ParticleRotationValueType::Euler) {
			changed |= MyGUI::CurveEditor("RotationAngleCurve", settings.angleCurve, angleCurveState_, setting).valueChanged;
		} else {
			changed |= MyGUI::CurveEditor(
				"RotationQuaternionCurve", settings.quaternionCurve, quaternionCurveState_, setting).valueChanged;
		}

		if (MyGUI::CollapsingHeader("Generate Curve", false)) {

			ImGui::Indent();
			if (settings.valueType == ParticleRotationValueType::Euler) {

				static const CurveBakeTarget targets[] = {
					{ "XYZ", { 0u, 1u, 2u } }, { "X", { 0u } }, { "Y", { 1u } }, { "Z", { 2u } } };
				changed |= DrawCurveGenerator(angleGeneratorState_, settings.angleCurve.channels, targets);
			} else {

				static const CurveBakeTarget targets[] = { { "Angle", { 1u } } };
				changed |= DrawCurveGenerator(
					quaternionGeneratorState_, settings.quaternionCurve.channels, targets);
			}
			ImGui::Unindent();
		}
	}
	changed |= ParticleGUI::DrawLoopSettings(settings.angleLoop);
	return changed;
}
