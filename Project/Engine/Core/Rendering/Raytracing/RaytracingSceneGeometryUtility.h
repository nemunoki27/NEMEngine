#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Assets/RenderPipelineAsset.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshResourceTypes.h>
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshShaderSharedTypes.h>
#include <Engine/Core/Rendering/Core/RenderingFeatureTypes.h>
#include <Engine/Core/Rendering/Raytracing/RaytracingStructures.h>

// c++
#include <span>
#include <unordered_set>

namespace Engine {
	class RenderAssetLibrary;
	class AssetDatabase;
	struct RendererRenderSettings;
	enum class MeshRenderFlags : uint32_t;
	struct ResolvedRenderView;
	struct SubMeshMaterial;
}

namespace Engine::RaytracingSceneGeometryUtility {

	inline uint32_t GetEmissiveTriangleCount(const MeshSubMeshShaderData& material, uint32_t indexCount) {

		const auto& color = material.emissiveColor;
		return (material._materialPad >> 16u) != static_cast<uint32_t>(MaterialSurfaceMode::Transparent) &&
			color.a > 0.0f && (color.r > 0.0f || color.g > 0.0f || color.b > 0.0f) ? indexCount / 3u : 0u;
	}

	// 描画Flagを変換する
	uint32_t ToRaytracingRenderFlags(Engine::MeshRenderFlags flags,
		uint32_t renderingLayerMask = 0xFFFFFFFFu);
	// Cull設定を変換する
	D3D12_RAYTRACING_INSTANCE_FLAGS ToRaytracingCullFlags(
		const D3D12_RASTERIZER_DESC& rasterizer, bool reverseWinding = false);
	uint32_t ResolveEmitterFaceFlags(const D3D12_RASTERIZER_DESC& rasterizer, const RendererRenderSettings* settings);
	// 描画面のPipelineを選択する
	const Engine::PipelineVariantDesc* ResolveSurfacePipelineVariant(
		Engine::RenderAssetLibrary& assetLibrary,
		const Engine::MaterialAsset& material,
		Engine::MaterialSurfaceMode surfaceMode,
		const Engine::GraphicsRuntimeFeatures& runtimeFeatures, bool maskedPass = false);
	float ResolveMaterialAlphaClip(const MaterialAsset& material, const MaterialParameterSet& overrides);
	// Materialが参照するCamera出力を収集する
	void CollectRenderTextureParameters(const Engine::MaterialParameterSet& parameters, const Engine::AssetDatabase& database,
		std::unordered_set<Engine::AssetID>& inputs);
	// Material内容を識別する
	uint64_t ComputeSceneMaterialHash(
		std::span<const Engine::MeshSubMeshShaderData> subMeshes);
	// TLASの再構築条件を判定する
	bool RequiresTLASRebuildForTraceQuality(
		size_t instanceCount, uint32_t changedInstanceCount);
	// せん断を含む変換の最大伸長率を上から抑える
	float GetMatrixMaxScale(const Engine::Matrix4x4& matrix);
	// 包含する球を更新する
	void EncapsulateSphere(const Engine::Vector3& sourceCenter,
		float sourceRadius, Engine::Vector3& center, float& radius);
	// MeshのWorld Boundsを求める
	void CalculateMeshWorldBounds(
		const Engine::MeshGPUResource& meshResource,
		std::span<const Engine::SubMeshMaterial> subMeshes,
		const Engine::Matrix4x4& worldMatrix,
		Engine::Vector3& outCenter, float& outRadius);
}
