#include "../Common/meshShaderSharedTypes.hlsli"

cbuffer BoundsConstants : register(b0) {
	uint meshletCount;
	uint groupWidth;
};
StructuredBuffer<MeshletDrawDesc> gMeshlets : register(t0);
StructuredBuffer<uint> gMeshletVertexIndices : register(t1);
StructuredBuffer<MeshInstance> gMeshInstances : register(t2);
StructuredBuffer<MeshVertex> gDeformedVertices : register(t3);
StructuredBuffer<MeshletBounds> gStaticBounds : register(t4);
RWStructuredBuffer<MeshletBounds> gDeformedBounds : register(u0);

groupshared float3 lower[64];
groupshared float3 upper[64];
groupshared uint invalid[64];

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {

	const uint meshletIndex = group.x + group.z * groupWidth;
	if (meshletIndex >= meshletCount) return;
	const uint outputIndex = group.y * meshletCount + meshletIndex;
	const MeshInstance instance = gMeshInstances[group.y];
	if ((instance.flags & (MESH_INSTANCE_FLAG_SKINNED | MESH_INSTANCE_FLAG_CLOTH)) == 0u) {
		if (lane == 0u) gDeformedBounds[outputIndex] = gStaticBounds[meshletIndex];
		return;
	}
	const MeshletDrawDesc meshlet = gMeshlets[meshletIndex];
	const uint base = (instance.flags & MESH_INSTANCE_FLAG_CLOTH) != 0u ? 0u : instance.skinnedVertexOffset;
	float3 position = 0;
	if (lane < meshlet.vertexCount) {
		position = gDeformedVertices[base + gMeshletVertexIndices[meshlet.vertexOffset + lane]].position.xyz;
	}
	lower[lane] = lane < meshlet.vertexCount ? position : 3.402823466e+38f;
	upper[lane] = lane < meshlet.vertexCount ? position : -3.402823466e+38f;
	invalid[lane] = any(!isfinite(position));
	GroupMemoryBarrierWithGroupSync();
	[unroll]
	for (uint stride = 32u; stride > 0u; stride >>= 1u) {
		if (lane < stride) {
			lower[lane] = min(lower[lane], lower[lane + stride]);
			upper[lane] = max(upper[lane], upper[lane + stride]);
			invalid[lane] |= invalid[lane + stride];
		}
		GroupMemoryBarrierWithGroupSync();
	}
	if (lane == 0u) {
		MeshletBounds bounds = (MeshletBounds)0;
		bounds.center = lower[0] * 0.5f + upper[0] * 0.5f;
		bounds.extents = max(abs(lower[0] - bounds.center), abs(upper[0] - bounds.center));
		bounds.radius = length(bounds.extents);
		bounds.coneCutoff = -1.0f;
		if (invalid[0] != 0u || meshlet.vertexCount == 0u || meshlet.vertexCount > 64u || !isfinite(bounds.radius)) bounds.radius = -1.0f;
		gDeformedBounds[outputIndex] = bounds;
	}
}
