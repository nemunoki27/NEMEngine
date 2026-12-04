#ifndef NEM_MESH_SURFACE_LIGHTING_HLSLI
#define NEM_MESH_SURFACE_LIGHTING_HLSLI

//============================================================================
//	include
//============================================================================
#include "defaultMesh.hlsli"
#include "pbrShading.hlsli"
#include "../../Common/temporalMotion.hlsli"
#define NEM_FORWARD_LIGHT_CLUSTER
#include "../../Lighting/lightCluster.hlsli"
#undef NEM_FORWARD_LIGHT_CLUSTER

//============================================================================
//	Mesh surface lighting
//============================================================================
// 解決済みサーフェスへ影響するライトと環境光を適用する
float3 EvaluateMeshSurfaceLighting(VSOutput input, ResolvedPBRMaterial material, float transmission = 0.0f) {

	uint instanceFlags = gMeshInstances[input.instanceID].flags;
	if ((instanceFlags & MESH_INSTANCE_FLAG_LIGHTING) == 0u) {
		return material.baseColor.rgb + material.emissive;
	}

	float3 V = normalize(renderCameraPos - input.worldPos);
	float3 F0 = lerp(0.04f.xxx, material.baseColor.rgb, material.metallic);
	float diffuseWeight = 1.0f - saturate(transmission);
	uint layerMask = instanceFlags >> 8u;

	float3 lighting = 0.0f.xxx;
	[loop]
	for (uint i = 0; i < directionalCount; ++i) {
		if (!IsLightRenderingLayerEnabled(gDirectionalLights[i].renderingLayerMask, layerMask)) continue;
		lighting += EvaluatePBRDirectionalLight(
			gDirectionalLights[i], material.N, V,
			material.baseColor.rgb, material.metallic,
			material.roughness, F0, diffuseWeight);
	}

	uint localLightCount = pointCount + spotCount + rectCount;
	LightClusterHeader cluster = (LightClusterHeader)0;
	bool clustered = false;
	if (16u <= localLightCount) {
		bool orthographic = all(viewProjection._m03_m13_m23 == 0.0f);
		clustered = ResolveForwardLightCluster(mul(float4(input.worldPos, 1.0f), viewProjection), orthographic, cluster);
	}
	uint lightCount = clustered ? cluster.count : localLightCount;
	[loop]
	for (uint i = 0; i < lightCount; ++i) {
		uint index = i;
		if (clustered) index = gLightClusterIndices[cluster.offset + i];
		if (index < pointCount) {
			PointLight light = gPointLights[index];
			if (IsLightRenderingLayerEnabled(light.renderingLayerMask, layerMask)) {
				lighting += EvaluatePBRPointLight(light, input.worldPos, material.N, V,
					material.baseColor.rgb, material.metallic, material.roughness, F0, diffuseWeight);
			}
		} else if (index < pointCount + spotCount) {
			SpotLight light = gSpotLights[index - pointCount];
			if (IsLightRenderingLayerEnabled(light.renderingLayerMask, layerMask)) {
				lighting += EvaluatePBRSpotLight(light, input.worldPos, material.N, V,
					material.baseColor.rgb, material.metallic, material.roughness, F0, diffuseWeight);
			}
		} else {
			RectLight light = gRectLights[index - pointCount - spotCount];
			if (IsLightRenderingLayerEnabled(light.renderingLayerMask, layerMask)) {
				lighting += EvaluatePBRRectLight(light, input.worldPos, material.N, V,
					material.baseColor.rgb, material.metallic, material.roughness, F0, diffuseWeight);
			}
		}
	}

	float3 ambient = 0.0f.xxx;
	if ((instanceFlags & MESH_INSTANCE_FLAG_RECEIVE_IBL) != 0u) {
		ambient = 0.03f * material.baseColor.rgb * material.ao;
	}
	return lighting + ambient * diffuseWeight + material.emissive;
}

#endif // NEM_MESH_SURFACE_LIGHTING_HLSLI
