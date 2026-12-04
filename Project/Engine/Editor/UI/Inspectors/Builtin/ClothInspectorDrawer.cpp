#include "ClothInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorPresentation.h>

using namespace Engine;

void ClothInspectorDrawer::OnSyncDraftFromWorld(ECSWorld& world, const Entity& entity, const ClothComponent&) {

	const auto* record = TryGetCloth(world, entity);
	settings_ = record ? record->settings : ClothSettings{};
}

void ClothInspectorDrawer::SerializeDraft(ECSWorld&, const Entity&, const ClothComponent&, nlohmann::json& out) const {

	out = settings_;
}

void ClothInspectorDrawer::ApplyPreview(ECSWorld& world, const Entity& entity, const ClothComponent&) {

	SetClothSettings(world, entity, settings_);
}

void ClothInspectorDrawer::DrawFields(const EditorPanelContext& context, ECSWorld& world, const Entity& entity, bool& active) {

	const auto* renderer = FindClothShape(world, entity);
	if (!renderer) {
		ImGui::PushStyleColor(ImGuiCol_Text, Engine::EditorPalette::Get("Panels.warning"));
		MyGUI::Text("Set a Plane in Mesh Filter and add a Mesh Renderer.");
		ImGui::PopStyleColor();
		return;
	}
	auto& s = settings_;
	const auto field = [&](ValueEditResult edit) { PushEditResult(edit, active); };
	field(MyGUI::CheckboxField("Enabled", s.enabled));
	ImGui::SeparatorText("Preview");
	field(MyGUI::CheckboxField("Play in Edit Mode", s.playInEditMode));

	ImGui::SeparatorText("Pin Position");
	field(MyGUI::EnumCombo("Pin Mode", s.pinMode));
	field(MyGUI::EnumCombo("Pinned Edge", s.edge));
	if (s.pinMode == ClothPinMode::Fasteners) {
		field(MyGUI::DragInt("Pin Count", s.fasteners, {.minValue = 2, .maxValue = kMaxPrimitiveDivide + 1}));
	}
	field(MyGUI::DragFloat("Fold Depth", s.foldDepth, {.dragSpeed = 0.001f, .minValue = 0.0f}));

	ImGui::SeparatorText("Cloth Properties");
	// 柔らかさを百万倍して小さな値もプロパティ行で調整できるようにする
	const auto compliance = [&](const char* label, float& value) {
		float scaled = value * 1.0e6f;
		const auto edit = MyGUI::DragFloat(label, scaled, {.dragSpeed = 0.25f, .minValue = 0.0f, .maxValue = 1.0e6f});
		if (edit.valueChanged) value = scaled * 1.0e-6f;
		field(edit);
	};
	compliance("Stretch Compliance", s.stretchCompliance);
	compliance("Shear Compliance", s.shearCompliance);
	compliance("Bend Compliance", s.bendCompliance);
	field(MyGUI::DragFloat("Falloff", s.damping, {.minValue = 0.0f}));
	field(MyGUI::DragFloat("Gravity Scale", s.gravityScale));

	ImGui::SeparatorText("Wind");
	field(MyGUI::CheckboxField("Enable Wind", s.windEnabled));
	field(MyGUI::CheckboxField("Receive Scene Wind", s.receiveSceneWind));
	if (s.receiveSceneWind) field(DrawInspectorMask(context, "Wind Collision Layers", s.windCollisionMask, InspectorMaskDomain::Collision));
	ImGui::BeginDisabled(!s.windEnabled);
	field(MyGUI::DragVector3("Wind Direction", s.windDirection));
	field(MyGUI::DragFloat("Wind Strength", s.windStrength, {.minValue = 0.0f}));
	field(MyGUI::DragFloat("Gust Strength", s.gustStrength, {.minValue = 0.0f}));
	field(MyGUI::DragFloat("Gust Speed", s.gustFrequency, {.minValue = 0.0f}));

	ImGui::EndDisabled();

	ImGui::SeparatorText("Collision");
	field(DrawInspectorMask(context, "Collision Layers", s.collisionMask, InspectorMaskDomain::Collision));
	field(MyGUI::DragFloat("Thickness", s.thickness, {.dragSpeed = 0.001f, .minValue = 0.0f}));
}
