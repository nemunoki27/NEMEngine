//============================================================================
//	include
//============================================================================
#include "defaultSprite.hlsli"
#include "../Common/temporalMotion.hlsli"

//============================================================================
//	output
//============================================================================
struct PSOutput {

	float4 color : SV_TARGET0;
};

//============================================================================
//	resources
//============================================================================
Texture2D<float4> baseColorTexture : register(t0, space2);
SamplerState gSampler : register(s0);

cbuffer MaterialParameters : register(b3) {

	float4 color;
};

StructuredBuffer<PSInstance> gPSInstances : register(t2);

//============================================================================
//	main
//============================================================================
PSOutput main(VSOutput input) {

	PSInstance instance = gPSInstances[input.instanceID];

	float4 transformUV = mul(float4(input.texcoord, 0.0f, 1.0f), instance.uvMatrix);
	float4 textureColor = baseColorTexture.Sample(gSampler, transformUV.xy);

	PSOutput output;
	output.color = ApplyShineHighlight(textureColor * (useInstanceColor != 0u ? instance.instanceColor : color), input.texcoord, instance.shine);

	return output;
}

uint4 PickSprite(VSOutput input) : SV_Target0 {

	clip(main(input).color.a - 1.0f / 255.0f);
	return uint4(gPSInstances[input.instanceID].entity, 0u, 1u);
}
