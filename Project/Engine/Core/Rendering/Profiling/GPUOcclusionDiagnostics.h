#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Rendering/Renderer/Views/RenderViewTypes.h>

namespace Engine {

	enum class MaterialPassKind : uint8_t;

	// GPUが判定したクラスタとカメラを同一フレームの記録として保持する
	class GPUOcclusionDiagnostics {
	public:
		struct Bounds {
			Vector3 center;
			Vector3 extent;
		};
		struct Snapshot {
			uint64_t serial = UINT64_MAX;
			Matrix4x4 viewProjection = Matrix4x4::Identity();
			std::array<uint32_t, 4> counts{}, triangles{};
			std::array<std::vector<Bounds>, 4> bounds;
		};
		bool IsEnabled() const { return enabled_; }
		bool IsFrozen() const { return frozen_; }
		RenderViewKind GetView() const { return view_; }
		uint32_t GetPass() const { return pass_; }
		const Snapshot& GetSnapshot() const { return snapshot_; }
		void Configure(bool enabled, RenderViewKind view, uint32_t pass);
		void SetFrozen(bool frozen);

		void BeginFrame();
		void BeginView(const ResolvedRenderView& view, const ResolvedRenderView* cullingView);
		void EndView() { activeView_ = nullptr; }
		D3D12_GPU_VIRTUAL_ADDRESS Prepare(ID3D12Device* device, ID3D12GraphicsCommandList* commands,
			const ResolvedRenderView* view, MaterialPassKind pass, uint32_t& count);
		D3D12_GPU_VIRTUAL_ADDRESS GetIdleAddress(ID3D12Device* device);
		void Resolve(ID3D12GraphicsCommandList* commands);
		void ReleaseInactive(uint32_t count);
		void Finalize(GraphicsResourceRetirement* retirement);
	private:
		struct Frame {
			ComPtr<ID3D12Resource> records, readback;
			Matrix4x4 viewProjection = Matrix4x4::Identity();
			uint64_t generation = 0;
			uint64_t serial = UINT64_MAX;
			bool captured = false;
			bool wrote = false;
			bool resolved = false;
		};
		void Collect(const Frame& frame);
		static constexpr uint32_t kBoundsPerState = 1024;
		static constexpr size_t kHeaderBytes = 8 * sizeof(uint32_t);
		static constexpr size_t kBufferBytes = kHeaderBytes + 4 * kBoundsPerState * sizeof(Bounds);
		static_assert(sizeof(Bounds) == 24);
		std::array<Frame, kGraphicsFrameContextCount> frames_{};
		ComPtr<ID3D12Resource> zeroHeader_, idleBuffer_;
		const ResolvedRenderView* activeView_ = nullptr;
		Snapshot snapshot_{};
		RenderViewKind view_ = RenderViewKind::Scene;
		uint32_t pass_ = 1;
		uint64_t generation_ = 1;
		uint64_t worldRevision_ = UINT64_MAX;
		bool enabled_ = false, frozen_ = false;
	};
}
