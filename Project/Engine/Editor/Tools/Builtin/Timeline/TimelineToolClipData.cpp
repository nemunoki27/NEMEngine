#include "TimelineTool.h"
#include "TimelineClipFields.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Animation/Timeline/TimelineClipInstance.h>
#include <Engine/Core/World/Components/Animation/SkinnedAnimationComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

// c++
#include <stdexcept>

using namespace Engine;

bool TimelineTool::ValidateClipData(const TimelineTrack& track, const TimelineClip& clip) {

	const std::string signature = std::to_string(static_cast<int>(track.kind)) + ":" +
		std::to_string(static_cast<int>(clip.easing)) + clip.data.dump();
	if (signature == checkedClipData_) return clipDataError_.empty();
	checkedClipData_ = signature;
	clipDataError_.clear();
	try {
		const auto& data = clip.data;
		if (!data.is_object()) throw std::invalid_argument("Clip settings must be an object.");
		if (track.kind <= TimelineTrackKind::TimeScale && track.kind != TimelineTrackKind::Group) {
			if (!CreateBuiltinTimelineClip(track, clip, clipDataError_)) return false;
		}
		for (const char* key : {"debug", "eulerEdit", "loop"}) {
			if (data.contains(key) && !data.at(key).is_boolean()) throw std::invalid_argument(std::string(key) + " must be a boolean.");
		}
		for (const char* key : {"asset", "timeline"}) {
			if (data.contains(key) && !data.at(key).is_string()) throw std::invalid_argument(std::string(key) + " must be an asset GUID.");
		}
		if (track.kind == TimelineTrackKind::Event || track.kind == TimelineTrackKind::Window || track.kind == TimelineTrackKind::Custom) {
			for (const char* key : {"name", "stringParam", "typeName"}) {
				if (data.contains(key) && !data.at(key).is_string()) throw std::invalid_argument(std::string(key) + " must be a string.");
			}
		}
		if (track.kind == TimelineTrackKind::SubTimeline && data.contains("bindings")) {
			if (!data.at("bindings").is_object()) throw std::invalid_argument("Invalid child timeline binding format.");
			for (const auto& binding : data.at("bindings")) if (!binding.is_string())
				throw std::invalid_argument("Child timeline binding names must be strings.");
		}
		if (track.kind == TimelineTrackKind::Custom && data.contains("fields") && !data.at("fields").is_object())
			throw std::invalid_argument("Invalid custom clip field format.");
	} catch (const std::exception& error) { clipDataError_ = error.what(); }
	return clipDataError_.empty();
}

void TimelineTool::DrawClipData(const EditorToolContext& context, TimelineTrack& track, TimelineClip& clip) {

	namespace Field = TimelineClipFields;
	auto& data = clip.data;
	auto* database = context.toolContext.assetDatabase;
	switch (track.kind) {
	case TimelineTrackKind::SkinnedAnimation: {
		std::string selected = data.value("clip", "");
		const Entity target = ResolveTrackTarget(context, track);
		const auto* runtime = context.GetWorld() ? TryGetSkinnedAnimationRuntime(*context.GetWorld(), target) : nullptr;
		if (runtime && !runtime->availableClips.empty()) {
			if (MyGUI::StringCombo("Skinned Animation", selected, runtime->availableClips, "Select an option", true).valueChanged)
				data["clip"] = selected;
		} else Field::Text("Skinned Animation Name", data, "clip");
		Field::Bool("Loop Source", data, "loop");
		break;
	}
	case TimelineTrackKind::Motion: DrawMotionClipData(context, clip); break;
	case TimelineTrackKind::Particle:
		Field::Bool("Emit Once", data, "oneShot");
		Field::Integer("Random Seed", data, "randomSeed", 1);
		Field::Bool("Stop Emitting at End", data, "stopEmittingOnEnd", true);
		Field::Bool("Clear Particles on Cancel", data, "clearOnCancel", true);
		MyGUI::Text("Concurrent Emission", "For overlapping clips, use a different particle system or prefab.");
		break;
	case TimelineTrackKind::Prefab:
		Field::Asset("Prefab", data, "asset", database, {AssetType::Prefab});
		Field::Binding("Follow Target", data, "parentBinding", session_.GetAsset());
		Field::Text("Bone Name", data, "joint");
		Field::Vector("Position", data, "offset");
		Field::Vector("Rotation", data, "rotation");
		Field::Vector("Scale", data, "scale", Vector3(1, 1, 1));
		Field::Bool("Destroy at End", data, "destroyOnEnd", true);
		break;
	case TimelineTrackKind::Collision:
		Field::Bool("Show Shape", data, "debug", true);
		MyGUI::Text("Clip Range", "Enables collision during the clip and disables it at the end.");
		MyGUI::Text("Gameplay", "Use C# collision callbacks to handle hits.");
		break;
	case TimelineTrackKind::Camera:
		Field::Binding("Shot Camera", data, "shotBinding", session_.GetAsset());
		Field::Number("Field of View", data, "fov", 60.0f, 1.0f, 179.0f);
		Field::Vector("Shake Strength", data, "shake");
		Field::Number("Shake Frequency", data, "shakeFrequency", 12.0f, 0.0f);
		Field::Integer("Random Seed", data, "seed", 1);
		break;
	case TimelineTrackKind::Audio:
		Field::Asset("Audio", data, "asset", database, {AssetType::Audio});
		Field::Number("Volume", data, "volume", 1.0f, 0.0f, 4.0f);
		Field::Number("Pitch", data, "pitch", 1.0f, 0.01f, 4.0f);
		Field::Number("Spatial Blend", data, "spatialBlend", 0.0f, 0.0f, 1.0f);
		Field::Bool("Loop Source", data, "loop");
		break;
	case TimelineTrackKind::Property: DrawPropertyClipData(context, track, clip); break;
	case TimelineTrackKind::Activation:
		Field::Bool("Enabled During Clip", data, "active", true);
		break;
	case TimelineTrackKind::TimeScale:
		Field::Number("Time Scale", data, "scale", 0.25f, 0.0f, 100.0f);
		Field::Bool("Apply Globally", data, "global");
		Field::Bool("Hit Stop", data, "hitStop");
		if (data.value("hitStop", false) || data.value("scale", 0.25f) == 0.0f)
			Field::Number("Real-Time Duration", data, "holdSeconds", 0.1f, 0.001f, 60.0f);
		break;
	case TimelineTrackKind::Event:
		Field::Text("Signal Name", data, "name");
		Field::Number("Float Value", data, "floatParam");
		Field::Integer("Int Value", data, "intParam");
		Field::Text("String Value", data, "stringParam");
		MyGUI::Text("Trigger Time", "Sends the signal at the start of the clip.");
		break;
	case TimelineTrackKind::Window:
		Field::Text("Input Window Name", data, "name");
		MyGUI::Text("C#", "Use IsWindowOpen to query this window.");
		break;
	case TimelineTrackKind::SubTimeline: {
		Field::Asset("Child Timeline", data, "timeline", database, {AssetType::Timeline});
		Field::Bool("Loop Child Timeline", data, "loop");
		MyGUI::Text("Bindings", "Inherits bindings and parameters with matching names.");
		const AssetID child = ParseAssetID(data, "timeline");
		const uint64_t revision = database ? database->GetContentRevision(child) : 0;
		if (child != childAsset_ || revision != childRevision_) {
			childAsset_ = child;
			childRevision_ = revision;
			childError_.clear();
			childLoaded_ = database && child && LoadTimelineAsset(database->ResolveFullPath(child), childTimeline_, &childError_);
		}
		if (child == session_.GetAssetID()) MyGUI::Text("Child Timeline", "A timeline cannot reference itself.");
		else if (childLoaded_ && MyGUI::CollapsingHeader("Child Timeline Bindings", false)) {
			ImGui::Indent();
			if (!data.contains("bindings") || !data["bindings"].is_object()) data["bindings"] = nlohmann::json::object();
			for (const auto& role : childTimeline_.bindings) {
				ImGui::PushID(ToString(role.id).c_str());
				nlohmann::json mapping{{"role", data["bindings"].value(role.name, role.name)}};
				const std::string label(TimelineEditorFields::BindingLabel(role.name));
				if (Field::Binding(label.c_str(), mapping, "role", session_.GetAsset()).valueChanged) {
					if (mapping.value("role", "").empty()) data["bindings"].erase(role.name);
					else data["bindings"][role.name] = mapping.at("role");
				}
				ImGui::PopID();
			}
			ImGui::Unindent();
		}
		if (!childError_.empty()) MyGUI::Text("Child Timeline", childError_);
		break;
	}
	case TimelineTrackKind::Custom: DrawCustomClipData(context, clip); break;
	case TimelineTrackKind::Beam:
	case TimelineTrackKind::Trail:
	case TimelineTrackKind::Group: break;
	}
}
