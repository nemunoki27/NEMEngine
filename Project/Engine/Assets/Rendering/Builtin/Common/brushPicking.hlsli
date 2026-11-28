#ifndef NEM_BRUSH_PICKING_HLSLI
#define NEM_BRUSH_PICKING_HLSLI

struct BrushPickingOutput {
	uint4 objectID : SV_Target0;
	uint4 surface : SV_Target1;
};

BrushPickingOutput BuildBrushPickingOutput(uint4 objectID, float3 worldPosition) {

	BrushPickingOutput output;
	output.objectID = objectID;
	float3 face = cross(ddx_fine(worldPosition), ddy_fine(worldPosition));
	float largest = max(abs(face.x), max(abs(face.y), abs(face.z)));
	output.surface = 0;
	if (largest > 0 && isfinite(largest)) {
		float3 normal = normalize(face / largest);
		uint3 packed = asuint((int3)round(normal * 511.0f)) & 1023u;
		output.surface = uint4(asuint(worldPosition), 0x80000000u | packed.x | (packed.y << 10) | (packed.z << 20));
	}
	return output;
}

#endif
