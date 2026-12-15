#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Identity/UUID.h>

// c++
#include <vector>

// directX
#include <d3d12.h>

namespace Engine {

	class ECSWorld;
	class FrameConstantBufferAllocator;
	struct RenderDrawContext;
	struct RenderItem;

	// シーンと描画レイヤーごとに2Dライトの転送先を共有する
	class Light2DDrawBindings {
	public:

		void BeginFrame();
		D3D12_GPU_VIRTUAL_ADDRESS GetAddress(const RenderDrawContext& context, const RenderItem& item,
			FrameConstantBufferAllocator& allocator);

	private:

		struct Entry {

			ECSWorld* world = nullptr;
			UUID scene{};
			UUID persistent{};
			uint32_t layerMask = 0;
			D3D12_GPU_VIRTUAL_ADDRESS address = 0;
		};

		std::vector<Entry> cache_;
	};
} // Engine
