#ifndef NEM_PRIMITIVE2D_HLSLI
#define NEM_PRIMITIVE2D_HLSLI

#include "primitiveUV.hlsli"

//============================================================================
//	Primitive2D 共有型
//	頂点とインスタンスは3D描画と共用し、正射投影で前方描画する
//============================================================================
cbuffer ViewConstants : register(b0) {

	float4x4 viewProjection;
	float4x4 unjitteredViewProjection;
	float4x4 previousViewProjection;
	float3 cameraPosition;
	uint frameSerial;
	float materialPadding;
	uint unassignedMaterialTextureMask;
	uint useInstanceColor;
	float _viewPad;
	float4 geometryBounds;
	float4 planarUVBounds;
};

#include "../Common/shineHighlight.hlsli"

struct PrimitiveInstance {

	float4x4 worldMatrix;
	float4x4 previousWorldMatrix;
	float4x4 uvMatrix;
	float4 shapeParams0;
	float4 shapeParams1;
	float4 instanceColor;
	float4 centerColor;
	float4 bottomColor;
	uint flags;
	uint motionFrameSerial;
	uint2 entity;
	float4 hexTiling;
	ShineHighlightData shine;
};
static const uint PRIMITIVE_INSTANCE_FLAG_FLIP_SCREEN_V = 1u << 5;

struct VSOutput {

	float4 position : SV_POSITION;
	float2 texcoord : TEXCOORD0;
	float2 localTexcoord : TEXCOORD1;
	float4 uvCoordinates : TEXCOORD2;
	nointerpolation float4 ringParams : TEXCOORD3;
	nointerpolation float4 uvBasis : TEXCOORD4;
	nointerpolation uint instanceID : TEXCOORD5;
	nointerpolation float4 hexTiling : TEXCOORD6;
	float2 shineUV : TEXCOORD7;
};

float2 ResolvePrimitive2DTexcoord(
	float2 uv,
	PrimitiveInstance instance) {

	if ((instance.flags &
		PRIMITIVE_INSTANCE_FLAG_FLIP_SCREEN_V) != 0u) {

		uv.y = 1.0f - uv.y;
	}
	return uv;
}

VSOutput BuildPrimitive2DVertexOutput(
	float3 localPosition,
	float2 uv,
	PrimitiveInstance instance, uint instanceID) {

	VSOutput output;
	output.instanceID = instanceID;
	output.shineUV = (localPosition.xy - planarUVBounds.xy) * planarUVBounds.zw;
	output.hexTiling = instance.hexTiling;
	float4 worldPosition = mul(
		float4(localPosition, 1.0f),
		instance.worldMatrix);
	output.position = mul(worldPosition, viewProjection);
	output.localTexcoord = ResolvePrimitive2DTexcoord(
		uv, instance);
	output.uvCoordinates = float4(localPosition.xy, output.localTexcoord);
	output.ringParams = instance.shapeParams1.z > 0.5f ? instance.shapeParams0 : 0.0f.xxxx;
	output.uvBasis = float4(instance.uvMatrix[0].xy, instance.uvMatrix[1].xy);
	output.texcoord = mul(
		float4(output.localTexcoord, 0.0f, 1.0f),
		instance.uvMatrix).xy;
	return output;
}

VSOutput BuildPrimitive2DVertexOutput(float3 localPosition, float2 uv, PrimitiveInstance instance) {

	return BuildPrimitive2DVertexOutput(localPosition, uv, instance, 0u);
}

#endif // NEM_PRIMITIVE2D_HLSLI
