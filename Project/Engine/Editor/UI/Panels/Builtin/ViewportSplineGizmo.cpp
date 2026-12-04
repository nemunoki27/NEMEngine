#include "ViewportSplineGizmo.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <Engine/Editor/Commands/Components/SetSerializedComponentCommand.h>
#include <Engine/Core/Rendering/Renderer/Views/RenderViewTypes.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>

#include <cmath>

using namespace Engine;

namespace {

	constexpr float kTangentDistance = 20.0f;
	constexpr float kTangentSeparation = 17.0f;

	// 短い接線を画面上で制御点から離す
	Vector2 PlaceTangent(Vector2 offset, float fallbackX) {

		const float length = offset.Length();
		if (length < 0.001f) return {fallbackX * kTangentDistance, 0.0f};
		if (length < kTangentDistance) return offset * (kTangentDistance / length);
		return offset;
	}

	// 入側と出側の接線が重なるときは左右に分ける
	void SeparateTangents(Vector2& in, Vector2& out) {

		if (kTangentSeparation <= (out - in).Length()) return;

		Vector2 side = Vector2(-out.y, out.x).Normalize();
		const float distance = Vector2::Dot(out - in, side);
		if (distance < 0.0f) side = -side;
		const auto offset = side * ((kTangentSeparation - std::abs(distance)) * 0.5f);
		in -= offset;
		out += offset;
	}
}

ViewportSplineGizmo::~ViewportSplineGizmo() {

	EndPreview();
}

void ViewportSplineGizmo::EndPreview() {

	const auto lifetime = lifetime_.lock();
	if (point_ >= 0 && lifetime && lifetime->IsAlive() && world_) {
		const auto entity = world_->FindByUUID(owner_);
		if (world_->IsAlive(entity) && world_->HasComponent<SplineComponent>(entity)) world_->ApplyComponentJson(entity, "Spline", before_);
	}
	point_ = -1;
	world_ = nullptr;
	lifetime_.reset();
	before_ = {};
}

bool ViewportSplineGizmo::Draw(const EditorPanelContext& context, ImVec2 imagePosition, ImVec2 imageSize) {

	auto* world = context.GetWorld();
	if (!world || !context.editorState || !context.sceneRenderView || imageSize.x <= 0 || imageSize.y <= 0) {
		EndPreview();
		return false;
	}
	const auto entity = context.editorState->selectedEntity;
	if (!world->IsAlive(entity) || !IsEntityActiveInHierarchy(*world, entity)) { EndPreview(); return false; }
	if (point_ >= 0 && (world != world_ || lifetime_.lock() != world->GetLifetime() || owner_ != world->GetUUID(entity))) EndPreview();
	const bool navigating = context.editorState->sceneCameraNavigating || ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
		ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsKeyPressed(ImGuiKey_Escape);
	if (navigating || !context.CanEditScene()) EndPreview();
	const auto* data = TryGetSpline(*world, entity);
	const auto* transform = world->TryGetComponent<TransformComponent>(entity);
	if (!data || !transform || !data->drawDebug) { EndPreview(); return false; }
	const auto* camera = context.sceneRenderView->FindCamera(data->is2D ?
		RenderCameraDomain::Orthographic : RenderCameraDomain::Perspective);
	if (!camera || !camera->valid) { EndPreview(); return false; }
	const bool canEdit = context.CanEditScene() && !navigating && !context.editorState->cameraFocusing &&
		((!context.editorState->sceneOrientationHovered && !context.editorState->sceneOrientationActive) || IsActive());
	Matrix4x4 inverseWorld;
	Matrix4x4 inverseView;
	const auto& viewProjection = camera->matrices.viewProjectionMatrix;
	if (!Matrix4x4::TryInverse(transform->worldMatrix, inverseWorld) || !Matrix4x4::TryInverse(viewProjection, inverseView)) return false;
	const auto project = [&](Vector3 local, ImVec2& screen, float& depth) {
		const auto worldPosition = Vector3::Transform(local, transform->worldMatrix);
		const float w = worldPosition.x * viewProjection.m[0][3] + worldPosition.y * viewProjection.m[1][3] +
			worldPosition.z * viewProjection.m[2][3] + viewProjection.m[3][3];
		if (w <= 1e-6f) return false;
		const auto ndc = Vector3::Transform(worldPosition, viewProjection);
		screen = ImVec2(imagePosition.x + (ndc.x * 0.5f + 0.5f) * imageSize.x,
			imagePosition.y + (0.5f - ndc.y * 0.5f) * imageSize.y);
		depth = ndc.z;
		return true;
	};
	auto* draw = ImGui::GetWindowDrawList();
	const ImU32 splineColor = EditorPalette::U32("Guides.spline");
	const ImU32 splinePointColor = EditorPalette::U32("Guides.splinePoint");
	const ImU32 splineTangentColor = EditorPalette::U32("Guides.splineTangent");
	const ImU32 splineTangentLineColor = EditorPalette::U32("Guides.splineTangentLine");
	draw->PushClipRect(imagePosition, ImVec2(imagePosition.x + imageSize.x, imagePosition.y + imageSize.y), true);
	if (data->is2D) {
		const auto samples = BuildSplineSamples(*data, Matrix4x4::Identity());
		for (size_t i = 1; i < samples.size(); ++i) {
			ImVec2 a, b;
			float depth;
			if (project(samples[i - 1].position, a, depth) && project(samples[i].position, b, depth))
				draw->AddLine(a, b, splineColor, 2);
		}
	}
	const auto mouse = ImGui::GetMousePos();
	int32_t hoverPoint = -1;
	uint32_t hoverPart = 0;
	float hoverDepth = 0;
	Vector2 hoverScreen;
	Vector2 hoverDisplayOffset;
	float bestDistance = 64;
	for (size_t i = 0; i < data->points.size(); ++i) {
		const auto& point = data->points[i];
		ImVec2 pixels[3];
		bool visible[3];
		float depths[3];
		const Vector3 handles[3] = {point.position, point.position + point.tangentIn, point.position + point.tangentOut};
		for (uint32_t part = 0; part < 3; ++part)
			visible[part] = project(handles[part], pixels[part], depths[part]);

		ImVec2 display[3] = {pixels[0], pixels[1], pixels[2]};
		if (data->is2D && visible[0] && visible[1] && visible[2]) {
			const Vector2 center(pixels[0].x, pixels[0].y);
			auto in = PlaceTangent(Vector2(pixels[1].x, pixels[1].y) - center, -1.0f);
			auto out = PlaceTangent(Vector2(pixels[2].x, pixels[2].y) - center, 1.0f);
			SeparateTangents(in, out);
			display[1] = ImVec2(center.x + in.x, center.y + in.y);
			display[2] = ImVec2(center.x + out.x, center.y + out.y);
			if (static_cast<int32_t>(i) == point_) {
				display[part_] = ImVec2(pixels[part_].x + dragDisplayOffset_.x, pixels[part_].y + dragDisplayOffset_.y);
			}
			for (uint32_t part = 1; part < 3; ++part)
				draw->AddLine(display[0], display[part], splineTangentLineColor, 1);
		}

		for (uint32_t part = 0; part < 3; ++part) {
			if (!visible[part]) continue;
			draw->AddCircleFilled(display[part], part == 0 ? 5.0f : 4.0f,
				part == 0 ? splinePointColor : splineTangentColor);
			const float dx = mouse.x - display[part].x;
			const float dy = mouse.y - display[part].y;
			const float distance = dx * dx + dy * dy;
			if (distance < bestDistance) {
				bestDistance = distance;
				hoverPoint = static_cast<int32_t>(i);
				hoverPart = part;
				hoverDepth = depths[part];
				hoverScreen = {pixels[part].x, pixels[part].y};
				hoverDisplayOffset = {display[part].x - pixels[part].x, display[part].y - pixels[part].y};
			}
		}
		if (!data->is2D) {
			for (uint32_t part = 1; part < 3; ++part) if (visible[0] && visible[part])
				draw->AddLine(pixels[0], pixels[part], splineTangentLineColor, 1);
		}
	}
	draw->PopClipRect();
	if (!canEdit) return false;
	const bool inside = mouse.x >= imagePosition.x && mouse.y >= imagePosition.y &&
		mouse.x < imagePosition.x + imageSize.x && mouse.y < imagePosition.y + imageSize.y;
	if (point_ < 0 && inside && hoverPoint >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
		world_ = world;
		lifetime_ = world->GetLifetime();
		owner_ = world->GetUUID(entity);
		to_json(before_, *data);
		draft_ = *data;
		point_ = hoverPoint;
		part_ = hoverPart;
		depth_ = hoverDepth;
		if (data->is2D) {
			dragMouseStart_ = {mouse.x, mouse.y};
			dragScreenStart_ = hoverScreen;
			dragDisplayOffset_ = hoverDisplayOffset;
			const auto& point = draft_.points[static_cast<size_t>(point_)];
			dragLocalStart_ = part_ == 0 ? point.position : part_ == 1 ? point.tangentIn : point.tangentOut;
		}
	}
	const bool captured = point_ >= 0 || (inside && hoverPoint >= 0);
	if (point_ >= 0) {
		auto& point = draft_.points[static_cast<size_t>(point_)];
		auto& value = part_ == 0 ? point.position : part_ == 1 ? point.tangentIn : point.tangentOut;
		const Vector2 mouseDelta = Vector2(mouse.x, mouse.y) - dragMouseStart_;
		const Vector2 screen = draft_.is2D ? dragScreenStart_ + mouseDelta : Vector2(mouse.x, mouse.y);
		const Vector3 ndc((screen.x - imagePosition.x) / imageSize.x * 2 - 1,
			1 - (screen.y - imagePosition.y) / imageSize.y * 2, depth_);
		auto local = Vector3::Transform(Vector3::Transform(ndc, inverseView), inverseWorld);
		if (draft_.is2D) {
			const auto nearPoint = Vector3::Transform(Vector3::Transform(Vector3(ndc.x, ndc.y, ViewDepth::kNear), inverseView), inverseWorld);
			const auto farPoint = Vector3::Transform(Vector3::Transform(Vector3(ndc.x, ndc.y, ViewDepth::kFar), inverseView), inverseWorld);
			const auto direction = farPoint - nearPoint;
			if (std::abs(direction.z) < 0.000001f) return captured;
			local = nearPoint - direction * (nearPoint.z / direction.z);
			local.z = 0;
		}
		Vector3 next = part_ == 0 ? local : local - point.position;
		if (draft_.is2D && mouseDelta.x == 0.0f && mouseDelta.y == 0.0f) next = dragLocalStart_;
		if (value != next) {
			value = next;
			SetSpline(*world, entity, draft_);
		}
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			nlohmann::json after;
			to_json(after, draft_);
			point_ = -1;
			if (context.host && before_ != after) context.host->ExecuteEditorCommand(
				std::make_unique<SetSerializedComponentCommand>(entity, "Spline", before_, after));
			world_ = nullptr;
			lifetime_.reset();
		}
	}
	if (captured) context.editorState->useSceneGizmo = true;
	return captured;
}
