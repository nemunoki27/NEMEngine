#include "MeshGPUBuilder.h"
#include "MeshUploadPreparation.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>

#include <algorithm>
#include <cmath>
#include <span>

namespace {

	// テクスチャアセットIDをパスから解決する、見つからない場合はインポートする
	Engine::AssetID ResolveTextureAssetIDFromPath(Engine::AssetDatabase& assetDatabase, const std::string& assetPath) {

		if (assetPath.empty()) {
			return {};
		}
		if (const auto* meta = assetDatabase.FindByPath(assetPath)) {
			return meta->guid;
		}
		return assetDatabase.ImportOrGet(assetPath, Engine::AssetType::Texture);
	}
	// サブメッシュのテクスチャアセットIDを解決する、エディタ編集で上書きされたテクスチャがあればそちらを優先する
	void ResolveSubMeshDefaultTextureAssets(Engine::AssetDatabase& assetDatabase,
		Engine::MeshGPUResource& mesh) {

		for (auto& subMesh : mesh.subMeshes) {

			auto& dst = subMesh.defaultTextureAssets;
			const auto& src = subMesh.defaultTextures;

			dst.baseColorTexture = ResolveTextureAssetIDFromPath(assetDatabase, src.baseColorTexturePath);
			dst.normalTexture = ResolveTextureAssetIDFromPath(assetDatabase, src.normalTexturePath);
			dst.metallicRoughnessTexture = ResolveTextureAssetIDFromPath(assetDatabase, src.metallicRoughnessTexturePath);
			dst.metallicTexture = ResolveTextureAssetIDFromPath(assetDatabase, src.metallicTexturePath);
			dst.roughnessTexture = ResolveTextureAssetIDFromPath(assetDatabase, src.roughnessTexturePath);
			dst.displacementTexture = ResolveTextureAssetIDFromPath(assetDatabase, src.displacementTexturePath);
			dst.specularTexture = ResolveTextureAssetIDFromPath(assetDatabase, src.specularTexturePath);
			dst.emissiveTexture = ResolveTextureAssetIDFromPath(assetDatabase, src.emissiveTexturePath);
			dst.occlusionTexture = ResolveTextureAssetIDFromPath(assetDatabase, src.occlusionTexturePath);
			dst.opacityTexture = ResolveTextureAssetIDFromPath(assetDatabase, src.opacityTexturePath);
		}
	}
	template <typename T>
	void CreateImmutableSRV(ID3D12Device* device, Engine::BufferUploadService& uploadService,
		Engine::SRVDescriptor& srvDescriptor, Engine::MeshStructuredHandle<T>& out,
		const std::vector<T>& data, const wchar_t* debugName) {

		// MeshとPrimitiveでBufferと番号の所有を揃える
		out.Create(device, uploadService, srvDescriptor, std::span<const T>(data), debugName);
	}


}

Engine::MeshGPUResource Engine::MeshGPUBuilder::Create(const ImportedMeshAsset& imported,
	AssetDatabase* assetDatabase, ID3D12Device* device, BufferUploadService* uploadService, SRVDescriptor* srvDescriptor) {

	// 非同期読込ではworkerで構築した配列を再利用する
	const auto fallback = imported.uploadData ? nullptr : std::make_shared<MeshUploadData>(MeshUploadPreparation::Build(imported));
	const MeshUploadData& upload = imported.uploadData ? *imported.uploadData : *fallback;

	// リソース情報を設定
	MeshGPUResource mesh{};
	mesh.assetID = imported.assetID;
	mesh.probeSurface = upload.probeSurface;
	mesh.vertexCount = static_cast<uint32_t>(imported.vertices.size());
	mesh.hasVertexColors = upload.hasVertexColors;
	if (!imported.vertices.empty()) {
		const auto heights = std::minmax_element(imported.vertices.begin(), imported.vertices.end(),
			[](const auto& lhs, const auto& rhs) { return lhs.position.y < rhs.position.y; });
		mesh.minHeight = heights.first->position.y;
		mesh.maxHeight = heights.second->position.y;
	}
	mesh.indexCount = static_cast<uint32_t>(imported.indices.size());
	mesh.meshletCount = static_cast<uint32_t>(imported.meshlets.size());
	mesh.isSkinned = imported.isSkinned;
	mesh.boneCount = imported.boneCount;
	// インスタンス単位カリングで使用するメッシュ全体Boundsを作る
	mesh.boundsCenter = upload.boundsCenter;
	mesh.boundsRadius = upload.boundsRadius;

	mesh.subMeshes = imported.subMeshes;
	for (size_t index = 0; index < mesh.subMeshes.size() && index < upload.subMeshBounds.size(); ++index) {
		const auto& bounds = upload.subMeshBounds[index];
		mesh.subMeshes[index].boundsCenter = Vector3(bounds.x, bounds.y, bounds.z);
		mesh.subMeshes[index].boundsRadius = bounds.w;
	}
	if (mesh.subMeshes.empty() && 0 < mesh.indexCount) {
		mesh.subMeshes.emplace_back(SubMeshDesc{ 0, mesh.indexCount });
		mesh.subMeshes.back().boundsCenter = mesh.boundsCenter;
		mesh.subMeshes.back().boundsRadius = mesh.boundsRadius;
	}

	if (mesh.subMeshes.size() == 1) {
		mesh.subMeshes.front().vertexCount = mesh.vertexCount;
	} else if (std::any_of(mesh.subMeshes.begin(), mesh.subMeshes.end(), [](const SubMeshDesc& subMesh) {
		return subMesh.vertexCount == 0;
	})) {
		// 製品パックでは頂点の所属情報から復元する
		for (auto& subMesh : mesh.subMeshes) subMesh.vertexCount = 0;
		for (uint32_t index : imported.vertexSubMeshIndices) {
			if (index < mesh.subMeshes.size()) ++mesh.subMeshes[index].vertexCount;
		}
	}

	// サブメッシュのテクスチャアセットIDを解決
	if (assetDatabase) ResolveSubMeshDefaultTextureAssets(*assetDatabase, mesh);

	// 頂点SRVリソース
	{
		CreateImmutableSRV(device, *uploadService, *srvDescriptor,
			mesh.vertexSRV, imported.vertices, L"MeshVertices");
	}

	// 描画用圧縮頂点SRVリソース
	{
		// MeshShader側の帯域削減用に、法線を圧縮した頂点バッファも作る
		const auto& packedVertices = upload.packedVertices;
		CreateImmutableSRV(device, *uploadService, *srvDescriptor,
			mesh.packedVertexSRV, packedVertices, L"MeshPackedVertices");
	}

	// 頂点色がないMeshも白の最小領域を接続する
	CreateImmutableSRV(device, *uploadService, *srvDescriptor,
		mesh.vertexColorSRV, upload.vertexColors, L"MeshVertexColors");

	// 32bit IndexはShaderとIndex描画で同じBufferを読む
	CreateImmutableSRV(device, *uploadService, *srvDescriptor,
		mesh.indexSRV, imported.indices, L"MeshIndices");

	// インデックスバッファ
	{
		// 16bitに収まるメッシュはIBVだけ16bit化して帯域を減らす
		const bool useIndex16 = upload.useIndex16;
		if (useIndex16) {
			const auto& indices16 = upload.indices16;
			// BLAS構築でも同じIBを読むため、最終状態はINDEX_BUFFER単独ではなくGENERIC_READにする
			mesh.indexBuffer.Create(device, *uploadService, std::span(indices16),
				D3D12_RESOURCE_STATE_GENERIC_READ);
		} else {
			if (mesh.indexSRV.buffer) {
				mesh.indexBuffer.Share32BitResource(uploadService->GetResourceRetirement(),
					mesh.indexSRV.buffer->GetResource(), static_cast<uint32_t>(imported.indices.size()));
			}
		}
	}

	// スキニングインフルエンスSRVリソース
	if (mesh.isSkinned && !imported.vertexInfluences.empty()) {
		CreateImmutableSRV(device, *uploadService, *srvDescriptor,
			mesh.skinInfluenceSRV, imported.vertexInfluences, L"SkinInfluences");
	}

	// 頂点サブメッシュインデックスSRVリソース
	{
		CreateImmutableSRV(device, *uploadService, *srvDescriptor,
			mesh.vertexSubMeshIndexSRV, imported.vertexSubMeshIndices, L"MeshVertexSubMeshIndices");
	}

	// PrimitiveIndex()->サブメッシュインデックス参照用
	{
		const auto& primitiveSubMeshTable = upload.primitiveSubMeshIndices;
		CreateImmutableSRV(device, *uploadService, *srvDescriptor,
			mesh.primitiveSubMeshIndexSRV, primitiveSubMeshTable, L"MeshPrimitiveSubMeshIndices");
	}

	// メッシュレットSRVリソース
	if (!imported.meshlets.empty()) {
		if (upload.useIndex16) mesh.clusterIndexBuffer.Create(device, *uploadService, std::span(upload.clusterIndices16));
		else mesh.clusterIndexBuffer.Create(device, *uploadService, std::span(upload.clusterIndices32));
		CreateImmutableSRV(device, *uploadService, *srvDescriptor, mesh.orderedClusterSRV, upload.orderedClusters, L"OrderedClusterBounds");
		// MSが使う範囲情報だけを分離して読み込み量を減らす
		const auto& drawDescs = upload.meshletDraws;
		CreateImmutableSRV(device, *uploadService, *srvDescriptor,
			mesh.meshletDrawSRV, drawDescs, L"MeshletDrawDescs");

		// ASで先にカリングできるようBounds/NormalConeだけを分離する
		const auto& bounds = upload.meshletBounds;
		CreateImmutableSRV(device, *uploadService, *srvDescriptor,
			mesh.meshletBoundsSRV, bounds, L"MeshletBounds");
	}
	if (!imported.meshletVertexIndices.empty()) {
		CreateImmutableSRV(device, *uploadService, *srvDescriptor,
			mesh.meshletVertexIndexSRV, imported.meshletVertexIndices, L"MeshletVertexIndices");

		mesh.usePackedMeshletVertexIndices = upload.usePackedMeshletIndices;
		if (mesh.usePackedMeshletVertexIndices) {

			// 16bitに収まるメッシュレット頂点Indexは2個ずつ詰めて転送量を減らす
			const auto& packedIndices = upload.packedMeshletIndices;
			CreateImmutableSRV(device, *uploadService, *srvDescriptor,
				mesh.packedMeshletVertexIndexSRV, packedIndices, L"PackedMeshletVertexIndices");
		}
	}
	if (!imported.meshletPrimitiveIndices.empty()) {
		CreateImmutableSRV(device, *uploadService, *srvDescriptor,
			mesh.meshletPrimitiveIndexSRV, imported.meshletPrimitiveIndices, L"MeshletPrimitiveIndices");
	}

	// このメッシュで積んだDEFAULT heap初期転送を1Batchとして提出し描画Queue側はGPU Waitで順序保証する
	uploadService->SubmitBatch();

	return mesh;
}

void Engine::MeshGPUBuilder::Release(MeshGPUResource& mesh) {

	mesh.vertexSRV.Release();
	mesh.packedVertexSRV.Release();
	mesh.vertexColorSRV.Release();
	mesh.indexSRV.Release();
	mesh.vertexSubMeshIndexSRV.Release();
	mesh.primitiveSubMeshIndexSRV.Release();
	mesh.meshletDrawSRV.Release();
	mesh.orderedClusterSRV.Release();
	mesh.meshletBoundsSRV.Release();
	mesh.meshletVertexIndexSRV.Release();
	mesh.packedMeshletVertexIndexSRV.Release();
	mesh.meshletPrimitiveIndexSRV.Release();
	mesh.skinInfluenceSRV.Release();
}
