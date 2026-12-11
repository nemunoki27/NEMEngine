#include "defaultMesh.hlsli"

groupshared MeshDispatchPayload payload;
groupshared uint visibleMask;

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
	if (visible) {

		payload.meshletIndices[visibleOffset] = meshletIndex;
		payload.instanceIndices[visibleOffset] = instanceIndex;
	}
	GroupMemoryBarrierWithGroupSync();

	DispatchMesh(visibleCount, 1, 1, payload);
}
