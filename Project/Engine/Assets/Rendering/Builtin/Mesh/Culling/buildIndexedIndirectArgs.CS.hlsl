//============================================================================
//	include
//============================================================================
#include "../Common/meshShaderSharedTypes.hlsli"

//============================================================================
//	resources
//============================================================================
cbuffer IndirectArgsConstants : register(b0) {

	uint indexCount;
	uint clusterMode;
	uint firstCandidate;
	uint candidateCount;
	float3 subMeshBoundsCenter;
	float subMeshBoundsRadius;
};
cbuffer ViewConstants : register(b1) {

#include "../Common/meshViewFields.hlsli"
};
cbuffer MeshDrawConstants : register(b2) {

#include "../Common/meshDrawFields.hlsli"
};
StructuredBuffer<MeshInstance> gMeshInstances : register(t0);
StructuredBuffer<SubMeshShaderData> gSubMeshes : register(t3, space1);
Texture2D<float> gOcclusionDepthPyramid : register(t1);
Texture2D<float> gPreviousOcclusionDepthPyramid : register(t2);
StructuredBuffer<MeshletDrawDesc> gMeshlets : register(t0, space1);
StructuredBuffer<MeshletBounds> gMeshletBounds : register(t4, space1);
struct OrderedClusterBounds { float3 center; uint firstIndex; float3 extents; uint padding; };
StructuredBuffer<OrderedClusterBounds> gOrderedClusters : register(t5, space1);
RWStructuredBuffer<MeshInstance> gVisibleMeshInstances : register(u0);
RWByteAddressBuffer gIndexedIndirectArgs : register(u1);

#define NEM_OCCLUSION_DEPTH_PYRAMID gOcclusionDepthPyramid
#define NEM_PREVIOUS_OCCLUSION_DEPTH_PYRAMID gPreviousOcclusionDepthPyramid
#include "../../Common/CullingHelpers.hlsli"
#include "../../Common/OcclusionCandidate.hlsli"
#include "../../Common/occlusionDiagnostics.hlsli"

void EncapsulateSphere(inout float3 center, inout float radius, float3 addCenter, float addRadius) {

	float3 diff = addCenter - center;
	float dist = length(diff);
	if (dist + addRadius <= radius) {
		return;
	}
	if (dist + radius <= addRadius) {
		center = addCenter;
		radius = addRadius;
		return;
	}

	float newRadius = (radius + dist + addRadius) * 0.5f;
	if (dist > 0.00001f) {
		center += diff * ((newRadius - radius) / dist);
	}
	radius = newRadius;
}

// 背面法アウトラインでBoundsへ加えるモデル空間方向の膨張量
float ResolveOutlineCullLocalExpansion() {
	return invertedHullOutlinePass != 0u ? outlineMaxModelExpansion : 0.0f;
}
// Camera Z Offsetによるワールド方向の追加膨張量
float ResolveOutlineCullWorldExtra() {
	return invertedHullOutlinePass != 0u ? outlineMaxAbsCameraZOffset : 0.0f;
}

void CalcInstanceCullBounds(MeshInstance instance, out float3 center, out float radius) {

	const float outlineLocal = ResolveOutlineCullLocalExpansion();
	const float outlineWorldExtra = ResolveOutlineCullWorldExtra() + GetFoliageWorldExpansion(instance);

	if (subMeshBoundsRadius >= 0.0f && firstCandidate < instance.subMeshCount) {
		float4x4 world = mul(gSubMeshes[instance.subMeshDataOffset + firstCandidate].localMatrix, instance.worldMatrix);
		center = mul(float4(subMeshBoundsCenter, 1), world).xyz;
		radius = (subMeshBoundsRadius + maxDisplacement + outlineLocal) * GetMatrixMaxScale(world) + outlineWorldExtra;
		return;
	}
	center = mul(float4(meshBoundsCenter, 1.0f), instance.worldMatrix).xyz;
	radius = (meshBoundsRadius + outlineLocal) * GetMatrixMaxScale(instance.worldMatrix) + outlineWorldExtra;
	if (instance.subMeshCount == 0u) {
		return;
	}

	bool initialized = false;
	for (uint i = 0; i < instance.subMeshCount; ++i) {

		SubMeshShaderData subMesh = gSubMeshes[instance.subMeshDataOffset + i];

		// 実描画はsubMesh.localMatrixをworldMatrixの前に掛けるため、カリングBoundsも同じ空間で膨らませる
		float3 localCenter = mul(float4(meshBoundsCenter, 1.0f), subMesh.localMatrix).xyz;
		float localRadius = (meshBoundsRadius + outlineLocal) * GetMatrixMaxScale(subMesh.localMatrix);
		float3 worldCenter = mul(float4(localCenter, 1.0f), instance.worldMatrix).xyz;
		float worldRadius = localRadius * GetMatrixMaxScale(instance.worldMatrix) + outlineWorldExtra;

		if (!initialized) {
			center = worldCenter;
			radius = worldRadius;
			initialized = true;
			continue;
		}
		EncapsulateSphere(center, radius, worldCenter, worldRadius);
	}
}

float CalcProjectedPixelRadius(float3 center, float radius) {

	float2 radiusXY = CalcProjectedPixelRadiusXY(
		cullingViewProjection, cullingView, cullingNearClip, cullingProjectionScale,
		cullingViewSize, contributionPixelThreshold, center, radius);
	return max(radiusXY.x, radiusXY.y);
}

bool HasContribution(float3 center, float radius) {

	if (contributionCullingEnabled == 0u) {
		return true;
	}
	return CalcProjectedPixelRadius(center, radius) >= contributionPixelThreshold;
}

bool IsInstanceVisible(uint index, MeshInstance instance) {

	if (occlusionCullingEnabled == 4u) return false;
	if (cullingEnabled == 0u || deformedBoundsStride != 0u) {
		if (occlusionCullingEnabled == 3u || occlusionCullingEnabled == 5u) return false;
		if (occlusionDiagnosticCount != 0u) {
			float3 center;
			float radius;
			CalcInstanceCullBounds(instance, center, radius);
			RecordOcclusionCandidate(index, center, radius.xxx, 3u, indexCount / 3u);
		}
		return true;
	}

	float3 center;
	float radius;
	CalcInstanceCullBounds(instance, center, radius);
	if (frustumCullingEnabled != 0u &&
		!IsSphereInFrustum(cullingViewProjection, center, radius)) {
		return false;
	}
	if (!HasContribution(center, radius)) {
		return false;
	}
	const float4x4 identity = float4x4(1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1);
	uint status = ClassifyOcclusionCandidate(center, radius.xxx, identity, 0);
	RecordOcclusionCandidate(index, center, radius.xxx, status, indexCount / 3u);
	return IsOcclusionCandidateDrawn(status);
}

uint FirstClusterRunEnd(uint4 ends, uint lane) {
	// waveは最大128lane。先頭より後ろの最初の終端を取る
	uint word = lane >> 5;
	uint bits = ends[word] & (0xffffffffu << (lane & 31u));
	if (bits) return word * 32u + firstbitlow(bits);
	[unroll] for (uint next = 1u; next < 4u; ++next) {
		if (next > word && ends[next]) return next * 32u + firstbitlow(ends[next]);
	}
	return lane;
}

void BuildClusterCommand(uint threadIndex) {
	if (threadIndex >= candidateCount) return;
	uint candidate = firstCandidate + threadIndex;
	uint instanceID = candidate / meshletCount;
	uint clusterID = meshletOffset + candidate % meshletCount;
	MeshInstance instance = gMeshInstances[instanceID];
	MeshletDrawDesc cluster = gMeshlets[clusterID];
	SubMeshShaderData sub = gSubMeshes[instance.subMeshDataOffset + cluster.subMeshIndex];
	MeshletBounds bounds = gMeshletBounds[clusterID + instanceID * deformedBoundsStride];
	float4x4 world = mul(sub.localMatrix, instance.worldMatrix);
	uint startIndex = 3u * cluster.primitiveOffset;
	uint primitiveBase = 0x80000000u | cluster.primitiveOffset;
	if (clusterMode == 3u) {
		OrderedClusterBounds ordered = gOrderedClusters[clusterID];
		bounds.center = ordered.center;
		bounds.extents = ordered.extents;
		bounds.radius = length(ordered.extents);
		startIndex = ordered.firstIndex;
		primitiveBase = (startIndex - meshIndexOffset) / 3u;
	}
	float expansion = GetFoliageWorldExpansion(instance) + maxDisplacement * GetMatrixMaxScale(world);
	float3 center = mul(float4(bounds.center, 1), world).xyz;
	float radius = bounds.radius * GetMatrixMaxScale(world) + expansion;
	float3 extent = mul(bounds.extents, abs((float3x3)world)) + expansion;
	bool orderedDeformed = clusterMode == 3u && deformedBoundsStride != 0u;
	bool groupVisible = subMeshGroupIndex == 0xffffffffu || sub.renderGroupIndex == subMeshGroupIndex;
	uint status = 4u;
	if (groupVisible && occlusionCullingEnabled != 4u) {
		if (orderedDeformed || bounds.radius < 0.0f || cullingEnabled == 0u) {
			status = (occlusionCullingEnabled == 3u || occlusionCullingEnabled == 5u) ? 4u : 3u;
		} else if ((!frustumCullingEnabled || IsSphereInFrustum(cullingViewProjection, center, radius)) && HasContribution(center, radius)) {
			bool testCone = clusterMode == 2u && normalConeCullingEnabled != 0u && bounds.coneCutoff >= 0.5f && expansion == 0;
			if (!testCone || IsTransformedNormalConeVisible(bounds.coneAxis, bounds.coneCutoff,
				cullingCameraPos - center, bounds.radius, (float3x3)world)) {
				status = ClassifyOcclusionCandidate(bounds.center, bounds.extents, world, expansion);
			}
		}
	}
	RecordOcclusionCandidate(candidate, center, extent, status, cluster.primitiveCount);
	bool visible = IsOcclusionCandidateDrawn(status);
	uint slot = threadIndex;
	uint indexCountForDraw = 3u * cluster.primitiveCount;
	if (clusterMode == 2u) {
		// 連続して見える範囲は同じInstance・Primitive番号のまま1コマンドで描画する
		uint lane = WaveGetLaneIndex();
		uint next = min(lane + 1u, WaveGetLaneCount() - 1u);
		uint previous = lane ? lane - 1u : 0u;
		uint4 active = WaveActiveBallot(true);
		bool nextActive = lane != next && (active[next >> 5] & (1u << (next & 31u))) != 0;
		bool previousActive = lane != previous && (active[previous >> 5] & (1u << (previous & 31u))) != 0;
		bool nextVisible = WaveReadLaneAt(visible, next);
		uint nextInstance = WaveReadLaneAt(instanceID, next);
		uint nextIndex = WaveReadLaneAt(startIndex, next);
		bool joinNext = nextActive && visible && nextVisible && instanceID == nextInstance && startIndex + indexCountForDraw == nextIndex;
		bool joinsPrevious = WaveReadLaneAt(joinNext, previous);
		bool first = visible && !(previousActive && joinsPrevious);
		uint4 ends = WaveActiveBallot(visible && !joinNext);
		uint endIndex = WaveReadLaneAt(startIndex + indexCountForDraw, FirstClusterRunEnd(ends, lane));
		indexCountForDraw = endIndex - startIndex;
		uint count = WaveActiveCountBits(first);
		uint prefix = WavePrefixCountBits(first);
		uint base = 0;
		if (WaveIsFirstLane() && count) gIndexedIndirectArgs.InterlockedAdd(0, count, base);
		base = WaveReadLaneFirst(base);
		if (!first) return;
		slot = base + prefix;
	}
	uint address = 4u + slot * 28u;
	gIndexedIndirectArgs.Store4(address, uint4(instanceID, primitiveBase, indexCountForDraw, visible ? 1u : 0u));
	gIndexedIndirectArgs.Store3(address + 16u, uint3(startIndex, 0, 0));
}

void AppendVisibleInstance(MeshInstance instance) {

	uint visibleIndex = 0u;
	gIndexedIndirectArgs.InterlockedAdd(4u, 1u, visibleIndex);
	gVisibleMeshInstances[visibleIndex] = instance;
}

//============================================================================
//	main
//============================================================================
[numthreads(256, 1, 1)]
void main(uint groupThreadID : SV_GroupThreadID, uint3 dispatchID : SV_DispatchThreadID) {

	if (clusterMode == 1u) {
		if (!dispatchID.x) gIndexedIndirectArgs.Store(0, 0);
		return;
	}
	if (clusterMode != 0u) {
		if (clusterMode == 2u && candidateCount <= 256u) {
			if (groupThreadID == 0u) gIndexedIndirectArgs.Store(0, 0);
			DeviceMemoryBarrierWithGroupSync();
		}
		BuildClusterCommand(dispatchID.x);
		return;
	}

	if (groupThreadID == 0) {

		gIndexedIndirectArgs.Store(0u, indexCount);
		gIndexedIndirectArgs.Store(4u, 0u);
		gIndexedIndirectArgs.Store(8u, meshIndexOffset);
		gIndexedIndirectArgs.Store(12u, 0u);
		gIndexedIndirectArgs.Store(16u, 0u);
	}
	// UAVの初期化を全スレッドへ反映してから加算する
	DeviceMemoryBarrierWithGroupSync();
	if (preserveInstanceOrder != 0u) {
		if (groupThreadID == 0u) {
			for (uint i = 0u; i < instanceCount; ++i) {
				MeshInstance instance = gMeshInstances[i];
				if (IsInstanceVisible(i, instance)) {
					AppendVisibleInstance(instance);
				}
			}
		}
		return;
	}

	for (uint i = groupThreadID; i < instanceCount; i += 256u) {

		MeshInstance instance = gMeshInstances[i];
		if (!IsInstanceVisible(i, instance)) {
			continue;
		}

		AppendVisibleInstance(instance);
	}
}
