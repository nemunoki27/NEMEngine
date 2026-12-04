#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

namespace Engine::PrimitiveMeshShapeFields {

	template <typename Draw>
	void DrawParameters(PrimitiveMeshShape& shape, Draw&& draw) {

		switch (shape.type) {
		case PrimitiveType::Plane:
			draw([&]() { return MyGUI::DragVector2("Size", shape.plane.size, { .dragSpeed = 0.01f }); });
			draw([&]() { return MyGUI::DragVector2("Origin", shape.plane.pivot, { .dragSpeed = 0.01f }); });
			draw([&]() { return InspectorDrawerCommon::DrawEnumComboField("Axis", shape.plane.axis); });
			draw([&]() { return MyGUI::DragInt("Columns", shape.plane.divideX, { .minValue = 1,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return MyGUI::DragInt("Rows", shape.plane.divideY, { .minValue = 1,.maxValue = kMaxPrimitiveDivide }); });
			break;
		case PrimitiveType::CrossPlane:
			draw([&]() { return MyGUI::DragVector2("Size", shape.crossPlane.size, { .dragSpeed = 0.01f }); });
			draw([&]() { return MyGUI::DragVector2("Origin", shape.crossPlane.pivot, { .dragSpeed = 0.01f }); });
			draw([&]() { return MyGUI::DragInt("Plane Count", shape.crossPlane.planeCount, { .minValue = 2,.maxValue = 8 }); });
			break;
		case PrimitiveType::Ring:
			draw([&]() { return MyGUI::DragFloat("Outer Radius", shape.ring.outerRadius, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("Inner Radius", shape.ring.innerRadius, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("Start Angle", shape.ring.startAngle, { .dragSpeed = 0.5f,.minValue = 0.0f,.maxValue = 360.0f }); });
			draw([&]() { return MyGUI::DragFloat("End Angle", shape.ring.endAngle, { .dragSpeed = 0.5f,.minValue = 0.0f,.maxValue = 360.0f }); });
			draw([&]() { return MyGUI::DragInt("Subdivisions", shape.ring.divide, { .minValue = 3,.maxValue = kMaxPrimitiveDivide }); });
			break;
		case PrimitiveType::Cylinder:
			draw([&]() { return MyGUI::DragFloat("Top Radius", shape.cylinder.topRadius, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("Middle Radius", shape.cylinder.centerRadius, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("Bottom Radius", shape.cylinder.bottomRadius, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("Top Weight", shape.cylinder.topRadiusWeight, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 1.0f }); });
			draw([&]() { return MyGUI::DragFloat("Bottom Weight", shape.cylinder.bottomRadiusWeight, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 1.0f }); });
			draw([&]() { return MyGUI::ColorEdit("Top Color", shape.cylinder.topColor); });
			draw([&]() { return MyGUI::ColorEdit("Middle Color", shape.cylinder.centerColor); });
			draw([&]() { return MyGUI::ColorEdit("Bottom Color", shape.cylinder.bottomColor); });
			draw([&]() { return MyGUI::DragFloat("Height", shape.cylinder.height, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("Sweep Angle", shape.cylinder.maxAngle, { .dragSpeed = 0.5f,.minValue = 0.0f,.maxValue = 360.0f }); });
			draw([&]() { return MyGUI::DragInt("Radial Segments", shape.cylinder.radialDivide, { .minValue = 3,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return MyGUI::DragInt("Height Segments", shape.cylinder.heightDivide, { .minValue = 2,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return InspectorDrawerCommon::DrawEnumComboField("Caps", shape.cylinder.cap); });
			draw([&]() { return InspectorDrawerCommon::DrawEnumComboField("UV Mode", shape.cylinder.uvMode); });
			break;
		case PrimitiveType::Sphere:
			draw([&]() { return MyGUI::DragFloat("Radius", shape.sphere.radius, { .dragSpeed = 0.01f,.minValue = 0.001f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragInt("Longitude Segments", shape.sphere.longitudeDivide, { .minValue = 3,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return MyGUI::DragInt("Latitude Segments", shape.sphere.latitudeDivide, { .minValue = 2,.maxValue = kMaxPrimitiveDivide }); });
			break;
		case PrimitiveType::Hemisphere:
			draw([&]() { return MyGUI::DragFloat("Radius", shape.hemisphere.radius, { .dragSpeed = 0.01f,.minValue = 0.001f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragInt("Longitude Segments", shape.hemisphere.longitudeDivide, { .minValue = 3,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return MyGUI::DragInt("Latitude Segments", shape.hemisphere.latitudeDivide, { .minValue = 2,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return InspectorDrawerCommon::DrawCheckboxField("Bottom Cap", shape.hemisphere.bottomCap); });
			break;
		case PrimitiveType::Cube:
			draw([&]() { return MyGUI::DragVector3("Size", shape.cube.size, { .dragSpeed = 0.01f }); });
			draw([&]() { return MyGUI::DragVector3("Origin", shape.cube.pivot, { .dragSpeed = 0.01f }); });
			break;
		}
	}
} // Engine::PrimitiveMeshShapeFields
