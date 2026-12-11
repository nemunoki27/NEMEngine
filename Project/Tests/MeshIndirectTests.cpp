#include "GPUPipelineRetirementTests.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/DxObject/Core/DxShaderCompiler.h>
#include <Engine/Core/Rendering/DxObject/Common/DxUtils.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshBatchResources.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Externals/DirectX12/d3dx12.h>
#include <array>
#include <cstring>
#include <iostream>
#include <vector>

bool NEMTests::CheckMeshIndirectArguments(ID3D12Device* device, ID3D12CommandQueue* queue) {

	using namespace Engine;
	constexpr uint32_t count = 513;
	constexpr uint32_t argsBytes = sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
	constexpr uint32_t instanceBytes = sizeof(MeshInstanceData) * count;
	constexpr uint32_t resultBytes = argsBytes + instanceBytes;
	DxShaderCompiler compiler;
	compiler.Init();
	const auto path = RuntimePaths::GetEngineAssetsRoot() / "Rendering/Builtin/Mesh/Culling/buildIndexedIndirectArgs.CS.hlsl";
	const auto shader = compiler.CompileShader(path.wstring(), L"cs_6_0", L"main", ShaderStage::CS);
	if (!shader.IsValid()) return false;

	// 製品と同じComputeへ既知のInstance配列を渡す
	CD3DX12_DESCRIPTOR_RANGE depthRange(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1);
	CD3DX12_DESCRIPTOR_RANGE previousDepthRange(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 2);
	CD3DX12_ROOT_PARAMETER parameters[13];
	parameters[0].InitAsConstantBufferView(1);
	parameters[1].InitAsConstantBufferView(2);
	parameters[2].InitAsShaderResourceView(0);
	parameters[3].InitAsShaderResourceView(3, 1);
	parameters[4].InitAsUnorderedAccessView(0);
	parameters[5].InitAsUnorderedAccessView(1);
	parameters[6].InitAsDescriptorTable(1, &depthRange);
	parameters[7].InitAsConstantBufferView(0);
	parameters[8].InitAsDescriptorTable(1, &previousDepthRange);
	parameters[9].InitAsShaderResourceView(0, 1);
	parameters[10].InitAsShaderResourceView(4, 1);
	parameters[11].InitAsShaderResourceView(5, 1);
	parameters[12].InitAsUnorderedAccessView(0, 31);
	const CD3DX12_ROOT_SIGNATURE_DESC rootDesc(_countof(parameters), parameters);
	ComPtr<ID3DBlob> signature, errors;
	ComPtr<ID3D12RootSignature> root;
	ComPtr<ID3D12PipelineState> pipeline;
	if (FAILED(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &errors)) ||
		FAILED(device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&root)))) return false;
	D3D12_COMPUTE_PIPELINE_STATE_DESC pipelineDesc{};
	pipelineDesc.pRootSignature = root.Get();
	pipelineDesc.CS = { shader.GetBytecodePointer(), shader.GetBytecodeSize() };
	if (FAILED(device->CreateComputePipelineState(&pipelineDesc, IID_PPV_ARGS(&pipeline)))) return false;

	ComPtr<ID3D12DescriptorHeap> heap;
	const D3D12_DESCRIPTOR_HEAP_DESC heapDesc{ D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 3, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
	if (FAILED(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap)))) return false;
	D3D12_SHADER_RESOURCE_VIEW_DESC nullDepth{};
	nullDepth.Format = DXGI_FORMAT_R32_FLOAT;
	nullDepth.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	nullDepth.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	nullDepth.Texture2D.MipLevels = 1;
	device->CreateShaderResourceView(nullptr, &nullDepth, heap->GetCPUDescriptorHandleForHeapStart());

	ComPtr<ID3D12Resource> input, draws, indices, subMeshes, visible, args, readback;
	DxUtils::CreateUploadBufferResource(device, input, instanceBytes);
	DxUtils::CreateUploadBufferResource(device, draws, 256);
	DxUtils::CreateUploadBufferResource(device, indices, 256);
	DxUtils::CreateUploadBufferResource(device, subMeshes, sizeof(MeshSubMeshShaderData));
	DxUtils::CreateUavBufferResource(device, visible, instanceBytes);
	struct TestCase { uint32_t phase, current, previous; float z, previousCameraX; bool expected; };
	constexpr TestCase cases[]{
		{1, 1, 0, 0.25f, 0, false}, // 壁に隠れる
		{1, 2, 0, 0.25f, 0, true},  // 開口部と重なる
		{1, 1, 0, 0.98f, 0, true},  // Nearを跨ぐ
		{2, 2, 1, 0.25f, 0, false}, // 前フレームで遮蔽
		{3, 2, 1, 0.25f, 0, true},  // 現フレームで露出
		{3, 1, 1, 0.25f, 0, false}, // 両フレームで遮蔽
		{2, 1, 1, 0.25f, 3, true},  // 前フレームの画面外
		{3, 1, 1, 0.25f, 3, false}  // 先行描画と重複しない
	};
	constexpr UINT clusterResultBytes = 4 + 28;
	constexpr size_t commandsBytes = resultBytes * 2 + _countof(cases) * clusterResultBytes;
	// 各分類につき境界1件。表示上限を超えた件数も計数する
	constexpr size_t diagnosticBytes = 32 + 4 * 24;
	constexpr size_t readbackBytes = commandsBytes + diagnosticBytes;
	ComPtr<ID3D12Resource> diagnostic, clearDiagnostic;
	DxUtils::CreateUavBufferResource(device, diagnostic, diagnosticBytes);
	DxUtils::CreateUploadBufferResource(device, clearDiagnostic, diagnosticBytes);
	DxUtils::CreateUavBufferResource(device, args, clusterResultBytes);
	DxUtils::CreateReadbackBufferResource(device, readback, readbackBytes);
	std::array<MeshInstanceData, count> instances{};
	for (uint32_t index = 0; index < count; ++index) {
		instances[index].worldMatrix.m[3][2] = 10.0f;
		instances[index].entityIndex = index;
		instances[index].subMeshDataOffset = index * 3;
	}
	auto upload = [](ID3D12Resource* resource, const void* data, size_t size) {
		void* mapped = nullptr;
		const D3D12_RANGE empty{ 0, 0 };
		if (FAILED(resource->Map(0, &empty, &mapped))) return false;
		std::memcpy(mapped, data, size);
		resource->Unmap(0, nullptr);
		return true;
	};
	MeshDrawConstants draw{};
	draw.instanceCount = count;
	draw.meshBoundsRadius = 1.0f;
	draw.meshIndexOffset = 9u;
	const MeshIndirectArgsConstants indexConstants{ .indexCount = 300u };
	if (!upload(indices.Get(), &indexConstants, sizeof(indexConstants))) return false;
	GraphicsResourceRetirement retirement;
	MeshBatchViewResources views;
	views.Init(retirement, device);
	std::array<D3D12_GPU_VIRTUAL_ADDRESS, 2> viewAddresses{};
	ResolvedRenderView cullingView{};
	cullingView.valid = cullingView.perspective.valid = true;
	for (uint32_t viewIndex = 0; viewIndex < 2; ++viewIndex) {
		ResolvedRenderView view{};
		view.width = view.height = 1000;
		view.valid = view.perspective.valid = true;
		// カリングCameraを固定したまま描画Cameraだけ離す
		view.perspective.matrices.viewMatrix.m[3][2] = viewIndex == 0 ? 0.0f : 1000.0f;
		view.perspective.cameraPos.z = viewIndex == 0 ? 0.0f : -1000.0f;
		views.UpdateView(view, &cullingView);
		viewAddresses[viewIndex] = views.GetViewGPUAddress(view.kind);
	}
	if (!upload(input.Get(), instances.data(), sizeof(instances)) || !upload(draws.Get(), &draw, sizeof(draw)) ||
		viewAddresses[0] == viewAddresses[1]) return false;
	ComPtr<ID3D12CommandAllocator> allocator;
	ComPtr<ID3D12GraphicsCommandList> commands;
	ComPtr<ID3D12Fence> fence;
	if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) ||
		FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), pipeline.Get(), IID_PPV_ARGS(&commands))) ||
		FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) return false;
	commands->SetComputeRootSignature(root.Get());
	ID3D12DescriptorHeap* heaps[]{ heap.Get() };
	commands->SetDescriptorHeaps(1, heaps);
	commands->SetComputeRootConstantBufferView(1, draws->GetGPUVirtualAddress());
	commands->SetComputeRootShaderResourceView(2, input->GetGPUVirtualAddress());
	commands->SetComputeRootShaderResourceView(3, subMeshes->GetGPUVirtualAddress());
	commands->SetComputeRootUnorderedAccessView(4, visible->GetGPUVirtualAddress());
	commands->SetComputeRootUnorderedAccessView(5, args->GetGPUVirtualAddress());
	commands->SetComputeRootDescriptorTable(6, heap->GetGPUDescriptorHandleForHeapStart());
	commands->SetComputeRootConstantBufferView(7, indices->GetGPUVirtualAddress());
	commands->SetComputeRootDescriptorTable(8, heap->GetGPUDescriptorHandleForHeapStart());
	commands->SetComputeRootShaderResourceView(9, input->GetGPUVirtualAddress());
	commands->SetComputeRootShaderResourceView(10, input->GetGPUVirtualAddress());
	commands->SetComputeRootShaderResourceView(11, input->GetGPUVirtualAddress());
	const std::array<std::byte, diagnosticBytes> zeros{};
	if (!upload(clearDiagnostic.Get(), zeros.data(), zeros.size())) return false;
	auto diagnosticBarrier = CD3DX12_RESOURCE_BARRIER::Transition(diagnostic.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
	commands->ResourceBarrier(1, &diagnosticBarrier);
	commands->CopyBufferRegion(diagnostic.Get(), 0, clearDiagnostic.Get(), 0, diagnosticBytes);
	diagnosticBarrier = CD3DX12_RESOURCE_BARRIER::Transition(diagnostic.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	commands->ResourceBarrier(1, &diagnosticBarrier);
	commands->SetComputeRootUnorderedAccessView(12, diagnostic->GetGPUVirtualAddress());
	for (uint32_t viewIndex = 0; viewIndex < 2; ++viewIndex) {
		const auto before = viewIndex == 0 ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_COPY_SOURCE;
		const D3D12_RESOURCE_BARRIER toWrite[]{
			CD3DX12_RESOURCE_BARRIER::Transition(args.Get(), before, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			CD3DX12_RESOURCE_BARRIER::Transition(visible.Get(), before, D3D12_RESOURCE_STATE_UNORDERED_ACCESS) };
		commands->ResourceBarrier(2, toWrite);
		commands->SetComputeRootConstantBufferView(0, viewAddresses[viewIndex]);
		commands->Dispatch(1, 1, 1);
		const D3D12_RESOURCE_BARRIER toRead[]{
			CD3DX12_RESOURCE_BARRIER::Transition(args.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE),
			CD3DX12_RESOURCE_BARRIER::Transition(visible.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE) };
		commands->ResourceBarrier(2, toRead);
		commands->CopyBufferRegion(readback.Get(), resultBytes * viewIndex, args.Get(), 0, argsBytes);
		commands->CopyBufferRegion(readback.Get(), resultBytes * viewIndex + argsBytes, visible.Get(), 0, instanceBytes);
	}
	// Hi-Zの実テクスチャと、描画に使うコマンド列を検査する
	const UINT increment = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	const auto depthHandle = [&](uint32_t i) { return CD3DX12_GPU_DESCRIPTOR_HANDLE(heap->GetGPUDescriptorHandleForHeapStart(), i, increment); };
	const auto textureDesc = CD3DX12_RESOURCE_DESC::Tex2D(DXGI_FORMAT_R32_FLOAT, 8, 8, 1, 1);
	const CD3DX12_HEAP_PROPERTIES defaultHeap(D3D12_HEAP_TYPE_DEFAULT);
	std::array<ComPtr<ID3D12Resource>, 2> textures, texUploads;
	for (uint32_t i = 0; i < textures.size(); ++i) {
		if (FAILED(device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &textureDesc,
			D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&textures[i])))) return false;
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
		UINT64 size = 0;
		device->GetCopyableFootprints(&textureDesc, 0, 1, 0, &layout, nullptr, nullptr, &size);
		std::vector<float> pixels((size + 3) / 4, 0.75f);
		if (i == 1) pixels[4 * layout.Footprint.RowPitch / 4 + 4] = 0;
		DxUtils::CreateUploadBufferResource(device, texUploads[i], size);
		if (!upload(texUploads[i].Get(), pixels.data(), static_cast<size_t>(size))) return false;
		const CD3DX12_TEXTURE_COPY_LOCATION source(texUploads[i].Get(), layout), destination(textures[i].Get(), 0);
		commands->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
		const auto readable = CD3DX12_RESOURCE_BARRIER::Transition(textures[i].Get(),
			D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		commands->ResourceBarrier(1, &readable);
		device->CreateShaderResourceView(textures[i].Get(), &nullDepth,
			CD3DX12_CPU_DESCRIPTOR_HANDLE(heap->GetCPUDescriptorHandleForHeapStart(), i + 1, increment));
	}
	ComPtr<ID3D12Resource> testInput, meshlet, clusterView, clusterDraw, clusterBounds, clusterArgs;
	DxUtils::CreateUploadBufferResource(device, testInput, sizeof(MeshInstanceData));
	DxUtils::CreateUploadBufferResource(device, meshlet, sizeof(MeshletDrawDesc));
	DxUtils::CreateUploadBufferResource(device, clusterView, sizeof(MeshViewConstants));
	DxUtils::CreateUploadBufferResource(device, clusterDraw, _countof(cases) * 256);
	DxUtils::CreateUploadBufferResource(device, clusterBounds, _countof(cases) * 256);
	DxUtils::CreateUploadBufferResource(device, clusterArgs, 512);
	const MeshInstanceData testInstance{};
	const MeshSubMeshShaderData subMesh{};
	const MeshletDrawDesc desc{ .primitiveOffset = 7, .primitiveCount = 3 };
	const MeshViewConstants identityView{};
	std::array<std::byte, 512> argData{};
	const MeshIndirectArgsConstants reset{ .clusterMode = 1 }, compact{ .clusterMode = 2, .candidateCount = 1 };
	std::memcpy(argData.data(), &reset, sizeof(reset));
	std::memcpy(argData.data() + 256, &compact, sizeof(compact));
	if (!upload(testInput.Get(), &testInstance, sizeof(testInstance)) || !upload(subMeshes.Get(), &subMesh, sizeof(subMesh)) ||
		!upload(meshlet.Get(), &desc, sizeof(desc)) || !upload(clusterView.Get(), &identityView, sizeof(identityView)) ||
		!upload(clusterArgs.Get(), argData.data(), argData.size())) return false;
	std::array<std::byte, _countof(cases) * 256> drawData{}, boundData{};
	const auto visibleToWrite = CD3DX12_RESOURCE_BARRIER::Transition(visible.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	commands->ResourceBarrier(1, &visibleToWrite);
	commands->SetComputeRootConstantBufferView(0, clusterView->GetGPUVirtualAddress());
	commands->SetComputeRootShaderResourceView(2, testInput->GetGPUVirtualAddress());
	commands->SetComputeRootShaderResourceView(9, meshlet->GetGPUVirtualAddress());
	for (size_t i = 0; i < _countof(cases); ++i) {
		const auto& test = cases[i];
		MeshletBounds box{};
		box.center.z = test.z;
		box.extents = Vector3::AnyInit(0.04f);
		box.radius = 0.07f;
		MeshDrawConstants culling{};
		culling.cullingEnabled = culling.meshletCount = culling.instanceCount = 1;
		culling.occlusionCullingEnabled = test.phase;
		culling.occlusionDiagnosticCount = 1;
		culling.previousOcclusionViewProjection = Matrix4x4::Identity();
		culling.previousOcclusionViewProjection.m[3][0] = test.previousCameraX;
		std::memcpy(drawData.data() + i * 256, &culling, sizeof(culling));
		std::memcpy(boundData.data() + i * 256, &box, sizeof(box));
		commands->SetComputeRootConstantBufferView(1, clusterDraw->GetGPUVirtualAddress() + i * 256);
		commands->SetComputeRootDescriptorTable(6, depthHandle(test.current));
		commands->SetComputeRootDescriptorTable(8, depthHandle(test.previous));
		commands->SetComputeRootShaderResourceView(10, clusterBounds->GetGPUVirtualAddress() + i * 256);
		const auto write = CD3DX12_RESOURCE_BARRIER::Transition(args.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		commands->ResourceBarrier(1, &write);
		commands->SetComputeRootConstantBufferView(7, clusterArgs->GetGPUVirtualAddress());
		commands->Dispatch(1, 1, 1);
		const auto barrier = CD3DX12_RESOURCE_BARRIER::UAV(args.Get());
		commands->ResourceBarrier(1, &barrier);
		commands->SetComputeRootConstantBufferView(7, clusterArgs->GetGPUVirtualAddress() + 256);
		commands->Dispatch(1, 1, 1);
		const auto read = CD3DX12_RESOURCE_BARRIER::Transition(args.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
		commands->ResourceBarrier(1, &read);
		commands->CopyBufferRegion(readback.Get(), resultBytes * 2 + i * clusterResultBytes, args.Get(), 0, clusterResultBytes);
	}
	// 同じInstanceの連続クラスタだけを連結し、穴とInstance境界を跨がない
	constexpr UINT runBytes = 4 + 8 * 28;
	ComPtr<ID3D12Resource> runInputs, runDraws, runDescs, runBounds, runConfig, runCommands, runReadback;
	const std::array<MeshInstanceData, 2> runInstances{};
	std::array<MeshletDrawDesc, 4> runClusters{};
	std::array<MeshletBounds, 4> runBoxes{};
	for (uint32_t i = 0; i < runClusters.size(); ++i) {
		runClusters[i].primitiveOffset = i * 2;
		runClusters[i].primitiveCount = 2;
		runBoxes[i].center = {i == 2 ? -0.5f : 0.0f, 0, 0.25f};
		runBoxes[i].extents = Vector3::AnyInit(0.04f);
		runBoxes[i].radius = 0.07f;
	}
	MeshDrawConstants runDraw{};
	runDraw.meshletCount = 4;
	runDraw.instanceCount = 2;
	runDraw.cullingEnabled = runDraw.occlusionCullingEnabled = 1;
	const MeshIndirectArgsConstants runConstants{.clusterMode = 2, .candidateCount = 8};
	auto uploadNew = [&](ComPtr<ID3D12Resource>& resource, const auto& value) {
		DxUtils::CreateUploadBufferResource(device, resource, sizeof(value));
		return upload(resource.Get(), &value, sizeof(value));
	};
	if (!uploadNew(runInputs, runInstances) || !uploadNew(runDraws, runDraw) || !uploadNew(runDescs, runClusters) ||
		!uploadNew(runBounds, runBoxes) || !uploadNew(runConfig, runConstants)) return false;
	DxUtils::CreateUavBufferResource(device, runCommands, runBytes);
	DxUtils::CreateReadbackBufferResource(device, runReadback, runBytes);
	auto runBarrier = CD3DX12_RESOURCE_BARRIER::Transition(runCommands.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	commands->ResourceBarrier(1, &runBarrier);
	commands->SetComputeRootConstantBufferView(1, runDraws->GetGPUVirtualAddress());
	commands->SetComputeRootShaderResourceView(2, runInputs->GetGPUVirtualAddress());
	commands->SetComputeRootUnorderedAccessView(5, runCommands->GetGPUVirtualAddress());
	commands->SetComputeRootDescriptorTable(6, depthHandle(2));
	commands->SetComputeRootConstantBufferView(7, runConfig->GetGPUVirtualAddress());
	commands->SetComputeRootShaderResourceView(9, runDescs->GetGPUVirtualAddress());
	commands->SetComputeRootShaderResourceView(10, runBounds->GetGPUVirtualAddress());
	commands->Dispatch(1, 1, 1);
	runBarrier = CD3DX12_RESOURCE_BARRIER::Transition(runCommands.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
	commands->ResourceBarrier(1, &runBarrier);
	commands->CopyBufferRegion(runReadback.Get(), 0, runCommands.Get(), 0, runBytes);
	diagnosticBarrier = CD3DX12_RESOURCE_BARRIER::Transition(diagnostic.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
	commands->ResourceBarrier(1, &diagnosticBarrier);
	commands->CopyBufferRegion(readback.Get(), commandsBytes, diagnostic.Get(), 0, diagnosticBytes);
	if (!upload(clusterDraw.Get(), drawData.data(), drawData.size()) || !upload(clusterBounds.Get(), boundData.data(), boundData.size()) ||
		FAILED(commands->Close())) return false;
	ID3D12CommandList* lists[]{ commands.Get() };
	queue->ExecuteCommandLists(1, lists);
	if (FAILED(queue->Signal(fence.Get(), 1))) return false;
	HANDLE completed = CreateEvent(nullptr, FALSE, FALSE, nullptr);
	if (!completed) return false;
	const HRESULT wait = fence->SetEventOnCompletion(1, completed);
	const DWORD result = SUCCEEDED(wait) ? WaitForSingleObject(completed, 30000) : WAIT_FAILED;
	CloseHandle(completed);
	if (result != WAIT_OBJECT_0) return false;

	// 数とInstanceの内容を順序に依存せず確認する
	void* mapped = nullptr;
	const D3D12_RANGE range{ 0, readbackBytes };
	if (FAILED(readback->Map(0, &range, &mapped))) return false;
	bool valid = true;
	for (uint32_t viewIndex = 0; viewIndex < 2; ++viewIndex) {
		const auto* bytes = static_cast<const std::byte*>(mapped) + resultBytes * viewIndex;
		const auto* output = reinterpret_cast<const D3D12_DRAW_INDEXED_ARGUMENTS*>(bytes);
		valid &= output->InstanceCount == count && output->IndexCountPerInstance == indexConstants.indexCount &&
			output->StartIndexLocation == draw.meshIndexOffset;
		std::array<bool, count> seen{};
		const auto* copied = reinterpret_cast<const MeshInstanceData*>(bytes + argsBytes);
		for (uint32_t index = 0; index < count; ++index) {
			const uint32_t id = copied[index].entityIndex;
			if (id >= count || seen[id]) { valid = false; continue; }
			seen[id] = true;
			valid &= std::memcmp(&copied[index], &instances[id], sizeof(MeshInstanceData)) == 0;
		}
	}
	for (size_t i = 0; i < _countof(cases); ++i) {
		const auto* command = reinterpret_cast<const uint32_t*>(static_cast<const std::byte*>(mapped) + resultBytes * 2 + i * clusterResultBytes);
		if (command[0] != static_cast<uint32_t>(cases[i].expected) ||
			(cases[i].expected && (command[1] != 0 || command[2] != (0x80000000u | 7u) ||
				command[3] != 9 || command[4] != 1 || command[5] != 21))) {
			std::cerr << "Indexed Hi-Z cluster mismatch, case " << i << " count " << command[0] << '\n';
			valid = false;
		}
	}
	const D3D12_RANGE empty{ 0, 0 };
	const auto* counters = reinterpret_cast<const uint32_t*>(static_cast<const std::byte*>(mapped) + commandsBytes);
	constexpr std::array<uint32_t, 4> expectedCounts{3, 1, 2, 0};
	for (size_t state = 0; state < expectedCounts.size(); ++state) {
		valid &= counters[state] == expectedCounts[state] && counters[4 + state] == expectedCounts[state] * desc.primitiveCount;
	}
	const auto* rescuedBounds = reinterpret_cast<const float*>(counters + 8) + 6;
	valid &= rescuedBounds[2] == 0.25f && rescuedBounds[3] == 0.04f;
	readback->Unmap(0, &empty);
	const D3D12_RANGE runRange{0, runBytes};
	if (FAILED(runReadback->Map(0, &runRange, &mapped))) return false;
	const auto* runs = static_cast<const uint32_t*>(mapped);
	std::array<uint32_t, 2> triangles{};
	valid &= runs[0] == 4;
	for (uint32_t slot = 0; slot < (std::min)(runs[0], 8u); ++slot) {
		const auto* command = runs + 1 + slot * 7;
		const uint32_t instance = command[0], first = command[4] / 3, countTris = command[2] / 3;
		if (instance >= triangles.size() || first >= 8 || countTris > 8 - first) { valid = false; continue; }
		valid &= command[1] == (0x80000000u | first) && command[3] == 1;
		const uint32_t bits = ((1u << countTris) - 1) << first;
		valid &= !(triangles[instance] & bits);
		triangles[instance] |= bits;
	}
	valid &= triangles[0] == 0xcf && triangles[1] == 0xcf;
	runReadback->Unmap(0, &empty);
	if (!valid) std::cerr << "Mesh indirect counts or instance data mismatch\n";
	return valid;
}
