#include "defaultMesh.hlsli"

groupshared MeshDispatchPayload payload;
groupshared uint visibleMask;
groupshared uint visibleOffsets[32];

//============================================================================
//	main
//============================================================================
[numthreads(32, 1, 1)]
void main(uint groupThreadID : SV_GroupThreadID, uint3 groupID : SV_GroupID) {

	const uint localMeshletIndex = groupID.x * 32u + groupThreadID;
	const uint instanceIndex = groupID.y;
	const uint meshletIndex = meshletOffset + localMeshletIndex;
	const bool inRange = instanceIndex < instanceCount && localMeshletIndex < meshletCount;
	bool visible = false;
	if (inRange) visible = IsMeshletVisible(meshletIndex, instanceIndex);

	uint visibleOffset, visibleCount;
	if (WaveGetLaneCount() >= 32u) {
		visibleOffset = WavePrefixCountBits(visible);
		visibleCount = WaveActiveCountBits(visible);
	} else {
		if (groupThreadID == 0u) visibleMask = 0u;
		GroupMemoryBarrierWithGroupSync();
		const uint bit = 1u << groupThreadID;
		if (visible) InterlockedOr(visibleMask, bit);
		GroupMemoryBarrierWithGroupSync();
		visibleOffset = countbits(visibleMask & (bit - 1u));
		visibleCount = countbits(visibleMask);
	}
	if (visible) visibleOffsets[visibleOffset] = groupThreadID;
	GroupMemoryBarrierWithGroupSync();

	// 1グループ内で共通のインスタンスと先頭番号を除き、相対番号を4件ずつ格納する
	if (groupThreadID == 0u) {
		payload.meshletBase = meshletOffset + groupID.x * 32u;
		payload.instanceIndex = instanceIndex;
	}
	const uint first = groupThreadID * 4u;
	if (first < visibleCount) {
		uint packed = visibleOffsets[first];
		[unroll]
		for (uint i = 1u; i < 4u; ++i) {
			if (first + i < visibleCount) packed |= visibleOffsets[first + i] << (8u * i);
		}
		payload.packedOffsets[groupThreadID] = packed;
	}

	DispatchMesh(visibleCount, 1, 1, payload);
}
