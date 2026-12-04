#include "ParticleColorUVModuleDrawer.h"

#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>
#include <Engine/Core/Animation/Curves/QuaternionAxisKeyUtility.h>

#include <algorithm>
#include <span>

using namespace Engine;

namespace {

	constexpr size_t kVector2ChannelCount = 2;
}

bool ParticleColorUVModuleDrawer::Draw(IParticleModule& module) {

	auto* concrete = dynamic_cast<ParticleColorUVModule*>(&module);
	if (!concrete) {
		return false;
	}
	auto settings = concrete->GetSettings();

	bool changed = false;
	changed |= DrawOffsetSettings(settings);
	changed |= DrawScaleSettings(settings);
	changed |= DrawRotationSettings(settings);
	if (changed) {
		concrete->SetSettings(settings);
	}
	return changed;

}

bool ParticleColorUVModuleDrawer::DrawOffsetSettings(ParticleColorUVModule::Settings& settings) {

	if (!MyGUI::CollapsingHeader("Coordinates", false)) {
		return false;
	}

	ImGui::PushID("Offset");
	ImGui::Indent();
	bool changed = false;
	changed |= MyGUI::EnumCombo("Update Mode", settings.updateType).valueChanged;
	if (settings.updateType == ParticleUVUpdateType::Scroll) {

		changed |= MyGUI::DragVector2("Scroll Speed", settings.scrollSpeed, ParticleGUI::MakeDragSetting(-100.0f, 100.0f)).valueChanged;
		ImGui::Unindent();
		ImGui::PopID();
		return changed;
	}
	changed |= MyGUI::DragVector2("Start Position", settings.startOffset, ParticleGUI::MakeDragSetting(-100.0f, 100.0f)).valueChanged;
	changed |= MyGUI::DragVector2("End Position", settings.endOffset, ParticleGUI::MakeDragSetting(-100.0f, 100.0f)).valueChanged;
	changed |= ParticleGUI::DrawInterpolationEasing(settings.offsetEasingType);
	changed |= MyGUI::Checkbox("Use Curve", settings.useOffsetCurve);
	if (settings.useOffsetCurve) {

		CurveEditSetting setting{};
		setting.size = ImVec2(0.0f, 260.0f);
		setting.fixedTimeRange = true;
		auto channels = std::span(settings.offsetCurve.channels.data(), kVector2ChannelCount);
		changed |= MyGUI::CurveEditor("OffsetCurve", channels, offsetCurveState_, setting).valueChanged;

		if (MyGUI::CollapsingHeader("Generate Curve", false)) {

			ImGui::Indent();
			static const CurveBakeTarget targets[] = {
				{ "XY", { 0u, 1u } }, { "X", { 0u } }, { "Y", { 1u } } };
			changed |= DrawCurveGenerator(offsetGeneratorState_, channels, targets);
			ImGui::Unindent();
		}
	}
	changed |= ParticleGUI::DrawLoopSettings(settings.offsetLoop);
	ImGui::Unindent();
	ImGui::PopID();
	return changed;
}

bool ParticleColorUVModuleDrawer::DrawScaleSettings(ParticleColorUVModule::Settings& settings) {

	if (!MyGUI::CollapsingHeader("Scale", false)) {
		return false;
	}

	ImGui::PushID("Scale");
	ImGui::Indent();
	bool changed = false;
	changed |= MyGUI::DragVector2("Start Scale", settings.startScale, ParticleGUI::MakeDragSetting(0.0f, 100.0f)).valueChanged;
	changed |= MyGUI::DragVector2("End Scale", settings.endScale, ParticleGUI::MakeDragSetting(0.0f, 100.0f)).valueChanged;
	changed |= ParticleGUI::DrawInterpolationEasing(settings.scaleEasingType);
	changed |= MyGUI::Checkbox("Use Curve", settings.useScaleCurve);
	if (settings.useScaleCurve) {

		CurveEditSetting setting{};
		setting.size = ImVec2(0.0f, 260.0f);
		setting.fixedTimeRange = true;
		auto channels = std::span(settings.scaleCurve.channels.data(), kVector2ChannelCount);
		changed |= MyGUI::CurveEditor("ScaleCurve", channels, scaleCurveState_, setting).valueChanged;

		if (MyGUI::CollapsingHeader("Generate Curve", false)) {

			ImGui::Indent();
			static const CurveBakeTarget targets[] = {
				{ "XY", { 0u, 1u } }, { "X", { 0u } }, { "Y", { 1u } } };
			changed |= DrawCurveGenerator(scaleGeneratorState_, channels, targets);
			ImGui::Unindent();
		}
	}
	changed |= ParticleGUI::DrawLoopSettings(settings.scaleLoop);
	ImGui::Unindent();
	ImGui::PopID();
	return changed;
}

bool ParticleColorUVModuleDrawer::DrawRotationSettings(ParticleColorUVModule::Settings& settings) {

	if (!MyGUI::CollapsingHeader("Rotation", false)) {
		return false;
	}

	ImGui::PushID("Rotation");
	ImGui::Indent();
	bool changed = false;
	changed |= MyGUI::DragVector2("UV Pivot", settings.pivot, ParticleGUI::MakeDragSetting(-1.0f, 1.0f)).valueChanged;
	changed |= MyGUI::DragFloat("Start Rotation", settings.startRotation, ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f)).valueChanged;
	changed |= MyGUI::DragFloat("End Rotation", settings.endRotation, ParticleGUI::MakeDragSetting(-3600.0f, 3600.0f)).valueChanged;
	changed |= ParticleGUI::DrawInterpolationEasing(settings.rotationEasingType);
	changed |= MyGUI::Checkbox("Use Curve", settings.useRotationCurve);
	if (settings.useRotationCurve) {

		CurveEditSetting setting{};
		setting.size = ImVec2(0.0f, 260.0f);
		setting.fixedTimeRange = true;
		changed |= MyGUI::CurveEditor("RotationCurve", settings.rotationCurve, rotationCurveState_, setting).valueChanged;

		if (MyGUI::CollapsingHeader("Generate Curve", false)) {

			ImGui::Indent();
			static const CurveBakeTarget targets[] = { { "Value", { 0u } } };
			changed |= DrawCurveGenerator(rotationGeneratorState_, GetCurveChannels(settings.rotationCurve), targets);
			ImGui::Unindent();
		}
	}
	changed |= ParticleGUI::DrawLoopSettings(settings.rotationLoop);
	ImGui::Unindent();
	ImGui::PopID();
	return changed;
}
