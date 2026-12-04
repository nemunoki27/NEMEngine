#include "CameraPostProcessEditor.h"

//============================================================================
//	CameraPostProcessEditor classMethods
//============================================================================
Engine::ValueEditResult Engine::CameraPostProcessEditor::Draw(
	ColorPipelineSettings& settings) {

	ValueEditResult result{};
	const auto accumulate = [&](const ValueEditResult& field) {

		result.valueChanged |= field.valueChanged;
		result.anyItemActive |= field.anyItemActive;
		result.editFinished |= field.editFinished;
	};

	// 露出と明暗の順応を編集する
	accumulate(MyGUI::EnumCombo("Exposure Mode", settings.exposure.mode));
	accumulate(MyGUI::DragFloat("EV100", settings.exposure.manualEV100));
	accumulate(MyGUI::DragFloat("Exposure Compensation", settings.exposure.compensation));
	const bool preExposureChanged = MyGUI::Checkbox("Pre-Exposure", settings.exposure.usePreExposure);
	result.valueChanged |= preExposureChanged;
	result.editFinished |= preExposureChanged;
	accumulate(MyGUI::DragFloat("Min EV100", settings.exposure.minEV100));
	accumulate(MyGUI::DragFloat("Max EV100", settings.exposure.maxEV100));
	const auto drawAdaptationSpeed = [&](const char* label, float& speed, const char* tooltip) {

		ImGui::BeginGroup();
		accumulate(MyGUI::DragFloat(label, speed, {.minValue = 0.0f}));
		ImGui::EndGroup();
		ImGui::SetItemTooltip("%s", tooltip);
	};
	drawAdaptationSpeed("Bright Adaptation Speed", settings.exposure.speedUp, "Adaptation speed from dark to bright areas (EV/s).");
	drawAdaptationSpeed("Dark Adaptation Speed", settings.exposure.speedDown, "Adaptation speed from bright to dark areas (EV/s).");

	// フィルム特性と色補正を編集する
	accumulate(MyGUI::DragFloat("Slope", settings.filmic.slope));
	accumulate(MyGUI::DragFloat("Toe", settings.filmic.toe));
	accumulate(MyGUI::DragFloat("Shoulder", settings.filmic.shoulder));
	accumulate(MyGUI::DragFloat("Black Clip", settings.filmic.blackClip));
	accumulate(MyGUI::DragFloat("White Clip", settings.filmic.whiteClip));
	accumulate(MyGUI::ColorEdit("Color Filter", settings.colorGrading.colorFilter));
	accumulate(MyGUI::DragFloat("Color Temperature", settings.colorGrading.temperature));
	accumulate(MyGUI::DragFloat("Tint", settings.colorGrading.tint));
	accumulate(MyGUI::DragVector3("Saturation", settings.colorGrading.saturation));
	accumulate(MyGUI::DragVector3("Contrast", settings.colorGrading.contrast));
	accumulate(MyGUI::DragVector3("Gamma", settings.colorGrading.gamma));
	accumulate(MyGUI::DragVector3("Gain", settings.colorGrading.gain));
	accumulate(MyGUI::DragVector3("Offset", settings.colorGrading.offset));
	return result;
}
