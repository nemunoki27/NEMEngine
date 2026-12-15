#include "GPUPipelineRetirementTests.h"
#include "GPUFilterTestFixture.h"
#include "TestFixtures.h"
#include "ParticleGPUFixture.h"
#include "TestContracts.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/DxObject/Core/DxShaderCompiler.h>
#include <Engine/Core/Rendering/DxObject/Common/DxUtils.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Rendering/Raytracing/RaytracingSceneGeometryUtility.h>
#include <Externals/DirectX12/d3dx12.h>
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshResourceTypes.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphMaterialBuilder.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshBatchTypes.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/StructuredInstanceBuffer.h>
#include <Engine/Core/Rendering/Pipelines/Bind/RootBindingCommandHelper.h>

// c++
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>

bool NEMTests::TestDeformedMeshletBounds() {

	using namespace Engine;
	// 頂点位置を書き換えないGraphだけがCook後も元のBoundsを使える
	auto graph = CreateDefaultSurfaceShaderGraph("Meshlet bounds");
	graph.vertexOutputNode = Engine::UUID::New();
	ShaderGraphNode vertexOutput{};
	vertexOutput.id = graph.vertexOutputNode;
	vertexOutput.kind = ShaderGraphNodeKind::VertexOutput;
	graph.nodes.push_back(vertexOutput);
	ShaderGraphLink link{};
	link.id = Engine::UUID::New();
	link.outputNode = graph.nodes.front().id;
	link.inputNode = graph.vertexOutputNode;
	link.inputSlot = 1;
	graph.links.push_back(link);
	const AssetID graphID{1, 1};
	auto material = ShaderGraphMaterialBuilder::CreateMaterial(graph, graphID);
	material.shaderGraph = {};
	MaterialAsset loaded;
	if (!FromJson(ToJson(material), loaded) || !loaded.graphPreservesMeshPosition) return false;
	graph.links.back().inputSlot = 0;
	material = ShaderGraphMaterialBuilder::CreateMaterial(graph, graphID);
	material.shaderGraph = {};
	if (!FromJson(ToJson(material), loaded) || loaded.graphPreservesMeshPosition) return false;

	ParticleGPUFixture fixture;
	auto pipeline = fixture.MakePipeline("../../Mesh/Culling/deformedMeshletBounds.CS.hlsl");
	if (!pipeline) return false;
	auto* command = fixture.commands.GetCommandList();
	command->SetComputeRootSignature(pipeline->GetRootSignature());
	command->SetPipelineState(pipeline->GetComputePipeline());

	// 同じMeshの通常・Cloth・Skinningを別のInstanceに割り当てる
	std::array<MeshletBounds, 2> staticBounds{};
	staticBounds[0].center = Vector3(120, 11, -50);
	staticBounds[1].radius = 23.0f;
	std::array<MeshInstanceData, 3> instances{};
	instances[1].flags = kMeshInstanceFlagCloth;
	instances[2].flags = kMeshInstanceFlagSkinned;
	instances[2].skinnedVertexOffset = 3;
	std::array<MeshVertex, 6> vertices{};
	vertices[0].position = {-3, 0, -12, 1};
	vertices[1].position = {5, 4, -2, 1};
	vertices[2].position = {0, 5, 0, 1};
	vertices[3].position = {54, -4, 31, 1};
	vertices[4].position = {50, -8, 31, 1};
	vertices[5].position = {(std::numeric_limits<float>::quiet_NaN)(), 0, 0, 1};
	const std::array<MeshletDrawDesc, 2> draws{{{0, 2}, {2, 1}}};
	const std::array<uint32_t, 3> indices{1, 0, 2};
	const std::array<uint32_t, 4> constants{2, 1};
	const auto allocation = fixture.constants.AllocateAndUpload(fixture.retirement, fixture.device.Get(), constants);
	RootBindingCommand::SetComputeCBV(command, pipeline->FindBindingByName("BoundsConstants", ShaderBindingKind::CBV), allocation.gpuAddress);
	const auto bind = [&](const char* name, auto& buffer, const auto& values) {
		buffer.Init(fixture.device.Get(), &fixture.descriptors);
		buffer.Upload(std::span(values));
		RootBindingCommand::SetComputeSRV(command, pipeline->FindBindingByName(name, ShaderBindingKind::SRV),
			buffer.GetGPUAddress(), buffer.GetGPUHandle());
	};
	StructuredInstanceBuffer<MeshletDrawDesc> meshlets;
	StructuredInstanceBuffer<uint32_t> indexBuffer;
	StructuredInstanceBuffer<MeshInstanceData> instanceBuffer;
	StructuredInstanceBuffer<MeshVertex> vertexBuffer;
	StructuredInstanceBuffer<MeshletBounds> boundsBuffer;
	bind("gMeshlets", meshlets, draws);
	bind("gMeshletVertexIndices", indexBuffer, indices);
	bind("gMeshInstances", instanceBuffer, instances);
	bind("gDeformedVertices", vertexBuffer, vertices);
	bind("gStaticBounds", boundsBuffer, staticBounds);

	std::array<MeshletBounds, 6> result{};
	StructuredRWBuffer<MeshletBounds> output;
	output.Init(fixture.device.Get(), &fixture.descriptors);
	output.EnsureCapacity(static_cast<uint32_t>(result.size()));
	output.Transition(fixture.commands, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	RootBindingCommand::SetComputeUAV(command, pipeline->FindBindingByName("gDeformedBounds", ShaderBindingKind::UAV),
		output.GetGPUAddress(), output.GetUAVGPUHandle());
	command->Dispatch(1, 3, 2);
	output.Transition(fixture.commands, D3D12_RESOURCE_STATE_COPY_SOURCE);
	const auto bytes = fixture.ReadResource(output.GetResource(), sizeof(result));
	std::memcpy(result.data(), bytes.data(), sizeof(result));
	return std::memcmp(result.data(), staticBounds.data(), sizeof(staticBounds)) == 0 &&
		result[2].center == Vector3(1, 2, -7) && result[2].extents == Vector3(4, 2, 5) &&
		result[3].center == Vector3(0, 5, 0) && result[3].radius == 0.0f &&
		result[4].center == Vector3(52, -6, 31) && result[4].extents == Vector3(2, 2, 0) &&
		result[2].coneCutoff < 0.0f && result[4].coneCutoff < 0.0f && result[5].radius < 0.0f &&
		fixture.CheckMessages();
}

bool NEMTests::CheckDepthPyramidMips(ID3D12Device* device, ID3D12CommandQueue* queue) {

	const auto path = Engine::RuntimePaths::GetEngineAssetsRoot() / "Rendering/Builtin/Mesh/Culling/buildDepthPyramid.CS.hlsl";
	const auto reduce = [](const FilterTestTexture& source) {
		FilterTestTexture mip{(std::max)(1u, source.width / 2), (std::max)(1u, source.height / 2), DXGI_FORMAT_R32_FLOAT};
		mip.pixels.resize(size_t(mip.width) * mip.height, 1.0f);
		for (uint32_t y = 0; y < source.height; ++y) {
			for (uint32_t x = 0; x < source.width; ++x) {
				const auto dest = (std::min)(y / 2, mip.height - 1) * mip.width + (std::min)(x / 2, mip.width - 1);
				mip.pixels[dest] = (std::min)(mip.pixels[dest], source.pixels[y * source.width + x]);
			}
		}
		return mip;
	};
	constexpr std::array<uint32_t, 1> slots{0};
	const FilterTestLayout layout{.inputSlots = slots, .constantRegister = 0, .mipOutputs = true};
	FilterShaderCache cache;
	constexpr uint32_t sizes[][2]{{8, 8}, {3, 3}, {9, 9}, {17, 15}, {35, 17}, {39, 39}, {64, 32}, {1, 33}, {34, 1}, {1, 1}};
	for (const auto& size : sizes) {
		FilterTestTexture source{size[0], size[1], DXGI_FORMAT_R32_FLOAT};
		for (uint32_t y = 0; y < source.height; ++y) {
			for (uint32_t x = 0; x < source.width; ++x) {
				source.pixels.push_back(float(1u + ((x * 67u + y * 97u) % 251u)) / 256.0f);
			}
		}
		source.pixels.back() = 0.0f;
		bool copy = true;
		for (;;) {
			std::vector<FilterTestTexture> expected{copy ? source : reduce(source)};
			while (expected.size() < 4) {
				const auto& mip = expected.back();
				if (mip.width == 1 && mip.height == 1) break;
				if (expected.size() > 1 && ((mip.width > 1 && (mip.width & 1)) || (mip.height > 1 && (mip.height & 1)))) break;
				expected.push_back(reduce(mip));
			}
			const auto& first = expected.front();
			const std::array<uint32_t, 8> integers{source.width, source.height, first.width, first.height,
				uint32_t(copy), static_cast<uint32_t>(expected.size())};
			const auto constants = std::bit_cast<std::array<float, 8>>(integers);
			const std::vector<DXGI_FORMAT> formats(expected.size(), DXGI_FORMAT_R32_FLOAT);
			auto result = RunFilterShader(device, queue, path, first.width, first.height, std::span(&source, 1), formats, constants, nullptr, &layout, &cache);
			for (size_t i = 0; i < expected.size(); ++i) {
				if (result[i].pixels != expected[i].pixels) {
					std::cerr << "Hi-Z reduction mismatch " << source.width << 'x' << source.height << " mip " << i << '\n';
					return false;
				}
			}
			source = std::move(result.back());
			if (source.width == 1 && source.height == 1) break;
			copy = false;
		}
	}
	return true;
}

bool NEMTests::CheckHiZSampleBounds(ID3D12Device* device, ID3D12CommandQueue* queue) {

	using namespace Engine;
	struct Input {
		float rectangle[4];
		uint32_t width;
		uint32_t height;
		uint32_t mipCount;
		uint32_t padding = 0;
		Matrix4x4 transform = Matrix4x4::Identity();
		Vector4 cone = Vector4(0.0f, 0.0f, 1.0f, 1.0f);
		Vector4 cameraRadius = Vector4(0.0f, 0.0f, 10.0f, 1.0f);
	};
	static_assert(sizeof(Input) == 128);
	struct Output {
		std::array<uint32_t, 6> bounds;
		float scale;
		uint32_t coneVisible;
		uint32_t projectionCovered;
		uint32_t boxCovered;
	};
	static_assert(sizeof(Output) == 40);
	// 元pixelで範囲を指定し、ShaderにはUVで渡す
	std::array<Input, 5> inputs{{
		{ { 1.8f, 1.8f, 4.2f, 4.2f }, 64, 64, 7 },
		{ { 3.9f, 1.8f, 4.05f, 4.2f }, 65, 64, 7 },
		{ { 62.9f, 1.8f, 64.9f, 4.2f }, 65, 63, 7 },
		{ { 0.0f, 0.0f, 1.0f, 1.0f }, 1, 1, 1 },
		{ { 0.0f, 0.0f, 40.0f, 40.0f }, 64, 64, 3 }
	}};
	// pixelMin.xy、pixelMax.xy、Mip、四隅で覆えるか
	const std::array<std::array<uint32_t, 6>, 5> expected{{
		{ 0, 0, 1, 1, 2, 1 }, { 0, 0, 1, 1, 2, 1 }, { 15, 0, 15, 1, 2, 1 },
		{ 0, 0, 0, 0, 0, 1 }, { 0, 0, 10, 10, 2, 0 }
	}};
	// せん断・反転・退化・回転後の球も変換先を包む
	inputs[1].transform.m[0][1] = 1.0f;
	inputs[2].transform.m[0][0] = -2.0f;
	inputs[2].transform.m[1][1] = 3.0f;
	inputs[3].transform.m[0][0] = inputs[3].transform.m[1][1] = inputs[3].transform.m[2][2] = 0.0f;
	inputs[4].transform.m[0][0] = inputs[4].transform.m[1][1] = 0.0f;
	inputs[4].transform.m[0][1] = 2.0f;
	inputs[4].transform.m[1][0] = -3.0f;
	inputs[1].cameraRadius.z = -10.0f;
	// 反転面の中心は背向きでも、球内には正面向きの点が残る
	inputs[2].cameraRadius = Vector4(1.0f, 0.0f, 0.1f, 0.5f);
	inputs[3].cameraRadius.z = -0.5f;
	inputs[4].cone.w = 0.5f;
	inputs[4].cameraRadius.z = -10.0f;
	const std::array<uint32_t, 5> coneVisible{ 1, 0, 1, 1, 0 };
	const size_t outputSize = sizeof(Output) * inputs.size();
	std::array<float, 5> scales{};
	for (size_t index = 0; index < inputs.size(); ++index) {
		const auto& transform = inputs[index].transform;
		scales[index] = RaytracingSceneGeometryUtility::GetMatrixMaxScale(transform);
		// 単位球上の方向を変換し、CPUの半径が不足しないことを確かめる
		for (int latitude = 0; latitude <= 16; ++latitude) {
			for (int longitude = 0; longitude < 32; ++longitude) {
				const float theta = latitude * 3.14159265f / 16.0f;
				const float phi = longitude * 3.14159265f / 16.0f;
				const Vector3 point(std::sin(theta) * std::cos(phi), std::sin(theta) * std::sin(phi), std::cos(theta));
				if (Vector3::Transform(point, transform).Length() > scales[index] + 0.00001f) return false;
			}
		}
	}
	for (auto& input : inputs) {
		input.rectangle[0] /= input.width;
		input.rectangle[2] /= input.width;
		input.rectangle[1] /= input.height;
		input.rectangle[3] /= input.height;
	}
	TestDirectory directory("HiZBounds");
	const auto sourcePath = directory.GetPath() / "bounds.CS.hlsl";
	{
		// 製品と同じhelperを実GPUで実行する
		std::ofstream source(sourcePath, std::ios::binary);
		source << "#include \"" << Algorithm::PathToUTF8(
			RuntimePaths::GetEngineAssetsRoot() / "Rendering/Builtin/Common/CullingHelpers.hlsli") << "\"\n"
			"struct Input { float4 rectangle; uint2 size; uint mipCount; uint padding; row_major float4x4 transform;\n"
			" float4 cone; float4 cameraRadius; };\n"
			"StructuredBuffer<Input> gInput : register(t0);\n"
			"RWStructuredBuffer<uint> gOutput : register(u0);\n"
			"[numthreads(1,1,1)] void main(uint3 id : SV_DispatchThreadID) {\n"
			" Input value = gInput[id.x]; uint mip; uint2 lo, hi;\n"
			" bool covered = ResolveHiZSampleBounds(value.size, value.mipCount, value.rectangle.xy, value.rectangle.zw, mip, lo, hi);\n"
			" uint offset = id.x * 10; gOutput[offset] = lo.x; gOutput[offset + 1] = lo.y;\n"
			" gOutput[offset + 2] = hi.x; gOutput[offset + 3] = hi.y;\n"
			" gOutput[offset + 4] = mip; gOutput[offset + 5] = covered ? 1 : 0;\n"
			" gOutput[offset + 6] = asuint(GetMatrixMaxScale(value.transform));\n"
			" float3 camera = mul(float4(value.cameraRadius.xyz, 0), value.transform).xyz;\n"
			" gOutput[offset + 7] = IsTransformedNormalConeVisible(value.cone.xyz, value.cone.w,\n"
			" camera, value.cameraRadius.w, (float3x3)value.transform) ? 1 : 0;\n"
			// 画面端の球を包む立方体の投影範囲が欠けないか確認する
			" float4x4 view = (float4x4)0; view[0][0] = 1; view[1][1] = 1; view[2][2] = 1; view[3][3] = 1;\n"
			" float4x4 projection = (float4x4)0; projection[0][0] = 1; projection[1][1] = 1;\n"
			" projection[2][2] = -1.0 / 99.0; projection[2][3] = 1; projection[3][2] = 100.0 / 99.0;\n"
			" float3 center = float3((id.x < 3) ? 1.0 : -1.0, 2.0 + id.x, 10.0); center.x *= 5.0 + id.x;\n"
			" float2 uvMin, uvMax; float depth;\n"
			" bool projectionCovered = CalcSphereOcclusionProjection(projection, view, 1.0, float2(1,1),\n"
			" float2(64,64), float3(0,0,1), center, 1.0, uvMin, uvMax, depth);\n"
			" for (uint corner = 0; corner < 8; ++corner) {\n"
			" float3 pointValue = float3((corner & 1) != 0, (corner & 2) != 0, (corner & 4) != 0) * 2.0 - 1.0;\n"
			" float3 pointValueWorld = center + pointValue;\n"
			" float4 clip = mul(float4(pointValueWorld,1), projection);\n"
			" float2 uv = saturate(clip.xy / clip.w * float2(0.5,-0.5) + 0.5);\n"
			" projectionCovered = projectionCovered && all(uv >= uvMin - 0.00001) && all(uv <= uvMax + 0.00001) && clip.z / clip.w <= depth + 0.00001; }\n"
			" gOutput[offset + 8] = projectionCovered ? 1 : 0;\n"
			" float4x4 world = value.transform; world[3] = float4(center, 1);\n"
			" if (id.x == 4) { projection = view; projection[0][0] = projection[1][1] = 0.05; projection[2][2] = 0.02; }\n"
			" float3 extents = float3(0.7, 0.3, 0.5); float expansion = 0.15;\n"
			" bool boxCovered = ProjectOcclusionBox(0, extents, world, expansion, projection, uvMin, uvMax, depth);\n"
			" for (uint corner = 0; corner < 64; ++corner) {\n"
			" float3 local = float3((corner & 1) != 0, (corner & 2) != 0, (corner & 4) != 0) * 2 - 1;\n"
			" float3 pad = float3((corner & 8) != 0, (corner & 16) != 0, (corner & 32) != 0) * 2 - 1;\n"
			" float3 cornerWorld = mul(float4(local * extents, 1), world).xyz + pad * expansion;\n"
			" float4 clip = mul(float4(cornerWorld, 1), projection); float2 uv = clip.xy / clip.w * float2(0.5,-0.5) + 0.5;\n"
			" boxCovered = boxCovered && all(uv >= uvMin - 0.00001) && all(uv <= uvMax + 0.00001) && clip.z / clip.w <= depth + 0.00001; }\n"
			" gOutput[offset + 9] = boxCovered ? 1 : 0; }\n";
		if (!source) return false;
	}
	DxShaderCompiler compiler;
	compiler.Init();
	const auto shader = compiler.CompileShader(sourcePath.wstring(), L"cs_6_0", L"main", ShaderStage::CS);
	if (!shader.IsValid()) return false;
	CD3DX12_ROOT_PARAMETER parameters[2];
	parameters[0].InitAsShaderResourceView(0);
	parameters[1].InitAsUnorderedAccessView(0);
	const CD3DX12_ROOT_SIGNATURE_DESC rootDesc(2, parameters);
	ComPtr<ID3DBlob> signature, errors;
	ComPtr<ID3D12RootSignature> root;
	ComPtr<ID3D12PipelineState> pipeline;
	if (FAILED(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &errors)) ||
		FAILED(device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&root)))) return false;
	D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
	desc.pRootSignature = root.Get();
	desc.CS = { shader.GetBytecodePointer(), shader.GetBytecodeSize() };
	if (FAILED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline)))) return false;
	ComPtr<ID3D12Resource> input, output, readback;
	DxUtils::CreateUploadBufferResource(device, input, sizeof(inputs));
	DxUtils::CreateUavBufferResource(device, output, outputSize);
	DxUtils::CreateReadbackBufferResource(device, readback, outputSize);
	void* mapped = nullptr;
	const D3D12_RANGE empty{ 0, 0 };
	if (FAILED(input->Map(0, &empty, &mapped))) return false;
	std::memcpy(mapped, inputs.data(), sizeof(inputs));
	input->Unmap(0, nullptr);
	ComPtr<ID3D12CommandAllocator> allocator;
	ComPtr<ID3D12GraphicsCommandList> commands;
	ComPtr<ID3D12Fence> fence;
	if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) ||
		FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), pipeline.Get(), IID_PPV_ARGS(&commands))) ||
		FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) return false;
	const auto toWrite = CD3DX12_RESOURCE_BARRIER::Transition(output.Get(),
		D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	commands->ResourceBarrier(1, &toWrite);
	commands->SetComputeRootSignature(root.Get());
	commands->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress());
	commands->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
	commands->Dispatch(static_cast<uint32_t>(inputs.size()), 1, 1);
	const auto toRead = CD3DX12_RESOURCE_BARRIER::Transition(output.Get(),
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
	commands->ResourceBarrier(1, &toRead);
	commands->CopyBufferRegion(readback.Get(), 0, output.Get(), 0, outputSize);
	if (FAILED(commands->Close())) return false;
	ID3D12CommandList* lists[]{ commands.Get() };
	queue->ExecuteCommandLists(1, lists);
	if (FAILED(queue->Signal(fence.Get(), 1))) return false;
	HANDLE completed = CreateEvent(nullptr, FALSE, FALSE, nullptr);
	if (!completed) return false;
	const HRESULT wait = fence->SetEventOnCompletion(1, completed);
	const DWORD result = SUCCEEDED(wait) ? WaitForSingleObject(completed, 30000) : WAIT_FAILED;
	CloseHandle(completed);
	if (result != WAIT_OBJECT_0) return false;
	const D3D12_RANGE range{ 0, outputSize };
	if (FAILED(readback->Map(0, &range, &mapped))) return false;
	std::array<Output, 5> results{};
	std::memcpy(results.data(), mapped, outputSize);
	readback->Unmap(0, &empty);
	bool valid = true;
	for (size_t index = 0; index < results.size(); ++index) {
		const bool itemValid = results[index].bounds == expected[index] && results[index].coneVisible == coneVisible[index] &&
			results[index].projectionCovered == 1 && results[index].boxCovered == 1 && std::isfinite(results[index].scale) &&
			std::abs(results[index].scale - scales[index]) <= 0.00001f;
		if (!itemValid) {
			std::cerr << "Culling mismatch index=" << index << " bounds=";
			for (uint32_t value : results[index].bounds) std::cerr << value << ',';
			std::cerr << " scale=" << results[index].scale << " expectedScale=" << scales[index] <<
				" cone=" << results[index].coneVisible << " projection=" << results[index].projectionCovered << '\n';
		}
		valid &= itemValid;
	}
	if (!valid) std::cerr << "Culling bounds differ from the conservative CPU result\n";
	return valid;
}
