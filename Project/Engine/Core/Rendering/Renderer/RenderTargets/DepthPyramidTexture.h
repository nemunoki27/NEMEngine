#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/DxObject/Common/ComPtr.h>

// c++
#include <Engine/Core/Foundation/Math/Matrix4x4.h>
#include <cstdint>
#include <string_view>
#include <vector>
// directX
#include <d3d12.h>

namespace Engine {

	// 前方宣言
	class DxCommand;
	class SRVDescriptor;

	//============================================================================
	//	DepthPyramidTexture class
	// 深度プリパスを縮小したHi-ZテクスチャをView単位で保持する
	//============================================================================
	class DepthPyramidTexture {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		DepthPyramidTexture() = default;
		~DepthPyramidTexture();
		DepthPyramidTexture(const DepthPyramidTexture&) = delete;
		DepthPyramidTexture& operator=(const DepthPyramidTexture&) = delete;

		// サイズに合わせて全MipのSRV/UAVを生成する
		void Create(ID3D12Device* device, SRVDescriptor* srvDescriptor,
			uint32_t width, uint32_t height);
		// 破棄
		void Destroy();

		// 指定Mipだけを遷移する
		void TransitionMip(DxCommand& dxCommand, uint32_t mipIndex,
			D3D12_RESOURCE_STATES newState);

		//--------- accessor -----------------------------------------------------

		bool IsValid() const { return resource_ != nullptr; }
		ID3D12Resource* GetResource() const { return resource_.Get(); }
		uint32_t GetWidth() const { return width_; }
		uint32_t GetHeight() const { return height_; }
		uint32_t GetMipCount() const { return mipCount_; }
		void MarkBuilt(uint64_t frameSerial, const Matrix4x4& viewProjection, const Matrix4x4& projection) {
			lastBuiltFrameSerial_ = frameSerial;
			viewProjection_ = viewProjection;
			projection_ = projection;
		}
		const Matrix4x4& GetViewProjection() const { return viewProjection_; }
		const Matrix4x4& GetProjection() const { return projection_; }
		bool IsBuiltForFrame(uint64_t frameSerial) const { return lastBuiltFrameSerial_ == frameSerial; }
		const D3D12_GPU_DESCRIPTOR_HANDLE& GetSRVGPUHandle() const { return srvGPUHandle_; }
		const D3D12_GPU_DESCRIPTOR_HANDLE& GetMipSRVGPUHandle( uint32_t mipIndex) const { return mipSRVGPUHandles_[mipIndex]; }
		const D3D12_GPU_DESCRIPTOR_HANDLE& GetMipUAVGPUHandle( uint32_t mipIndex) const { return mipUAVGPUHandles_[mipIndex]; }
		static constexpr std::string_view kBindingName =
			"gOcclusionDepthPyramid";
	private:
		friend class RenderPathResources;
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- variables ----------------------------------------------------

		SRVDescriptor* srvDescriptor_ = nullptr;
		ComPtr<ID3D12Resource> resource_{};
		uint32_t width_ = 0;
		uint32_t height_ = 0;
		uint32_t mipCount_ = 0;
		uint64_t lastBuiltFrameSerial_ = UINT64_MAX;
		Matrix4x4 viewProjection_{}, projection_{};

		uint32_t srvIndex_ = UINT32_MAX;
		D3D12_GPU_DESCRIPTOR_HANDLE srvGPUHandle_{};
		std::vector<uint32_t> mipSRVIndices_{};
		std::vector<uint32_t> mipUAVIndices_{};
		std::vector<D3D12_GPU_DESCRIPTOR_HANDLE> mipSRVGPUHandles_{};
		std::vector<D3D12_GPU_DESCRIPTOR_HANDLE> mipUAVGPUHandles_{};
		std::vector<D3D12_RESOURCE_STATES> mipStates_{};

		//--------- functions ----------------------------------------------------

		static uint32_t CalculateMipCount(uint32_t width, uint32_t height);
		// 完成した資源と管理状態を交換する
		void Swap(DepthPyramidTexture& other) noexcept;

	};
}
