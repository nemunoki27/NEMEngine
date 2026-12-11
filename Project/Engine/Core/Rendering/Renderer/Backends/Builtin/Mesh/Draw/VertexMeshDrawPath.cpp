#include "VertexMeshDrawPath.h"
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/DxObject/Core/DxCommand.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshBatchResources.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshDrawPathCommon.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/DepthPyramidTexture.h>
#include <Engine/Core/Rendering/DxObject/Buffers/RenderBufferRegistry.h>
#include <Engine/Core/Rendering/Pipelines/Bind/RootBindingCommandHelper.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Foundation/Diagnostics/Assert.h>

//============================================================================
//	VertexMeshDrawPath classMethods
//============================================================================
Engine::VertexMeshDrawPath::VertexMeshDrawPath() {
	diagnosticsUAVSlot_ = indirectArgsBindCache_.AddSlot("gOcclusionDiagnostics", ShaderBindingKind::UAV);

	// IndirectArgs生成Compute用スロットを初期化時に登録する
	indirectArgsCBVSlot_     = indirectArgsBindCache_.AddSlot("IndirectArgsConstants",  ShaderBindingKind::CBV);
	iaViewCBVSlot_           = indirectArgsBindCache_.AddSlot("ViewConstants",           ShaderBindingKind::CBV);
	iaDrawCBVSlot_           = indirectArgsBindCache_.AddSlot("MeshDrawConstants",       ShaderBindingKind::CBV);
	iaMeshInstSRVSlot_       = indirectArgsBindCache_.AddSlot("gMeshInstances",          ShaderBindingKind::SRV);
	iaSubMeshSRVSlot_        = indirectArgsBindCache_.AddSlot("gSubMeshes",              ShaderBindingKind::SRV);
	occlusionDepthSRVSlot_   = indirectArgsBindCache_.AddSlot("gOcclusionDepthPyramid", ShaderBindingKind::SRV);
	previousDepthSRVSlot_    = indirectArgsBindCache_.AddSlot("gPreviousOcclusionDepthPyramid", ShaderBindingKind::SRV);
	clusterDescSlot_         = indirectArgsBindCache_.AddSlot("gMeshlets", ShaderBindingKind::SRV);
	clusterBoundsSlot_       = indirectArgsBindCache_.AddSlot("gMeshletBounds", ShaderBindingKind::SRV);
	orderedBoundsSlot_       = indirectArgsBindCache_.AddSlot("gOrderedClusters", ShaderBindingKind::SRV);
	visibleInstUAVSlot_      = indirectArgsBindCache_.AddSlot("gVisibleMeshInstances",   ShaderBindingKind::UAV);
	idxIndirectArgsUAVSlot_  = indirectArgsBindCache_.AddSlot("gIndexedIndirectArgs",    ShaderBindingKind::UAV);

	// Draw時:カリング済みインスタンス配列をgMeshInstancesとして再バインドする
	drawMeshInstSRVSlot_ = drawBindCache_.AddSlot("gMeshInstances", ShaderBindingKind::SRV);
}

bool Engine::VertexMeshDrawPath::Supports(const PipelineVariantDesc& variant) const {

	return variant.kind == PipelineVariantKind::GraphicsVertex ||
		variant.kind == PipelineVariantKind::GraphicsGeometry;
}

void Engine::VertexMeshDrawPath::EnsureCommandSignature(ID3D12Device* device) {

	if (commandSignature_) {
		return;
	}

	// 1コマンドでDrawIndexedInstanced相当の引数だけを読む
	D3D12_INDIRECT_ARGUMENT_DESC argumentDesc{};
	argumentDesc.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;

	D3D12_COMMAND_SIGNATURE_DESC signatureDesc{};
	signatureDesc.ByteStride = sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
	signatureDesc.NumArgumentDescs = 1;
	signatureDesc.pArgumentDescs = &argumentDesc;

	HRESULT hr = device->CreateCommandSignature(&signatureDesc, nullptr, IID_PPV_ARGS(&commandSignature_));
	Assert::Call(SUCCEEDED(hr), "描画用CommandSignatureの作成に失敗しました");
}

void Engine::VertexMeshDrawPath::Setup(const MeshPathSetupContext& context) {

	const auto& prepared = *context.prepared;

	context.commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context.commandList->IASetIndexBuffer(&prepared.gpuMesh->indexBuffer.GetIndexBufferView());
}

void Engine::VertexMeshDrawPath::Draw(const MeshPathDrawContext& context) {

	const auto& prepared = *context.prepared;

	ID3D12PipelineState* graphicsPipeline =
		prepared.pipelineState->GetGraphicsPipeline(
			prepared.items.front()->blendMode);
	context.commandList->SetPipelineState(graphicsPipeline);

	// Pickingはクリック時だけ全インスタンスを直接描画する
	// Indirectカリング用バッファを介さず元のEntity IDをそのままPSへ渡す
	if (context.drawContext->passKind ==
		MaterialPassKind::EditorPicking) {

		const bool singleSubMesh = prepared.subMeshIndex != kAllMeshSubMeshes;
		context.commandList->DrawIndexedInstanced(
			singleSubMesh ? prepared.gpuMesh->subMeshes[prepared.subMeshIndex].indexCount : prepared.gpuMesh->indexCount,
			prepared.instanceCount,
			singleSubMesh ? prepared.gpuMesh->subMeshes[prepared.subMeshIndex].indexOffset : 0u, 0, 0);
		return;
	}

	EnsureCommandSignature(context.graphicsCore->GetDXObject().GetDevice());
	// Index数は固定、Instance数や可視インスタンス配列はComputeで決定する
	const uint32_t indexCount =
		prepared.subMeshIndex != kAllMeshSubMeshes ?
		prepared.gpuMesh->subMeshes[prepared.subMeshIndex].indexCount :
		prepared.gpuMesh->indexCount;
	const bool single = prepared.subMeshIndex != kAllMeshSubMeshes;
	const auto& mesh = *prepared.gpuMesh;
	const uint32_t clusters = single ? mesh.subMeshes[prepared.subMeshIndex].meshletCount : mesh.meshletCount;
	const uint64_t total = uint64_t(clusters) * prepared.instanceCount;
	const auto pass = context.drawContext->passKind;
	const bool hasDepth = context.drawContext->occlusionPhase != 0 ||
		(pass != MaterialPassKind::ZPrepass && context.drawContext->occlusionDepthPyramidReady);
	const auto& features = context.drawContext->runtimeFeatures;
	const bool cullClusters = features.useFrustumCulling || features.useContributionCulling || features.useNormalConeCulling ||
		(features.useOcclusionCulling && (hasDepth || context.drawContext->occlusionDiagnosticCount));
	const bool eligible = (pass == MaterialPassKind::ZPrepass || pass == MaterialPassKind::Masked ||
		pass == MaterialPassKind::Draw || pass == MaterialPassKind::Transparent) &&
		cullClusters && clusters && total <= UINT32_MAX &&
		mesh.clusterIndexBuffer.IsCreatedResource() && prepared.variant->kind == PipelineVariantKind::GraphicsVertex;
	auto* clusterSignature = eligible ? prepared.pipelineState->GetIndexedClusterSignature(context.graphicsCore->GetDXObject().GetDevice()) : nullptr;
	if (clusterSignature) {
		const bool ordered = pass == MaterialPassKind::Transparent || prepared.preservePrimitiveOrder;
		const auto& indices = ordered ? mesh.indexBuffer : mesh.clusterIndexBuffer;
		context.commandList->IASetIndexBuffer(&indices.GetIndexBufferView());
		// 大量のInstanceも同じ引数領域を使い回す
		constexpr uint32_t kChunkSize = 65536;
		const uint32_t capacity = (std::min)(static_cast<uint32_t>(total), kChunkSize);
		prepared.resources->EnsureIndexedIndirectCapacity(4 + capacity * PipelineState::kIndexedClusterStride);
		for (uint64_t first = 0; first < total; first += kChunkSize) {
			const auto count = static_cast<uint32_t>((std::min)(total - first, uint64_t(kChunkSize)));
			const MeshIndirectArgsConstants constants{indexCount, ordered ? 3u : 2u, static_cast<uint32_t>(first), count};
			if (!BuildIndexedIndirectArgs(context, constants)) return;
			context.commandList->SetPipelineState(graphicsPipeline);
			auto* buffer = prepared.resources->GetIndexedIndirectArgsResource();
			context.commandList->ExecuteIndirect(clusterSignature, count, buffer, 4, ordered ? nullptr : buffer, 0);
		}
		if (auto* counter = context.drawContext->vertexCounter)
			counter->Add(prepared.resources->CountDrawVertices(mesh, prepared.subMeshIndex, prepared.subMeshGroupIndex));
		return;
	}
	MeshIndirectArgsConstants fallback{indexCount};
	if (single) {
		const auto& sub = mesh.subMeshes[prepared.subMeshIndex];
		fallback.firstCandidate = prepared.subMeshIndex;
		fallback.subMeshBoundsCenter = sub.boundsCenter;
		fallback.subMeshBoundsRadius = sub.boundsRadius;
	}
	if (!BuildIndexedIndirectArgs(context, fallback)) {
		return;
	}

	// Indirect引数生成でCompute PSOへ切り替わるため描画前にGraphics PSOへ戻す
	context.commandList->SetPipelineState(graphicsPipeline);

	// カリング済みインスタンス配列をgMeshInstancesとして読む
	drawBindCache_.Sync(*prepared.pipelineState);
	if (!drawBindCache_.Has(drawMeshInstSRVSlot_)) {
		return;
	}

	const RootBindingLocation* instanceBinding =
		drawBindCache_.Get(drawMeshInstSRVSlot_);
	Assert::Call(
		instanceBinding->parameterType ==
			D3D12_ROOT_PARAMETER_TYPE_SRV,
		"描画対象InstanceのSRVはRootDescriptorである必要があります");
	if (instanceBinding->parameterType !=
		D3D12_ROOT_PARAMETER_TYPE_SRV) {
		return;
	}

	RootBindingCommand::SetGraphicsSRV(context.commandList, instanceBinding,
		prepared.resources->GetVisibleInstanceMeshGPUAddress());
	context.commandList->ExecuteIndirect(commandSignature_.Get(), 1,
		prepared.resources->GetIndexedIndirectArgsResource(), 0, nullptr, 0);
	if (auto* counter = context.drawContext->vertexCounter) {
		counter->Add(prepared.resources->CountDrawVertices(*prepared.gpuMesh, prepared.subMeshIndex, prepared.subMeshGroupIndex));
	}
}

bool Engine::VertexMeshDrawPath::BuildIndexedIndirectArgs(const MeshPathDrawContext& context, const MeshIndirectArgsConstants& constants) {

	const RenderDrawContext& drawContext = *context.drawContext;
	const MeshPreparedBatch& prepared = *context.prepared;
	if (!drawContext.assetDatabase || !drawContext.assetLibrary || !drawContext.pipelineCache) {
		return false;
	}

	if (!indirectArgsPipeline_) {

		// ビルトインPipelineはパスではなく.meta GUIDで固定参照する
		indirectArgsPipeline_ = BuiltinAssets::Pipelines::BuildIndexedIndirectArgs;
	}

	const PipelineState* pipelineState = drawContext.pipelineCache->GetORCreate(
		context.graphicsCore->GetDXObject(), *drawContext.assetLibrary,
		indirectArgsPipeline_, PipelineVariantKind::Compute, {}, DXGI_FORMAT_UNKNOWN);
	if (!pipelineState) {
		return false;
	}

	DxCommand* dxCommand = context.graphicsCore->GetDXObject().GetDxCommand();
	ID3D12Resource* indirectArgs = prepared.resources->GetIndexedIndirectArgsResource();
	ID3D12Resource* visibleInstances = prepared.resources->GetVisibleInstanceMeshResource();
	// ComputeがIndirectArgsと可視インスタンス配列を書き込める状態にする
	dxCommand->TransitionBarriers(indirectArgs, prepared.resources->GetIndexedIndirectArgsState(),
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	prepared.resources->SetIndexedIndirectArgsState(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	dxCommand->TransitionBarriers(visibleInstances, prepared.resources->GetVisibleInstanceMeshState(),
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	prepared.resources->SetVisibleInstanceMeshState(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

	context.commandList->SetComputeRootSignature(pipelineState->GetRootSignature());
	context.commandList->SetPipelineState(pipelineState->GetComputePipeline());

	// 固定Draw情報、ビュー、カリング設定、入力インスタンスをComputeへ渡す
	indirectArgsBindCache_.Sync(*pipelineState);
	prepared.resources->UpdateIndexedIndirectArgsConstants(constants);
	if (indirectArgsBindCache_.Has(diagnosticsUAVSlot_)) {
		auto address = drawContext.occlusionDiagnosticAddress;
		if (!address) address = GPUFrameProfiler::GetInstance().GetOcclusionDiagnostics().GetIdleAddress(
			context.graphicsCore->GetDXObject().GetDevice());
		RootBindingCommand::SetComputeUAV(context.commandList, indirectArgsBindCache_.Get(diagnosticsUAVSlot_), address, {});
	}
	if (indirectArgsBindCache_.Has(indirectArgsCBVSlot_)) {
		RootBindingCommand::SetComputeCBV(context.commandList, indirectArgsBindCache_.Get(indirectArgsCBVSlot_),
			prepared.resources->GetIndirectArgsConstantsGPUAddress());
	}
	if (indirectArgsBindCache_.Has(iaViewCBVSlot_)) {
		RootBindingCommand::SetComputeCBV(context.commandList, indirectArgsBindCache_.Get(iaViewCBVSlot_),
			prepared.resources->GetViewGPUAddress(drawContext.view->kind));
	}
	if (indirectArgsBindCache_.Has(iaDrawCBVSlot_)) {
		RootBindingCommand::SetComputeCBV(context.commandList, indirectArgsBindCache_.Get(iaDrawCBVSlot_),
			prepared.resources->GetDrawGPUAddress());
	}
	if (indirectArgsBindCache_.Has(iaMeshInstSRVSlot_) && prepared.resources->GetInstanceMeshGPUAddress() != 0) {
		RootBindingCommand::SetComputeSRV(context.commandList, indirectArgsBindCache_.Get(iaMeshInstSRVSlot_),
			prepared.resources->GetInstanceMeshGPUAddress(), {});
	}
	if (indirectArgsBindCache_.Has(iaSubMeshSRVSlot_) && prepared.resources->GetSubMeshGPUAddress() != 0) {
		RootBindingCommand::SetComputeSRV(context.commandList, indirectArgsBindCache_.Get(iaSubMeshSRVSlot_),
			prepared.resources->GetSubMeshGPUAddress(), {});
	}
	const auto& mesh = *prepared.gpuMesh;
	const auto bindMeshBuffer = [&](auto slot, const auto& handle) {
		if (indirectArgsBindCache_.Has(slot)) {
			auto address = handle.buffer ? handle.buffer->GetResource()->GetGPUVirtualAddress() : prepared.resources->GetInstanceMeshGPUAddress();
			RootBindingCommand::SetComputeSRV(context.commandList, indirectArgsBindCache_.Get(slot), address, handle.srvGPUHandle);
		}
	};
	bindMeshBuffer(clusterDescSlot_, mesh.meshletDrawSRV);
	bindMeshBuffer(orderedBoundsSlot_, mesh.orderedClusterSRV);
	if (prepared.useDeformedBounds && indirectArgsBindCache_.Has(clusterBoundsSlot_)) {
		RootBindingCommand::SetComputeSRV(context.commandList, indirectArgsBindCache_.Get(clusterBoundsSlot_),
			prepared.resources->GetDeformedBoundsResource()->GetGPUVirtualAddress(), prepared.resources->GetDeformedBoundsSRVHandle());
	} else bindMeshBuffer(clusterBoundsSlot_, mesh.meshletBoundsSRV);
	if (indirectArgsBindCache_.Has(previousDepthSRVSlot_)) {
		const auto* history = drawContext.bufferRegistry ? drawContext.bufferRegistry->Find("gPreviousOcclusionDepthPyramid") : nullptr;
		const auto* fallback = context.graphicsCore->GetBuiltinTextureLibrary().GetWhiteTexture();
		const auto handle = history && history->srvGPUHandle.ptr ? history->srvGPUHandle :
			(fallback ? fallback->gpuHandle : D3D12_GPU_DESCRIPTOR_HANDLE{});
		if (!handle.ptr) return false;
		RootBindingCommand::SetComputeSRV(context.commandList, indirectArgsBindCache_.Get(previousDepthSRVSlot_), 0, handle);
	}
	if (indirectArgsBindCache_.Has(occlusionDepthSRVSlot_) &&
		drawContext.bufferRegistry) {

		const RegisteredRenderBuffer* depthPyramid =
			drawContext.bufferRegistry->Find(
				std::string(DepthPyramidTexture::kBindingName));
		if (depthPyramid && depthPyramid->srvGPUHandle.ptr != 0) {
			RootBindingCommand::SetComputeSRV(
				context.commandList,
				indirectArgsBindCache_.Get(
					occlusionDepthSRVSlot_),
				0, depthPyramid->srvGPUHandle);
		} else {
			const GPUTextureResource* fallback =
				context.graphicsCore->GetBuiltinTextureLibrary()
				.GetWhiteTexture();
			if (fallback) {
				RootBindingCommand::SetComputeSRV(
					context.commandList,
					indirectArgsBindCache_.Get(
						occlusionDepthSRVSlot_),
					0, fallback->gpuHandle);
			}
		}
	} else if (indirectArgsBindCache_.Has(
		occlusionDepthSRVSlot_)) {

		const GPUTextureResource* fallback =
			context.graphicsCore->GetBuiltinTextureLibrary()
			.GetWhiteTexture();
		if (fallback) {
			RootBindingCommand::SetComputeSRV(
				context.commandList,
				indirectArgsBindCache_.Get(
					occlusionDepthSRVSlot_),
				0, fallback->gpuHandle);
		}
	}
	if (indirectArgsBindCache_.Has(visibleInstUAVSlot_)) {
		RootBindingCommand::SetComputeUAV(context.commandList, indirectArgsBindCache_.Get(visibleInstUAVSlot_),
			prepared.resources->GetVisibleInstanceMeshGPUAddress(),
			prepared.resources->GetVisibleInstanceMeshUAVHandle());
	}
	if (indirectArgsBindCache_.Has(idxIndirectArgsUAVSlot_) && prepared.resources->GetIndexedIndirectArgsGPUAddress() != 0) {
		RootBindingCommand::SetComputeUAV(context.commandList, indirectArgsBindCache_.Get(idxIndirectArgsUAVSlot_),
			prepared.resources->GetIndexedIndirectArgsGPUAddress(), {});
	}
	if (constants.clusterMode == 2 && constants.candidateCount > 256) {
		MeshIndirectArgsConstants reset = constants;
		reset.clusterMode = 1;
		const auto address = prepared.resources->GetIndirectArgsConstantsGPUAddress();
		prepared.resources->UpdateIndexedIndirectArgsConstants(reset);
		RootBindingCommand::SetComputeCBV(context.commandList, indirectArgsBindCache_.Get(indirectArgsCBVSlot_),
			prepared.resources->GetIndirectArgsConstantsGPUAddress());
		context.commandList->Dispatch(1, 1, 1);
		dxCommand->UAVBarrier(indirectArgs);
		RootBindingCommand::SetComputeCBV(context.commandList, indirectArgsBindCache_.Get(indirectArgsCBVSlot_), address);
	}
	context.commandList->Dispatch(constants.clusterMode ? DxUtils::RoundUp(constants.candidateCount, 256) : 1, 1, 1);

	// 書き込み完了後、IndirectArgsはExecuteIndirect用、可視インスタンスはSRV用へ戻す
	dxCommand->UAVBarrier(indirectArgs);
	dxCommand->TransitionBarriers(indirectArgs, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
		D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
	prepared.resources->SetIndexedIndirectArgsState(D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
	if (constants.clusterMode) return true;
	dxCommand->UAVBarrier(visibleInstances);
	D3D12_RESOURCE_STATES visibleReadState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE |
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	dxCommand->TransitionBarriers(visibleInstances, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, visibleReadState);
	prepared.resources->SetVisibleInstanceMeshState(visibleReadState);
	return true;
}
