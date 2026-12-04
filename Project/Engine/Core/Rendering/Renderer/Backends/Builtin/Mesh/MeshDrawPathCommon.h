#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Backends/Common/BackendDrawCommon.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshRenderBackendTypes.h>
#include <Engine/Core/Rendering/Pipelines/Bind/GraphicsRootBinder.h>

namespace Engine {
	class ECSWorld;
	struct FoliageAsset;
	struct MeshRendererComponent;
	struct SubMeshMaterial;

	struct MeshSubMeshRenderState {

		AssetID material{};
		MaterialSurfaceMode surfaceMode = MaterialSurfaceMode::Opaque;
		bool surfaceModeOverridden = false;
	};
}

//============================================================================
//	MeshDrawPathCommon namespace
//	メッシュ描画パスで共通の処理
//============================================================================
namespace Engine::MeshDrawPathCommon {

	// 標準PBRの深度描画でAlphaClipが必ず通る保存値だけを判定する
	bool HasUnclippedDepth(const MaterialParameterSet& defaults, const MaterialParameterSet& overrides);
	// 標準Depthの描画状態を変えず位置専用Pipelineへ切り替えられるか
	bool CanUsePositionOnlyDepthPipeline(const PipelineVariantDesc& source, const PipelineVariantDesc& depth);

	// 描画とレイ判定で表面方式を揃える
	MeshSubMeshRenderState ResolveSubMeshRenderState(const MeshRendererComponent& renderer, const SubMeshMaterial& subMesh,
		const FoliageAsset* foliage = nullptr);

	const FoliageAsset* FindFoliageProfile(const AssetDatabase* database, AssetID foliage);
	const FoliageAsset* FindFoliageProfile(const AssetDatabase* database, const ECSWorld& world, Entity entity);
	bool UsesFoliageMaterial(const FoliageAsset* foliage, const MeshRendererComponent* renderer, const SubMeshMaterial& subMesh);
	MaterialParameterSet ResolveFoliageOverrides(const SubMeshMaterial& subMesh, const SubMeshMaterial* imported);

	// サブメッシュをMaterialと表面方式が同じ描画グループへ分類する
	void BuildSubMeshRenderGroups(
		const MeshRendererComponent& renderer,
		std::span<const SubMeshMaterial> subMeshes,
		std::vector<MeshSubMeshRenderState>& outGroups,
		std::vector<uint32_t>& outGroupIndices, const FoliageAsset* foliage = nullptr);

	// バッチ内で使用するメッシュアセットIDを解決
	AssetID ResolveBatchMesh(const RenderSceneBatch& batch, std::span<const RenderItem* const> items);
	// 形状とサブメッシュの描画範囲からバッチキーを作る
	uint64_t BuildMeshBatchKey(const MeshRenderPayload& payload, const ECSWorld& world, Entity entity);

	// サブメッシュのテクスチャアセットIDを解決(種別ごと)
	AssetID ResolveSubMeshBaseColorTextureAssetID(const MeshGPUResource& gpuMesh,
		std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex);
	AssetID ResolveSubMeshNormalTextureAssetID(const MeshGPUResource& gpuMesh,
		std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex);
	AssetID ResolveSubMeshMetallicRoughnessTextureAssetID(const MeshGPUResource& gpuMesh,
		std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex);
	AssetID ResolveSubMeshMetallicTextureAssetID(const MeshGPUResource& gpuMesh,
		std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex);
	AssetID ResolveSubMeshRoughnessTextureAssetID(const MeshGPUResource& gpuMesh,
		std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex);
	AssetID ResolveSubMeshDisplacementTextureAssetID(const MeshGPUResource& gpuMesh,
		std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex);
	AssetID ResolveSubMeshEmissiveTextureAssetID(const MeshGPUResource& gpuMesh,
		std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex);
	AssetID ResolveSubMeshOcclusionTextureAssetID(const MeshGPUResource& gpuMesh,
		std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex);
	AssetID ResolveSubMeshOpacityTextureAssetID(const MeshGPUResource& gpuMesh,
		std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex);
	AssetID ResolveSubMeshSpecularTextureAssetID(const MeshGPUResource& gpuMesh,
		std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex);

	// ベースカラーテクスチャが元々割り当てられていたか(解決可否は問わない)
	// 解決後AssetIDが空のとき、未割り当て(白)か割り当て済みだが未解決(エラー)かを区別するために使う
	bool WasSubMeshBaseColorTextureAssigned(const MeshGPUResource& gpuMesh,
		std::span<const SubMeshMaterial> subMeshes, uint32_t subMeshIndex);
} // Engine
