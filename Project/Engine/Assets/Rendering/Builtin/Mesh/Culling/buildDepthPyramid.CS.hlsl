#include "../../Common/sceneViewDepth.hlsli"
//============================================================================
//	resources
//============================================================================
cbuffer DepthPyramidConstants : register(b0) {

	uint2 sourceSize;
	uint2 destinationSize;
	uint copySource;
	uint outputMipCount;
	uint2 _pad0;
};
Texture2D<float> gSourceDepth : register(t0);
RWTexture2D<float> gOutputDepth : register(u0);
RWTexture2D<float> gOutputDepth1 : register(u1);
RWTexture2D<float> gOutputDepth2 : register(u2);
RWTexture2D<float> gOutputDepth3 : register(u3);
groupshared float tileDepth[64];

float ReduceSource(uint2 destination) {
	if (copySource != 0u) return gSourceDepth.Load(int3(destination, 0));
	const uint2 first = destination * 2u;
	const uint2 second = min(first + 1u, sourceSize - 1u);
	float depth = min(
		min(gSourceDepth.Load(int3(first, 0)), gSourceDepth.Load(int3(second.x, first.y, 0))),
		min(gSourceDepth.Load(int3(first.x, second.y, 0)), gSourceDepth.Load(int3(second, 0))));
	const bool2 extra = (first + 3u == sourceSize);
	if (extra.x) {
		depth = min(depth, min(gSourceDepth.Load(int3(first.x + 2u, first.y, 0)),
			gSourceDepth.Load(int3(first.x + 2u, second.y, 0))));
	}
	if (extra.y) {
		depth = min(depth, min(gSourceDepth.Load(int3(first.x, first.y + 2u, 0)),
			gSourceDepth.Load(int3(second.x, first.y + 2u, 0))));
	}
	if (all(extra)) depth = min(depth, gSourceDepth.Load(int3(first + 2u, 0)));
	return depth;
}

//============================================================================
//	main
//============================================================================
[numthreads(8, 8, 1)]
void main(uint3 dispatchID : SV_DispatchThreadID, uint lane : SV_GroupIndex) {

	const uint2 pixel = dispatchID.xy;
	const bool inRange = all(pixel < destinationSize);
	float depth = kSceneNearDepth;
	if (inRange) {
		depth = ReduceSource(pixel);
		gOutputDepth[pixel] = depth;
	}
	if (outputMipCount == 1u) return;

	// 奇数端が隣のグループにまたがる場合も、最後のペアに余った行と列を含める
	const uint2 pairedSize = max(destinationSize & ~1u, 1u);
	const bool paired = all(pixel < pairedSize);
	if (paired) {
		const bool2 extra = (pixel + 2u == destinationSize) & ((destinationSize & 1u) != 0u);
		if (extra.x) depth = min(depth, ReduceSource(pixel + uint2(1u, 0u)));
		if (extra.y) depth = min(depth, ReduceSource(pixel + uint2(0u, 1u)));
		if (all(extra)) depth = min(depth, ReduceSource(pixel + 1u));
	} else {
		depth = kSceneNearDepth;
	}
	tileDepth[lane] = depth;
	for (uint mip = 1u; mip < outputMipCount; ++mip) {
		GroupMemoryBarrierWithGroupSync();
		uint step = 1u << (mip - 1u);
		if (all((pixel & (step * 2u - 1u)) == 0u)) {
			depth = min(min(tileDepth[lane], tileDepth[lane + step]),
				min(tileDepth[lane + 8u * step], tileDepth[lane + 9u * step]));
			tileDepth[lane] = depth;
			if (paired) {
				if (mip == 1u) gOutputDepth1[pixel >> mip] = depth;
				else if (mip == 2u) gOutputDepth2[pixel >> mip] = depth;
				else gOutputDepth3[pixel >> mip] = depth;
			}
		}
	}
}
