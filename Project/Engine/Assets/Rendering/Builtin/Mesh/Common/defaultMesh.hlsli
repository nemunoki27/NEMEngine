#ifndef NEM_DEFAULT_MESH_HLSLI
#define NEM_DEFAULT_MESH_HLSLI

//============================================================================
//	Common VS/PS
//============================================================================
#include "meshShaderSharedTypes.hlsli"
#include "../../Common/descriptorHeapCompatibility.hlsli"
#include "../../Common/normalEncoding.hlsli"
#include "../../Common/hexTiling.hlsli"

//============================================================================
//	output
//============================================================================
struct VSOutput {

	float4 position : SV_Position;
	float3 normal : NORMAL0;
	float3 tangent : TANGENT0;
	float2 uv : TEXCOORD0;
	float3 worldPos : WORLDPOS0;
	float4 currentClipPosition : TEXCOORD6;
	float4 previousClipPosition : TEXCOORD7;
	uint instanceID : INSTANCEID0;
	uint subMeshIndex : SUBMESHINDEX0;
	// PS側のTBN構築で使う接線符号と向き符号
	float tangentSign : TANGENTSIGN0;
	float orientationSign : ORIENTATIONSIGN0;
};
struct DepthVSOutput {

	float4 position : SV_Position;
};

//============================================================================
//	resources
//============================================================================
cbuffer ViewConstants : register(b0) {

#include "meshViewFields.hlsli"
};
cbuffer SubMeshConstants : register(b1) {

	uint indexOffset;
	uint indexCount;
	uint subMeshIndex;
	uint _pad0;
};
cbuffer MeshDrawConstants : register(b0, space1) {

#include "meshDrawFields.hlsli"
};
// 共有GPU構造体はmeshShaderSharedTypes.hlsliへ集約済み

struct MeshDispatchPayload {

	uint meshletBase;
	uint instanceIndex;
	uint packedOffsets[8];

	uint ResolveMeshletIndex(uint index) {

		const uint packed = packedOffsets[index >> 2u];
		return meshletBase + ((packed >> ((index & 3u) * 8u)) & 0xffu);
	}
};

cbuffer IndexedClusterDraw : register(b0, space30) {
	uint indexedInstanceBase;
	uint indexedPrimitiveBase;
};

uint ResolveRasterPrimitive(uint primitive) {
	return primitive + indexedPrimitiveBase;
}

StructuredBuffer<MeshPackedVertex> gPackedVertices : register(t0);
StructuredBuffer<uint> gIndices : register(t1);
StructuredBuffer<uint> gVertexSubMeshIndices : register(t9);
StructuredBuffer<MeshInstance> gMeshInstances : register(t2);
StructuredBuffer<MeshVertex> gSkinnedVertices : register(t9, space1);
StructuredBuffer<MeshPackedVertex> gSkinnedPackedVertices : register(t6, space1);
StructuredBuffer<MeshletDrawDesc> gMeshlets : register(t0, space1);
StructuredBuffer<uint> gMeshletVertexIndices : register(t1, space1);
StructuredBuffer<uint> gMeshletPrimitiveIndices : register(t2, space1);
StructuredBuffer<SubMeshShaderData> gSubMeshes : register(t3, space1);
StructuredBuffer<MeshletBounds> gMeshletBounds : register(t4, space1);
StructuredBuffer<uint> gPackedMeshletVertexIndices : register(t5, space1);
Texture2D<float> gOcclusionDepthPyramid : register(t7, space1);
Texture2D<float> gPreviousOcclusionDepthPyramid : register(t0, space30);

// グラフのマテリアル構造体は生成シェーダー側で宣言する
#if !defined(NEM_SHADER_GRAPH_MATERIAL)
#include "meshPBRMaterial.hlsli"
#endif

#define NEM_OCCLUSION_DEPTH_PYRAMID gOcclusionDepthPyramid
#include "../../Common/CullingHelpers.hlsli"
#define NEM_PREVIOUS_OCCLUSION_DEPTH_PYRAMID gPreviousOcclusionDepthPyramid
#include "../../Common/OcclusionCandidate.hlsli"
#include "../../Common/occlusionDiagnostics.hlsli"

//============================================================================
//	functions
//============================================================================
SubMeshShaderData GetInstanceSubMesh(uint instanceID, uint localSubMeshIndex) {

	MeshInstance instance = gMeshInstances[instanceID];
	uint safeCount = max(instance.subMeshCount, 1u);
	uint clampedSubMeshIndex = min(localSubMeshIndex, safeCount - 1u);

	return gSubMeshes[instance.subMeshDataOffset + clampedSubMeshIndex];
}

bool IsSubMeshRenderGroupVisible(uint instanceID, uint localSubMeshIndex) {

	return subMeshGroupIndex == 0xFFFFFFFFu ||
		GetInstanceSubMesh(instanceID, localSubMeshIndex).renderGroupIndex ==
			subMeshGroupIndex;
}

float4x4 GetInstanceSubMeshWorldMatrix(uint instanceID, uint localSubMeshIndex) {

	MeshInstance instance = gMeshInstances[instanceID];
	SubMeshShaderData subMesh = GetInstanceSubMesh(instanceID, localSubMeshIndex);

	return mul(subMesh.localMatrix, instance.worldMatrix);
}

float4x4 GetInstanceSubMeshPreviousWorldMatrix(
	uint instanceID, uint localSubMeshIndex) {

	MeshInstance instance = gMeshInstances[instanceID];
	SubMeshShaderData subMesh = GetInstanceSubMesh(
		instanceID, localSubMeshIndex);
	float4x4 previousWorld = instance.motionFrameSerial == frameSerial ?
		instance.previousWorldMatrix : instance.worldMatrix;
	return mul(subMesh.localMatrix, previousWorld);
}

// 法線変換行列を合成する、CPUで構築済みなのでinverseは呼ばない
float4x4 GetInstanceSubMeshNormalMatrix(uint instanceID, uint localSubMeshIndex) {

	MeshInstance instance = gMeshInstances[instanceID];
	SubMeshShaderData subMesh = GetInstanceSubMesh(instanceID, localSubMeshIndex);

	return mul(subMesh.localNormalMatrix, instance.normalMatrix);
}

// 負スケールが奇数個で-1になる向き符号、従法線の向き補正に使う
float GetInstanceSubMeshOrientationSign(uint instanceID, uint localSubMeshIndex) {

	MeshInstance instance = gMeshInstances[instanceID];
	SubMeshShaderData subMesh = GetInstanceSubMesh(instanceID, localSubMeshIndex);

	return instance.orientationSign * subMesh.localOrientationSign;
}

// 法線をワールドへ変換する、向きはnormalMatrixを使う
float3 TransformMeshNormalToWorld(float3 localNormal, float4x4 normalMatrix) {

	return normalize(mul(localNormal, (float3x3) normalMatrix));
}

float4x4 BuildPreviousMeshNormalMatrix(float4x4 worldMatrix) {

	const float3x3 basis = (float3x3)worldMatrix;
	const float3 row0 = cross(basis[1], basis[2]);
	const float3 row1 = cross(basis[2], basis[0]);
	const float3 row2 = cross(basis[0], basis[1]);
	const float determinant = dot(basis[0], row0);
	if (abs(determinant) <= 0.00000001f) {
		return float4x4(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);
	}
	const float scale = rcp(determinant);
	return float4x4(float4(row0 * scale, 0.0f), float4(row1 * scale, 0.0f),
		float4(row2 * scale, 0.0f), float4(0.0f, 0.0f, 0.0f, 1.0f));
}

// 接線をワールドへ変換する、位置と同じworldMatrixの線形部を使う
float3 TransformMeshTangentToWorld(float3 localTangent, float4x4 worldMatrix) {

	return normalize(mul(localTangent, (float3x3) worldMatrix));
}

// 接線符号とTransformの向き符号から、向きを合わせた従法線を作る
float3 BuildMeshBitangent(float3 worldNormal, float3 worldTangent, float tangentSign, float orientationSign) {

	return cross(worldNormal, worldTangent) * (tangentSign * orientationSign);
}

// PS共通のTBN行列を構築する、tangentSignとorientationSignで従法線の向きを補正する
float3x3 BuildMeshTBN(VSOutput input) {

	float3 N = normalize(input.normal);
	// Gram-Schmidtで接線を再直交化
	float3 T = OrthogonalizeTangent(input.tangent, N);
	float3 B = BuildMeshBitangent(N, T, input.tangentSign, input.orientationSign);
	return float3x3(T, B, N);
}

uint3 UnpackPrimitiveIndex(uint packedIndex) {

	return uint3(
		packedIndex & 0x3FF,
		(packedIndex >> 10) & 0x3FF,
		(packedIndex >> 20) & 0x3FF);
}

float3 DecodeOctNormal(uint packedNormal) {

	return DecodePackedDirection(packedNormal);
}

MeshVertex DecodePackedVertex(MeshPackedVertex vertex) {

	MeshVertex outVertex;
	outVertex.normal = DecodeOctNormal(vertex.normalOct);
	outVertex.tangent = DecodeOctNormal(vertex.tangentOct);
	outVertex.tangentSign = vertex.tangentSign;
	outVertex.uv = vertex.uv;
	outVertex.position = float4(vertex.position.xyz, 1.0f);
	return outVertex;
}

#if defined(NEM_ENABLE_MESH_DISPLACEMENT)
// DisplacementのRチャンネルをローカル法線方向の頂点変位へ変換
MeshVertex ApplyMeshDisplacement(
	MeshVertex vertex, uint instanceID, uint localSubMeshIndex) {

	const MeshMaterialParameters material =
		GetInstanceMeshMaterialParameters(instanceID, localSubMeshIndex);
	if (material.displacementTexture == 0xFFFFFFFFu ||
		abs(material.displacementScale) <= 0.000001f) {

		return vertex;
	}

	const SubMeshShaderData subMesh =
		GetInstanceSubMesh(instanceID, localSubMeshIndex);
	const float2 uv = mul(float4(vertex.uv, 0.0f, 1.0f),
		subMesh.uvMatrix).xy;
	Texture2D<float4> texture = NEM_TEXTURE2D(material.displacementTexture);
	const float height = SampleHexDisplacement(texture, BuildHexTiling(uv, subMesh.hexTiling));
	const float offset = (height - material.displacementMidpoint) *
		material.displacementScale;
	vertex.position.xyz += normalize(vertex.normal) * offset;
	return vertex;
}
#endif

uint LoadMeshletVertexIndex(uint index) {

	if (packedMeshletVertexIndices == 0u) {
		return gMeshletVertexIndices[index];
	}

	uint packedPair = gPackedMeshletVertexIndices[index >> 1];
	if ((index & 1u) == 0u) {
		return packedPair & 0xFFFFu;
	}
	return (packedPair >> 16) & 0xFFFFu;
}

MeshVertex LoadMeshVertexAtPose(uint instanceID, uint vertexIndex, bool previous) {

	MeshInstance instance = gMeshInstances[instanceID];
	MeshVertex vertex;
	if ((instance.flags & MESH_INSTANCE_FLAG_CLOTH) != 0u) {
		vertex = gSkinnedVertices[vertexIndex];
	} else if ((instance.flags & MESH_INSTANCE_FLAG_SKINNED) != 0u) {

		vertex = DecodePackedVertex(
			gSkinnedPackedVertices[instance.skinnedVertexOffset + vertexIndex]);
	} else {

		vertex = DecodePackedVertex(gPackedVertices[vertexIndex]);
	}
	if (instance.foliageInvHeight > 0.0f) {
		if (previous && asuint(instance.foliageContact.w) == frameSerial) {
			instance.foliageWind = instance.previousFoliageWind;
			instance.foliageContact = instance.previousFoliageContact;
		}
		float mask = instance.foliageMask != 0u ? saturate(gPackedVertices[vertexIndex].position.w) : 1.0f;
		ApplyFoliageBend(vertex, instance, GetInstanceSubMesh(instanceID, gVertexSubMeshIndices[vertexIndex]), mask);
	}
#if defined(NEM_ENABLE_MESH_DISPLACEMENT)
	return ApplyMeshDisplacement(
		vertex, instanceID, gVertexSubMeshIndices[vertexIndex]);
#else
	return vertex;
#endif
}


MeshVertex LoadMeshVertex(uint instanceID, uint vertexIndex) {
	return LoadMeshVertexAtPose(instanceID, vertexIndex, false);
}

float4 GetPreviousMeshPosition(MeshVertex vertex, uint instanceID, uint vertexIndex) {
	[branch]
	if (gMeshInstances[instanceID].foliageInvHeight > 0.0f)
		return LoadMeshVertexAtPose(instanceID, vertexIndex, true).position;
	return vertex.position;
}

float CalcProjectedPixelRadius(float3 center, float radius) {

	float2 radiusXY = CalcProjectedPixelRadiusXY(
		cullingViewProjection, cullingView, cullingNearClip, cullingProjectionScale,
		cullingViewSize, contributionPixelThreshold, center, radius);
	return max(radiusXY.x, radiusXY.y);
}


bool HasContribution(float3 center, float radius) {

	if (contributionCullingEnabled == 0u) {
		return true;
	}
	return CalcProjectedPixelRadius(center, radius) >= contributionPixelThreshold;
}

bool IsNormalConeVisible(MeshletBounds bounds, float3 center, float3x3 worldMatrix) {

	if (normalConeCullingEnabled == 0u || bounds.coneCutoff < 0.5f) {
		return true;
	}

	return IsTransformedNormalConeVisible(bounds.coneAxis, bounds.coneCutoff,
		cullingCameraPos - center, bounds.radius, worldMatrix);
}

bool IsMeshletVisible(uint meshletIndex, uint instanceIndex) {

	MeshletDrawDesc meshlet = gMeshlets[meshletIndex];
	if (!IsSubMeshRenderGroupVisible(
		instanceIndex, meshlet.subMeshIndex)) {
		return false;
	}
	if (cullingEnabled == 0u && occlusionDiagnosticCount == 0u) return true;

	float4x4 worldMatrix = GetInstanceSubMeshWorldMatrix(instanceIndex, meshlet.subMeshIndex);
	MeshletBounds bounds = gMeshletBounds[meshletIndex + instanceIndex * deformedBoundsStride];
	if (bounds.radius < 0.0f) {
		if (occlusionCullingEnabled >= 3u && occlusionCullingEnabled <= 5u) return false;
		if (occlusionDiagnosticCount != 0u)
			RecordOcclusionCandidate(meshletIndex, worldMatrix[3].xyz, 0, 3u, meshlet.primitiveCount);
		return true;
	}
	float3 center = mul(float4(bounds.center, 1.0f), worldMatrix).xyz;
	// 背面法アウトラインは元形状より外へ膨張するため、Boundsを安全側へ広げる
	float localRadius = bounds.radius + maxDisplacement;
	if (invertedHullOutlinePass != 0u) {
		localRadius += outlineMaxModelExpansion;
	}
	MeshInstance instance = gMeshInstances[instanceIndex];
	float radius = localRadius * GetMatrixMaxScale(worldMatrix) + GetFoliageWorldExpansion(instance);
	if (invertedHullOutlinePass != 0u) {
		radius += outlineMaxAbsCameraZOffset;
	}
	if (frustumCullingEnabled != 0u &&
		!IsSphereInFrustum(cullingViewProjection, center, radius)) {
		return false;
	}
	if (!HasContribution(center, radius)) {
		return false;
	}
	if (instance.foliageInvHeight == 0.0f && !IsNormalConeVisible(bounds, center, (float3x3)worldMatrix)) {
		return false;
	}
	float3 extent = bounds.extents + maxDisplacement + (invertedHullOutlinePass ? outlineMaxModelExpansion : 0.0f);
	float extra = GetFoliageWorldExpansion(instance) + (invertedHullOutlinePass ? outlineMaxAbsCameraZOffset : 0.0f);
	uint status = ClassifyOcclusionCandidate(bounds.center, extent, worldMatrix, extra);
	if (occlusionDiagnosticCount != 0u) {
		float3 worldExtent = abs(worldMatrix[0].xyz) * extent.x + abs(worldMatrix[1].xyz) * extent.y +
			abs(worldMatrix[2].xyz) * extent.z + extra;
		RecordOcclusionCandidate(meshletIndex, center, worldExtent, status, meshlet.primitiveCount);
	}
	return IsOcclusionCandidateDrawn(status);
}

// 担当外のSubMeshをfar面の外へ送る
float4 ResolveMeshRenderGroupPosition(float4 position, uint instanceID, uint subMeshIndex) {

	if (!IsSubMeshRenderGroupVisible(instanceID, subMeshIndex)) {
		position.z = position.w * 2.0f;
	}
	return position;
}

// 本体と履歴の座標を同じ描画グループへ制限する
void ApplyMeshRenderGroupVisibility(inout VSOutput output) {

	if (!IsSubMeshRenderGroupVisible(output.instanceID, output.subMeshIndex)) {
		output.position = ResolveMeshRenderGroupPosition(output.position, output.instanceID, output.subMeshIndex);
		output.currentClipPosition = output.position;
		output.previousClipPosition = output.position;
	}
}

// VS経路のVSOutputを構築する、各PS系で共通の頂点処理
VSOutput BuildMeshSurfaceVertex(uint vertexID, uint instanceID) {

	MeshVertex vertex = LoadMeshVertex(instanceID, vertexID);

	// 頂点が属するサブメッシュのローカル行列を親行列に掛ける
	uint localSubMeshIndex = gVertexSubMeshIndices[vertexID];
	float4x4 worldMatrix = GetInstanceSubMeshWorldMatrix(instanceID, localSubMeshIndex);
	float4x4 normalMatrix = GetInstanceSubMeshNormalMatrix(instanceID, localSubMeshIndex);
	float4 worldPos = mul(vertex.position, worldMatrix);
	float4x4 previousWorldMatrix = GetInstanceSubMeshPreviousWorldMatrix(
		instanceID, localSubMeshIndex);
	float4 previousWorldPos = mul(GetPreviousMeshPosition(vertex, instanceID, vertexID), previousWorldMatrix);

	VSOutput output;

	output.position = mul(worldPos, viewProjection);
	output.currentClipPosition = mul(worldPos, unjitteredViewProjection);
	output.previousClipPosition = mul(previousWorldPos, previousViewProjection);
	output.worldPos = worldPos.xyz;
	// 法線はnormalMatrix、接線は位置と同じworldMatrixで変換する
	output.normal = TransformMeshNormalToWorld(vertex.normal, normalMatrix);
	output.tangent = TransformMeshTangentToWorld(vertex.tangent, worldMatrix);
	output.uv = vertex.uv;
	output.instanceID = instanceID;
	output.subMeshIndex = localSubMeshIndex;
	output.tangentSign = vertex.tangentSign;
	output.orientationSign = GetInstanceSubMeshOrientationSign(instanceID, localSubMeshIndex);
	ApplyMeshRenderGroupVisibility(output);

	return output;
}

#endif // NEM_DEFAULT_MESH_HLSLI
