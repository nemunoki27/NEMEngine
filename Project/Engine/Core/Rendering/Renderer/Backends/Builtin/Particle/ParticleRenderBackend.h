#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Backends/Core/BuiltinRenderBackendBase.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/BackendDrawCommon.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Particle/ParticleBatchResources.h>
#include <Engine/Core/Rendering/Primitive/PrimitiveGeometryManager.h>
#include <Engine/Core/Rendering/Particle/ParticleGPUService.h>
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshGPUResourceManager.h>
#include <Engine/Core/Rendering/Renderer/Backends/Common/FrameBatchResourcePool.h>
#include "ParticleGPUMaterialCurves.h"

// c++
#include <string>
#include <unordered_map>

namespace Engine {

	// front
	struct TrailRendererRecord;
	struct BeamRendererRecord;
	struct ParticleRenderSettings;
	struct ParticleEmitterRuntime;
	class IParticleParametricShape;

	//============================================================================
	//	ParticleRenderBackend class
	//	粒子を共有ジオメトリでインスタンシング描画する、形状アニメはMS対応GPUのみパラメトリック生成する
	//============================================================================
	class ParticleRenderBackend :
		public BuiltinRenderBackendBase {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		ParticleRenderBackend();
		~ParticleRenderBackend() override;

		// Model形状で使う全メッシュを同期作成する
		void PreloadMeshes(GraphicsCore& graphicsCore, AssetDatabase& assetDatabase,
			std::span<const AssetID> meshAssets);
		// Model粒子のメッシュを旧表示を保ったまま再読込する
		void RequestMeshReload(AssetID meshAssetID);

		// View数に関係なくGPU更新を記録する
		void PrepareSimulation(GraphicsCore& graphics, ECSWorld& world, RenderAssetLibrary& assets, PipelineStateCache& pipelines,
			const ParticleGPUFrameInputs& inputs = {});
		// World共通の描き込み結果を描画先へ接続する
		void PublishFeedback(GraphicsCore& graphics, RenderBufferRegistry& registry) { gpuService_.PublishFeedback(graphics, registry); }
		uint64_t GetFeedbackRevision() const { return gpuService_.GetFeedbackRevision(); }

		void BeginFrame(GraphicsCore& graphicsCore) override;

		void DrawBatch(const RenderDrawContext& context, std::span<const RenderItem* const> items) override;

		//--------- accessor -----------------------------------------------------

		uint32_t GetID() const override { return RenderBackendID::Particle; }
	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- variables ----------------------------------------------------

		// 粒子が使う共有ジオメトリ
		PrimitiveGeometryManager geometryManager_{};
		bool geometryManagerInitialized_ = false;

		// Model粒子が使うメッシュのGPUリソース
		MeshGPUResourceManager meshResourceManager_{};
		bool meshManagerInitialized_ = false;

		FrameBatchResourcePool<ParticleBatchResources> resourcePool_;
		ParticleGPUService gpuService_;
		ParticleGPUMaterialCurveCache materialCurveCache_;
		FrameUploadBufferAllocator materialCurveUpload_;
		ParticleTrailRenderData trailDataScratch_{};

		PipelineBindingCache::SlotID shapeConstantsCBVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID trailConstantsCBVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID verticesSRVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID geometrySRVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID materialsSRVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID customParametersSRVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID trailPointsSRVSlot_ = PipelineBindingCache::kInvalidSlot;
		PipelineBindingCache::SlotID trailSegmentsSRVSlot_ = PipelineBindingCache::kInvalidSlot;

		//--------- functions ----------------------------------------------------

		// Model粒子の描画用リソースを取得する
		const MeshGPUResource* ResolveModelMesh(const RenderDrawContext& context, AssetID model);

		// Camera固有の深度と表面設定を描画へ渡す
		void BindGPUSurface(const RenderDrawContext& context, const RenderItem& item, const ParticleRenderSettings& settings,
			const PipelineState& pipeline, bool customDataAvailable, const MaterialAsset& material,
			const MaterialParameterSet& instance, ID3D12GraphicsCommandList* commands);
		// PhaseのMaterial曲線を描画へ渡す
		void BindGPUMaterialCurves(const RenderDrawContext& context, const ParticleRenderSettings& settings,
			const BackendDrawCommon::ResolvedMaterialPass& material, const PipelineState& pipeline, uint32_t phase,
			const MaterialParameterSet& instance, const ParticlePhaseMaterialSettings& phaseMaterial,
			const ParticleCustomDataSettings& customData,
			ID3D12GraphicsCommandList* commands);
		// GPUが持つ粒子を間接描画する
		void DrawGPU(const RenderDrawContext& context, const RenderItem& item, const ParticleEmitterRuntime& emitter);
		// GPUの点列と間接描画要求を接続する
		void DrawGPUTrails(const RenderDrawContext& context, const RenderItem& item, const ParticleEmitterRuntime& emitter,
			const ParticleGPUDrawData& data, const ParticleGPUViewConstants& constants);

		// パラメトリックMS生成で描画する、パイプラインを解決できなければfalse
		bool DrawParametricShapePath(const RenderDrawContext& context, const RenderItem* item,
			const IParticleParametricShape& parametric, const ParticleRenderSettings& settings,
			const BackendDrawCommon::ResolvedMaterialPass& resolvedPass,
			const MaterialParameterSet* materialInstance,
			D3D12_GPU_VIRTUAL_ADDRESS geometryAddress, D3D12_GPU_VIRTUAL_ADDRESS materialsAddress,
			D3D12_GPU_VIRTUAL_ADDRESS customParametersAddress,
			uint32_t instanceCount,
			D3D12_GPU_VIRTUAL_ADDRESS viewAddress);
		// Model粒子をインスタンシング描画する、メッシュを解決できなければfalse
		bool DrawModelMeshPath(const RenderDrawContext& context, const RenderItem* item,
			const ParticleRenderSettings& settings,
			const BackendDrawCommon::ResolvedMaterialPass& resolvedPass,
			const MaterialParameterSet* materialInstance,
			D3D12_GPU_VIRTUAL_ADDRESS geometryAddress, D3D12_GPU_VIRTUAL_ADDRESS materialsAddress,
			D3D12_GPU_VIRTUAL_ADDRESS customParametersAddress,
			uint32_t instanceCount,
			D3D12_GPU_VIRTUAL_ADDRESS viewAddress);
		// 共有ジオメトリでインスタンシング描画する
		void DrawSharedGeometryPath(const RenderDrawContext& context, const RenderItem* item,
			const ParticleRenderSettings& settings,
			const BackendDrawCommon::ResolvedMaterialPass& resolvedPass,
			const MaterialParameterSet* materialInstance,
			D3D12_GPU_VIRTUAL_ADDRESS geometryAddress, D3D12_GPU_VIRTUAL_ADDRESS materialsAddress,
			D3D12_GPU_VIRTUAL_ADDRESS customParametersAddress,
			uint32_t instanceCount,
			D3D12_GPU_VIRTUAL_ADDRESS viewAddress);
		// トレイルを描画する
		void DrawTrails(const RenderDrawContext& context, const RenderItem* item,
			std::span<const RenderItem* const> items,
			const BackendDrawCommon::ResolvedMaterialPass& resolvedPass, ParticleBatchResources& resources,
			const TrailRendererRecord* trail = nullptr, const BeamRendererRecord* beam = nullptr);
	};
} // Engine
