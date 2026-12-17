#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Backends/Common/StructuredInstanceBuffer.h>
#include <Engine/Core/Rendering/DxObject/Buffers/DxFrameMappedUploadBuffer.h>
#include <Engine/Core/Foundation/Math/Matrix4x4.h>
#include <Engine/Core/Foundation/Math/Vector2.h>
#include <Engine/Core/Foundation/Math/Vector3.h>
#include <Engine/Core/Foundation/Math/Vector4.h>
#include <Engine/Core/Foundation/Math/Color.h>
#include <Engine/Core/Rendering/Particle/Structures/ParticleMaterialStructures.h>
#include <Engine/Core/Rendering/Pipelines/Stage/ShaderReflection.h>
#include <Engine/Core/Rendering/Textures/GPUTextureResource.h>

// c++
#include <vector>
#include <cstdint>

namespace Engine {

	// front
	class GraphicsCore;

	//============================================================================
	//	ParticleCustomParameterLayout
	//	PSのStructuredBuffer reflectionから作る可変パラメータレイアウト
	//============================================================================
	struct ParticleCustomParameterLayout {

		uint32_t stride = 0;
		Color4 materialColor = Color4::White();
		std::vector<ShaderConstantBufferVariable> variables{};
		std::vector<uint8_t> defaultData{};
		std::vector<TextureOwnership> textureOwnerships;
	};

	//============================================================================
	//	ParticleGeometryData
	//	VSとMSが読む粒子の形状データ
	//============================================================================
	struct ParticleGeometryData {

		Matrix4x4 worldMatrix = Matrix4x4::Identity();
		Color4 vertexColor = Color4::White();
		// 形状アニメーション用のパラメータと断面色
		Vector4 shapeParams0 = Vector4(0.0f, 0.0f, 0.0f, 0.0f);
		Vector4 shapeParams1 = Vector4(0.0f, 0.0f, 0.0f, 0.0f);
		Color4 topColor = Color4::White();
		Color4 centerColor = Color4::White();
		Color4 bottomColor = Color4::White();
	};
	static_assert(sizeof(ParticleGeometryData) == 160);

	//============================================================================
	//	ParticleMaterialData
	//	PSだけが読む粒子のマテリアルデータ
	//============================================================================
	struct ParticleMaterialData {

		// 発光色と強さ、wが強さ
		Vector4 emissive = Vector4(0.0f, 0.0f, 0.0f, 0.0f);
		// xがアルファ棄却の閾値、yがScreen2D PlaneのV反転、zがBlendMode
		Vector4 materialParams = Vector4(0.0f, 0.0f, 0.0f, 0.0f);
		// フェーズマテリアルの寿命アニメーション色
		Color4 materialColor = Color4::White();
		// カラーテクスチャのUV変換行列
		Matrix4x4 uvMatrix = Matrix4x4::Identity();
		Vector4 velocityAge{};
		Vector4 lifetimeRandom{};
		Vector4 customData1{};
		Vector4 customData2{};
		Vector4 particleColor{1, 1, 1, 1};
	};

	// CPUでフェーズ分割する粒子データ
	struct ParticleDrawInstanceData {

		ParticleGeometryData geometry{};
		ParticleMaterialData material{};
	};

	//============================================================================
	//	ParticleTrailPointData
	//	GPUでリボンへ展開する評価済みのトレイル点
	//============================================================================
	struct ParticleTrailPointData {

		Vector3 position = Vector3::AnyInit(0.0f);
		float halfWidth = 0.0f;
		Vector3 tangent = Vector3(0.0f, 0.0f, 1.0f);
		float ribbonT = 0.0f;
		Color4 color = Color4::White();
		uint32_t materialIndex = 0;
		Vector3 side = Vector3::AnyInit(0.0f);
	};
	static_assert(sizeof(ParticleTrailPointData) == 64);

	//============================================================================
	//	ParticleTrailRenderData
	//	トレイル描画で共有する点列とマテリアルデータ
	//============================================================================
	struct ParticleTrailRenderData {

		std::vector<ParticleTrailPointData> points{};
		std::vector<uint32_t> segments{};
		std::vector<ParticleMaterialData> materials{};
		std::vector<uint8_t> customParameters{};

		void Clear();
	};

	//============================================================================
	//	ParticleBatchResources class
	//	バッチ1つ分のインスタンスバッファを管理する
	//============================================================================
	class ParticleBatchResources {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		ParticleBatchResources() = default;
		~ParticleBatchResources() = default;

		// 初期化
		void Init(GraphicsCore& graphicsCore);

		// インスタンス配列をアップロードする
		void UploadInstances(const std::vector<ParticleDrawInstanceData>& instances);
		// PSのreflectionレイアウトで構築した可変データを転送する
		void UploadCustomParameters(const std::vector<uint8_t>& data);
		// トレイル点列とセグメント索引をアップロードする
		void UploadTrailGeometry(const ParticleTrailRenderData& data);
		// トレイルの固定マテリアルデータをアップロードする
		void UploadTrailMaterials(const std::vector<ParticleMaterialData>& materials);
		// トレイルの可変カスタムデータをアップロードする
		void UploadTrailCustomParameters(const std::vector<uint8_t>& data);

		//--------- accessor -----------------------------------------------------

		D3D12_GPU_VIRTUAL_ADDRESS GetGeometryGPUAddress() const { return geometry_.GetGPUAddress(); }
		D3D12_GPU_VIRTUAL_ADDRESS GetMaterialsGPUAddress() const { return materials_.GetGPUAddress(); }
		D3D12_GPU_VIRTUAL_ADDRESS GetCustomParametersGPUAddress() const { return customParameterBuffer_.GetGPUAddress(); }
		uint32_t GetInstanceCount() const { return instanceCount_; }
		D3D12_GPU_VIRTUAL_ADDRESS GetTrailPointsGPUAddress() const { return trailPoints_.GetGPUAddress(); }
		D3D12_GPU_VIRTUAL_ADDRESS GetTrailSegmentsGPUAddress() const { return trailSegments_.GetGPUAddress(); }
		D3D12_GPU_VIRTUAL_ADDRESS GetTrailMaterialsGPUAddress() const { return trailMaterials_.GetGPUAddress(); }
		D3D12_GPU_VIRTUAL_ADDRESS GetTrailCustomParametersGPUAddress() const { return trailCustomParameterBuffer_.GetGPUAddress(); }
		uint32_t GetTrailSegmentCount() const { return trailSegmentCount_; }
	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- variables ----------------------------------------------------

		StructuredInstanceBuffer<ParticleGeometryData> geometry_{ "gParticleGeometry" };
		StructuredInstanceBuffer<ParticleMaterialData> materials_{ "gParticleMaterials" };
		ID3D12Device* device_ = nullptr;
		DxFrameMappedUploadBuffer customParameterBuffer_{};
		uint32_t instanceCount_ = 0;
		std::vector<ParticleGeometryData> geometryScratch_;
		std::vector<ParticleMaterialData> materialScratch_;
		StructuredInstanceBuffer<ParticleTrailPointData> trailPoints_{ "gTrailPoints" };
		StructuredInstanceBuffer<uint32_t> trailSegments_{ "gTrailSegments" };
		StructuredInstanceBuffer<ParticleMaterialData> trailMaterials_{ "gParticleMaterials_Trail" };
		DxFrameMappedUploadBuffer trailCustomParameterBuffer_{};
		uint32_t trailSegmentCount_ = 0;
		bool initialized_ = false;

		//--------- functions ----------------------------------------------------

		// 可変パラメータ用バッファを必要なバイト数まで拡張する
		void EnsureCustomParameterCapacity(uint32_t requiredSize);
		// トレイル可変パラメータ用バッファを必要なバイト数まで拡張する
		void EnsureTrailCustomParameterCapacity(uint32_t requiredSize);
	};
} // Engine
