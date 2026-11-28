#include "MaterialPaintSurface.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/DxObject/Core/DxCommand.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Meshes/MeshSubMeshPicker.h>
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace Engine {

	void MaterialPaintSurface::Clear() {

		geometry_.reset();
		buffer_.reset();
		ready_.clear();
		fence_ = 0;
		source_ = nullptr;
		surfaces_.clear();
		discardPending_ = false;
	}

	bool MaterialPaintSurface::Update(const EditorPanelContext& context, const Matrix4x4& matrix, bool foliagePlacement, std::span<const Entity> surfaces) {

		if (!context.graphicsCore || !context.renderPipeline) return false;
		auto& graphics = *context.graphicsCore;
		auto& dx = graphics.GetDXObject();
		const auto* view = context.sceneRenderView;
		if (!view || !view->width || !view->height) return false;
		if (!geometry_ || geometry_->GetWidth() != view->width || geometry_->GetHeight() != view->height) {
			Clear();
			geometry_ = std::make_shared<MultiRenderTarget>();
			MeshSubMeshPicker::CreatePickTarget(graphics, *geometry_, view->width, view->height, true);
		}
		auto* surface = geometry_->GetColorTexture(1);
		if (!surface || !surface->IsValid()) return false;
		auto* resource = surface->GetResource();
		const auto desc = resource->GetDesc();
		if (source_ != resource) {
			source_ = resource;
			fence_ = 0;
			ready_.clear();
			width_ = static_cast<uint32_t>(desc.Width);
			height_ = desc.Height;
			dx.GetDevice()->GetCopyableFootprints(&desc, 0, 1, 0, &footprint_, nullptr, nullptr, nullptr);
			pitch_ = footprint_.Footprint.RowPitch;
			buffer_ = std::make_unique<DxReadbackBuffer<uint8_t>>();
			buffer_->CreateBuffer(dx.GetResourceRetirement(), dx.GetDevice(), size_t(height_) * pitch_);
		}
		if (!std::ranges::equal(surfaces_, surfaces)) {
			surfaces_.assign(surfaces.begin(), surfaces.end());
			ready_.clear();
			discardPending_ = fence_ != 0;
		}
		if (fence_ && dx.GetCommandQueue()->GetCompletedFenceValue() >= fence_) {
			if (!discardPending_) {
				const auto* pixels = &buffer_->GetReadbackData();
				ready_.assign(pixels, pixels + size_t(height_) * pitch_);
				readyMatrix_ = pendingMatrix_;
			}
			discardPending_ = false;
			fence_ = 0;
		}
		const bool sameCamera = !ready_.empty() && !std::memcmp(matrix.m, readyMatrix_.m, sizeof(matrix.m));
		const auto* world = context.GetWorld();
		const bool sceneChanged = world->GetRenderDataRevision() != renderRevision_ || world->GetRenderTransformRevision() != transformRevision_;
		const bool refresh = foliagePlacement ? sceneChanged && ImGui::GetTime() >= nextCapture_ : sceneChanged || ImGui::GetTime() >= nextCapture_;
		if (!fence_ && (!sameCamera || refresh)) {
			if (!context.renderPipeline->RenderBrushPicking(graphics, *geometry_, foliagePlacement, surfaces)) return false;
			auto* cmd = dx.GetDxCommand();
			const auto previous = surface->GetCurrentState();
			surface->Transition(*cmd, D3D12_RESOURCE_STATE_COPY_SOURCE);
			D3D12_TEXTURE_COPY_LOCATION src{};
			src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
			src.pResource = resource;
			D3D12_TEXTURE_COPY_LOCATION dst{};
			dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
			dst.pResource = buffer_->GetResource();
			dst.PlacedFootprint = footprint_;
			cmd->GetCommandList()->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
			surface->Transition(*cmd, previous);
			pendingMatrix_ = matrix;
			renderRevision_ = world->GetRenderDataRevision();
			transformRevision_ = world->GetRenderTransformRevision();
			nextCapture_ = ImGui::GetTime() + 0.2;
			fence_ = dx.GetCommandQueue()->GetLastSignaledFenceValue() + 1;
		}
		return sameCamera;
	}

	MaterialPaintPositionImage::HitPixel MaterialPaintPositionImage::Pixel(float u, float v) const {

		static_assert(sizeof(HitPixel) == 16);
		HitPixel hit{};
		if (0 <= u && u < 1 && 0 <= v && v < 1 && !pixels.empty()) {
			const size_t offset = size_t(v * height) * pitch + size_t(u * width) * sizeof(hit);
			std::memcpy(&hit, pixels.data() + offset, sizeof(hit));
		}
		return hit;
	}

	bool MaterialPaintPositionImage::Sample(float u, float v, Vector3& position) const {

		const auto hit = Pixel(u, v);
		if (!hit.packedNormal) return false;
		position = {hit.xyz[0], hit.xyz[1], hit.xyz[2]};
		return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z);
	}

	bool MaterialPaintPositionImage::Visible(const Vector3& position, const Vector3& faceNormal) const {

		const auto ndc = Vector3::Transform(position, matrix);
		if (!(0 <= ndc.z && ndc.z <= 1)) return false;
		Vector3 surface;
		if (!Sample(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f, surface)) return false;
		constexpr float precision = 0.000002f;
		const float tolerance = 0.00015f + precision * (std::abs(surface.x) + std::abs(surface.y) + std::abs(surface.z));
		return std::abs(Vector3::Dot(surface - position, faceNormal)) <= tolerance;
	}

	Vector3 MaterialPaintPositionImage::Normal(float u, float v, Vector3 towardEye) const {

		const auto packed = Pixel(u, v).packedNormal;
		if (!packed) return {};
		const auto decode = [](uint32_t bits) { return float(int((bits & 1023u) ^ 512u) - 512) / 511.0f; };
		const Vector3 normal = Vector3(decode(packed), decode(packed >> 10), decode(packed >> 20)).Normalize();
		return Vector3::Dot(normal, towardEye) < 0 ? -normal : normal;
	}
}
