#include "../Mesh/Common/meshShaderSharedTypes.hlsli"

cbuffer FoliageDispatch : register(b0) {
	uint vertexCount;
};
StructuredBuffer<MeshInstance> gFoliageInstance : register(t0);
StructuredBuffer<MeshVertex> gRestVertices : register(t1);
StructuredBuffer<uint> gVertexSubMeshes : register(t2);
StructuredBuffer<SubMeshShaderData> gFoliageSubMeshes : register(t3);
StructuredBuffer<float4> gFoliageMasks : register(t4);
RWStructuredBuffer<MeshVertex> gBentVertices : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {

	if (id.x >= vertexCount) return;
	MeshInstance instance = gFoliageInstance[0];
	MeshVertex vertex = gRestVertices[id.x];
	float mask = instance.foliageMask != 0u ? saturate(gFoliageMasks[id.x].x) : 1.0f;
	ApplyFoliageBend(vertex, instance, gFoliageSubMeshes[gVertexSubMeshes[id.x]], mask);
	gBentVertices[id.x] = vertex;
}
