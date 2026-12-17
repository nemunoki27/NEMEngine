//============================================================================
//	include
//============================================================================
#include "primitive2D.hlsli"

//============================================================================
//	resources
//============================================================================
cbuffer MaterialParameters : register(b3) {

	float4 color;
};
Texture2D<float4> baseColorTexture : register(t0, space2);
StructuredBuffer<PrimitiveInstance> gInstances : register(t1);
SamplerState gSampler : register(s0);

//============================================================================
//	output
//============================================================================
struct PSOutput {

	float4 color : SV_TARGET0;
};

//============================================================================
//	main
//============================================================================
PSOutput main(VSOutput input) {

	// ベースカラー = マテリアル色 × テクスチャ、ライティングは行わない
	float2 uv = 0.0f.xx;
	[branch]
	if ((unassignedMaterialTextureMask & 1u) == 0u) {
		uv = ResolvePrimitivePixelUV(input.texcoord,
			input.uvCoordinates, input.ringParams, input.uvBasis);
	}
	const HexTilingData hex = BuildHexTiling(uv, input.hexTiling);
	float4 baseColor = SamplePrimitiveMaterialTexture(baseColorTexture, gSampler, hex,
		unassignedMaterialTextureMask, 0u) *
		(useInstanceColor != 0u ? gInstances[input.instanceID].instanceColor : color);

	PSOutput output;
	output.color = baseColor;
	output.color = ApplyShineHighlight(output.color, input.shineUV, gInstances[input.instanceID].shine);
	return output;
}

uint4 PickPrimitive2D(VSOutput input) : SV_Target0 {

	clip(main(input).color.a - 1.0f / 255.0f);
	return uint4(gInstances[input.instanceID].entity, 0u, 1u);
}
