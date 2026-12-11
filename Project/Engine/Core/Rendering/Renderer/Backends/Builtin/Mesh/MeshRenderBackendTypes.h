#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Queues/RenderQueue.h>
#include <Engine/Core/Rendering/Renderer/Backends/Core/IRenderBackend.h>
#include <Engine/Core/Rendering/Pipelines/PipelineState.h>
#include <Engine/Core/Rendering/Assets/RenderPipelineAsset.h>
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshGPUResourceManager.h>
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshShaderSharedTypes.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/Foundation/Math/Color.h>

namespace Engine {

	// front
	class MeshBatchResources;
	struct MaterialAsset;

	//============================================================================
	//	MeshRenderBackendTypes class
	//============================================================================
	// メッシュ描画のために準備されたバッチ
	struct MeshPreparedBatch {

		// DrawBatch呼び出し中だけ有効なRenderQueue側の連続参照
		std::span<const RenderItem* const> items{};

		AssetID batchMesh{};
		// バッチが描画するサブメッシュ、UINT32_MAXは全体
		uint32_t subMeshIndex = kAllMeshSubMeshes;
		// 混在モデルの描画対象グループ、UINT32_MAXは全体
		uint32_t subMeshGroupIndex = UINT32_MAX;

		MeshBatchResources* resources = nullptr;
		const MeshGPUResource* gpuMesh = nullptr;
		ID3D12Resource* clothVertices = nullptr;
		uint32_t clothVertexDescriptor = UINT32_MAX;
		uint64_t clothRevision = 0;
		bool useDeformedBounds = false;
		bool preservePrimitiveOrder = false;
		bool boundsKnown = true;
		float maxDisplacement = 0.0f;

		const PipelineVariantDesc* variant = nullptr;
		const PipelineState* pipelineState = nullptr;
		// 解決済みマテリアル、reflection駆動のMaterialParametersバインドに使う
		const MaterialAsset* material = nullptr;

		uint32_t instanceCount = 0;
		bool normalConeAllowed = false;
	};
	// メッシュ描画のセットアップのためのコンテキスト
	struct MeshPathSetupContext {

		ID3D12GraphicsCommandList6* commandList = nullptr;
		const RenderDrawContext* drawContext = nullptr;
		const MeshPreparedBatch* prepared = nullptr;
	};
	// メッシュ描画の実行のためのコンテキスト
	struct MeshPathDrawContext {

		GraphicsCore* graphicsCore = nullptr;
		ID3D12GraphicsCommandList6* commandList = nullptr;
		const RenderDrawContext* drawContext = nullptr;
		const MeshPreparedBatch* prepared = nullptr;

	};
}
