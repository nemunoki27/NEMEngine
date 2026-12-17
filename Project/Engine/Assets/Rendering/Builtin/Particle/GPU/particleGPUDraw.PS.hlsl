#include "particleGPUDraw.hlsli"
#include "../Common/particleSurface.hlsli"

Texture2D<float4> baseColorTexture : register(t0, space2);

ParticleGPUPixelOutput main(ParticleGPUVertexOutput input) {
	float4 color = baseColorTexture.Sample(gSampler, input.uv) * input.color * particleMaterialColor;
	clip(color.a - input.alphaReference);
	color.a *= ParticleSoftFade(input.position, input.worldPosition);
	float3 N = ParticleSurfaceNormal(input.uv, input.normal, input.tangent, input.worldPosition);
	color.rgb = ParticleSurfaceLighting(color.rgb, input.worldPosition, N,
		particleSurfaceParameters.z, particleSurfaceParameters.w);
	color.rgb += input.emissive.rgb * input.emissive.w;
	ParticleGPUPixelOutput output;
	output.color = PrepareParticleGPUBlend(color, input.blendMode, input.position);
	return output;
}
