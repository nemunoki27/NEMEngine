#include "ViewLightData.h"

//============================================================================
//	include
//============================================================================
#include "LightGPUConversion.h"
#include <Engine/Core/Rendering/Renderer/Lighting/AtmosphereLighting.h>
#include <Engine/Core/Rendering/Renderer/Lighting/Interface/ILightExtractor.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <execution>
#include <thread>

namespace {

	uint64_t HashBytes(uint64_t hash, const void* data, size_t size) {

		const auto* bytes = static_cast<const uint8_t*>(data);
		for (size_t i = 0; i < size; ++i) {
			hash ^= bytes[i];
			hash *= 1099511628211ull;
		}
		return hash;
	}

	uint64_t BuildSourceHash(const Engine::PerViewLightSet& lightSet) {

		uint64_t hash = 1469598103934665603ull;
		const uint64_t atmosphereRevision = lightSet.sourceWorld ? lightSet.sourceWorld->GetLightDataRevision() : 0;
		hash = HashBytes(hash, &atmosphereRevision, sizeof(atmosphereRevision));
		hash = HashBytes(hash, &lightSet.sourceWorld,
			sizeof(lightSet.sourceWorld));
		const Engine::ECSWorldLifetime* sourceLifetime =
			lightSet.sourceWorldLifetime.get();
		hash = HashBytes(hash, &sourceLifetime,
			sizeof(sourceLifetime));
		hash = HashBytes(hash, &lightSet.sceneInstanceID,
			sizeof(lightSet.sceneInstanceID));
		const bool available = lightSet.camera && lightSet.view && lightSet.view->valid;
		return HashBytes(hash, &available, sizeof(available));
	}

	uint64_t BuildViewHash(const Engine::PerViewLightSet& lightSet) {

		uint64_t hash = 1469598103934665603ull;
		if (!lightSet.view || !lightSet.camera) {
			return hash;
		}
		hash = HashBytes(hash, &lightSet.camera->valid, sizeof(lightSet.camera->valid));
		hash = HashBytes(hash, &lightSet.camera->cameraPos.y, sizeof(lightSet.camera->cameraPos.y));
		hash = HashBytes(hash, &lightSet.view->valid,
			sizeof(lightSet.view->valid));
		hash = HashBytes(hash, &lightSet.view->width,
			sizeof(lightSet.view->width));
		hash = HashBytes(hash, &lightSet.view->height,
			sizeof(lightSet.view->height));
		hash = HashBytes(hash, &lightSet.camera->matrices.viewMatrix,
			sizeof(lightSet.camera->matrices.viewMatrix));
		hash = HashBytes(hash, &lightSet.camera->matrices.projectionMatrix,
			sizeof(lightSet.camera->matrices.projectionMatrix));
		hash = HashBytes(hash, &lightSet.camera->nearClip,
			sizeof(lightSet.camera->nearClip));
		hash = HashBytes(hash, &lightSet.camera->farClip,
			sizeof(lightSet.camera->farClip));
		hash = HashBytes(hash, &lightSet.camera->cullingMask,
			sizeof(lightSet.camera->cullingMask));
		return hash;
	}

	template <typename SrcPtrT, typename DstT, typename ConvertFn>
	void FillLightScratch(const std::vector<const SrcPtrT*>& source,
		std::vector<DstT>& scratch, ConvertFn&& convert) {

		// 毎フレーム作り直さず再利用
		scratch.clear();

		// 必要数が現在容量を超える時だけ拡張
		if (scratch.capacity() < source.size()) {
			scratch.reserve(source.size());
		}
		for (const SrcPtrT* item : source) {

			scratch.emplace_back(convert(*item));
		}
	}
}

void Engine::ViewLightData::Update(const PerViewLightSet& lightSet) {

	const uint64_t sourceHash = BuildSourceHash(lightSet);
	const uint64_t viewHash = BuildViewHash(lightSet);
	const bool sourceChanged = !cacheValid_ || cachedSourceHash_ != sourceHash || cachedLightRevision_ != lightSet.sourceRevision;
	const bool viewChanged = !cacheValid_ || cachedViewHash_ != viewHash;
	if (!sourceChanged && !viewChanged) return;

	// ライト数を設定
	LightCountsGPU counts{};
	counts.directionalCount = lightSet.GetDirectionalCount();
	counts.pointCount = lightSet.GetPointCount();
	counts.spotCount = lightSet.GetSpotCount();
	counts.rectCount = lightSet.GetRectCount();
	counts.localCount = lightSet.GetLocalLightCount();
	bool clustersChanged = viewChanged || counts.pointCount != lightCountsScratch_.pointCount ||
		counts.rectCount != lightCountsScratch_.rectCount || counts.spotCount != lightCountsScratch_.spotCount;
	lightCountsScratch_ = counts;

	// 平行光源
	Entity owner{}, sun{}, moon{};
	auto* world = lightSet.directionalLights.empty() ? nullptr : lightSet.directionalLights.front()->common.world;
	const auto* sky = world && lightSet.view ?
		AtmosphereLighting::Find(*world, lightSet.view->GetCullingMask(RenderCameraDomain::Perspective),
			owner, lightSet.sceneInstanceID) : nullptr;
	float groundHeight = 0.0f;
	if (sky) {
		const uint32_t mask = lightSet.view->GetCullingMask(RenderCameraDomain::Perspective);
		sun = AtmosphereLighting::ResolveSun(*world, owner, *sky, mask);
		moon = AtmosphereLighting::ResolveMoon(*world, owner, *sky, mask);
		groundHeight = LightExtract::GetWorldPos(*world, owner).y;
	}
	FillLightScratch(lightSet.directionalLights, directionalScratch_,
		[&](const DirectionalLightItem& item) {
			auto result = LightGPUConversion::ToGPU(item);
			if (sky && lightSet.camera && (item.common.entity == sun || item.common.entity == moon)) {
				const Vector3 transmission = AtmosphereLighting::SunTransmittance(*sky,
					(lightSet.camera->cameraPos.y - groundHeight) * 0.001f, item.direction * -1.0f);
				result.color.r *= transmission.x;
				result.color.g *= transmission.y;
				result.color.b *= transmission.z;
			}
			return result;
		});
	const auto hasFilter = [](const LightItemCommon& common) {
		const auto& influence = common.influence;
		return influence.shadowExcludedLayerMask != 0u || (common.world && !influence.shadowExclusions.empty() &&
			!ResolveLightShadowExclusions(*common.world, common.entity, influence).empty());
	};
	uint32_t filterIndex = 0;
	for (const auto* item : lightSet.directionalLights) {
		if (hasFilter(item->common)) directionalScratch_[filterIndex].shadowFilterIndex = filterIndex;
		++filterIndex;
	}

	// 視点だけが変わったときはローカル光源の変換結果を保持する
	if (sourceChanged) {
		++changes_.revision;
		changes_.count = 0;
		changes_.invalidateAll = !cacheValid_ || pointScratch_.size() != lightSet.pointLights.size() ||
			spotScratch_.size() != lightSet.spotLights.size() || rectScratch_.size() != lightSet.rectLights.size();
		hasExclusions_ = false;
		for (const auto* item : lightSet.directionalLights) {
			const auto& influence = item->common.influence;
			hasExclusions_ |= influence.shadowExcludedLayerMask != 0 || !influence.shadowExclusions.empty();
		}
		auto update = [&](const auto& lights, auto& scratch, auto member, auto radius) {
			const size_t count = scratch.size();
			scratch.resize(lights.size());
			LightRange dirty{};
			for (size_t i = 0; i < lights.size(); ++i, ++filterIndex) {
				const auto& common = lights[i]->common;
				hasExclusions_ |= common.influence.shadowExcludedLayerMask != 0 || !common.influence.shadowExclusions.empty();
				auto light = LightGPUConversion::ToGPU(*lights[i]);
				if (hasFilter(common)) light.shadowFilterIndex = filterIndex;
				auto& old = scratch[i];
				if (i < count && std::memcmp(&light, &old, sizeof(light)) == 0) continue;
				clustersChanged |= old.pos != light.pos || old.*radius != light.*radius;
				// 移動前後の影響球を両方含め、光源が離れた面も再評価する
				if (!changes_.invalidateAll) {
					const Vector3 center = (old.pos + light.pos) * 0.5f;
					const float range = (std::max)(old.*radius, light.*radius) +
						(std::max)(Vector3::Length(old.pos - center), Vector3::Length(light.pos - center));
					if (changes_.count == changes_.bounds.size() || !std::isfinite(range)) {
						changes_.invalidateAll = true;
					} else {
						const float extent = (std::max)(0.0f, range) * 1.00001f + 0.0001f;
						changes_.indices[changes_.count] = filterIndex - counts.directionalCount;
						changes_.bounds[changes_.count++] = { center.x, center.y, center.z, extent * extent };
					}
				}
				old = light;
				dirty.first = (std::min)(dirty.first, i);
				dirty.end = i + 1;
			}
			for (auto& frame : pending_) {
				auto& range = frame.*member;
				range.first = (std::min)(range.first, dirty.first);
				range.end = (std::max)(range.end, dirty.end);
			}
		};
		update(lightSet.pointLights, pointScratch_, &PendingLights::point, &PointLightGPU::radius);
		update(lightSet.spotLights, spotScratch_, &PendingLights::spot, &SpotLightGPU::distance);
		update(lightSet.rectLights, rectScratch_, &PendingLights::rect, &RectLightGPU::attenuationRadius);
	}
	if (clustersChanged) {
		BuildClusters(lightSet);
		++clusterSerial_;
	}
	cachedSourceHash_ = sourceHash;
	cachedLightRevision_ = lightSet.sourceRevision;
	cachedViewHash_ = viewHash;
	cacheValid_ = true;
	++dataSerial_;
	if (dataSerial_ == 0) {
		dataSerial_ = 1;
	}
}

void Engine::ViewLightData::Reset() {

	directionalScratch_.clear();
	pointScratch_.clear();
	rectScratch_.clear();
	spotScratch_.clear();
	directionalScratch_.shrink_to_fit();
	pointScratch_.shrink_to_fit();
	rectScratch_.shrink_to_fit();
	spotScratch_.shrink_to_fit();
	clusterHeaderScratch_.clear();
	clusterLightIndexScratch_.clear();
	clusterCountScratch_.clear();
	clusterCursorScratch_.clear();
	clusterBoundsScratch_.clear();
	clusterWorkerCursorScratch_.clear();
	clusterWorkerIndicesScratch_.clear();
	lightCountsScratch_ = {};
	clusterConstantsScratch_ = {};
	pending_ = {};
	changes_ = {};
	clusterSerial_ = 0;
	hasExclusions_ = false;
	cachedLightRevision_ = 0;
	cachedViewHash_ = 0;
	dataSerial_ = 0;
	cacheValid_ = false;
}

void Engine::ViewLightData::BuildClusters(
	const PerViewLightSet& lightSet) {

	constexpr uint32_t kTileSize = 32;
	constexpr uint32_t kZSliceCount = 16;

	LightClusterConstantsGPU constants{};
	constants.tileSize = kTileSize;
	constants.zSliceCount = kZSliceCount;
	clusterHeaderScratch_.clear();
	clusterLightIndexScratch_.clear();

	if (!lightSet.view || !lightSet.camera ||
		!lightSet.view->valid || !lightSet.camera->valid ||
		lightSet.view->width == 0 || lightSet.view->height == 0) {
		clusterConstantsScratch_ = constants;
		FrameProfiler::GetInstance().SetClusterStatistics(
			0, lightSet.GetLocalLightCount(), 0, 0);
		return;
	}

	const ResolvedRenderView& view = *lightSet.view;
	const ResolvedCameraView& camera = *lightSet.camera;
	const auto& viewMatrix = camera.matrices.viewMatrix;
	const auto& projection = camera.matrices.projectionMatrix;
	// 透明描画は透視投影のWか平行投影の反転Zからビュー深度を求める
	const bool perspective = projection.m[2][3] == 1.0f && projection.m[3][3] == 0.0f;
	const bool orthographic = projection.m[2][3] == 0.0f && projection.m[3][3] == 1.0f &&
		projection.m[2][2] < 0.0f && 0.001f <= camera.nearClip && camera.nearClip + 0.001f <= camera.farClip;
	if (projection.m[0][3] == 0.0f && projection.m[1][3] == 0.0f && (perspective || orthographic)) {
		constants.viewportWidth = view.width;
		constants.viewportHeight = view.height;
	}
	constants.tileCountX = (view.width + kTileSize - 1) / kTileSize;
	constants.tileCountY = (view.height + kTileSize - 1) / kTileSize;
	constants.nearClip = (std::max)(camera.nearClip, 0.001f);
	constants.farClip = (std::max)(
		camera.farClip, constants.nearClip + 0.001f);
	const float logDepthRange = std::log2(
		constants.farClip / constants.nearClip);
	constants.sliceScale = static_cast<float>(kZSliceCount) /
		(std::max)(logDepthRange, 0.001f);
	constants.sliceBias = -std::log2(constants.nearClip) *
		constants.sliceScale;
	constants.clusterCount =
		constants.tileCountX * constants.tileCountY * kZSliceCount;

	clusterBoundsScratch_.clear();
	clusterBoundsScratch_.reserve(lightSet.GetLocalLightCount());

	auto depthToSlice = [&](float depth) {
		const float slice = std::log2(
			(std::max)(depth, constants.nearClip)) *
			constants.sliceScale + constants.sliceBias;
		return (std::min)(static_cast<uint32_t>(
			(std::max)(slice, 0.0f)), kZSliceCount - 1);
		};
	auto appendBounds = [&](const Vector3& worldCenter,
		float radius, uint32_t lightIndex) {

		radius = (std::max)(radius, 0.001f);
		const Vector3 viewCenter = Vector3::Transform(worldCenter, viewMatrix);
		const float minDepth = viewCenter.z - radius;
		const float maxDepth = viewCenter.z + radius;
		if (maxDepth < constants.nearClip ||
			constants.farClip < minDepth) {
			return;
		}

		ClusterBoundsScratch bounds{};
		bounds.lightIndex = lightIndex;
		bounds.minZ = depthToSlice(
			(std::max)(minDepth, constants.nearClip));
		bounds.maxZ = depthToSlice(
			(std::min)(maxDepth, constants.farClip));

		// 球の接線で投影範囲を求め、近クリップ面を跨ぐ時はクリップ済みの箱で囲う
		const auto projectAxis = [&](float center, uint32_t axis) -> Vector2 {
			const float scale = projection.m[axis][axis];
			if (projection.m[3][3] != 0.0f) {
				return { scale * (center - radius) + projection.m[3][axis], scale * (center + radius) + projection.m[3][axis] };
			}
			float lower, upper;
			if (minDepth > constants.nearClip) {
				const float denom = minDepth * maxDepth;
				const float tangent = radius * std::sqrt(center * center + denom);
				lower = (center * viewCenter.z - tangent) / denom;
				upper = (center * viewCenter.z + tangent) / denom;
			} else {
				const float lo = center - radius, hi = center + radius;
				lower = lo / (lo < 0 ? constants.nearClip : maxDepth);
				upper = hi / (hi > 0 ? constants.nearClip : maxDepth);
			}
			return { lower * scale + projection.m[2][axis], upper * scale + projection.m[2][axis] };
		};
		const Vector2 x = projectAxis(viewCenter.x, 0), y = projectAxis(viewCenter.y, 1);
		if (x.y < -1.0f || x.x > 1.0f || y.y < -1.0f || y.x > 1.0f) return;
		const auto tile = [](float ndc, uint32_t dimension, uint32_t count) {
			const float uv = std::clamp(ndc * 0.5f + 0.5f, 0.0f, 1.0f);
			return (std::min)(static_cast<uint32_t>(uv * dimension) / kTileSize, count - 1);
		};
		bounds.minX = tile(x.x, view.width, constants.tileCountX);
		bounds.maxX = tile(x.y, view.width, constants.tileCountX);
		bounds.minY = tile(-y.y, view.height, constants.tileCountY);
		bounds.maxY = tile(-y.x, view.height, constants.tileCountY);
		clusterBoundsScratch_.emplace_back(bounds);
		};

	for (uint32_t index = 0;
		index < static_cast<uint32_t>(lightSet.pointLights.size()); ++index) {
		const PointLightItem& light = *lightSet.pointLights[index];
		appendBounds(light.pos, light.radius, index);
	}
	for (uint32_t index = 0;
		index < static_cast<uint32_t>(lightSet.spotLights.size()); ++index) {
		const SpotLightItem& light = *lightSet.spotLights[index];
		appendBounds(light.pos, light.distance,
			static_cast<uint32_t>(lightSet.pointLights.size()) + index);
	}
	for (uint32_t index = 0;
		index < static_cast<uint32_t>(lightSet.rectLights.size()); ++index) {
		const RectLightItem& light = *lightSet.rectLights[index];
		appendBounds(light.pos, light.attenuationRadius,
			static_cast<uint32_t>(
				lightSet.pointLights.size() +
				lightSet.spotLights.size()) + index);
	}

	uint32_t overflowCount = 0;
	auto visitClusters = [&](const ClusterBoundsScratch& bounds, auto&& visit) {
		for (uint32_t z = bounds.minZ; z <= bounds.maxZ; ++z) {
			for (uint32_t y = bounds.minY; y <= bounds.maxY; ++y) {
				for (uint32_t x = bounds.minX; x <= bounds.maxX; ++x) {
					const uint32_t clusterIndex =
						(z * constants.tileCountY + y) *
						constants.tileCountX + x;
					visit(clusterIndex);
				}
			}
		}
		};
	uint64_t clusterVisitCount = 0;
	for (const ClusterBoundsScratch& bounds : clusterBoundsScratch_) {
		const uint64_t xCount =
			bounds.maxX - bounds.minX + 1;
		const uint64_t yCount =
			bounds.maxY - bounds.minY + 1;
		const uint64_t zCount =
			bounds.maxZ - bounds.minZ + 1;
		clusterVisitCount += xCount * yCount * zCount;
	}

	const uint32_t hardwareThreads =
		(std::max)(std::thread::hardware_concurrency(), 1u);
	const uint32_t workerCount = (std::min)({
		hardwareThreads, 16u,
		static_cast<uint32_t>(clusterBoundsScratch_.size())
		});
	const bool useParallel =
		1 < workerCount && 8192 < clusterVisitCount;

	clusterHeaderScratch_.resize(constants.clusterCount);
	uint32_t totalIndexCount = 0;
	uint32_t maxLightsPerCluster = 0;
	if (useParallel) {

		const size_t workerStride = constants.clusterCount;
		clusterWorkerCursorScratch_.assign(
			workerStride * workerCount, 0);
		clusterWorkerIndicesScratch_.resize(workerCount);
		for (uint32_t worker = 0;
			worker < workerCount; ++worker) {
			clusterWorkerIndicesScratch_[worker] = worker;
		}

		// ワーカーごとの領域へ数えることでatomic競合を避ける
		std::for_each(std::execution::par,
			clusterWorkerIndicesScratch_.begin(),
			clusterWorkerIndicesScratch_.end(),
			[&](uint32_t worker) {
				uint32_t* counts =
					clusterWorkerCursorScratch_.data() +
					workerStride * worker;
				for (size_t boundsIndex = worker;
					boundsIndex < clusterBoundsScratch_.size();
					boundsIndex += workerCount) {
					visitClusters(
						clusterBoundsScratch_[boundsIndex],
						[&](uint32_t clusterIndex) {
							++counts[clusterIndex];
						});
				}
			});

		for (uint32_t clusterIndex = 0;
			clusterIndex < constants.clusterCount;
			++clusterIndex) {
			LightClusterHeaderGPU& header =
				clusterHeaderScratch_[clusterIndex];
			header.offset = totalIndexCount;
			header.count = 0;
			for (uint32_t worker = 0;
				worker < workerCount; ++worker) {
				const size_t cursorIndex =
					workerStride * worker + clusterIndex;
				const uint32_t count =
					clusterWorkerCursorScratch_[cursorIndex];
				clusterWorkerCursorScratch_[cursorIndex] =
					header.offset + header.count;
				header.count += count;
			}
			totalIndexCount += header.count;
			maxLightsPerCluster = (std::max)(
				maxLightsPerCluster, header.count);
		}

		clusterLightIndexScratch_.resize(totalIndexCount);
		std::for_each(std::execution::par,
			clusterWorkerIndicesScratch_.begin(),
			clusterWorkerIndicesScratch_.end(),
			[&](uint32_t worker) {
				uint32_t* cursors =
					clusterWorkerCursorScratch_.data() +
					workerStride * worker;
				for (size_t boundsIndex = worker;
					boundsIndex < clusterBoundsScratch_.size();
					boundsIndex += workerCount) {
					const ClusterBoundsScratch& bounds =
						clusterBoundsScratch_[boundsIndex];
					visitClusters(bounds,
						[&](uint32_t clusterIndex) {
							clusterLightIndexScratch_[
								cursors[clusterIndex]++] =
								bounds.lightIndex;
						});
				}
			});
	} else {

		clusterCountScratch_.assign(constants.clusterCount, 0);
		for (const ClusterBoundsScratch& bounds :
			clusterBoundsScratch_) {
			visitClusters(bounds,
				[&](uint32_t clusterIndex) {
					++clusterCountScratch_[clusterIndex];
				});
		}
		for (uint32_t clusterIndex = 0;
			clusterIndex < constants.clusterCount;
			++clusterIndex) {
			LightClusterHeaderGPU& header =
				clusterHeaderScratch_[clusterIndex];
			header.offset = totalIndexCount;
			header.count =
				clusterCountScratch_[clusterIndex];
			totalIndexCount += header.count;
			maxLightsPerCluster = (std::max)(
				maxLightsPerCluster, header.count);
		}
		clusterLightIndexScratch_.resize(totalIndexCount);
		clusterCursorScratch_.assign(
			constants.clusterCount, 0);
		for (const ClusterBoundsScratch& bounds :
			clusterBoundsScratch_) {
			visitClusters(bounds,
				[&](uint32_t clusterIndex) {
					uint32_t& cursor =
						clusterCursorScratch_[clusterIndex];
					const LightClusterHeaderGPU& header =
						clusterHeaderScratch_[clusterIndex];
					if (cursor < header.count) {
						clusterLightIndexScratch_[
							header.offset + cursor] =
							bounds.lightIndex;
						++cursor;
					}
				});
			}
	}

	constants.maxLightsPerCluster = maxLightsPerCluster;
	clusterConstantsScratch_ = constants;
	FrameProfiler::GetInstance().SetClusterStatistics(
		constants.clusterCount, lightSet.GetLocalLightCount(),
		totalIndexCount, overflowCount);
}
