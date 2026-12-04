#include "InspectorPresentation.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Common/EditorIconButton.h>
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Editor/UI/ImGui/EditorWindowPresentation.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpersInternal.h>
#include <Engine/Editor/Settings/ProjectRenderingLayerSettings.h>
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Core/Physics/Collision/CollisionSettings.h>

// c++
#include <array>
#include <bit>

namespace {

	struct FieldDefinition { const char* key; const char* label; };
	constexpr std::array<FieldDefinition, 28> kFields{{
		FieldDefinition{"Enabled", "Enabled"}, {"Visible", "Visible"}, {"DisplayLayer", "Rendering Layers"},
		{"CameraLayer", "Culling Mask"}, {"ReceiverLayer", "Receiver Layers"}, {"CollisionTypes", "Collision Type"},
		{"SortLayer", "Sorting Layer"}, {"DrawOrder", "Order in Layer"}, {"BlendMode", "Blend Mode"}, {"RenderQueue", "Render Queue"},
		{"PlayOnStart", "Play on Start"}, {"PlayInEditMode", "Playback in Edit Mode"}, {"EditorPreview", "Preview in Edit Mode"},
		{"UnscaledTime", "Ignore Time Scale"}, {"Loop", "Loop"}, {"PlaybackSpeed", "Playback Speed"},
		{"Restitution", "Restitution"}, {"Friction", "Friction"}, {"AllowTopple", "Fall When Unsupported"}, {"AlphaThreshold", "Alpha Threshold"},
		{"PlaybackMode", "Repeat"}, {"Duration", "Duration"}, {"StartDelay", "Start Delay"},
		{"PlaybackState", "Playback Status"}, {"AxisAngle", "Axis and Angle"}, {"Once", "Once"}, {"PingPong", "Ping Pong"}, {"DrawDebug", "Debug Draw"}
	}};
	struct CategoryDefinition { std::string_view key; const char* label; };
	constexpr std::array<CategoryDefinition, 11> kCategories{{
		CategoryDefinition{"Core", "Spatial"}, {"Rendering", "Rendering"}, {"Particle", "Particles"}, {"Camera", "Camera"},
		{"Lighting", "Lighting"}, {"Physics", "Physics"}, {"UI", "UI"}, {"Audio", "Audio"}, {"Animation", "Animation"}, {"Time", "Time"}, {"Scripting", "Scripts"}
	}};
}

Engine::InspectorPlaybackAction Engine::DrawInspectorPlaybackControls(bool enabled, bool timer,
	std::span<const InspectorPlaybackAction> actions, bool frameStepEnabled) {

	constexpr InspectorPlaybackAction defaults[]{InspectorPlaybackAction::Play, InspectorPlaybackAction::Pause,
		InspectorPlaybackAction::Resume, InspectorPlaybackAction::Stop, InspectorPlaybackAction::Reset};
	if (actions.empty()) actions = defaults;
	constexpr const char* labels[]{"", "Play", "Pause", "Resume", "Stop", "Reset", "Play Once", "Clear", "Previous Frame", "Next Frame"};
	using namespace EditorIconButton::Playback;
	constexpr const char* icons[]{"", Play, Pause, Resume, Stop, Reset, EmitOnce, Clear, Previous, Next};
	const float width = MyGUI::CalcEqualItemWidth(static_cast<int>(actions.size()));
	auto result = InspectorPlaybackAction::None;
	ImGui::BeginDisabled(!enabled);
	for (size_t index = 0; index < actions.size(); ++index) {
		if (index) ImGui::SameLine();
		const auto action = actions[index];
		const char* label = timer && action == InspectorPlaybackAction::Play ? "Start" : labels[static_cast<size_t>(action)];
		const bool stepping = action == InspectorPlaybackAction::PreviousFrame || action == InspectorPlaybackAction::NextFrame;
		ImGui::BeginDisabled(stepping && !frameStepEnabled);
		if (EditorIconButton::Draw(label, icons[static_cast<size_t>(action)], label, false, ImVec2(width, ImGui::GetFrameHeight()))) result = action;
		ImGui::EndDisabled();
	}
	ImGui::EndDisabled();
	return result;
}

const char* Engine::GetInspectorPlaybackState(bool playing, bool paused, bool finished, bool timer) {

	return paused ? "Paused" : playing ? (timer ? "Running" : "Playing") : finished ? "Complete" : "Stopped";
}

Engine::ValueEditResult Engine::DrawInspectorLoopField(bool& loop) {

	ValueEditResult result;
	if (!MyGUI::BeginPropertyRow(GetInspectorLabel(InspectorFieldID::PlaybackMode))) return result;
	const char* labels[]{GetInspectorLabel(InspectorFieldID::Once), GetInspectorLabel(InspectorFieldID::Loop)};
	int selected = loop ? 1 : 0;
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	result.valueChanged = ImGui::Combo("##Repeat", &selected, labels, 2);
	result.editFinished = result.valueChanged;
	result.anyItemActive = ImGui::IsItemActive();
	if (result.valueChanged) loop = selected == 1;
	MyGUI::EndPropertyRow();
	return result;
}

std::array<ImVec4, 3> Engine::GetInspectorHeaderColors(bool component) {

	return {
		EditorPalette::Get(component ? "Inspector.ComponentHeader" : "Inspector.SectionHeader"),
		EditorPalette::Get(component ? "Inspector.ComponentHeaderHovered" : "Inspector.SectionHeaderHovered"),
		EditorPalette::Get(component ? "Inspector.ComponentHeaderActive" : "Inspector.SectionHeaderActive"),
	};
}

bool Engine::DrawInspectorComponentHeader(const char* label, std::string_view componentType) {

	const MyGUI::ScopedHeaderColors colors(GetInspectorHeaderColors(true));
	if (!EditorWindowPresentation::HasIconFont()) return MyGUI::CollapsingHeader(label);

	struct ComponentIcon { std::string_view type; const char* glyph; };
	static constexpr ComponentIcon icons[] = {
		{"Transform", "\xef\x81\x87"}, {"MeshFilter", "\xef\x86\xb3"}, {"MeshRenderer", "\xef\x86\xb2"},
		{"PrimitiveRenderer", "\xef\x81\x8d"}, {"SpriteRenderer", "\xef\x80\xbe"}, {"TextRenderer", "\xef\x80\xb1"},
		{"ParticleSystem", "\xef\x83\x90"}, {"FoliageRenderer", "\xef\x86\xbb"}, {"BeamRenderer", "\xef\x83\xa7"},
		{"PerspectiveCamera", "\xef\x80\xb0"}, {"OrthographicCamera", "\xef\x80\xb0"},
		{"PointLight", "\xef\x83\xab"}, {"SpotLight", "\xef\x83\xab"}, {"DirectionalLight", "\xef\x86\x85"},
		{"Collision", "\xef\x89\x87"}, {"Collision2D", "\xef\x89\x87"}, {"Rigidbody", "\xef\x86\xb2"},
		{"Rigidbody2D", "\xef\x86\xb2"}, {"Canvas", "\xef\x80\x89"}, {"AudioSource", "\xef\x80\xa8"},
		{"AudioListener", "\xef\x80\xa5"}, {"Script", "\xef\x84\xa1"}, {"Timer", "\xef\x80\x97"},
		{"TimeScale", "\xef\x80\x97"}, {"TimelinePlayer", "\xee\x8a\x9c"}, {"Spline", "\xef\x95\x82"},
	};
	const char* icon = EditorWindowPresentation::GetIcon({});
	for (const auto& item : icons) {
		if (item.type != componentType) continue;
		icon = item.glyph;
		break;
	}
	if (componentType.ends_with("Animation")) icon = "\xef\x80\x88";

	constexpr float kComponentIconScale = 0.72f;
	return DrawCollapsingHeader(label, true, icon, kComponentIconScale);
}

void Engine::DrawInspectorComponentSpacing() {

	const float spacing = EditorPalette::Get("Style.InspectorComponentSpacing").x;
	if (spacing <= 0.0f) return;
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0.0f));
	ImGui::Dummy(ImVec2(0.0f, spacing));
	ImGui::PopStyleVar();
}

Engine::InspectorIndentScope::InspectorIndentScope(const char* id) : hasID_(id != nullptr) {

	ImGui::Indent();
	if (hasID_) ImGui::PushID(id);
}

Engine::InspectorIndentScope::~InspectorIndentScope() {

	if (hasID_) ImGui::PopID();
	ImGui::Unindent();
}

const char* Engine::GetInspectorLabel(InspectorFieldID field) { return kFields.at(static_cast<size_t>(field)).label; }
const char* Engine::GetInspectorFieldKey(InspectorFieldID field) { return kFields.at(static_cast<size_t>(field)).key; }

const char* Engine::GetInspectorCategoryLabel(std::string_view category) {

	for (const auto& value : kCategories) if (value.key == category) return value.label;
	return nullptr;
}

int Engine::GetInspectorCategoryOrder(std::string_view category) {

	for (size_t index = 0; index < kCategories.size(); ++index) if (kCategories[index].key == category) return static_cast<int>(index);
	return static_cast<int>(kCategories.size());
}

std::string_view Engine::GetInspectorComponentCategory(std::string_view component, std::string_view fallback) {

	if (component == "ParticleSystem" || component == "ParticlePaintReceiver" || component == "ForceField" ||
		component == "VectorField" || component == "HeightmapCollider") return "Particle";
	if (component == "FlipbookAnimation") return "Animation";
	return fallback;
}

Engine::ValueEditResult Engine::DrawInspectorMask(const EditorPanelContext& context, const char* label,
	uint32_t& value, InspectorMaskDomain domain, const char* id) {

	ValueEditResult result;
	if (!MyGUI::BeginPropertyRow(label, {.id = id})) return result;
	ImGui::PushID(id ? id : label);
	const uint32_t all = domain == InspectorMaskDomain::Rendering ? kRenderingLayerMaskBits : UINT32_MAX;
	const uint32_t defined = domain == InspectorMaskDomain::Rendering && context.renderingLayerSettings ?
		context.renderingLayerSettings->GetDefinedMask() : all;
	const auto& types = CollisionSettings::GetInstance().GetTypes();
	const uint32_t selected = value & defined;
	std::string preview = selected == 0 ? "None" : selected == defined ? "All" : std::to_string(std::popcount(selected)) + " selected";
	if (domain == InspectorMaskDomain::Rendering && std::popcount(selected) == 1 && context.renderingLayerSettings)
		preview = context.renderingLayerSettings->GetNames()[std::countr_zero(selected)];
	if (domain == InspectorMaskDomain::Visibility && std::popcount(selected) == 1) {
		preview = "Layer " + std::to_string(std::countr_zero(selected));
	}
	if (domain == InspectorMaskDomain::Collision && std::popcount(selected) == 1) {
		const auto index = static_cast<size_t>(std::countr_zero(selected));
		if (index < types.size()) preview = types[index].name;
	}
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	if (ImGui::BeginCombo("##Mask", preview.c_str())) {
		if (ImGui::Selectable("All", defined != 0 && selected == defined)) { value = all; result.valueChanged = true; }
		if (ImGui::Selectable("None", value == 0)) { value = 0; result.valueChanged = true; }
		ImGui::Separator();
		for (uint32_t index = 0; index < 32; ++index) {
			std::string name;
			if (domain == InspectorMaskDomain::Rendering) {
				if (!context.renderingLayerSettings || index >= ProjectRenderingLayerSettings::kLayerCount) continue;
				name = context.renderingLayerSettings->GetNames()[index];
				if (name.empty()) continue;
			} else if (domain == InspectorMaskDomain::Visibility) {
				name = "Layer " + std::to_string(index);
			} else {
				if (index >= types.size()) continue;
				name = types[index].name;
			}
			ImGui::PushID(static_cast<int>(index));
			result.valueChanged |= ImGui::CheckboxFlags(name.c_str(), &value, uint32_t(1) << index);
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	result.anyItemActive = ImGui::IsItemActive();
	result.editFinished = result.valueChanged;
	ImGui::PopID();
	MyGUI::EndPropertyRow();
	return result;
}

Engine::ValueEditResult Engine::DrawInspectorCommonFields(const EditorPanelContext& context,
	const InspectorCommonFields& fields) {

	ValueEditResult result;
	auto row = [&](InspectorFieldID id, auto&& draw) {
		ImGui::PushID(GetInspectorFieldKey(id));
		result.Merge(draw());
		ImGui::Separator();
		ImGui::PopID();
	};
	auto toggle = [&](InspectorFieldID id, bool* value) {
		if (!value) return;
		row(id, [&] { return MyGUI::CheckboxField(GetInspectorLabel(id), *value,
			{.id = GetInspectorFieldKey(id)}); });
	};
	auto mask = [&](InspectorFieldID id, uint32_t* value, InspectorMaskDomain domain) {
		if (!value) return;
		row(id, [&] { return DrawInspectorMask(context, GetInspectorLabel(id), *value, domain, GetInspectorFieldKey(id)); });
	};
	toggle(InspectorFieldID::Enabled, fields.enabled);
	toggle(InspectorFieldID::Visible, fields.visible);
	mask(InspectorFieldID::DisplayLayer, fields.displayLayer, InspectorMaskDomain::Rendering);
	if (fields.cameraLayer) row(InspectorFieldID::CameraLayer, [&] {
		uint32_t value = static_cast<uint32_t>(*fields.cameraLayer);
		auto edit = DrawInspectorMask(context, GetInspectorLabel(InspectorFieldID::CameraLayer), value,
			InspectorMaskDomain::Visibility, GetInspectorFieldKey(InspectorFieldID::CameraLayer));
		if (edit.valueChanged) *fields.cameraLayer = static_cast<int32_t>(value);
		return edit;
	});
	mask(InspectorFieldID::CollisionTypes, fields.collisionTypes, InspectorMaskDomain::Collision);
	return result;
}

Engine::ValueEditResult Engine::DrawInspectorCommonFooter(const InspectorCommonFields& fields) {

	if (!fields.drawDebug) return {};
	ImGui::Separator();
	return MyGUI::CheckboxField(GetInspectorLabel(InspectorFieldID::DrawDebug), *fields.drawDebug);
}
