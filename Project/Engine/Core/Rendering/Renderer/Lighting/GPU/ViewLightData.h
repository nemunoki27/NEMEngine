#pragma once

//============================================================================
//	include
//============================================================================
#include "LightGPUTypes.h"
#include <Engine/Core/Rendering/Renderer/Lighting/FrameLightBatch.h>

#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <array>
#include <vector>

namespace Engine {

	struct LocalLightChanges {

		static constexpr uint32_t kMaxBounds = 64;
		std::array<Vector4, kMaxBounds> bounds{};
		std::array<uint32_t, kMaxBounds> indices{};
		uint32_t count = 0;
		uint64_t revision = 0;
		bool invalidateAll = true;
	};

	//============================================================================
	//	ViewLightData class
	//	View別のCPUライトとCluster索引を保持する
	//============================================================================
	class ViewLightData {
		friend class ViewLightBufferSet;
	public:
		//========================================================================
		//	public Methods
		//========================================================================
		void Update(const PerViewLightSet& lightSet);
		const LocalLightChanges& GetLocalLightChanges() const { return changes_; }
		void Reset();
	private:
		//========================================================================
		//	private Methods
		//========================================================================
		//--------- structure ----------------------------------------------------

		struct ClusterBoundsScratch {

			uint32_t minX = 0;
			uint32_t maxX = 0;
			uint32_t minY = 0;
			uint32_t maxY = 0;
			uint32_t minZ = 0;
			uint32_t maxZ = 0;
			uint32_t lightIndex = 0;

			bool operator==(const ClusterBoundsScratch&) const = default;
		};

		//--------- variables ----------------------------------------------------

		struct LightRange {
			size_t first = SIZE_MAX;
			size_t end = 0;
		};
		struct PendingLights {
			LightRange point, spot, rect;
			uint32_t firstHeader = UINT32_MAX;
			uint32_t firstIndex = UINT32_MAX;
		};
		std::array<PendingLights, kGraphicsFrameContextCount> pending_{};
		LocalLightChanges changes_{};

		// 毎フレーム再利用するCPU側配列
		std::vector<DirectionalLightGPU> directionalScratch_{};
		std::vector<PointLightGPU> pointScratch_{};
		std::vector<RectLightGPU> rectScratch_{};
		std::vector<SpotLightGPU> spotScratch_{};
		std::vector<LightClusterHeaderGPU> clusterHeaderScratch_{};
		std::vector<uint32_t> clusterLightIndexScratch_{};
		static constexpr uint32_t kZSliceCount = 16;
		std::array<uint32_t, kZSliceCount> clusterPeaks_{};
		uint32_t clusterStride_ = 0;
		std::vector<ClusterBoundsScratch> clusterBoundsScratch_{};
		std::vector<ClusterBoundsScratch> previousClusterBounds_{};
		LightCountsGPU lightCountsScratch_{};
		LightClusterConstantsGPU clusterConstantsScratch_{};

		// ライト集合とカメラが同じ間はCPUクラスタを再構築せずフレーム別GPUバッファだけ更新する
		uint64_t cachedLightRevision_ = 0;
		uint64_t cachedViewHash_ = 0;
		uint64_t cachedSourceHash_ = 0;
		uint64_t clusterSerial_ = 0;
		bool hasExclusions_ = false;
		uint64_t dataSerial_ = 0;
		bool cacheValid_ = false;

		//--------- functions ----------------------------------------------------

		// カメラ空間を分割してライト索引を構築する
		void BuildClusters(const PerViewLightSet& lightSet);
	};
}
