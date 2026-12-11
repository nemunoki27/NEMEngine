#include "TestContracts.h"
#include "GPUCompatibilityTests.h"
#include "TestRunner.h"
#include "GPUPipelineRetirementTests.h"
#include "GPUAccelerationStructureTests.h"
#include "GPUBufferLifetimeTests.h"
#include "GPUMeshPublicationTests.h"
#include "GPUFBXDrawTests.h"
#include "GPURenderTextureBindingTests.h"
#include "GPUParticleShapeTests.h"
#include "GPUFontPublicationTests.h"
#include "GPUUploadReuseTests.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>
#include <Engine/Core/Rendering/Renderer/Views/RenderViewTypes.h>
#include <Engine/Core/Rendering/DxObject/Common/DxUtils.h>
#include <Engine/Core/Rendering/DxObject/Core/BufferUploadService.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/DefaultStructuredInstanceBuffer.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/StructuredInstanceBuffer.h>
#include <Engine/Core/Rendering/DxObject/Buffers/DxFrameMappedUploadBuffer.h>
#include <Engine/Core/Rendering/Raytracing/AccelerationStructure/BottomLevelAccelerationStructure.h>
#include <Engine/Core/Rendering/Raytracing/AccelerationStructure/TopLevelAccelerationStructure.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/MultiRenderTarget.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/DepthPyramidTexture.h>
#include <Engine/Core/Rendering/DxObject/Descriptors/DxRenderTargetView.h>
#include <Engine/Core/Rendering/DxObject/Descriptors/DxDepthStencilView.h>

// c++
#include <array>
#include <cstring>
#include <iostream>
#include <vector>
// directX
#include <dxgi1_6.h>
#include <d3d12sdklayers.h>

#pragma comment(lib, "dxgi.lib")

namespace {

	static_assert(!std::is_copy_constructible_v<Engine::DxFrameMappedUploadBuffer>);
	static_assert(!std::is_copy_constructible_v<Engine::BottomLevelAccelerationStructure>);
	static_assert(!std::is_copy_constructible_v<Engine::TopLevelAccelerationStructure>);
	static_assert(!std::is_copy_constructible_v<Engine::RenderTexture2D>);
	static_assert(!std::is_copy_constructible_v<Engine::DepthTexture2D>);
	static_assert(!std::is_copy_constructible_v<Engine::DepthPyramidTexture>);

	bool RecordViewOwnerRetirement(ID3D12Device* device, ID3D12GraphicsCommandList6* commands,
		Engine::RTVDescriptor& renderTargets, Engine::DSVDescriptor& depths,
		Engine::SRVDescriptor& descriptors, ComPtr<ID3D12Resource>& readback) {

		const uint32_t initialDescriptors = descriptors.GetUseDescriptorCount();
		DxUtils::CreateReadbackBufferResource(device, readback, 3072);
		Engine::MultiRenderTarget surface;
		Engine::DepthPyramidTexture pyramid;
		for (uint32_t generation = 0; generation < 3; ++generation) {
			Engine::MultiRenderTargetCreateDesc desc{};
			desc.width = 1u << generation;
			desc.height = 4;
			desc.colors.push_back({ .name = "ViewRetirement", .createUAV = true });
			desc.depth = Engine::DepthTextureCreateDesc{ .width = 4, .height = 4 };
			surface.Create(device, &renderTargets, &depths, &descriptors, desc);
			pyramid.Create(device, &descriptors, desc.width, desc.height);
			Engine::RenderTexture2D* color = surface.GetColorTexture(0);
			const float clearColor[]{ 1.0f, 0.0f, 0.0f, 1.0f };
			commands->ClearRenderTargetView(color->GetRenderTarget().rtvHandle, clearColor, 0, nullptr);
			commands->ClearDepthStencilView(surface.GetDepthTexture()->GetDSVCPUHandle(),
				D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
			D3D12_RESOURCE_BARRIER barrier{};
			barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
			barrier.Transition.pResource = color->GetResource();
			barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
			barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
			barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
			commands->ResourceBarrier(1, &barrier);
			D3D12_TEXTURE_COPY_LOCATION source{};
			source.pResource = color->GetResource();
			source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
			D3D12_TEXTURE_COPY_LOCATION destination{};
			destination.pResource = readback.Get();
			destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
			const D3D12_RESOURCE_DESC resourceDesc = color->GetResource()->GetDesc();
			device->GetCopyableFootprints(&resourceDesc, 0, 1, generation * 1024,
				&destination.PlacedFootprint, nullptr, nullptr, nullptr);
			commands->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
		}
		surface.Destroy();
		pyramid.Destroy();
		surface.Destroy();
		pyramid.Destroy();
		return renderTargets.GetUseDescriptorCount() == 3 && depths.GetUseDescriptorCount() == 3 &&
			descriptors.GetUseDescriptorCount() == initialDescriptors + 30;
	}


	bool CheckViewVertexCounts(ID3D12Device* device, ID3D12CommandQueue* queue) {

		ComPtr<ID3D12CommandAllocator> allocator;
		ComPtr<ID3D12GraphicsCommandList> commands;
		ComPtr<ID3D12Fence> fence;
		if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) ||
			FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&commands))) ||
			FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) return false;

		const D3D12_DRAW_INDEXED_ARGUMENTS indirect{ 6, 3, 0, 0, 0 };
		ComPtr<ID3D12Resource> arguments;
		DxUtils::CreateBufferResource(device, arguments, sizeof(indirect));
		void* data = nullptr;
		const D3D12_RANGE read{ 0, 0 };
		if (FAILED(arguments->Map(0, &read, &data))) return false;
		std::memcpy(data, &indirect, sizeof(indirect));
		arguments->Unmap(0, nullptr);

		Engine::GraphicsResourceRetirement retirement;
		auto& profiler = Engine::GPUFrameProfiler::GetInstance();
		const uint32_t index = Engine::GraphicsFrameState::GetCurrentIndex();
		Engine::GraphicsFrameState::BeginFrame(index);
		profiler.BeginFrame(device, queue, retirement);
		profiler.RequestVertexCounts();
		auto* game = profiler.GetVertexCounter(Engine::RenderViewKind::Game);
		auto* scene = profiler.GetVertexCounter(Engine::RenderViewKind::Scene);
		if (!game || !scene) {
			profiler.Finalize();
			return false;
		}
		game->Add(24, 2);
		scene->Add(UINT32_MAX, 2);
		// 読み戻しが複数ページになる場合もView間で混ざらない
		for (size_t draw = 0; draw < 1025; ++draw) {
			game->AddIndirect(commands.Get(), arguments.Get(), offsetof(D3D12_DRAW_INDEXED_ARGUMENTS, InstanceCount), 4);
		}
		profiler.Resolve(commands.Get());
		bool valid = SUCCEEDED(commands->Close());
		if (valid) {
			ID3D12CommandList* lists[]{ commands.Get() };
			queue->ExecuteCommandLists(1, lists);
			valid = SUCCEEDED(queue->Signal(fence.Get(), 1)) && SUCCEEDED(fence->SetEventOnCompletion(1, nullptr));
		}
		if (valid) {
			Engine::GraphicsFrameState::BeginFrame(index);
			profiler.BeginFrame(device, queue, retirement);
			valid = profiler.GetVertexCount(Engine::RenderViewKind::Game) == 48 + 1025 * 12 &&
				profiler.GetVertexCount(Engine::RenderViewKind::Scene) == uint64_t(UINT32_MAX) * 2;
		}
		profiler.Finalize();
		return valid;
	}

	bool CheckGraphicsFenceRetirement(ID3D12Device* device, ID3D12CommandQueue* queue) {

		ComPtr<ID3D12CommandAllocator> allocator;
		ComPtr<ID3D12GraphicsCommandList6> commands;
		ComPtr<ID3D12Fence> gate;
		ComPtr<ID3D12Fence> completed;
		if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) ||
			FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
				IID_PPV_ARGS(&commands))) || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))) ||
			FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&completed)))) return false;
		HANDLE completion = CreateEvent(nullptr, FALSE, FALSE, nullptr);
		if (!completion) return false;
		Engine::SRVDescriptor descriptors;
		descriptors.Init(device, { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE });
		Engine::GraphicsResourceRetirement retirement;
		descriptors.SetRetirementQueue(retirement);
		Engine::RTVDescriptor renderTargets;
		Engine::DSVDescriptor depths;
		renderTargets.Init(device, { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, D3D12_DESCRIPTOR_HEAP_FLAG_NONE });
		depths.Init(device, { D3D12_DESCRIPTOR_HEAP_TYPE_DSV, D3D12_DESCRIPTOR_HEAP_FLAG_NONE });
		renderTargets.SetRetirementQueue(retirement);
		depths.SetRetirementQueue(retirement);
		ComPtr<ID3D12Resource> readback;
		const std::array<uint32_t, 3> values{ 23, 29, 31 };
		DxUtils::CreateReadbackBufferResource(device, readback, sizeof(values));
		{
			Engine::StructuredInstanceBuffer<uint32_t> buffer;
			buffer.Init(device, &descriptors);
			buffer.Upload(std::span<const uint32_t>(values));
			// 後続の転送で先のCopy元が書き換わらないことを確認する
			for (size_t index = 0; index < values.size(); ++index) {
				buffer.Upload(std::span<const uint32_t>(&values[index], 1));
				commands->CopyBufferRegion(readback.Get(), index * sizeof(uint32_t), buffer.GetResource(), 0, sizeof(uint32_t));
			}
		}
		ComPtr<ID3D12Resource> staticReadback;
		if (!NEMTests::RecordStaticBufferRetirement(device, queue, commands.Get(), descriptors, staticReadback)) return false;
		const size_t structuredRetained = retirement.GetPendingCount();
		ComPtr<ID3D12Resource> frameReadback;
		DxUtils::CreateReadbackBufferResource(device, frameReadback, sizeof(values) * Engine::kGraphicsFrameContextCount);
		bool valid = true;
		for (uint32_t frameCount = 1; frameCount <= Engine::kGraphicsFrameContextCount; ++frameCount) {
			Engine::GraphicsFrameState::SetActiveCount(frameCount);
			Engine::GraphicsFrameState::BeginFrame(frameCount - 1);
			Engine::DxFrameMappedUploadBuffer source;
			source.SetRetirementQueue(retirement);
			valid &= source.EnsureCapacity(device, sizeof(values), "RetirementTest");
			valid &= !source.EnsureCapacity(device, sizeof(values), "RetirementTest");
			valid &= source.GetResource(frameCount - 1) != nullptr;
			if (frameCount < Engine::kGraphicsFrameContextCount) {
				valid &= source.GetResource(frameCount) == nullptr;
			}
			source.Write(nullptr, 0);
			source.Write(values.data(), sizeof(values));
			commands->CopyBufferRegion(frameReadback.Get(), sizeof(values) * (frameCount - 1),
				source.GetResource(), 0, sizeof(values));
			valid &= source.EnsureCapacity(device, 512, "RetirementTest");
			Engine::DxFrameMappedUploadBuffer moved(std::move(source));
			valid &= source.GetCapacity() == 0 && source.GetResource() == nullptr;
			source.SetRetirementQueue(retirement);
			source.EnsureCapacity(device, 256, "RetirementTestMoved");
			source = std::move(moved);
			valid &= moved.GetCapacity() == 0 && moved.GetResource() == nullptr;
			source.Release();
			source.Release();
		}
		valid &= retirement.GetPendingCount() == structuredRetained + 3 * (1 + 2);
		{
			// 稼働フレーム数だけ増えても既存の転送先を保つ
			Engine::GraphicsFrameState::SetActiveCount(1);
			Engine::GraphicsFrameState::BeginFrame(0);
			Engine::DxFrameMappedUploadBuffer source;
			source.SetRetirementQueue(retirement);
			valid &= source.EnsureCapacity(device, 64, "FrameCountTest");
			ID3D12Resource* first = source.GetResource(0);
			valid &= source.GetResource(1) == nullptr;
			Engine::GraphicsFrameState::SetActiveCount(2);
			Engine::GraphicsFrameState::BeginFrame(1);
			valid &= source.EnsureCapacity(device, 64, "FrameCountTest");
			valid &= source.GetResource(0) == first && source.GetResource(1) != nullptr;

		}
		ComPtr<ID3D12Resource> viewReadback;
		valid &= RecordViewOwnerRetirement(device, commands.Get(), renderTargets, depths, descriptors, viewReadback);
		ComPtr<ID3D12Resource> asReadback;
		valid &= NEMTests::RecordASOwnerRetirement(device, commands.Get(), retirement, asReadback);
		ComPtr<ID3D12Resource> pipelineReadback;
		ID3D12DescriptorHeap* heaps[]{ descriptors.GetDescriptorHeap() };
		commands->SetDescriptorHeaps(1, heaps);
		valid &= NEMTests::RecordPipelineOwnerRetirement(device, commands.Get(), descriptors, pipelineReadback);
		valid &= NEMTests::CheckShaderGraphMeshPipelines(device, retirement);
		const bool particlePipelines = NEMTests::CheckParticleShapePipelines(device, retirement);
		if (!particlePipelines) std::cerr << "Particle shape pipeline test failed\n";
		valid &= particlePipelines;
		const bool textureBindings = NEMTests::CheckRenderTextureBindings(device, retirement);
		if (!textureBindings) std::cerr << "RenderTexture binding cache test failed\n";
		valid &= textureBindings;
		// 同じframeの2Viewを記録し、提出前にProfilerを終了する
		auto& profiler = Engine::GPUFrameProfiler::GetInstance();
		const size_t beforeProfiler = retirement.GetPendingCount();
		for (const char* view : { "Game", "Scene" }) {
			profiler.BeginFrame(device, queue, retirement);
			profiler.BeginPass(commands.Get(), view);
			profiler.EndPass(commands.Get());
			profiler.Resolve(commands.Get());
		}
		profiler.Finalize();
		valid &= retirement.GetPendingCount() == beforeProfiler + 2 * Engine::kGraphicsFrameContextCount;
		ComPtr<ID3D12Resource> textureReadback;
		valid &= NEMTests::RecordTexturePublication(device, commands.Get(), descriptors, textureReadback);
		ComPtr<ID3D12Resource> meshReadback;
		const bool meshPublication =
			NEMTests::RecordMeshPublication(device, queue, commands.Get(), descriptors, meshReadback);
		if (!meshPublication) std::cerr << "Mesh publication test failed\n";
		valid &= meshPublication;
		ComPtr<ID3D12Resource> fbxReadback;
		const bool fbxDraw = NEMTests::RecordFBXDraw(device, queue, commands.Get(), descriptors, fbxReadback);
		if (!fbxDraw) std::cerr << "FBX GPU draw recording failed\n";
		valid &= fbxDraw;
		ComPtr<ID3D12Resource> guiReadback;
		ComPtr<ID3D12CommandAllocator> guiAllocator;
		ComPtr<ID3D12GraphicsCommandList6> guiCommands;
		valid &= NEMTests::RecordImGuiRetirement(
			device, queue, descriptors, guiAllocator, guiCommands, guiReadback);
		const uint32_t heldDescriptors = descriptors.GetUseDescriptorCount();
		const size_t pendingCount = retirement.GetPendingCount();
		commands->Close();
		// 描画実行を止めたままOwnerを破棄し、完了前の回収を試す
		valid &= SUCCEEDED(queue->Wait(gate.Get(), 1));
		ID3D12CommandList* lists[]{ commands.Get(), guiCommands.Get() };
		queue->ExecuteCommandLists(static_cast<UINT>(std::size(lists)), lists);
		valid &= SUCCEEDED(queue->Signal(completed.Get(), 1));
		retirement.Seal(1);
		retirement.Collect(completed->GetCompletedValue());
		valid &= retirement.GetPendingCount() == pendingCount && descriptors.GetUseDescriptorCount() == heldDescriptors && heldDescriptors >= 35 &&
			renderTargets.GetUseDescriptorCount() == 3 && depths.GetUseDescriptorCount() == 3;
		valid &= SUCCEEDED(gate->Signal(1));
		const HRESULT eventResult = completed->SetEventOnCompletion(1, completion);
		const DWORD waitResult = SUCCEEDED(eventResult) ? WaitForSingleObject(completion, 30000) : WAIT_FAILED;
		CloseHandle(completion);
		if (waitResult != WAIT_OBJECT_0) return false;
		void* mapped = nullptr;
		D3D12_RANGE readRange{ 0, sizeof(values) };
		if (FAILED(readback->Map(0, &readRange, &mapped))) return false;
		valid &= std::memcmp(mapped, values.data(), sizeof(values)) == 0;
		D3D12_RANGE writtenRange{ 0, 0 };
		readback->Unmap(0, &writtenRange);
		readRange.End = 24;
		if (FAILED(staticReadback->Map(0, &readRange, &mapped))) return false;
		const uint32_t expectedStatic[]{ 101, 103, 107, 109, 113, 127 };
		valid &= std::memcmp(mapped, expectedStatic, sizeof(expectedStatic)) == 0;
		staticReadback->Unmap(0, &writtenRange);
		if (asReadback) {
			readRange.End = 18 * sizeof(uint32_t);
			if (FAILED(asReadback->Map(0, &readRange, &mapped))) return false;
			const uint32_t expectedHits[]{ 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 1, 1, 1, 1, 0, 0, 1, 1 };
			valid &= std::memcmp(mapped, expectedHits, sizeof(expectedHits)) == 0;
			asReadback->Unmap(0, &writtenRange);
		}
		readRange.End = sizeof(values) * Engine::kGraphicsFrameContextCount;
		if (FAILED(frameReadback->Map(0, &readRange, &mapped))) return false;
		for (uint32_t frameIndex = 0; frameIndex < Engine::kGraphicsFrameContextCount; ++frameIndex) {
			valid &= std::memcmp(static_cast<std::byte*>(mapped) + sizeof(values) * frameIndex,
				values.data(), sizeof(values)) == 0;
		}
		frameReadback->Unmap(0, &writtenRange);
		readRange.End = 3072;
		if (FAILED(viewReadback->Map(0, &readRange, &mapped))) return false;
		const std::array<uint8_t, 4> expectedPixel{ 255, 0, 0, 255 };
		for (uint32_t generation = 0; generation < 3; ++generation) {
			for (uint32_t row = 0; row < 4; ++row) {
				for (uint32_t column = 0; column < (1u << generation); ++column) {
					valid &= std::memcmp(static_cast<std::byte*>(mapped) + generation * 1024 + row * 256 + column * 4,
						expectedPixel.data(), expectedPixel.size()) == 0;
				}
			}
		}
		viewReadback->Unmap(0, &writtenRange);
		readRange.End = sizeof(uint32_t) * 3;
		if (FAILED(pipelineReadback->Map(0, &readRange, &mapped))) return false;
		const std::array<uint32_t, 3> expectedConstants{ 73, 79, 83 };
		valid &= std::memcmp(mapped, expectedConstants.data(), sizeof(expectedConstants)) == 0;
		pipelineReadback->Unmap(0, &writtenRange);
		readRange.End = 1024;
		if (FAILED(textureReadback->Map(0, &readRange, &mapped))) return false;
		const std::array<uint8_t, 4> expectedBlue{ 0, 0, 255, 255 };
		valid &= std::memcmp(mapped, expectedPixel.data(), 4) == 0 &&
			std::memcmp(static_cast<std::byte*>(mapped) + 512, expectedBlue.data(), 4) == 0;
		textureReadback->Unmap(0, &writtenRange);
		readRange.End = sizeof(float) * 2;
		if (!meshReadback || FAILED(meshReadback->Map(0, &readRange, &mapped))) return false;
		const std::array<float, 2> expectedMeshHeights{ 5.0f, 7.0f };
		valid &= std::memcmp(mapped, expectedMeshHeights.data(), sizeof(expectedMeshHeights)) == 0;
		meshReadback->Unmap(0, &writtenRange);
		valid &= NEMTests::CheckFBXDraw(fbxReadback.Get());
		readRange.End = 8 * D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
		if (!guiReadback || FAILED(guiReadback->Map(0, &readRange, &mapped))) return false;
		const std::array<uint8_t, 4> expectedGUI{ 255, 255, 255, 255 };
		const bool guiValid = std::memcmp(static_cast<std::byte*>(mapped) +
			4 * D3D12_TEXTURE_DATA_PITCH_ALIGNMENT + 4 * 4, expectedGUI.data(), expectedGUI.size()) == 0;
		if (!guiValid) std::cerr << "ImGui texture sampling after backend shutdown failed\n";
		valid &= guiValid;
		guiReadback->Unmap(0, &writtenRange);
		retirement.Collect(completed->GetCompletedValue());
		return valid && retirement.GetPendingCount() == 0 && descriptors.GetUseDescriptorCount() == 0 &&
			renderTargets.GetUseDescriptorCount() == 0 && depths.GetUseDescriptorCount() == 0;
	}

	bool CheckOwnerRetirement(ID3D12Device* device, Engine::BufferUploadService& uploads) {

		Engine::SRVDescriptor descriptors;
		descriptors.Init(device, { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE });
		Engine::GraphicsResourceRetirement retirement;
		descriptors.SetRetirementQueue(retirement);
		bool valid = true;
		for (uint32_t frameCount = 1; frameCount <= Engine::kGraphicsFrameContextCount; ++frameCount) {
			Engine::GraphicsFrameState::SetActiveCount(frameCount);
			Engine::GraphicsFrameState::BeginFrame(0);
			{
				Engine::DefaultStructuredInstanceBuffer<uint32_t> defaultBuffer;
				Engine::StructuredInstanceBuffer<uint32_t> uploadBuffer;
				defaultBuffer.Init(device, &descriptors, &uploads);
				uploadBuffer.Init(device, &descriptors);
				defaultBuffer.UploadCurrentFrame({});
				valid &= descriptors.GetUseDescriptorCount() == frameCount;
				uploadBuffer.Upload(std::span<const uint32_t>{});
				for (uint32_t count : { 1u, 65u, 129u }) {
					const std::vector<uint32_t> values(count, count);
					defaultBuffer.MarkFullUpdate(count);
					defaultBuffer.UploadCurrentFrame(values);
					uploadBuffer.Upload(values);
				}
				defaultBuffer.Release();
				defaultBuffer.Release();
				uploadBuffer.Release();
				uploadBuffer.Release();
			}
			// Owner破棄後も未提出の候補はフレーム番号だけでは回収されない
			const size_t retained = retirement.GetPendingCount();
			valid &= retained > 0 && descriptors.GetUseDescriptorCount() == retained;
			Engine::GraphicsFrameState::BeginFrame(0);
			retirement.Collect(100);
			valid &= retirement.GetPendingCount() == retained;
			retirement.Seal(0);
			retirement.Collect(100);
			valid &= retirement.GetPendingCount() == retained;
			retirement.Seal(10);
			retirement.Collect(9);
			retirement.Collect(UINT64_MAX);
			valid &= descriptors.GetUseDescriptorCount() == retained;
			uploads.FlushAndWait();
			retirement.Collect(10);
			valid &= retirement.GetPendingCount() == 0 && descriptors.GetUseDescriptorCount() == 0;
		}
		{
			Engine::DefaultStructuredInstanceBuffer<uint32_t> buffer;
			buffer.Init(device, &descriptors, &uploads);
			for (uint32_t frameCount = 1; frameCount <= Engine::kGraphicsFrameContextCount; ++frameCount) {
				Engine::GraphicsFrameState::SetActiveCount(frameCount);
				Engine::GraphicsFrameState::BeginFrame(frameCount - 1);
				buffer.UploadCurrentFrame({});
				valid &= buffer.GetResource() != nullptr && descriptors.GetUseDescriptorCount() == frameCount;
			}
			buffer.Release();
			retirement.Seal(10);
			retirement.Collect(10);
			valid &= retirement.GetPendingCount() == 0 && descriptors.GetUseDescriptorCount() == 0;
		}
		// 複数提出の境界と回収後のスロット再利用を確認する
		const uint32_t first = descriptors.Allocate();
		descriptors.Retire(first, {});
		retirement.Seal(11);
		const uint32_t second = descriptors.Allocate();
		valid &= first != second;
		descriptors.Retire(second, {});
		retirement.Seal(12);
		retirement.Collect(11);
		valid &= !descriptors.IsAllocated(first) && descriptors.IsAllocated(second);
		const uint32_t reused = descriptors.Allocate();
		valid &= reused == first;
		descriptors.Free(reused);
		retirement.Collect(12);
		return valid && retirement.GetPendingCount() == 0;
	}

	bool CheckUploadOwnerLifetime(ID3D12Device* device, ID3D12CommandQueue* graphicsQueue,
		Engine::BufferUploadService& uploads) {

		ComPtr<ID3D12CommandAllocator> allocator;
		ComPtr<ID3D12GraphicsCommandList> commandList;
		ComPtr<ID3D12Fence> fence;
		if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) ||
			FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
				IID_PPV_ARGS(&commandList))) || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
			return false;
		}
		commandList->Close();
		bool valid = true;
		for (uint64_t pass = 1; pass <= 2; ++pass) {
			const std::array<uint32_t, 4> values{ 13, 17, 19, static_cast<uint32_t>(pass) };
			ComPtr<ID3D12Resource> destination;
			ComPtr<ID3D12Resource> readback;
			DxUtils::CreateDefaultBufferResource(device, destination, sizeof(values));
			DxUtils::CreateReadbackBufferResource(device, readback, sizeof(values));
			ID3D12Resource* borrowed = destination.Get();
			uploads.EnqueueBufferUpload(borrowed, std::as_bytes(std::span(values)), D3D12_RESOURCE_STATE_COPY_SOURCE);
			if (pass == 1) destination.Reset();
			uploads.SubmitBatch();
			if (pass == 2) destination.Reset();
			// 転送完了の回収前に描画キューで内容を読み戻す
			allocator->Reset();
			commandList->Reset(allocator.Get(), nullptr);
			commandList->CopyBufferRegion(readback.Get(), 0, borrowed, 0, sizeof(values));
			commandList->Close();
			ID3D12CommandList* lists[]{ commandList.Get() };
			graphicsQueue->ExecuteCommandLists(1, lists);
			graphicsQueue->Signal(fence.Get(), pass);
			HANDLE completion = CreateEvent(nullptr, FALSE, FALSE, nullptr);
			if (!completion) return false;
			const HRESULT eventResult = fence->SetEventOnCompletion(pass, completion);
			const DWORD waitResult = SUCCEEDED(eventResult) ? WaitForSingleObject(completion, 30000) : WAIT_FAILED;
			CloseHandle(completion);
			if (waitResult != WAIT_OBJECT_0) return false;
			void* mapped = nullptr;
			D3D12_RANGE readRange{ 0, sizeof(values) };
			if (FAILED(readback->Map(0, &readRange, &mapped))) return false;
			valid &= std::memcmp(mapped, values.data(), sizeof(values)) == 0;
			D3D12_RANGE writtenRange{ 0, 0 };
			readback->Unmap(0, &writtenRange);
			uploads.FlushAndWait();
		}
		return valid;
	}
}

// 指定したGPUで資源の回収と内容寿命を検証する
static bool RunGPURetirement(bool hardware, bool compatibleHardware) {

	ComPtr<ID3D12Debug1> debug;
	if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
		std::cerr << "D3D12 debug layer unavailable\n";
		return false;
	}
	debug->EnableDebugLayer();
	// 対応GPUではShaderのGPU検証も有効にする
	debug->SetEnableGPUBasedValidation(compatibleHardware ? FALSE : TRUE);
	ComPtr<IDXGIFactory4> factory;
	ComPtr<IDXGIAdapter> adapter;
	ComPtr<ID3D12Device> device;
	if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) return false;
	if (hardware) {
		for (UINT index = 0; ; ++index) {
			ComPtr<IDXGIAdapter1> candidate;
			if (FAILED(factory->EnumAdapters1(index, &candidate))) break;
			DXGI_ADAPTER_DESC1 description{};
			candidate->GetDesc1(&description);
			if (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
			ComPtr<ID3D12Device> candidateDevice;
			if (FAILED(D3D12CreateDevice(candidate.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&candidateDevice)))) continue;
			D3D12_FEATURE_DATA_D3D12_OPTIONS5 support{};
			candidateDevice->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &support, sizeof(support));
			D3D12_FEATURE_DATA_D3D12_OPTIONS7 meshSupport{};
			candidateDevice->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &meshSupport, sizeof(meshSupport));
			// 対応GPUと非対応GPUを別の実機検証として扱う
			if (compatibleHardware) {
				if (support.RaytracingTier != D3D12_RAYTRACING_TIER_NOT_SUPPORTED ||
					meshSupport.MeshShaderTier != D3D12_MESH_SHADER_TIER_NOT_SUPPORTED) { continue; }
			} else if (support.RaytracingTier == D3D12_RAYTRACING_TIER_NOT_SUPPORTED) { continue; }
			adapter = candidate;
			device = std::move(candidateDevice);
			break;
		}
		if (!device) {
			std::cerr << (compatibleHardware ? "Non-DXR/non-MS hardware adapter unavailable\n" :
				"DXR-capable hardware adapter unavailable\n");
			return false;
		}
	} else if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))) ||
		FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)))) {
		std::cerr << "D3D12 WARP unavailable\n";
		return false;
	}
	DXGI_ADAPTER_DESC adapterDesc{};
	adapter->GetDesc(&adapterDesc);
	std::cout << "GPU adapter: " << Engine::Algorithm::ConvertString(std::wstring(adapterDesc.Description)) << '\n';
	std::cout << "GPU based validation: " << (compatibleHardware ? "disabled" : "enabled") << std::endl;
	ComPtr<ID3D12InfoQueue> info;
	if (FAILED(device.As(&info))) return false;
	info->ClearStoredMessages();
	ComPtr<ID3D12CommandQueue> queue;
	D3D12_COMMAND_QUEUE_DESC queueDesc{};
	queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
	if (FAILED(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)))) return false;
	Engine::GraphicsResourceRetirement bufferRetirement;
	Engine::BufferUploadService uploads;
	uploads.Init(bufferRetirement, device.Get(), queue.Get());
	const uint32_t previousCount = Engine::GraphicsFrameState::GetActiveCount();
	const uint32_t previousIndex = Engine::GraphicsFrameState::GetCurrentIndex();
	bool valid = NEMTests::RunTest("CheckDescriptorCapacity", [&] { return NEMTests::CheckDescriptorCapacity(device.Get()); });
	valid &= NEMTests::RunTest("CheckBufferPublication", [&] { return NEMTests::CheckBufferPublication(device.Get()); });
	valid &= NEMTests::RunTest("CheckRenderTargetPublication", [&] { return NEMTests::CheckRenderTargetPublication(device.Get()); });
	valid &= NEMTests::RunTest("CheckRenderTexturePublication", [&] { return NEMTests::CheckRenderTexturePublication(device.Get()); });
	valid &= NEMTests::RunTest("CheckRenderTargetTransactions", [&] { return NEMTests::CheckRenderTargetTransactions(device.Get()); });
	valid &= NEMTests::RunTest("CheckRootSignaturePlanning", [&] { return NEMTests::CheckRootSignaturePlanning(device.Get()); });
	valid &= NEMTests::RunTest("CheckMaskCompositeResampling", [&] { return NEMTests::CheckMaskCompositeResampling(device.Get(), queue.Get()); });
	valid &= NEMTests::RunTest("CheckMeshIndirectArguments", [&] { return NEMTests::CheckMeshIndirectArguments(device.Get(), queue.Get()); });
	valid &= NEMTests::RunTest("CheckHiZSampleBounds", [&] { return NEMTests::CheckHiZSampleBounds(device.Get(), queue.Get()); });
	valid &= NEMTests::RunTest("CheckDepthPyramidMips", [&] { return NEMTests::CheckDepthPyramidMips(device.Get(), queue.Get()); });
	valid &= NEMTests::RunTest("CheckViewVertexCounts", [&] { return CheckViewVertexCounts(device.Get(), queue.Get()); });
	const bool graphicsValid = NEMTests::RunTest("CheckGraphicsFenceRetirement", [&] { return CheckGraphicsFenceRetirement(device.Get(), queue.Get()); });
	if (!graphicsValid) std::cerr << "Graphics owner retirement failed\n";
	valid &= graphicsValid;
	valid &= NEMTests::RunTest("CheckFontRenderPublication", [&] { return NEMTests::CheckFontRenderPublication(device.Get(), queue.Get()); });
	valid &= NEMTests::RunTest("CheckUploadOwnerLifetime", [&] { return CheckUploadOwnerLifetime(device.Get(), queue.Get(), uploads); });
	valid &= NEMTests::RunTest("CheckOwnerRetirement", [&] { return CheckOwnerRetirement(device.Get(), uploads); });
	valid &= NEMTests::RunTest("CheckDifferentialBufferUpdates", [&] { return NEMTests::CheckDifferentialBufferUpdates(device.Get(), queue.Get()); });
	Engine::GraphicsFrameState::SetActiveCount(2);
	valid &= NEMTests::RunTest("CheckUploadPageReuse", [&] { return NEMTests::CheckUploadPageReuse(device.Get(), queue.Get()); });
	valid &= NEMTests::RunTest("CheckSharedIndexLifetime", [&] { return NEMTests::CheckSharedIndexLifetime(device.Get(), queue.Get()); });
	valid &= NEMTests::RunTest("CheckAsyncUploadLifetime", [&] { return NEMTests::CheckAsyncUploadLifetime(device.Get(), queue.Get()); });
	valid &= NEMTests::RunTest("CheckBufferCacheRetirement", [&] { return NEMTests::CheckBufferCacheRetirement(device.Get(), queue.Get()); });
	Engine::GraphicsFrameState::SetActiveCount(previousCount);
	Engine::GraphicsFrameState::SetCurrentIndex(previousIndex);
	uploads.Finalize();
	for (UINT64 index = 0; index < info->GetNumStoredMessagesAllowedByRetrievalFilter(); ++index) {
		SIZE_T size = 0;
		info->GetMessage(index, nullptr, &size);
		std::vector<std::byte> storage(size);
		auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
		if (SUCCEEDED(info->GetMessage(index, message, &size)) && message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) {
			std::cerr << message->pDescription << '\n';
			valid = false;
		}
	}
	return NEMTests::RunTest("CheckFenceWaitAndRemoval", NEMTests::CheckFenceWaitAndRemoval) && valid;
}

bool NEMTests::TestGPURetirement(bool hardware) {

	return RunGPURetirement(hardware, false);
}

bool NEMTests::TestGPUCompatibility() {

	return RunGPURetirement(true, true);
}
