#include "FoliagePlacementTool.h"

#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Editor/Tools/Builtin/SurfaceBrushOverlay.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <algorithm>
#include <cmath>
#include <numbers>

using namespace Engine;

FoliagePlacementTool::Cell FoliagePlacementTool::GetCell(Vector3 point, float side) const {
	return {static_cast<int>(std::floor(point.x / side)), static_cast<int>(std::floor(point.y / side)),
		static_cast<int>(std::floor(point.z / side))};
}

void FoliagePlacementTool::Stamp(const MaterialPaintPositionImage& image, Vector3 center, Vector3 normal,
	Vector3 eyeDirection, const Matrix4x4& inverse, const FoliageLayer* layer) {

	auto& stroke = *stroke_;
	const float side = stroke.erase ? radius_ : spacing_;
	const auto visitNearby = [&](Vector3 point, auto&& visit) {
		const Cell cell = GetCell(point, side);
		for (int x = -1; x <= 1; ++x) for (int y = -1; y <= 1; ++y) for (int z = -1; z <= 1; ++z) {
			const auto it = stroke.cells.find({cell[0] + x, cell[1] + y, cell[2] + z});
			if (it == stroke.cells.end()) continue;
			for (const auto& item : it->second) {
				const Vector3 delta = item.world - point;
				if (Vector3::Dot(delta, delta) < side * side && visit(item)) return true;
			}
		}
		return false;
	};
	if (stroke.erase) {
		if (layer) visitNearby(center, [&](const NearbyInstance& item) {
			if (!stroke.removed[item.index]) {
				stroke.edits.push_back({item.index, layer->instances[item.index]});
				stroke.removed[item.index] = true;
			}
			return false;
		});
		return;
	}

	constexpr float pi = std::numbers::pi_v<float>;
	const Vector3 tangent = Vector3::NormalizeOr(Vector3::Cross(std::abs(normal.y) < 0.9f ? Vector3(0,1,0) : Vector3(0,0,1), normal), {1,0,0});
	const Vector3 bitangent = Vector3::Cross(normal, tangent);
	const float maxSlope = std::cos(slope_ * pi / 180.0f);
	std::uniform_real_distribution<float> unit(0, 1);
	const float area = pi * radius_ * radius_;
	const float expected = (stroke.stamped ? 0.33f : 1.0f) * area * density_;
	const int count = single_ ? 1 : std::min(8192, static_cast<int>(expected + unit(random_)));
	for (int i = 0; i < count; ++i) {
		Vector3 point = center, up = normal;
		if (!single_) {
			const float angle = unit(random_) * 2 * pi;
			const float r = radius_ * std::sqrt(unit(random_));
			const Vector3 candidate = center + tangent * (r * std::cos(angle)) + bitangent * (r * std::sin(angle));
			const Vector3 ndc = Vector3::Transform(candidate, image.matrix);
			const float u = ndc.x * 0.5f + 0.5f, v = 0.5f - ndc.y * 0.5f;
			if (!image.Sample(u, v, point) || (point - candidate).Length() > radius_ * 0.35f) continue;
			up = image.Normal(u, v, eyeDirection);
		}
		if (up.y < maxSlope || visitNearby(point, [](const auto&) { return true; })) continue;
		if (!alignNormal_) up = {0, 1, 0};
		const auto localUp = Vector3::NormalizeOr(Vector3::TransferNormal(up, inverse), {0,1,0});
		const float yaw = std::lerp(minYaw_, maxYaw_, unit(random_)) * pi / 180.0f;
		const Quaternion rotation = Quaternion::FromToY(localUp) * Quaternion::MakeAxisAngle({0,1,0}, yaw);
		const size_t index = stroke.originalCount + stroke.edits.size();
		stroke.edits.push_back({index, {Vector3::Transform(point, inverse), rotation, std::lerp(minScale_, maxScale_, unit(random_))}});
		stroke.cells[GetCell(point, side)].push_back({point, index});
	}
}

bool FoliagePlacementTool::DrawScene(const EditorPanelContext& context, ImVec2 origin, ImVec2 size, bool hovered) {

	if (!openWindow_ || !paintMode_ || !context.CanEditScene() || !context.host || !context.sceneRenderView ||
		!context.graphicsCore || !context.renderPipeline || !active_ || !target_) return false;
	auto& world = *context.GetWorld();
	if (world.GetLifetime() != world_.lock()) { EndScenePreview(); world_ = world.GetLifetime(); }
	const Entity owner = world.FindByUUID(target_);
	const auto* renderer = world.TryGetComponent<FoliageRendererComponent>(owner);
	const auto* transform = world.TryGetComponent<TransformComponent>(owner);
	if (!renderer || !transform || transform->dimension != Dimension::Type3D) { stroke_.reset(); return false; }
	const ImGuiID view = ImGui::GetID("##FoliageStroke");
	if (stroke_ && stroke_->view != view) return false;
	if (stroke_ && ImGui::IsKeyPressed(ImGuiKey_Escape)) { stroke_.reset(); return true; }
	if (stroke_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
		if (!stroke_->edits.empty()) context.host->ExecuteEditorCommand(
			std::make_unique<FoliageStrokeCommand>(target_, active_, stroke_->erase, std::move(stroke_->edits)));
		stroke_.reset();
		return true;
	}
	if (!hovered || context.editorState->sceneCameraNavigating || ImGui::GetIO().KeyAlt ||
		ImGui::IsKeyDown(ImGuiKey_Space) || ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
		pendingPress_.reset();
		return stroke_.has_value();
	}
	const auto* camera = context.sceneRenderView->FindCamera(RenderCameraDomain::Perspective);
	if (!camera || !camera->valid || size.x <= 0 || size.y <= 0) return false;
	const auto& matrix = camera->matrices.viewProjectionMatrix;
	const auto mouse = ImGui::GetMousePos();
	const Vector2 pointer((mouse.x - origin.x) / size.x, (mouse.y - origin.y) / size.y);
	if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
		pendingPress_ = pointer;
		pendingErase_ = ImGui::GetIO().KeyShift;
		context.editorState->scenePickPressActive = false;
		context.editorState->scenePickClickPending = false;
	}
	const Entity ground = surfaceTarget_ ? world.FindByUUID(surfaceTarget_) : Entity::Null();
	const std::span<const Entity> surfaces = surfaceTarget_ ? std::span<const Entity>(&ground, 1) : std::span<const Entity>{};
	if (!surface_.Update(context, matrix, true, surfaces)) return true;
	const auto image = surface_.GetImage();
	const bool pressed = pendingPress_.has_value();
	const auto sample = pendingPress_.value_or(pointer);
	pendingPress_.reset();
	const float u = sample.x, v = sample.y;
	Vector3 center;
	if (!image.Sample(u, v, center)) return true;
	const auto eye = [&](Vector3 p) { return camera->projectionMode == ResolvedProjectionMode::Orthographic ? -camera->forward :
		Vector3::NormalizeOr(camera->cameraPos - p, -camera->forward); };
	const Vector3 normal = image.Normal(u, v, eye(center));
	auto* draw = ImGui::GetWindowDrawList();
	draw->PushClipRect(origin, {origin.x + size.x, origin.y + size.y}, true);
	SurfaceBrushOverlay::DrawCircle(center, normal, radius_, matrix, origin, size, ImGui::GetColorU32(ImGuiCol_Text));
	const auto it = std::ranges::find(renderer->layers, active_, &FoliageLayer::foliage);
	const auto* layer = it != renderer->layers.end() ? &*it : nullptr;
	if (pressed && !pendingErase_) {
		const auto* db = context.editorContext->assetDatabase;
		const auto* asset = db ? assets_.Find(*db, active_) : nullptr;
		if (!asset || !asset->model || !db->Find(asset->model)) { draw->PopClipRect(); return true; }
	}
	if (pressed) {
		auto& stroke = stroke_.emplace();
		stroke.view = view;
		stroke.erase = pendingErase_;
		if (layer) {
			stroke.originalCount = layer->instances.size();
			if (stroke.erase) stroke.removed.resize(stroke.originalCount);
			for (size_t i = 0; i < layer->instances.size(); ++i) {
				const auto p = Vector3::Transform(layer->instances[i].position, transform->worldMatrix);
				stroke.cells[GetCell(p, stroke.erase ? radius_ : spacing_)].push_back({p, i});
			}
		}
	}
	if (stroke_) {
		auto& stroke = *stroke_;
		const float step = std::max(spacing_ * 0.25f, radius_ * 0.25f);
		const float distance = stroke.stamped ? (center - stroke.lastPosition).Length() : 0;
		Matrix4x4 inverse;
		if ((!stroke.stamped || ((!single_ || stroke.erase) && step <= distance)) &&
			Matrix4x4::TryInverse(transform->worldMatrix, inverse)) {
			const int steps = stroke.stamped ? std::clamp(static_cast<int>(distance / step), 1, 64) : 1;
			const Vector3 start = stroke.stamped ? stroke.lastPosition : center;
			for (int i = 1; i <= steps; ++i) {
				const Vector3 p = start + (center - start) * (static_cast<float>(i) / steps);
				const auto ndc = Vector3::Transform(p, matrix);
				const float sampleU = ndc.x * 0.5f + 0.5f, sampleV = 0.5f - ndc.y * 0.5f;
				Vector3 surface;
				if (!image.Sample(sampleU, sampleV, surface) || (surface - p).Length() > radius_ * 0.35f) continue;
				Stamp(image, surface, image.Normal(sampleU, sampleV, eye(surface)), eye(surface), inverse, layer);
				stroke.stamped = true;
			}
			stroke.lastPosition = center;
		}
		const ImU32 color = ImGui::GetColorU32(stroke.erase ? ImGuiCol_PlotHistogram : ImGuiCol_CheckMark);
		for (const auto& edit : stroke.edits) {
			const auto p = Vector3::Transform(edit.instance.position, transform->worldMatrix);
			draw->AddCircleFilled(SurfaceBrushOverlay::ToScreen(p, matrix, origin, size), 2.0f, color, 4);
		}
	}
	draw->PopClipRect();
	return true;
}
