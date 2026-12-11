#ifndef NEM_MESH_SHADER_SHARED_TYPES_HLSLI
#define NEM_MESH_SHADER_SHARED_TYPES_HLSLI

//============================================================================
//	Mesh描画で共有するGPU構造体、CPU側とfield順とpaddingを一致させる
//============================================================================
struct MeshVertex {

	float3 normal;
	float3 tangent;
	// 法線マップのTBNで従法線の符号に使う
	float tangentSign;
	float2 uv;
	float4 position;
};

struct MeshPackedVertex {

	uint normalOct;
	uint tangentOct;
	float tangentSign;
	float2 uv;
	float4 position;
};

struct MeshletDrawDesc {

	uint vertexOffset;
	uint vertexCount;
	uint primitiveOffset;
	uint primitiveCount;

	uint subMeshIndex;
};

struct MeshletBounds {

	float3 center;
	float radius;
	float3 coneAxis;
	float coneCutoff;
	float3 extents;
	float padding;
};

struct SubMeshShaderData {

	uint baseColorTextureIndex;
	uint normalTextureIndex;
	uint metallicRoughnessTextureIndex;
	uint emissiveTextureIndex;

	uint occlusionTextureIndex;
	uint specularTextureIndex;
	uint metallicTextureIndex;
	uint roughnessTextureIndex;

	float metallic;
	float roughness;
	uint opacityTextureIndex;
	uint _materialPad;

	// 位置やBoundsやCulling用のローカル行列
	float4x4 localMatrix;
	// 法線方向用のローカル法線行列
	float4x4 localNormalMatrix;

	float4 importedBaseColor;
	float4 color;
	float4 emissiveColor;
	float4x4 uvMatrix;

	float3 sourcePivot;
	// 負スケール時に-1になるlocalMatrix線形部の行列式の符号
	float localOrientationSign;

	// 同じMaterialと表面方式をまとめた描画グループ
	uint renderGroupIndex;
	uint useRasterHitMaterial;
	uint primitiveShape;
	uint primitiveShapeOffset;
	float4 hexTiling;
};

struct MeshInstance {

	// 位置やBoundsやCulling用のワールド行列
	float4x4 worldMatrix;
	// Transform更新フレームだけ参照する更新前ワールド行列
	float4x4 previousWorldMatrix;
	// 法線方向用のワールド法線行列
	float4x4 normalMatrix;

	uint subMeshDataOffset;
	uint subMeshCount;
	uint flags;
	uint skinnedVertexOffset;

	uint outlineDataIndex;
	// 負スケール時に-1になるworldMatrix線形部の行列式の符号
	float orientationSign;
	uint entityIndex;
	uint entityGeneration;

	// インスタンスごとの乗算色
	float4 color;
	uint motionFrameSerial;
	float foliageRoot, foliageInvHeight;
	uint foliageMask;
	float4 foliageShape;
	float4 foliageWind;
	float4 foliageContact;
	float4 previousFoliageWind, previousFoliageContact;
};

void ApplyFoliageBend(inout MeshVertex vertex, MeshInstance instance, SubMeshShaderData subMesh, float mask) {

	float height = saturate((vertex.position.y - instance.foliageRoot) * instance.foliageInvHeight);
	float phase = dot(instance.worldMatrix[3].xz, float2(0.73f, 0.47f));
	float time = instance.foliageWind.w;
	float3 wind = instance.foliageWind.xyz;
	float windSpeed = length(wind);
	float3 direction = wind / max(windSpeed, 0.0001f);
	float windLoad = windSpeed / (1.0f + windSpeed);
	float sway = 0.65f + 0.23f * sin(time * 1.6f + phase) + 0.12f * sin(time * 3.19f - phase);
	float3 worldBend = (instance.foliageContact.xyz +
		direction * (instance.foliageShape.x * windLoad * sway * instance.foliageShape.w)) * instance.foliageShape.z;
	float leaf = subMesh._materialPad == 2u ? 1.0f : (subMesh._materialPad == 1u ? 0.35f : 0.0f);
	float flutter = sin(7.5f * time + 11.0f * height + phase);
	float3 flutterAxis = float3(-direction.z, 0.0f, direction.x) *
		(instance.foliageShape.y * windLoad * leaf * instance.foliageShape.w);
	float3x3 inverseWorld = transpose((float3x3)mul(subMesh.localNormalMatrix, instance.normalMatrix));
	float3 bend = mul(worldBend, inverseWorld);
	float3 wave = mul(flutterAxis, inverseWorld);
	float weight = height * height * mask;
	vertex.position.xyz += (bend + wave * flutter) * weight;
	float3 derivative = (2.0f * height * (bend + wave * flutter) +
		wave * (height * height * 11.0f * cos(7.5f * time + 11.0f * height + phase))) *
		(mask * instance.foliageInvHeight);
	vertex.tangent += derivative * vertex.tangent.y;
	vertex.normal = normalize(float3(vertex.normal.x * (1.0f + derivative.y),
		vertex.normal.y - dot(vertex.normal.xz, derivative.xz), vertex.normal.z * (1.0f + derivative.y)));
}

float GetFoliageWorldExpansion(MeshInstance instance) {
	return instance.foliageInvHeight > 0.0f ?
		(length(instance.foliageContact.xyz) + abs(instance.foliageShape.x * instance.foliageShape.w)) *
		abs(instance.foliageShape.z) + abs(instance.foliageShape.y * instance.foliageShape.w) : 0.0f;
}

static const uint MESH_INSTANCE_FLAG_SKINNED = 1u;
// MeshRenderFlagsから写されるライティング適用フラグ
static const uint MESH_INSTANCE_FLAG_LIGHTING = 1u << 1;
static const uint MESH_INSTANCE_FLAG_RECEIVE_SHADOW = 1u << 2;
static const uint MESH_INSTANCE_FLAG_RECEIVE_IBL = 1u << 3;
static const uint MESH_INSTANCE_FLAG_RECEIVE_REFLECTION = 1u << 4;
static const uint MESH_INSTANCE_FLAG_CLOTH = 1u << 5;
static const uint MESH_INSTANCE_FLAG_RECEIVE_DECAL = 1u << 6;

#endif // NEM_MESH_SHADER_SHARED_TYPES_HLSLI
