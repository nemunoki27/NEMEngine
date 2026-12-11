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
	const uint2 sourceBase = destination * 2u;
	float farthestDepth = kSceneNearDepth;
	const uint sampleCountX =
		(sourceSize.x > destinationSize.x * 2u &&
			destination.x + 1u == destinationSize.x) ?
		3u : 2u;
	const uint sampleCountY =
		(sourceSize.y > destinationSize.y * 2u &&
			destination.y + 1u == destinationSize.y) ?
		3u : 2u;
	for (uint y = 0; y < sampleCountY; ++y) {
		for (uint x = 0; x < sampleCountX; ++x) {

			const uint2 source = sourceBase + uint2(x, y);
			if (all(source < sourceSize)) {
				farthestDepth = min(farthestDepth,
					gSourceDepth.Load(int3(source, 0)));
			}
		}
	}
	return farthestDepth;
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
	tileDepth[lane] = depth;
	for (uint mip = 1u; mip < outputMipCount; ++mip) {
		GroupMemoryBarrierWithGroupSync();
		uint step = 1u << (mip - 1u);
		if (all((pixel & (step * 2u - 1u)) == 0u)) {
			depth = min(min(tileDepth[lane], tileDepth[lane + step]),
				min(tileDepth[lane + 8u * step], tileDepth[lane + 9u * step]));
			tileDepth[lane] = depth;
			if (inRange) {
				if (mip == 1u) gOutputDepth1[pixel >> mip] = depth;
				else if (mip == 2u) gOutputDepth2[pixel >> mip] = depth;
				else gOutputDepth3[pixel >> mip] = depth;
			}
		}
	}
}
