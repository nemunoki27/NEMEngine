#ifndef NEM_OCCLUSION_DIAGNOSTICS_HLSLI
#define NEM_OCCLUSION_DIAGNOSTICS_HLSLI

RWByteAddressBuffer gOcclusionDiagnostics : register(u0, space31);

// 先行、救済、遮蔽、対象外の件数は境界の表示上限を超えても数える
void RecordOcclusionCandidate(uint candidate, float3 center, float3 extent, uint status, uint triangles) {
	if (occlusionDiagnosticCount == 0u || status >= 4u) return;
	uint index;
	gOcclusionDiagnostics.InterlockedAdd(status * 4u, 1u, index);
	gOcclusionDiagnostics.InterlockedAdd(16u + status * 4u, triangles);
	if (index >= occlusionDiagnosticCount) return;
	const uint offset = 32u + (status * occlusionDiagnosticCount + index) * 24u;
	gOcclusionDiagnostics.Store3(offset, asuint(center));
	gOcclusionDiagnostics.Store3(offset + 12u, asuint(extent));
}
#endif
