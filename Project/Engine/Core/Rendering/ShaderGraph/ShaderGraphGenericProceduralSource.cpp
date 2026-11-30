#include "ShaderGraphGenericSource.h"

//============================================================================
//	include
//============================================================================

std::string Engine::ShaderGraphStageSource::BuildGenericProceduralFunctions() {

	return R"hlsl(
// Unityの既定ノイズと同じTchouハッシュを使う
float2 ShaderGraphNoiseHash(float2 p) {
	uint2 cell = asuint(int2(round(p)));
	uint mixedY = cell.y ^ 1103515245u;
	uint mixedX = (cell.x + mixedY) * mixedY;
	mixedX = (mixedX ^ (mixedX >> 5u)) * 0x27d4eb2du;
	return float2(uint2(mixedX, mixedY ^ (mixedX << 3u)) >> 8u) * (1.0 / 16777215.0);
}

float ShaderGraphValueNoiseHash(float2 p, bool legacy) {
	return legacy ? frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453) : ShaderGraphNoiseHash(p).x;
}

float ShaderGraphValueNoise(float2 uv, bool legacy) {
	float2 cell = floor(uv);
	float2 local = frac(uv);
	float2 blend = local * local * (3.0 - 2.0 * local);
	float a = ShaderGraphValueNoiseHash(cell, legacy);
	float b = ShaderGraphValueNoiseHash(cell + float2(1, 0), legacy);
	float c = ShaderGraphValueNoiseHash(cell + float2(0, 1), legacy);
	float d = ShaderGraphValueNoiseHash(cell + float2(1, 1), legacy);
	return lerp(lerp(a, b, blend.x), lerp(c, d, blend.x), blend.y);
}

float ShaderGraphSimpleNoise(float2 uv, bool legacy) {
	return ShaderGraphValueNoise(uv, legacy) * 0.125 + ShaderGraphValueNoise(uv * 0.5, legacy) * 0.25 +
		ShaderGraphValueNoise(uv * 0.25, legacy) * 0.5;
}

float2 ShaderGraphVoronoi(float2 uv, float angle, bool legacy) {
	float2 cell = floor(uv);
	float2 local = frac(uv);
	float2 nearest = float2(8, 0);
	[unroll] for (int y = -1; y <= 1; ++y) {
		[unroll] for (int x = -1; x <= 1; ++x) {
			float2 delta = float2(x, y);
			float2 candidate = cell + delta;
			float2 hash = legacy ? frac(sin(mul(candidate, float2x2(15.27, 47.63, 99.41, 89.98)))) :
				ShaderGraphNoiseHash(candidate);
			float2 offset = float2(sin(hash.y * angle), cos(hash.x * angle)) * 0.5 + 0.5;
			float d = distance(delta + offset, local);
			if (d < nearest.x) nearest = float2(d, offset.x);
		}
	}
	return nearest;
}

float2 ShaderGraphGradientNoiseDirection(float2 p, bool legacy) {
	float value;
	if (legacy) {
		p = fmod(p, 289.0);
		float index = fmod((34.0 * p.x + 1.0) * p.x, 289.0) + p.y;
		index = fmod((34.0 * index + 1.0) * index, 289.0);
		value = frac(index / 41.0) * 2.0 - 1.0;
	} else {
		value = ShaderGraphNoiseHash(p).x;
	}
	return normalize(float2(value - floor(value + 0.5), abs(value) - 0.5));
}

float ShaderGraphGradientNoise(float2 uv, bool legacy) {
	float2 cell = floor(uv);
	float2 local = frac(uv);
	float a = dot(ShaderGraphGradientNoiseDirection(cell, legacy), local);
	float b = dot(ShaderGraphGradientNoiseDirection(cell + float2(1, 0), legacy), local - float2(1, 0));
	float c = dot(ShaderGraphGradientNoiseDirection(cell + float2(0, 1), legacy), local - float2(0, 1));
	float d = dot(ShaderGraphGradientNoiseDirection(cell + float2(1, 1), legacy), local - float2(1, 1));
	float2 blend = local * local * local * (local * (local * 6.0 - 15.0) + 10.0);
	return lerp(lerp(a, b, blend.x), lerp(c, d, blend.x), blend.y) + 0.5;
}

float2 ShaderGraphCheckerIntegral(float2 coordinate) {
	float2 phase = frac(coordinate * 0.5) * 2.0;
	return 1.0 - abs(phase - 1.0);
}

float3 ShaderGraphCheckerboard(float2 uv, float3 a, float3 b, float2 frequency) {
	float2 coordinate = uv * frequency;
	float2 footprint = max(abs(ddx(coordinate)) + abs(ddy(coordinate)), 1e-4);
	float2 high = ShaderGraphCheckerIntegral(coordinate + footprint * 0.5);
	float2 low = ShaderGraphCheckerIntegral(coordinate - footprint * 0.5);
	float2 average = clamp((high - low) / footprint, -1.0, 1.0);
	return lerp(a, b, 0.5 - 0.5 * average.x * average.y);
}

float ShaderGraphEllipse(float2 uv, float width, float height) {
	float distance = length((uv * 2.0 - 1.0) / max(abs(float2(width, height)), 1e-5));
	return saturate((1.0 - distance) / max(fwidth(distance), 1e-5));
}

float ShaderGraphRectangle(float2 uv, float width, float height) {
	float2 distance = abs(uv * 2.0 - 1.0) - abs(float2(width, height));
	float2 coverage = saturate(1.0 - distance / max(fwidth(distance), 1e-5));
	return min(coverage.x, coverage.y);
}

float ShaderGraphRoundedRectangle(float2 uv, float width, float height, float radius) {
	float2 halfSize = abs(float2(width, height));
	float corner = clamp(abs(radius * 2.0), 0.0, min(halfSize.x, halfSize.y));
	float2 q = abs(uv * 2.0 - 1.0) - halfSize + corner;
	float distance = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - corner;
	return saturate(0.5 - distance / max(fwidth(distance), 1e-5));
}

float ShaderGraphRoundedPolygon(float2 uv, float width, float height, float sides, float roundness) {
	float2 coordinate = (uv * 2.0 - 1.0) / max(abs(float2(width, height)), 1e-5);
	uint count = (uint)clamp(floor(sides + 0.5), 3.0, 64.0);
	float radius = saturate(roundness) * 0.5;
	float distance = 1e5;
	bool inside = true;
	[loop] for (uint i = 0u; i < count; ++i) {
		float angleA = 6.283185307 * float(i) / float(count) + 1.570796327;
		float angleB = 6.283185307 * float(i + 1u) / float(count) + 1.570796327;
		float2 a = float2(cos(angleA), sin(angleA)) * (1.0 - radius);
		float2 b = float2(cos(angleB), sin(angleB)) * (1.0 - radius);
		float2 edge = b - a;
		float2 delta = coordinate - a;
		float edgeDistance = length(delta - edge * saturate(dot(delta, edge) / max(dot(edge, edge), 1e-8)));
		distance = min(distance, edgeDistance);
		inside = inside && 0.0 <= edge.x * delta.y - edge.y * delta.x;
	}
	distance = (inside ? -distance : distance) - radius;
	return saturate(0.5 - distance / max(fwidth(distance), 1e-5));
}
)hlsl";
}
