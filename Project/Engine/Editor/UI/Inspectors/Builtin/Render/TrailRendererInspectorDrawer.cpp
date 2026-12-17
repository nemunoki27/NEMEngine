#include "TrailRendererInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Editor/UI/Inspectors/Common/RibbonRendererFields.h>
#include <Engine/Editor/UI/Common/SceneEntityReferenceFields.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Inspectors/Common/TimeSourceFields.h>

using namespace Engine;

void TrailRendererInspectorDrawer::OnSyncDraftFromWorld(ECSWorld& world, const Entity& entity, const TrailRendererComponent&) {

	if (inspected_ != world.GetUUID(entity)) {
		inspected_ = world.GetUUID(entity);
		invalidMaterial_ = false;
	}
	const auto* record = TryGetTrailRenderer(world, entity);
	settings_ = record ? record->settings : TrailRendererSettings{};
	rootID_ = record && world.IsAlive(record->runtime.rootOverride) ? world.GetUUID(record->runtime.rootOverride) : UUID{};
	tipID_ = record && world.IsAlive(record->runtime.tipOverride) ? world.GetUUID(record->runtime.tipOverride) : UUID{};
}

void TrailRendererInspectorDrawer::SerializeDraft(ECSWorld&, const Entity&, const TrailRendererComponent&, nlohmann::json& out) const {

	out = settings_;
}

void TrailRendererInspectorDrawer::ApplyPreview(ECSWorld& world, const Entity& entity, const TrailRendererComponent&) {

	SetTrailRendererSettings(world, entity, settings_);
	if (auto* record = TryGetTrailRenderer(world, entity)) {
		const Entity root = rootID_ ? world.FindByUUID(rootID_) : Entity::Null();
		const Entity tip = tipID_ ? world.FindByUUID(tipID_) : Entity::Null();
		if (record->runtime.rootOverride != root || record->runtime.tipOverride != tip) {
			record->runtime.rootOverride = root;
			record->runtime.tipOverride = tip;
			BreakTrail(world, entity);
		}
	}
}

void TrailRendererInspectorDrawer::DrawFields(const EditorPanelContext& context, ECSWorld& world, const Entity& entity, bool& active) {

	auto& s = settings_;
	const auto field = [&](const ValueEditResult& result) { PushEditResult(result, active); };
	const auto number = [&](const char* label, float& value) {
		field(MyGUI::DragFloat(label, value, { .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1000000.0f }));
	};

	field(DrawInspectorCommonFields(context, { .visible = &s.visible, .displayLayer = &s.renderingLayerMask }));
	InspectorDrawerCommon::DrawCommonRenderFields([&](auto&& f) { field(f()); }, s.layer, s.order);
	field(RibbonRendererFields::DrawMaterial(context, s.material, invalidMaterial_, BuiltinAssets::Materials::DefaultTrail));
	field(materialParameterDrawer_.DrawOverrides(context, s.material, BuiltinAssets::Materials::DefaultTrail,
		s.materialOverrides, s.materialInstance));

	field(MyGUI::CheckboxField("2D Rendering", s.is2D));
	field(MyGUI::EnumCombo("Generation Mode", s.mode));
	field(MyGUI::CheckboxField("Emit Trail", s.emitting));
	field(DrawTimeSourceField(context, world, entity, s.timeSource));
	number("Lifetime (s)", s.lifetime);
	number("Min Vertex Distance", s.minVertexDistance);
	if (s.mode == TrailMode::TwoPoints) {
		field(SceneEntityReferenceFields::Draw("Root", world, entity, s.root, {}, &rootID_));
		field(SceneEntityReferenceFields::Draw("Tip", world, entity, s.tip, {}, &tipID_));
	} else {
		if (!s.is2D) field(MyGUI::EnumCombo("Orientation", s.alignment));
		number("Width", s.width);
	}
	number("Width Multiplier", s.widthMultiplier);
	field(MyGUI::EnumCombo("Texture Mode", s.textureMode));

	InspectorIndentScope scope;
	RibbonRendererFields::DrawCurve("Width Curve", s.widthCurve, widthState_, field);
	RibbonRendererFields::DrawCurve("Color Gradient", s.colorGradient, colorState_, field);
}
