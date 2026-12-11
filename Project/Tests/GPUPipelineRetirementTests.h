#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>

namespace Engine { class SRVDescriptor; }

namespace NEMTests {

	// Graphの生成VSとMSをGBuffer用PSへ接続する
	bool CheckShaderGraphMeshPipelines(ID3D12Device* device, Engine::GraphicsResourceRetirement& retirement);

	bool CheckMeshIndirectArguments(ID3D12Device* device, ID3D12CommandQueue* queue);
	bool CheckHiZSampleBounds(ID3D12Device* device, ID3D12CommandQueue* queue);
	bool CheckDepthPyramidMips(ID3D12Device* device, ID3D12CommandQueue* queue);

	// 消失時の待機中止と保持解除を確認する
	bool CheckFenceWaitAndRemoval();


	// Pipeline所有元を破棄した後のGPU実行を記録する
	bool RecordPipelineOwnerRetirement(ID3D12Device* device, ID3D12GraphicsCommandList6* commands,
		Engine::SRVDescriptor& descriptors, ComPtr<ID3D12Resource>& readback);
	bool RecordTexturePublication(ID3D12Device* device,
		ID3D12GraphicsCommandList6* commands, Engine::SRVDescriptor& descriptors, ComPtr<ID3D12Resource>& readback);
	bool RecordImGuiRetirement(ID3D12Device* device, ID3D12CommandQueue* queue,
		Engine::SRVDescriptor& descriptors, ComPtr<ID3D12CommandAllocator>& allocator,
		ComPtr<ID3D12GraphicsCommandList6>& commands, ComPtr<ID3D12Resource>& readback);
}
