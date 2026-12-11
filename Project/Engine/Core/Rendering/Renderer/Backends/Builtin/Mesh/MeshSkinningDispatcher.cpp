#include "MeshSkinningDispatcher.h"

//============================================================================
//	include
//============================================================================
#include "MeshRenderBackendTypes.h"
#include "MeshBatchResources.h"
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Rendering/DxObject/Core/DxCommand.h>
#include <Engine/Core/Rendering/Pipelines/PipelineState.h>
#include <Engine/Core/Rendering/Pipelines/PipelineStateCache.h>
#include <Engine/Core/Rendering/Pipelines/Bind/RootBindingCommandHelper.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/Rendering/DxObject/Common/DxUtils.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>

// c++
#include <algorithm>
#include <cstdint>

//============================================================================
//	MeshSkinningDispatcher classMethods
//============================================================================
Engine::MeshSkinningDispatcher::MeshSkinningDispatcher() {

	boundsConstants_ = boundsBindings_.AddSlot("BoundsConstants", ShaderBindingKind::CBV);
	boundsDraws_ = boundsBindings_.AddSlot("gMeshlets", ShaderBindingKind::SRV);
	boundsIndices_ = boundsBindings_.AddSlot("gMeshletVertexIndices", ShaderBindingKind::SRV);
	boundsInstances_ = boundsBindings_.AddSlot("gMeshInstances", ShaderBindingKind::SRV);
	boundsVertices_ = boundsBindings_.AddSlot("gDeformedVertices", ShaderBindingKind::SRV);
	boundsStatic_ = boundsBindings_.AddSlot("gStaticBounds", ShaderBindingKind::SRV);
	boundsOutput_ = boundsBindings_.AddSlot("gDeformedBounds", ShaderBindingKind::UAV);

	skinConstCBVSlot_     = skinningBindCache_.AddSlot("SkinningConstants",      ShaderBindingKind::CBV);
	inputVtxSRVSlot_      = skinningBindCache_.AddSlot("gInputVertices",         ShaderBindingKind::SRV);
	vtxInflSRVSlot_       = skinningBindCache_.AddSlot("gVertexInfluences",      ShaderBindingKind::SRV);
	skinPaletteSRVSlot_   = skinningBindCache_.AddSlot("gSkinningPalette",       ShaderBindingKind::SRV);
	skinnedVtxUAVSlot_    = skinningBindCache_.AddSlot("gSkinnedVertices",       ShaderBindingKind::UAV);
	skinnedPkdVtxUAVSlot_ = skinningBindCache_.AddSlot("gSkinnedPackedVertices", ShaderBindingKind::UAV);
}

bool Engine::MeshSkinningDispatcher::Dispatch(const RenderDrawContext& context, const MeshPreparedBatch& prepared) {

	// スキニングしないメッシュの場合は何もしない
	if (!prepared.gpuMesh->isSkinned) {
		return false;
	}
	// 計算対象と出力先が揃っているか確認する
	if (prepared.resources->GetSkinnedInstanceCount() == 0||
		!prepared.resources->HasSkinningResources()) {
		return false;
	}

	GraphicsCore& graphicsCore = *context.graphicsCore;

	// スキニングに必要な入力が揃っていない場合は何もしない
	if (!prepared.gpuMesh->vertexSRV.buffer || !prepared.gpuMesh->skinInfluenceSRV.buffer) {
		return false;
	}

	// スキニングパイプラインアセットを読み込む
	if (!skinningPipeline_) {

		// ビルトインPipelineはパスではなく.meta GUIDで固定参照する
		skinningPipeline_ = BuiltinAssets::Pipelines::Skinning;
	}

	// スキニングパイプラインの取得
	const PipelineState* pipelineState = context.pipelineCache->GetORCreate(graphicsCore.GetDXObject(),
		*context.assetLibrary, skinningPipeline_, PipelineVariantKind::Compute, {}, DXGI_FORMAT_UNKNOWN);
	if (!pipelineState || !pipelineState->GetComputePipeline() || !pipelineState->GetRootSignature()) {
		return false;
	}
	// 同じポーズでもShaderを再生成したら再計算する
	if (prepared.resources->CanReuseSkinningOutput(pipelineState->GetUniqueID())) return true;

	const uint32_t dispatchX = DxUtils::RoundUp(prepared.gpuMesh->vertexCount, 256);
	const uint32_t dispatchY = prepared.resources->GetSkinnedInstanceCount();
	if (dispatchX == 0 || dispatchX > D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION ||
		dispatchY > D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION) return false;

	// 必須の接続が欠けたShaderでは計算を開始しない
	skinningBindCache_.Sync(*pipelineState);
	if (!skinningBindCache_.Has(skinConstCBVSlot_) || !skinningBindCache_.Has(inputVtxSRVSlot_) ||
		!skinningBindCache_.Has(vtxInflSRVSlot_) || !skinningBindCache_.Has(skinPaletteSRVSlot_) ||
		!skinningBindCache_.Has(skinnedVtxUAVSlot_) || !skinningBindCache_.Has(skinnedPkdVtxUAVSlot_)) return false;

	DxCommand* dxCommand = graphicsCore.GetDXObject().GetDxCommand();
	ID3D12GraphicsCommandList6* commandList = dxCommand->GetCommandList();

	// スキニング結果の出力先リソースを取得
	ID3D12Resource* output = prepared.resources->GetSkinnedVerticesResource();
	ID3D12Resource* packedOutput = prepared.resources->GetSkinnedPackedVerticesResource();
	if (!output || !packedOutput || !prepared.gpuMesh->vertexSRV.buffer->GetResource() ||
		!prepared.gpuMesh->skinInfluenceSRV.buffer->GetResource()) {
		return false;
	}
	prepared.resources->UploadSkinningInputs(*prepared.gpuMesh);
	if (prepared.resources->GetSkinningPaletteGPUAddress() == 0 ||
		prepared.resources->GetSkinningConstantsGPUAddress() == 0) return false;

	// UAV書き込みへ遷移
	dxCommand->TransitionBarriers(output, prepared.resources->GetSkinnedVertexState(),
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	prepared.resources->SetSkinnedVertexState(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	dxCommand->TransitionBarriers(packedOutput, prepared.resources->GetSkinnedPackedVertexState(),
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	prepared.resources->SetSkinnedPackedVertexState(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

	// パイプラインを設定
	commandList->SetComputeRootSignature(pipelineState->GetRootSignature());
	commandList->SetPipelineState(pipelineState->GetComputePipeline());

	// 検証済みの入力と両出力を接続する
	RootBindingCommand::SetComputeCBV(commandList, skinningBindCache_.Get(skinConstCBVSlot_),
		prepared.resources->GetSkinningConstantsGPUAddress());
	RootBindingCommand::SetComputeSRV(commandList, skinningBindCache_.Get(inputVtxSRVSlot_),
		prepared.gpuMesh->vertexSRV.buffer->GetResource()->GetGPUVirtualAddress(), prepared.gpuMesh->vertexSRV.srvGPUHandle);
	RootBindingCommand::SetComputeSRV(commandList, skinningBindCache_.Get(vtxInflSRVSlot_),
		prepared.gpuMesh->skinInfluenceSRV.buffer->GetResource()->GetGPUVirtualAddress(), prepared.gpuMesh->skinInfluenceSRV.srvGPUHandle);
	RootBindingCommand::SetComputeSRV(commandList, skinningBindCache_.Get(skinPaletteSRVSlot_),
		prepared.resources->GetSkinningPaletteGPUAddress(), {});
	RootBindingCommand::SetComputeUAV(commandList, skinningBindCache_.Get(skinnedVtxUAVSlot_),
		prepared.resources->GetSkinnedVerticesGPUAddress(), prepared.resources->GetSkinnedVerticesUAVHandle());
	RootBindingCommand::SetComputeUAV(commandList, skinningBindCache_.Get(skinnedPkdVtxUAVSlot_),
		prepared.resources->GetSkinnedPackedVerticesGPUAddress(), prepared.resources->GetSkinnedPackedVerticesUAVHandle());

	// スキニング処理をディスパッチ
	// Xは頂点数、Yはスキニング対象インスタンス数
	commandList->Dispatch(dispatchX, dispatchY, 1);
	FrameProfiler::GetInstance().AddSkinningDispatch(
		prepared.resources->GetSkinnedInstanceCount());

	// UAVバリアを挿入して、スキニング結果の書き込み完了を保証する
	dxCommand->UAVBarrier(output);
	dxCommand->UAVBarrier(packedOutput);

	D3D12_RESOURCE_STATES readState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE |
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

	// スキニング結果をシェーダーリソースとして使用できるように遷移
	dxCommand->TransitionBarriers(output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, readState);
	dxCommand->TransitionBarriers(packedOutput, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, readState);

	// スキニング結果のリソース状態を更新して、スキニング処理をディスパッチしたことをセットする
	prepared.resources->SetSkinnedVertexState(readState);
	prepared.resources->SetSkinnedPackedVertexState(readState);
	prepared.resources->MarkSkinningDispatched(pipelineState->GetUniqueID());
	return true;
}

bool Engine::MeshSkinningDispatcher::UpdateDeformedBounds(const RenderDrawContext& context, const MeshPreparedBatch& prepared) {

	auto& resources = *prepared.resources;
	const auto& mesh = *prepared.gpuMesh;
	if (!prepared.clothVertices && !resources.IsSkinningDispatched()) return false;
	const uint64_t count = static_cast<uint64_t>(mesh.meshletCount) * prepared.instanceCount;
	if (!count || count > UINT32_MAX || prepared.instanceCount > D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION ||
		!mesh.meshletDrawSRV.buffer || !mesh.meshletVertexIndexSRV.buffer || !mesh.meshletBoundsSRV.buffer) return false;

	auto& graphics = context.graphicsCore->GetDXObject();
	const auto* pipeline = context.pipelineCache->GetORCreate(graphics, *context.assetLibrary,
		BuiltinAssets::Pipelines::DeformedMeshletBounds, PipelineVariantKind::Compute, {}, DXGI_FORMAT_UNKNOWN);
	if (!pipeline || !pipeline->GetComputePipeline()) return false;
	auto* source = prepared.clothVertices ? prepared.clothVertices : resources.GetSkinnedVerticesResource();
	const auto revision = prepared.clothVertices ? prepared.clothRevision : resources.GetSkinningResultGeneration();
	if (resources.deformedSource_ == source && resources.deformedRevision_ == revision &&
		resources.deformedPipeline_ == pipeline->GetUniqueID()) return true;

	boundsBindings_.Sync(*pipeline);
	for (const auto slot : {boundsConstants_, boundsDraws_, boundsIndices_, boundsInstances_, boundsVertices_, boundsStatic_, boundsOutput_}) {
		if (!boundsBindings_.Has(slot)) return false;
	}
	const uint64_t serial = GraphicsFrameState::GetFrameSerial();
	if (boundsFrame_ != serial) {
		boundsAllocator_.BeginFrame();
		boundsFrame_ = serial;
	}
	struct Constants { uint32_t meshletCount, groupWidth, pad0, pad1; };
	// 大きなモデルではMeshlet番号をXとZに分ける
	const uint32_t width = (std::min)(mesh.meshletCount, static_cast<uint32_t>(D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION));
	const uint32_t depth = 1 + (mesh.meshletCount - 1) / width;
	if (depth > D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION) return false;
	const auto constants = boundsAllocator_.AllocateAndUpload(graphics.GetResourceRetirement(), graphics.GetDevice(),
		Constants{mesh.meshletCount, width, 0, 0});
	auto* dxCommand = graphics.GetDxCommand();
	auto* command = dxCommand->GetCommandList();
	auto& output = resources.deformedBounds_;
	output.EnsureCapacity(static_cast<uint32_t>(count));
	output.Transition(*dxCommand, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	command->SetComputeRootSignature(pipeline->GetRootSignature());
	command->SetPipelineState(pipeline->GetComputePipeline());
	RootBindingCommand::SetComputeCBV(command, boundsBindings_.Get(boundsConstants_), constants.gpuAddress);
	const auto bind = [&](auto slot, const auto& handle) {
		RootBindingCommand::SetComputeSRV(command, boundsBindings_.Get(slot), handle.buffer->GetResource()->GetGPUVirtualAddress(), handle.srvGPUHandle);
	};
	bind(boundsDraws_, mesh.meshletDrawSRV);
	bind(boundsIndices_, mesh.meshletVertexIndexSRV);
	bind(boundsStatic_, mesh.meshletBoundsSRV);
	RootBindingCommand::SetComputeSRV(command, boundsBindings_.Get(boundsInstances_),
		resources.meshData_.GetGPUAddress(), resources.meshData_.GetGPUHandle());
	const auto sourceHandle = prepared.clothVertices ?
		context.graphicsCore->GetSRVDescriptor().GetGPUHandle(prepared.clothVertexDescriptor) : resources.GetSkinnedVerticesSRVHandle();
	RootBindingCommand::SetComputeSRV(command, boundsBindings_.Get(boundsVertices_), source->GetGPUVirtualAddress(), sourceHandle);
	RootBindingCommand::SetComputeUAV(command, boundsBindings_.Get(boundsOutput_), output.GetGPUAddress(), output.GetUAVGPUHandle());
	command->Dispatch(width, prepared.instanceCount, depth);
	output.Transition(*dxCommand, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	resources.deformedSource_ = source;
	resources.deformedRevision_ = revision;
	resources.deformedPipeline_ = pipeline->GetUniqueID();
	return true;
}
