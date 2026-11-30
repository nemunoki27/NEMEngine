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
			draw([&]() { return MyGUI::DragVector2("大きさ", shape.plane.size, { .dragSpeed = 0.01f }); });
			draw([&]() { return MyGUI::DragVector2("基準点", shape.plane.pivot, { .dragSpeed = 0.01f }); });
			draw([&]() { return InspectorDrawerCommon::DrawEnumComboField("軸", shape.plane.axis); });
			draw([&]() { return MyGUI::DragInt("分割X", shape.plane.divideX, { .minValue = 1,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return MyGUI::DragInt("分割Y", shape.plane.divideY, { .minValue = 1,.maxValue = kMaxPrimitiveDivide }); });
			break;
		case PrimitiveType::CrossPlane:
			draw([&]() { return MyGUI::DragVector2("大きさ", shape.crossPlane.size, { .dragSpeed = 0.01f }); });
			draw([&]() { return MyGUI::DragVector2("基準点", shape.crossPlane.pivot, { .dragSpeed = 0.01f }); });
			draw([&]() { return MyGUI::DragInt("枚数", shape.crossPlane.planeCount, { .minValue = 2,.maxValue = 8 }); });
			break;
		case PrimitiveType::Ring:
			draw([&]() { return MyGUI::DragFloat("外周半径", shape.ring.outerRadius, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("内周半径", shape.ring.innerRadius, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("開始角", shape.ring.startAngle, { .dragSpeed = 0.5f,.minValue = 0.0f,.maxValue = 360.0f }); });
			draw([&]() { return MyGUI::DragFloat("終了角", shape.ring.endAngle, { .dragSpeed = 0.5f,.minValue = 0.0f,.maxValue = 360.0f }); });
			draw([&]() { return MyGUI::DragInt("分割数", shape.ring.divide, { .minValue = 3,.maxValue = kMaxPrimitiveDivide }); });
			break;
		case PrimitiveType::Cylinder:
			draw([&]() { return MyGUI::DragFloat("上面半径", shape.cylinder.topRadius, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("中心半径", shape.cylinder.centerRadius, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("下面半径", shape.cylinder.bottomRadius, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("上面の重み", shape.cylinder.topRadiusWeight, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 1.0f }); });
			draw([&]() { return MyGUI::DragFloat("下面の重み", shape.cylinder.bottomRadiusWeight, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 1.0f }); });
			draw([&]() { return MyGUI::ColorEdit("上面色", shape.cylinder.topColor); });
			draw([&]() { return MyGUI::ColorEdit("中心色", shape.cylinder.centerColor); });
			draw([&]() { return MyGUI::ColorEdit("底面色", shape.cylinder.bottomColor); });
			draw([&]() { return MyGUI::DragFloat("高さ", shape.cylinder.height, { .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragFloat("展開角", shape.cylinder.maxAngle, { .dragSpeed = 0.5f,.minValue = 0.0f,.maxValue = 360.0f }); });
			draw([&]() { return MyGUI::DragInt("円周分割", shape.cylinder.radialDivide, { .minValue = 3,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return MyGUI::DragInt("高さ分割", shape.cylinder.heightDivide, { .minValue = 2,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return InspectorDrawerCommon::DrawEnumComboField("フタ", shape.cylinder.cap); });
			draw([&]() { return InspectorDrawerCommon::DrawEnumComboField("UVモード", shape.cylinder.uvMode); });
			break;
		case PrimitiveType::Sphere:
			draw([&]() { return MyGUI::DragFloat("半径", shape.sphere.radius, { .dragSpeed = 0.01f,.minValue = 0.001f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragInt("経度分割", shape.sphere.longitudeDivide, { .minValue = 3,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return MyGUI::DragInt("緯度分割", shape.sphere.latitudeDivide, { .minValue = 2,.maxValue = kMaxPrimitiveDivide }); });
			break;
		case PrimitiveType::Hemisphere:
			draw([&]() { return MyGUI::DragFloat("半径", shape.hemisphere.radius, { .dragSpeed = 0.01f,.minValue = 0.001f,.maxValue = 10000.0f }); });
			draw([&]() { return MyGUI::DragInt("経度分割", shape.hemisphere.longitudeDivide, { .minValue = 3,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return MyGUI::DragInt("緯度分割", shape.hemisphere.latitudeDivide, { .minValue = 2,.maxValue = kMaxPrimitiveDivide }); });
			draw([&]() { return InspectorDrawerCommon::DrawCheckboxField("底面のフタ", shape.hemisphere.bottomCap); });
			break;
		case PrimitiveType::Cube:
			draw([&]() { return MyGUI::DragVector3("大きさ", shape.cube.size, { .dragSpeed = 0.01f }); });
			draw([&]() { return MyGUI::DragVector3("基準点", shape.cube.pivot, { .dragSpeed = 0.01f }); });
			break;
		}
	}
} // Engine::PrimitiveMeshShapeFields
