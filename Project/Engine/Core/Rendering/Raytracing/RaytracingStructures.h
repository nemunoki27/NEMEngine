#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshResourceTypes.h>
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshShaderSharedTypes.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>

// c++
#include <span>

// directX
#include <d3d12.h>

namespace Engine {

	//============================================================================
	//	RaytracingStructures structures
	//============================================================================
	// TLASインスタンスマスク、レイの用途ごとに当たるインスタンスを分ける
	static constexpr uint8_t kRaytracingMaskShadowCaster = 1u;
	static constexpr uint8_t kRaytracingMaskReflectionCaster = 1u << 1;
	// ピックなど常に当てたいレイ用、全インスタンスで必ず立てる
	static constexpr uint8_t kRaytracingMaskAlwaysHit = 1u << 2;
	static constexpr uint8_t kRaytracingMaskAO = 1u << 3;

	// 反射の命中時に使うMaterial Pass
	struct RaytracingHitMaterial {

		AssetID shader{};
		AssetID pipeline{};
		bool operator==(const RaytracingHitMaterial&) const = default;
		bool operator<(const RaytracingHitMaterial& rhs) const {
			return shader != rhs.shader ? shader < rhs.shader : pipeline < rhs.pipeline;
		}
	};

	// BLASへ登録する1つのジオメトリ
	struct RaytracingBLASGeometryInput {

		D3D12_GPU_VIRTUAL_ADDRESS vertexAddress = 0;
		uint32_t vertexStride = 0;
		uint32_t vertexCount = 0;
		DXGI_FORMAT vertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;

		D3D12_GPU_VIRTUAL_ADDRESS indexAddress = 0;
		uint32_t indexCount = 0;
		DXGI_FORMAT indexFormat = DXGI_FORMAT_R32_UINT;

		// ジオメトリ単位のローカル行列
		Matrix4x4 localMatrix = Matrix4x4::Identity();
		D3D12_RAYTRACING_GEOMETRY_FLAGS flags =
			D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
	};
	// BLAS構築入力
	struct RaytracingBLASInput {

		std::span<const RaytracingBLASGeometryInput> geometries{};
		bool allowUpdate = false;
		GraphicsSubmissionTicket submission;
	};
	// TLASインスタンス
	struct RaytracingTLASInstance {

		Matrix4x4 worldMatrix = Matrix4x4::Identity();
		ID3D12Resource* blas = nullptr;

		uint32_t instanceID = 0;
		uint32_t hitGroupIndex = 0;
		uint8_t mask = 0xFF;
		D3D12_RAYTRACING_INSTANCE_FLAGS flags = D3D12_RAYTRACING_INSTANCE_FLAG_NONE;
	};
	// インスタンス情報
	struct RaytracingInstanceShaderData {

		// 頂点/インデックス
		uint32_t vertexDescriptorIndex = 0;
		uint32_t indexDescriptorIndex = 0;
		// スキニングメッシュを使う時の頂点先頭オフセット
		uint32_t vertexOffset = 0;
		// このTLASインスタンスが参照するジオメトリデータの先頭
		uint32_t geometryDataOffset = 0;

		// ライティングやIBLをヒット地点で再現するための描画フラグ
		uint32_t renderFlags = 0;
		uint32_t entityIndex = UINT32_MAX;
		uint32_t entityGeneration = 0;
		uint32_t _pad = 0;
	};
	static_assert(sizeof(RaytracingInstanceShaderData) == 32,
		"RaytracingInstanceShaderData must match HLSL layout");
	// BLAS内ジオメトリ情報
	struct RaytracingGeometryShaderData {

		// このジオメトリが参照するサブメッシュデータ
		uint32_t subMeshDataIndex = 0;
		// インデックスバッファ内のサブメッシュ先頭
		uint32_t indexOffset = 0;
		// エディターピック記録のインデックス
		uint32_t pickRecordIndex = 0;
		uint32_t parameterOffset = 0;
		Vector4 boundsSphere{};
	};
	static_assert(sizeof(RaytracingGeometryShaderData) == 32);
	// 投影候補を選別するCPU側のGeometry境界
	struct RaytracingGeometryBounds {

		Vector3 center{};
		float radius = 0.0f;
		uint32_t instanceIndex = 0;
		bool receiveDecals = false;
		bool deformed = false;
		uint32_t emissiveTriangleCount = 0;
		uint32_t emitterFaceFlags = 0;
		bool probeBoundsGuaranteed = false;
		Vector4 probeBounds{};
		Vector3 probeHalfExtent{-1, -1, -1};
		std::shared_ptr<const MeshSurfaceGeometry> probeSurface;
		uint32_t probeSubMesh = 0;
		Matrix4x4 probeLocalMatrix = Matrix4x4::Identity();
	};
	// GPUへ渡すシーン共通データ
	struct RaytracingScene {

		float rayMin = 0.001f;
		float rayMax = 10000.0f;
		uint32_t instanceCount = 0;
		uint32_t _pad = 0;
	};
} // Engine
