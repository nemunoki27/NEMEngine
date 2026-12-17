#include "MeshMaterialBuffers.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Backends/Common/BackendDrawCommon.h>
#include <Engine/Core/Rendering/DxObject/Descriptors/DxShaderResourceView.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterBufferBuilder.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Textures/TextureUploadService.h>
#include <Engine/Core/Rendering/Textures/RuntimeTextureResolver.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLookup.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>

Engine::MeshMaterialBuffers::SubMeshMaterialParamBuffer&
Engine::MeshMaterialBuffers::GetSubMeshMaterialParamBuffer(
	MaterialPassKind passKind, AssetID renderTextureTarget) {

	size_t index = static_cast<size_t>(passKind);
	if (kSubMeshMaterialPassBufferCount <= index) {
		index = static_cast<size_t>(MaterialPassKind::Invalid);
	}
	auto& buffer = subMeshParamBuffers_[index][renderTextureTarget];
	if (!buffer) {
		buffer = std::make_unique<SubMeshMaterialParamBuffer>();
	}
	return *buffer;
}

void Engine::MeshMaterialBuffers::ReleaseSubMeshMaterialParamBuffer(
	SubMeshMaterialParamBuffer& buffer, SRVDescriptor* srvDescriptor) {

	if (srvDescriptor) {
		for (uint32_t& index : buffer.srvIndices) {

			if (index != UINT32_MAX) {
				srvDescriptor->Retire(index, {});
				index = UINT32_MAX;
			}
		}
	}
	buffer.buffer.Release();
	buffer.handles = {};
	buffer.packedScratch.clear();
	buffer.textureStates.clear();
	buffer.textureOwnerships.clear();
	buffer.sourceGenerations.clear();
	buffer.packedSourceGeneration = 0;
	buffer.elementGenerations.clear();
	buffer.uploadedElements = {};
	buffer.layoutHash = 0;
	buffer.materialHash = 0;
	buffer.material = nullptr;
	buffer.dataGeneration = 1;
	buffer.uploadedGenerations = {};
	buffer.stride = 0;
	buffer.available = false;
	buffer.dirty = true;
}

void Engine::MeshMaterialBuffers::UploadSubMeshMaterialParams(const MaterialAsset* material,
	const MaterialParameterLayout& layout, const RenderDrawContext& drawContext, ID3D12Device* device, SRVDescriptor* srvDescriptor,
	std::span<const MaterialParameterSet> parameters, std::span<const uint64_t> generations,
	uint64_t parameterGeneration) {


	FrameProfiler::ScopedSample total(FrameProfiler::Category::MeshBatchUpload);
	// Materialの転送先を検証
	activeSubMeshParamBuffer_ = nullptr;
	if (!layout.IsValid() || parameters.empty() || !device || !srvDescriptor) {
		return;
	}
	srvDescriptor_ = srvDescriptor;
	frameRegistration_.Bind(srvDescriptor->GetRetirementQueue().GetFrameResources(), this,
		[](void* owner, uint32_t count) {
			auto& buffers = *static_cast<MeshMaterialBuffers*>(owner);
			for (auto& pass : buffers.subMeshParamBuffers_) {
				for (auto& [target, buffer] : pass) {
					for (uint32_t index = count; index < kGraphicsFrameContextCount; ++index) {
						if (buffer->srvIndices[index] != UINT32_MAX) {
							buffers.srvDescriptor_->Retire(buffer->srvIndices[index], {});
							buffer->srvIndices[index] = UINT32_MAX;
						}
						buffer->handles[index] = {};
						buffer->uploadedGenerations[index] = 0;
						std::vector<uint64_t>{}.swap(buffer->uploadedElements[index]);
					}
				}
			}
			buffers.ResetActive();
		});

	// 描画中の出力を参照するMaterialは別の転送先へ分ける
	const AssetID writingTexture = RuntimeTextureResolver::GetWritingRenderTexture();
	const bool referencesTarget = writingTexture &&
		((material && MaterialParameterLookup::ReferencesAsset(material->parameters, writingTexture)) ||
			std::any_of(parameters.begin(), parameters.end(), [&](const MaterialParameterSet& values) {
				return MaterialParameterLookup::ReferencesAsset(values, writingTexture);
			}));
	SubMeshMaterialParamBuffer& buffer =
		GetSubMeshMaterialParamBuffer(drawContext.passKind, referencesTarget ? writingTexture : AssetID{});
	buffer.available = false;

	using TextureState = SubMeshMaterialParamBuffer::TextureState;
	uint32_t ownershipElement = 0;

	// Textureの用途に合わせてGPU番号を解決
	const auto resolveTexture = [&](MaterialParameterSemantic semantic,
		const AssetID& id) {

		const MaterialParameterBufferBuilder::TextureResolveResult result =
			BackendDrawCommon::ResolveMaterialTextureIndex(drawContext, semantic, id);
		auto& state = buffer.textureStates[ownershipElement];
		if (!result.cacheable) state = TextureState::Pending;
		else if (id && state == TextureState::None) state = TextureState::Bound;
		if (result.ownership) buffer.textureOwnerships[ownershipElement].push_back(result.ownership);
		return result;
		};

	const MaterialParameterSet emptyMap{};
	const MaterialParameterSet& defaults =
		material ? material->parameters : emptyMap;

	// Shaderの要素配置に合わせて転送領域を準備
	const uint32_t stride = layout.GetSizeInBytes();
	const uint32_t elementCount = static_cast<uint32_t>(parameters.size());
	const uint64_t layoutHash = layout.GetContentHash();
	const uint64_t materialHash = material ?
		material->parameters.GetContentHash() : 0;
	const uint64_t textureRevision = BackendDrawCommon::GetMaterialTextureRevision(drawContext);
	const bool texturesChanged = buffer.textureRevision != textureRevision;
	const bool rebuildPacked = buffer.dirty || buffer.layoutHash != layoutHash ||
		buffer.materialHash != materialHash || buffer.material != material ||
		buffer.sourceGenerations.size() != elementCount;
	if (rebuildPacked || texturesChanged || buffer.pendingTextures || buffer.packedSourceGeneration != parameterGeneration) {
		FrameProfiler::ScopedSample build(FrameProfiler::Category::MeshMaterialBuild);
		if (rebuildPacked) {
			buffer.packedScratch.assign(static_cast<size_t>(stride) * elementCount, 0);
			buffer.sourceGenerations.assign(elementCount, 0);
			buffer.elementGenerations.resize(elementCount);
			buffer.textureOwnerships.clear();
			buffer.textureOwnerships.resize(elementCount);
			buffer.textureStates.resize(elementCount);
		}
		buffer.pendingTextures = false;
		const MaterialParameterBufferBuilder::TextureResolver resolver = resolveTexture;
		MaterialParameterSet scratch;
		std::array<uint8_t, 256> smallElement{};
		for (uint32_t i = 0; i < elementCount; ++i) {
			auto& state = buffer.textureStates[i];
			const bool retry = state == TextureState::Pending || (texturesChanged && state == TextureState::Bound);
			if (!rebuildPacked && !retry && buffer.sourceGenerations[i] == generations[i]) continue;
			state = TextureState::None;
			// 変更した要素の所有だけを差し替える
			ownershipElement = i;
			buffer.textureOwnerships[i].clear();
			const size_t offset = static_cast<size_t>(stride) * i;
			const std::span<uint8_t> destination(buffer.packedScratch.data() + offset, stride);
			const std::span<uint8_t> element = stride <= smallElement.size() && (!rebuildPacked || stride < 16) ?
				std::span<uint8_t>(smallElement).first((std::max)(stride, 16u)) : destination;
			const auto& values = material ? ResolveRendererParameters(*material, parameters[i], scratch) : parameters[i];
			MaterialParameterBufferBuilder::BuildElementInto(
				element, defaults, values, layout, resolver);
			buffer.pendingTextures |= state == TextureState::Pending;
			buffer.sourceGenerations[i] = generations[i];
			if (element.data() != destination.data()) {
				if (!rebuildPacked && !std::memcmp(destination.data(), element.data(), stride)) continue;
				std::memcpy(destination.data(), element.data(), stride);
			}
			buffer.elementGenerations[i] = ++buffer.dataGeneration;
		}
		buffer.layoutHash = layoutHash;
		buffer.materialHash = materialHash;
		buffer.textureRevision = textureRevision;
		buffer.material = material;
		buffer.dirty = false;
		buffer.packedSourceGeneration = parameterGeneration;
	}

	// Bufferの容量とSRVの要素幅を更新
	const uint32_t requiredBytes =
		static_cast<uint32_t>(buffer.packedScratch.size());
	const std::string resourceName =
		"gMeshSubMeshMaterialParameters[" +
		std::to_string(static_cast<uint32_t>(drawContext.passKind)) + "]";
	buffer.buffer.SetRetirementQueue(srvDescriptor->GetRetirementQueue());
	const bool reallocated = buffer.buffer.EnsureCapacity(
		device, requiredBytes, resourceName, 4096);
	if (reallocated || stride != buffer.stride ||
		buffer.srvIndices[0] == UINT32_MAX) {

		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = DXGI_FORMAT_UNKNOWN;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
		srvDesc.Buffer.FirstElement = 0;
		srvDesc.Buffer.NumElements = (std::max)(static_cast<uint32_t>(buffer.buffer.GetCapacity()) / stride, 1u);
		srvDesc.Buffer.StructureByteStride = stride;
		srvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
		for (uint32_t frameIndex = 0;
			frameIndex < kGraphicsFrameContextCount; ++frameIndex) {

			if (buffer.srvIndices[frameIndex] != UINT32_MAX) {
				srvDescriptor->Retire(buffer.srvIndices[frameIndex], {});
				buffer.srvIndices[frameIndex] = UINT32_MAX;
			}
			buffer.handles[frameIndex] = {};
			if (frameIndex >= GraphicsFrameState::GetActiveCount()) {
				continue;
			}
			srvDescriptor->CreateSRV(
				buffer.srvIndices[frameIndex],
				buffer.buffer.GetResource(frameIndex), srvDesc);
			buffer.handles[frameIndex] =
				srvDescriptor->GetGPUHandle(
					buffer.srvIndices[frameIndex]);
		}
		buffer.stride = stride;
		buffer.uploadedGenerations = {};
		buffer.uploadedElements = {};
	}

	const uint32_t frameIndex = GraphicsFrameState::GetCurrentIndex();
	if (!buffer.packedScratch.empty() &&
		buffer.uploadedGenerations[frameIndex] !=
			buffer.dataGeneration) {

		FrameProfiler::ScopedSample transfer(FrameProfiler::Category::MeshBufferTransfer);
		auto& uploaded = buffer.uploadedElements[frameIndex];
		uploaded.resize(elementCount, 0);
		uint32_t first = 0;
		while (first < elementCount) {
			if (uploaded[first] == buffer.elementGenerations[first]) { ++first; continue; }
			uint32_t end = first + 1;
			while (end < elementCount && uploaded[end] != buffer.elementGenerations[end]) { ++end; }
			const size_t offset = static_cast<size_t>(first) * stride;
			const size_t bytes = static_cast<size_t>(end - first) * stride;
			buffer.buffer.Write(buffer.packedScratch.data() + offset, bytes, offset);
			FrameProfiler::GetInstance().AddMeshTransferBytes(bytes);
			for (uint32_t i = first; i < end; ++i) { uploaded[i] = buffer.elementGenerations[i]; }
			first = end;
		}
		buffer.uploadedGenerations[frameIndex] =
			buffer.dataGeneration;
	}
	buffer.available = true;
	activeSubMeshParamBuffer_ = &buffer;
}

void Engine::MeshMaterialBuffers::Release(SRVDescriptor* srvDescriptor) {

	frameRegistration_.Reset();

	for (auto& passBuffers : subMeshParamBuffers_) {

		for (auto& [target, buffer] : passBuffers) {
			ReleaseSubMeshMaterialParamBuffer(*buffer, srvDescriptor);
		}
		passBuffers.clear();
	}
	activeSubMeshParamBuffer_ = nullptr;
}

D3D12_GPU_VIRTUAL_ADDRESS Engine::MeshMaterialBuffers::GetGPUAddress() const {

	return activeSubMeshParamBuffer_ ? activeSubMeshParamBuffer_->buffer.GetGPUAddress() : 0;
}

D3D12_GPU_DESCRIPTOR_HANDLE Engine::MeshMaterialBuffers::GetGPUHandle() const {

	return activeSubMeshParamBuffer_ ? activeSubMeshParamBuffer_->handles[GraphicsFrameState::GetCurrentIndex()] : D3D12_GPU_DESCRIPTOR_HANDLE{};
}

void Engine::MeshMaterialBuffers::Invalidate() {

	for (auto& passBuffers : subMeshParamBuffers_) {
		for (auto& [target, buffer] : passBuffers) {
			buffer->dirty = true;
		}
	}
}
