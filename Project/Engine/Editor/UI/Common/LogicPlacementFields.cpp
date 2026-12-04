#include "LogicPlacementFields.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

#include <algorithm>
#include <array>

using namespace Engine;

namespace {

	// 共通のプロパティ行で選択肢を表示する
	template<typename T, size_t N>
	bool DrawChoice(const char* label, T& value, const std::array<std::string, N>& names, size_t count = N) {

		const auto index = static_cast<size_t>(value);
		std::string selected = names[index < count ? index : 0];
		const auto result = MyGUI::StringCombo(label, selected, std::span(names).first(count));
		if (result.valueChanged) value = static_cast<T>(std::find(names.begin(), names.end(), selected) - names.begin());
		return result.valueChanged;
	}
}

bool Engine::LogicPlacementFields::DrawShape(LogicPlacementSettings& settings, bool spline) {

	static const std::array<std::string, 4> shapes{"Circle", "Polygon", "Line", "Grid"};
	static const std::array<std::string, 3> planes{"XY", "XZ", "YZ"};
	static const std::array<std::string, 2> distributions{"Even", "Random"};
	bool changed = DrawChoice("Shape", settings.shape, shapes, spline ? 3 : 4);
	if (!settings.is2D) changed |= DrawChoice("Placement Plane", settings.plane, planes);
	const auto count = [&](const char* label, int32_t& value, int32_t minimum = 1) {
		return MyGUI::DragInt(label, value, {.minValue = minimum, .maxValue = spline ? 4096 : 10000}).valueChanged;
	};
	const auto positive = [&](const char* label, float& value) {
		return MyGUI::DragFloat(label, value, {.dragSpeed = 0.1f, .minValue = 0.001f, .maxValue = 1000000.0f}).valueChanged;
	};
	const bool radial = settings.shape == LogicPlacementShape::Circle || settings.shape == LogicPlacementShape::Polygon;
	if (radial) {
		changed |= positive("Radius", settings.radius);
		if (settings.shape == LogicPlacementShape::Circle) changed |= count("Perimeter Count", settings.count, 3);
		else {
			changed |= count("Vertex Count", settings.vertices, 3);
			changed |= count("Edge Subdivisions", settings.subdivisions);
		}
		changed |= MyGUI::DragFloat("Start Angle", settings.startAngle, {.dragSpeed = 1.0f, .minValue = -360, .maxValue = 360}).valueChanged;
		if (!spline) {
			changed |= MyGUI::Checkbox("Fill Interior", settings.fill);
			if (settings.fill) {
				ImGui::Indent();
				changed |= DrawChoice("Interior Distribution", settings.distribution, distributions);
				if (settings.distribution == LogicPlacementDistribution::Uniform) {
					changed |= count("Inner Rows", settings.interiorLayers, 0);
				} else {
					changed |= count("Interior Count", settings.interiorCount, 0);
					changed |= MyGUI::DragInt("Seed", settings.seed, {.minValue = 0}).valueChanged;
				}
				ImGui::Unindent();
			}
		}
	} else if (settings.shape == LogicPlacementShape::Line) {
		changed |= positive("Duration", settings.length);
		changed |= count("Instance Count", settings.count, 2);
	} else {
		changed |= count("Columns", settings.columns);
		changed |= count("Rows", settings.rows);
		if (!settings.is2D) changed |= count("Levels", settings.layers);
		changed |= positive("Column Spacing", settings.spacing.x);
		changed |= positive("Row Spacing", settings.spacing.y);
		if (!settings.is2D) changed |= positive("Level Spacing", settings.spacing.z);
	}
	return changed;
}

bool Engine::LogicPlacementFields::DrawOrientation(LogicPlacementRequest& request) {

	static const std::array<std::string, 3> modes{"Original Orientation", "Along Path", "Toward Center"};
	static const std::array<std::string, 6> axes{"+X", "+Y", "+Z", "-X", "-Y", "-Z"};
	static const std::array<std::string, 4> axes2D{"+X", "+Y", "-X", "-Y"};
	bool changed = DrawChoice("Orientation", request.orientation, modes);
	if (request.orientation == LogicPlacementOrientation::Original) return changed;
	if (request.settings.is2D) {
		int32_t selected = request.forward == LogicPlacementForwardAxis::PositiveY ? 1 :
			request.forward == LogicPlacementForwardAxis::NegativeX ? 2 : request.forward == LogicPlacementForwardAxis::NegativeY ? 3 : 0;
		if (DrawChoice("Forward Axis", selected, axes2D)) {
			const std::array values{LogicPlacementForwardAxis::PositiveX, LogicPlacementForwardAxis::PositiveY,
				LogicPlacementForwardAxis::NegativeX, LogicPlacementForwardAxis::NegativeY};
			request.forward = values[selected];
			changed = true;
		}
	} else changed |= DrawChoice("Forward Axis", request.forward, axes);
	if (request.settings.is2D) changed |= MyGUI::DragFloat("Rotation Offset", request.rotationOffset.z,
		{.dragSpeed = 1, .minValue = -360, .maxValue = 360}).valueChanged;
	else changed |= MyGUI::DragVector3("Rotation Offset", request.rotationOffset,
		{.dragSpeed = 1, .minValue = -360, .maxValue = 360}).valueChanged;
	return changed;
}
