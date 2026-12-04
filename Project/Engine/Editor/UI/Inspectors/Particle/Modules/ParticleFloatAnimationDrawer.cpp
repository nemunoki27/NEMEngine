#include "ParticleFloatAnimationDrawer.h"

#include <Engine/Editor/UI/Inspectors/Particle/GUI/ParticleGUIHelpers.h>

bool Engine::ParticleFloatAnimationDrawer::Draw(
	const char* header, const char* id, const char* startLabel, const char* endLabel,
	ParticleFloatAnimationSettings& settings, ParticleFloatAnimationEditState& state, float minValue, float maxValue) {

	if (!MyGUI::CollapsingHeader(header, false)) {
		return false;
	}

	ImGui::PushID(id);
	ImGui::Indent();
	bool changed = false;
	changed |= MyGUI::DragFloat(
		startLabel, settings.start, ParticleGUI::MakeDragSetting(minValue, maxValue)).valueChanged;
	changed |= MyGUI::DragFloat(
		endLabel, settings.end, ParticleGUI::MakeDragSetting(minValue, maxValue)).valueChanged;
	changed |= ParticleGUI::DrawInterpolationEasing(settings.easingType);
	changed |= MyGUI::Checkbox("Use Curve", settings.useCurve);
	if (settings.useCurve) {

		CurveEditSetting setting{};
		setting.size = ImVec2(0.0f, 260.0f);
		setting.fixedTimeRange = true;
		changed |= MyGUI::CurveEditor(
			"Curve", settings.curve, state.curveState, setting).valueChanged;

		if (MyGUI::CollapsingHeader("Generate Curve", false)) {

			ImGui::Indent();
			static const CurveBakeTarget targets[] = { { "Value", { 0u } } };
			changed |= DrawCurveGenerator(
				state.generatorState, GetCurveChannels(settings.curve), targets);
			ImGui::Unindent();
		}
	}
	changed |= ParticleGUI::DrawLoopSettings(settings.loop);
	ImGui::Unindent();
	ImGui::PopID();
	return changed;
}
