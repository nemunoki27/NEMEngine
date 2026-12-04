#include "TimelineTool.h"
#include "TimelineClipFields.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Animation/Motion/MotionAnimationEvaluation.h>
#include <Engine/Core/World/Components/Animation/MotionAnimationComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

// c++
#include <algorithm>

using namespace Engine;

void TimelineTool::DrawMotionClipData(const EditorToolContext& context, TimelineClip& clip) {

	MotionAnimationSettings settings;
	if (clip.data.contains("settings")) settings = clip.data.at("settings").get<MotionAnimationSettings>();
	bool changed = false;
	const auto edit = [&](const ValueEditResult& result) { changed |= result.valueChanged; };
	const char* modes[]{"Offset from Start", "Approach Target", "Move by Segment", "Move Along Spline"};
	int mode = static_cast<int>(settings.mode);
	if (TimelineEditorFields::Select("Movement Mode", mode, modes, 4).valueChanged) {
		settings.mode = static_cast<MotionAnimationMode>(mode); changed = true;
	}
	const char* planes[]{"3D", "Ground Plane (Keep Y)", "2D XY"};
	int plane = static_cast<int>(settings.plane);
	if (TimelineEditorFields::Select("Movement Plane", plane, planes, 3).valueChanged) {
		settings.plane = static_cast<MotionAnimationPlane>(plane); changed = true;
	}
	if (settings.mode == MotionAnimationMode::Relative) edit(MyGUI::DragVector3("Distance from Start", settings.offset));
	if (settings.mode == MotionAnimationMode::ApproachTarget ||
		(settings.applyRotation && settings.rotation == MotionAnimationRotation::LookAtTarget)) {
		TimelineClipFields::Binding("Target", clip.data, "targetBinding", session_.GetAsset());
		edit(MyGUI::CheckboxField("Track Moving Target", settings.trackTarget));
	}
	if (settings.mode == MotionAnimationMode::ApproachTarget)
		edit(MyGUI::DragFloat("Stopping Distance", settings.stoppingDistance, {.minValue = 0.0f, .maxValue = 1000000.0f}));
	if (settings.mode == MotionAnimationMode::Spline) {
		std::vector<UUID> ids{{}};
		std::vector<std::string> labels{"None"};
		const std::string current = clip.data.value("splineBinding", "");
		int selected = 0;
		for (const auto& role : session_.GetAsset().bindings) {
			TimelineTrack query;
			query.binding = role.id;
			const Entity target = ResolveTrackTarget(context, query);
			if (context.GetWorld() && context.GetWorld()->IsAlive(target) && !context.GetWorld()->HasComponent(target, "Spline")) continue;
			ids.push_back(role.id);
			labels.push_back(role.name);
			if (current == ToString(role.id) || current == role.name) selected = static_cast<int>(ids.size() - 1);
		}
		std::vector<const char*> names;
		for (const auto& name : labels) names.push_back(name.c_str());
		if (TimelineEditorFields::Select("Spline", selected, names.data(), static_cast<int>(names.size())).valueChanged)
			clip.data["splineBinding"] = ids[selected] ? ToString(ids[selected]) : std::string{};
		edit(MyGUI::DragFloat("Start Distance", settings.splineStart, {.minValue = 0.0f, .maxValue = 1000000.0f}));
		edit(MyGUI::DragFloat("End Distance", settings.splineEnd, {.minValue = 0.0f, .maxValue = 1000000.0f}));
	}
	if (settings.mode == MotionAnimationMode::Segments) {
		if (MyGUI::CollapsingHeader("Motion Segments")) {
			ImGui::Indent();
			for (size_t i = 0; i < settings.segments.size(); ++i) {
				ImGui::PushID(static_cast<int>(i));
				auto& segment = settings.segments[i];
				if (MyGUI::CollapsingHeader(("Segment " + std::to_string(i + 1)).c_str(), false)) {
					ImGui::Indent();
					edit(MyGUI::DragVector3("End Offset from Start", segment.offset));
					edit(MyGUI::DragFloat("Time Ratio", segment.duration, {.minValue = 0.0001f, .maxValue = 1000000.0f}));
					edit(MyGUI::EnumCombo("Easing", segment.easing));
					const bool remove = settings.segments.size() > 1 && ImGui::Button("Remove Segment", ImVec2(-1, 0));
					ImGui::Unindent();
					if (remove) {
						settings.segments.erase(settings.segments.begin() + i);
						changed = true;
						ImGui::PopID();
						break;
					}
				}
				ImGui::PopID();
			}
			if (settings.segments.size() < 1024 && ImGui::Button("Add Segment", ImVec2(-1, 0))) {
				settings.segments.push_back({settings.segments.back().offset + Vector3(0, 0, 1)});
				changed = true;
			}
			ImGui::Unindent();
		}
	}
	edit(MyGUI::CheckboxField("Apply Position", settings.applyPosition));
	edit(MyGUI::CheckboxField("Apply Rotation", settings.applyRotation));
	if (settings.applyRotation) {
		const char* rotations[]{"Rotation from Start", "Face Target", "Face Movement Direction"};
		int rotation = static_cast<int>(settings.rotation);
		if (TimelineEditorFields::Select("Rotation Mode", rotation, rotations, 3).valueChanged) {
			settings.rotation = static_cast<MotionAnimationRotation>(rotation); changed = true;
		}
		if (settings.rotation == MotionAnimationRotation::Relative) {
			const char* rotationModes[]{"Axis and Angle", "Euler Angles"};
			int rotationEdit = static_cast<int>(settings.rotationEdit);
			if (TimelineEditorFields::Select("Rotation Editing", rotationEdit, rotationModes, 2).valueChanged) {
				SetMotionAnimationRotationEdit(settings, static_cast<SimpleAnimationRotationMode>(rotationEdit));
				changed = true;
			}
			if (settings.rotationEdit == SimpleAnimationRotationMode::Euler) edit(MyGUI::DragVector3("Angle", settings.euler));
			else {
				edit(MyGUI::DragVector3("Rotation Axis", settings.axis));
				edit(MyGUI::DragFloat("Angle", settings.angle));
			}
		}
	}
	edit(MyGUI::CheckboxField("Debug Draw", settings.drawDebug));
	if (changed) {
		settings.target = {};
		settings.spline = {};
		clip.data["settings"] = settings;
	}
}
