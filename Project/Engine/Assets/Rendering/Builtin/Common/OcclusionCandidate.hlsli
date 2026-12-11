#ifndef NEM_OCCLUSION_CANDIDATE_HLSLI
#define NEM_OCCLUSION_CANDIDATE_HLSLI

bool OcclusionBoxHidden(Texture2D<float> pyramid, float4x4 viewProjection, float3 center,
	float3 extent, float4x4 world, float expansion) {
	float2 uvMin, uvMax;
	float nearest;
	if (!ProjectOcclusionBox(center, extent, world, expansion, viewProjection, uvMin, uvMax, nearest)) return false;
	uint width, height, count, mip;
	uint2 lo, hi;
	pyramid.GetDimensions(0, width, height, count);
	if (!ResolveHiZSampleBounds(uint2(width, height), count, saturate(uvMin), saturate(uvMax), mip, lo, hi)) return false;
	float farthest = min(min(pyramid.Load(int3(lo, mip)), pyramid.Load(int3(hi, mip))),
		min(pyramid.Load(int3(lo.x, hi.y, mip)), pyramid.Load(int3(hi.x, lo.y, mip))));
	return IsBehindHiZ(nearest, farthest);
}

uint ClassifyOcclusionCandidate(float3 center, float3 extent, float4x4 world, float expansion) {
	if (occlusionCullingEnabled == 0u) return 3u;
	if (occlusionCullingEnabled == 4u) return 4u;
	// 可視化時だけ、深度プリパスから復帰した候補も区別する
	if (occlusionCullingEnabled == 6u) {
		if (OcclusionBoxHidden(NEM_OCCLUSION_DEPTH_PYRAMID, cullingViewProjection, center, extent, world, expansion)) return 2u;
		return OcclusionBoxHidden(NEM_PREVIOUS_OCCLUSION_DEPTH_PYRAMID, previousOcclusionViewProjection,
			center, extent, world, expansion) ? 1u : 0u;
	}
	if (occlusionCullingEnabled >= 2u) {
		bool previousHidden = OcclusionBoxHidden(NEM_PREVIOUS_OCCLUSION_DEPTH_PYRAMID, previousOcclusionViewProjection,
			center, extent, world, expansion);
		if (occlusionCullingEnabled == 2u) return previousHidden ? 4u : 0u;
		if (!previousHidden) return 4u;
		if (occlusionCullingEnabled == 5u) return 1u;
	}
	if (OcclusionBoxHidden(NEM_OCCLUSION_DEPTH_PYRAMID, cullingViewProjection, center, extent, world, expansion)) return 2u;
	return occlusionCullingEnabled == 3u ? 1u : 0u;
}

bool IsOcclusionCandidateDrawn(uint status) {
	return status == 0u || status == 1u || status == 3u;
}
#endif
