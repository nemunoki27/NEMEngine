#include "DecalPass.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Decals/DecalCollector.h>
#include <Engine/Core/Rendering/Decals/DecalProjection.h>
#include <Engine/Core/Rendering/Meshes/Utility/MeshBoundsUtility.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>

// c++
#include <span>

namespace {

	// 配置とMaterialと候補の変更を同じ世代へまとめる
	template<typename T>
	void HashValues(uint64_t& hash, const std::vector<T>& values) {

		for (const std::byte byte : std::as_bytes(std::span<const T>(values))) {
			hash = (hash ^ std::to_integer<uint8_t>(byte)) * 1099511628211ull;
		}
	}
}

void Engine::DecalPass::Prepare(GraphicsCore& graphicsCore, SceneExecutionContext& context, State& state) {

	DecalCollector::Collect(graphicsCore, *deps_.assetLibrary, context, state.items);
	const bool raytracingEnabled = context.raytracing.tlasResource && graphicsCore.GetDXObject().ShouldUseDispatchRays();
	if (state.items.empty() && !raytracingEnabled) return;
	state.decalInputs.clear();
	for (const auto& item : state.items) state.decalInputs.push_back(item.gpu);
	uint64_t hash = 14695981039346656037ull;
	HashValues(hash, state.decalInputs);
	for (const auto& item : state.items) {
		Algorithm::HashCombine(hash, item.graphWords.size());
		HashValues(hash, item.graphWords);
	}
	if (raytracingEnabled && !state.items.empty()) {
		Algorithm::HashCombine(hash, raytracingEnabled);
		Algorithm::HashCombine(hash, context.raytracing.geometryGeneration);
		Algorithm::HashCombine(hash, context.raytracing.materialGeneration);
	}
	if (hash == 0) hash = 1;
	if (hash != state.sourceRevision) {
		BuildCandidates(context, state, raytracingEnabled);
		state.sourceRevision = hash;
	}
	if (!state.initialized) {
		auto* device = graphicsCore.GetDXObject().GetDevice();
		auto* descriptors = &graphicsCore.GetSRVDescriptor();
		state.decals.Init(device, descriptors);
		state.receivers.Init(device, descriptors);
		state.candidates.Init(device, descriptors);
		state.initialized = true;
	}
	auto& uploaded = state.uploadedRevisions[GraphicsFrameState::GetCurrentIndex()];
	if (uploaded != state.contentRevision || !state.decals.GetResource() || !state.receivers.GetResource() || !state.candidates.GetResource()) {
		state.decals.Upload(state.gpuData);
		state.receivers.Upload(state.ranges);
		state.candidates.Upload(state.indices);
		uploaded = state.contentRevision;
	} else {
		state.decals.RetainCurrentForFrame();
		state.receivers.RetainCurrentForFrame();
		state.candidates.RetainCurrentForFrame();
	}
	const auto publish = [&](const char* name, const auto& buffer, uint32_t count, uint32_t stride) {
		context.bufferRegistry.Register({.alias = name, .resource = buffer.GetResource(), .gpuAddress = buffer.GetGPUAddress(),
			.srvGPUHandle = buffer.GetGPUHandle(), .elementCount = count, .stride = stride});
	};
	publish("gDecals", state.decals, state.decalCount, sizeof(DecalGPUData));
	publish("gDecalReceiverRanges", state.receivers, state.receiverCount, sizeof(DecalReceiverRange));
	publish("gDecalReceiverIndices", state.candidates, static_cast<uint32_t>(state.indices.size()), sizeof(uint32_t));
	if (constantFrameSerial_ != GraphicsFrameState::GetFrameSerial()) {
		constants_.BeginFrame();
		constantFrameSerial_ = GraphicsFrameState::GetFrameSerial();
	}
	const uint32_t counts[]{state.decalCount, state.receiverCount, 0, 0};
	const auto allocation = constants_.AllocateAndUpload(graphicsCore.GetDXObject().GetResourceRetirement(),
		graphicsCore.GetDXObject().GetDevice(), counts);
	context.bufferRegistry.Register({.alias = "DecalSceneConstants", .gpuAddress = allocation.gpuAddress});
	// 削除や設定変更を反射の蓄積履歴へ伝える
	context.raytracing.materialGeneration ^= state.contentRevision + 0x9e3779b97f4a7c15ull +
		(context.raytracing.materialGeneration << 6) + (context.raytracing.materialGeneration >> 2);
}

void Engine::DecalPass::BuildCandidates(SceneExecutionContext& context, State& state, bool raytracingEnabled) {

	state.gpuData = state.decalInputs;
	const uint32_t decalCount = static_cast<uint32_t>(state.gpuData.size());
	const auto& raytracing = context.raytracing;
	state.ranges.assign(raytracingEnabled && decalCount != 0 ? raytracing.geometryBounds.size() : 0, {});
	state.indices.clear();
	// 反射先のGeometryと交差する投影だけをShaderへ渡す
	for (size_t index = 0; index < state.ranges.size() && decalCount > 0; ++index) {
		const auto& bounds = raytracing.geometryBounds[index];
		if (!bounds.receiveDecals || bounds.instanceIndex >= raytracing.instanceWorldMatrices.size() ||
			bounds.instanceIndex >= raytracing.instanceData.size()) continue;
		const auto& matrix = raytracing.instanceWorldMatrices[bounds.instanceIndex];
		Vector3 center = bounds.center;
		float radius = bounds.radius;
		MeshBoundsUtility::TransformSphere(matrix, center, radius);
		const uint32_t mask = raytracing.instanceData[bounds.instanceIndex].renderFlags >> 8u;
		auto& range = state.ranges[index];
		range.offset = static_cast<uint32_t>(state.indices.size());
		for (uint32_t decal = 0; decal < decalCount; ++decal) {
			const auto& data = state.gpuData[decal];
			if ((mask & data.receiverMask) && DecalProjectionUtility::Intersects(data.worldToDecal, center, radius)) {
				state.indices.push_back(decal);
				++range.count;
			}
		}
	}
	// Geometryの候補列の後に投影式を置き、RasterとDXRで同じSRVから読む
	for (size_t i = 0; i < state.items.size(); ++i) {
		const auto& words = state.items[i].graphWords;
		if (words.empty()) continue;
		state.gpuData[i].graphOffset = static_cast<uint32_t>(state.indices.size());
		state.indices.insert(state.indices.end(), words.begin(), words.end());
	}
	// 小さな空Bufferも正しい範囲数と組み合わせて公開する
	state.decalCount = decalCount;
	state.receiverCount = static_cast<uint32_t>(state.ranges.size());
	uint64_t hash = 14695981039346656037ull;
	HashValues(hash, state.gpuData);
	HashValues(hash, state.ranges);
	HashValues(hash, state.indices);
	state.contentRevision = hash ? hash : 1;
	if (state.gpuData.empty()) state.gpuData.emplace_back().channels = 0;
	if (state.ranges.empty()) state.ranges.emplace_back();
	if (state.indices.empty()) state.indices.push_back(0);
}
