#pragma once

#include <Engine/Core/Rendering/DxObject/Buffers/DxReadbackBuffer.h>
#include <Engine/Core/World/ECS/Entity/Entity.h>
#include <Engine/Core/Foundation/Math/Matrix4x4.h>
#include <Engine/Core/Foundation/Math/Vector3.h>

#include <memory>
#include <span>
#include <vector>

namespace Engine {

	struct EditorPanelContext;
	class MultiRenderTarget;

	struct MaterialPaintPositionImage {
		std::span<const uint8_t> pixels;
		uint32_t width, height, pitch;
		const Matrix4x4& matrix;
		bool Sample(float u, float v, Vector3& position) const;
		bool Visible(const Vector3& position, const Vector3& faceNormal) const;
		Vector3 Normal(float u, float v, Vector3 towardEye) const;
	private:
		struct HitPixel { float xyz[3]; uint32_t packedNormal; };
		HitPixel Pixel(float u, float v) const;
	};

	// SceneViewの可視表面をブラシの位置と遮蔽判定で共有する
	class MaterialPaintSurface {
	public:
		bool Update(const EditorPanelContext& context, const Matrix4x4& viewProjection, bool foliagePlacement, std::span<const Entity> surfaces);
		MaterialPaintPositionImage GetImage() const { return {ready_, width_, height_, pitch_, readyMatrix_}; }
		void Clear();
	private:
		std::unique_ptr<DxReadbackBuffer<uint8_t>> buffer_;
		std::vector<uint8_t> ready_;
		uint32_t width_ = 0, height_ = 0, pitch_ = 0;
		std::vector<Entity> surfaces_;
		bool discardPending_ = false;
		uint64_t fence_ = 0;
		uint64_t renderRevision_ = 0, transformRevision_ = 0;
		double nextCapture_ = 0;
		Matrix4x4 pendingMatrix_{}, readyMatrix_{};
		std::shared_ptr<MultiRenderTarget> geometry_;
		const void* source_ = nullptr;
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint_{};
	};
}
