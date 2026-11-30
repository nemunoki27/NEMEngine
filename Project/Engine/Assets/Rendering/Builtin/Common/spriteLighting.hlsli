#ifndef NEM_SPRITE_LIGHTING
#define NEM_SPRITE_LIGHTING

#include "descriptorHeapCompatibility.hlsli"

struct SpriteLightData {
	float4 color;
	float4 originAndRadius;
	float4 worldToLocal;
	float4 angleAndFalloff;
	float4 cookieAndNormal;
	uint4 options;
	float4 points[8];
};

cbuffer SpriteLightConstants : register(b0, space12) {
	uint gSpriteLightCount;
	uint3 gSpriteLightPadding;
	SpriteLightData gSpriteLights[64];
};

float2 SpriteLightPoint(SpriteLightData light, uint index) {
	float4 points = light.points[index >> 1u];
	return (index & 1u) == 0u ? points.xy : points.zw;
}

float SpriteLightPolygon(SpriteLightData light, float2 p) {
	bool inside = false;
	float distanceSquared = 1e30f;
	uint count = light.options.w;
	float2 a = SpriteLightPoint(light, count - 1u);
	for (uint i = 0u; i < count; ++i) {
		float2 b = SpriteLightPoint(light, i);
		float2 edge = b - a;
		float2 fromA = p - a;
		float t = saturate(dot(fromA, edge) / max(dot(edge, edge), 1e-8f));
		distanceSquared = min(distanceSquared, dot(fromA - edge * t, fromA - edge * t));
		if ((a.y < p.y) != (b.y < p.y)) {
			if (p.x < a.x + edge.x * (p.y - a.y) / edge.y) inside = !inside;
		}
		a = b;
	}
	return inside ? 1.0f : 1.0f - saturate(sqrt(distanceSquared) / max(light.angleAndFalloff.z, 1e-5f));
}

float3 EvaluateSpriteLighting(float3 baseColor, float3 worldPosition, float3 normal, float3x3 tangentToWorld,
	float4 mask, SamplerState samplerState) {
	float3 multiply = 0;
	float3 additive = 0;
	for (uint i = 0u; i < min(gSpriteLightCount, 64u); ++i) {
		SpriteLightData light = gSpriteLights[i];
		float3 source = light.color.rgb;
		float coverage = 1.0f;
		if (light.options.x != 0u) {
			float2 delta = worldPosition.xy - light.originAndRadius.xy;
			float2 p = float2(dot(delta, light.worldToLocal.xy), dot(delta, light.worldToLocal.zw));
			if (light.options.x == 1u) {
				float radius = length(p);
				coverage = 1.0f - saturate((radius - light.originAndRadius.z) /
					max(light.originAndRadius.w - light.originAndRadius.z, 1e-5f));
				coverage = pow(coverage, max(0.001f, 0.5f + light.angleAndFalloff.z * 2.0f));
				if (light.angleAndFalloff.w == 0.0f && 1e-5f < radius) {
					coverage *= saturate((p.y / radius - light.angleAndFalloff.x) /
						max(light.angleAndFalloff.y - light.angleAndFalloff.x, 1e-5f));
				}
			} else if (light.options.x == 2u) {
				coverage = SpriteLightPolygon(light, p);
			} else {
				float2 uv = p / light.cookieAndNormal.xy * float2(1, -1) + 0.5f;
				if (any(uv < 0.0f) || any(1.0f < uv)) continue;
				Texture2D<float4> cookie = NEM_TEXTURE2D(light.options.w);
				float4 texel = cookie.SampleLevel(samplerState, uv, 0);
				source *= texel.rgb;
				coverage = texel.a;
			}
			if (0.0f < light.cookieAndNormal.z) {
				float3 direction = float3(-delta, 0);
				float3 tangentLight = float3(dot(direction, tangentToWorld[0]), dot(direction, tangentToWorld[1]),
					light.cookieAndNormal.z);
				coverage *= saturate(dot(normal, normalize(tangentLight)));
			}
		}
		coverage *= saturate(light.color.a);
		if (light.options.y == 0u) {
			multiply = light.options.z == 0u ? multiply + source * coverage : lerp(multiply, source, coverage);
		} else {
			additive = light.options.z == 0u ? additive + source * coverage : lerp(additive, source, coverage);
		}
	}
	return baseColor * multiply * mask.r + additive * mask.g;
}

#endif
