#ifndef NEM_LIGHT_CLUSTER_HLSLI
#define NEM_LIGHT_CLUSTER_HLSLI

struct LightClusterHeader {

	uint offset;
	uint count;
};

#if defined(NEM_FORWARD_LIGHT_CLUSTER)
#define NEM_LIGHT_CLUSTER_CBV b0, space6
#define NEM_LIGHT_CLUSTER_HEADERS t0, space6
#define NEM_LIGHT_CLUSTER_INDICES t1, space6
#else
#define NEM_LIGHT_CLUSTER_CBV b2
#define NEM_LIGHT_CLUSTER_HEADERS t9
#define NEM_LIGHT_CLUSTER_INDICES t11
#endif

cbuffer LightClusterConstants : register(NEM_LIGHT_CLUSTER_CBV) {

	uint clusterTileCountX;
	uint clusterTileCountY;
	uint clusterZSliceCount;
	uint clusterTileSize;

	float clusterNearClip;
	float clusterFarClip;
	float clusterSliceScale;
	float clusterSliceBias;

	uint clusterCount;
	uint clusterMaxLights;
	uint2 clusterViewportSize;
};
StructuredBuffer<LightClusterHeader> gLightClusterHeaders : register(NEM_LIGHT_CLUSTER_HEADERS);
StructuredBuffer<uint> gLightClusterIndices : register(NEM_LIGHT_CLUSTER_INDICES);

#undef NEM_LIGHT_CLUSTER_CBV
#undef NEM_LIGHT_CLUSTER_HEADERS
#undef NEM_LIGHT_CLUSTER_INDICES

bool ResolveLightClusterAt(int2 pixel, float viewDepth, out LightClusterHeader header) {

	header = (LightClusterHeader)0;
	if (clusterCount == 0u || clusterTileCountX == 0u ||
		clusterTileCountY == 0u || clusterZSliceCount == 0u) return false;

	uint2 tile = min(uint2(max(pixel, int2(0, 0))) / max(clusterTileSize, 1u),
		uint2(clusterTileCountX - 1u, clusterTileCountY - 1u));
	uint zSlice = (uint)clamp(floor(log2(max(viewDepth, clusterNearClip)) * clusterSliceScale + clusterSliceBias),
		0.0f, float(clusterZSliceCount - 1u));
	uint clusterIndex = (zSlice * clusterTileCountY + tile.y) * clusterTileCountX + tile.x;
	if (clusterCount <= clusterIndex) return false;

	header = gLightClusterHeaders[clusterIndex];
	return true;
}

#if defined(NEM_FORWARD_LIGHT_CLUSTER)
bool ResolveForwardLightCluster(float4 clip, bool orthographic, out LightClusterHeader header) {

	header = (LightClusterHeader)0;
	if (any(clusterViewportSize == 0u) || clusterCount == 0u) return false;

	// 透明面は不透明深度や出力先のViewportに頼らずにクラスタを引く
	if (clip.w <= 0.0f || any(clip.w < abs(clip.xy))) return false;
	float viewDepth = orthographic ? lerp(clusterFarClip, clusterNearClip, clip.z) : clip.w;
	if (viewDepth < clusterNearClip || clusterFarClip < viewDepth) return false;

	float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
	return ResolveLightClusterAt(int2(uv * clusterViewportSize), viewDepth, header);
}
#endif

#endif // NEM_LIGHT_CLUSTER_HLSLI
