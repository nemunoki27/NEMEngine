#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/AssetTypes.h>
#include <Engine/Core/Assets/RenderComponentTypes.h>
#include <Engine/Core/Rendering/DxObject/Buffers/DxImmutableStructuredBuffer.h>
#include <Engine/Core/Rendering/DxObject/Buffers/ImmutableIndexBuffer.h>
#include <Engine/Core/Rendering/DxObject/Descriptors/DxShaderResourceView.h>
#include <Engine/Core/Rendering/Meshes/MeshNode.h>
#include <Engine/Core/Foundation/Math/Vector2.h>
#include <Engine/Core/Foundation/Math/Vector3.h>
#include <Engine/Core/Foundation/Math/Vector4.h>
#include <Engine/Core/Foundation/Math/Color.h>
#include <Engine/Core/Foundation/Math/Quaternion.h>

// c++
#include <array>
#include <utility>
#include <memory>

namespace Engine {

	class MeshSurfaceGeometry;

	//============================================================================
	//	MeshResourceTypes structures
	//============================================================================
	// 頂点データ
	struct MeshVertex {

		Vector3 normal = Vector3::AnyInit(0.0f);
		Vector3 tangent = Vector3::AnyInit(0.0f);
		// 接線の利き手でbitangentの向きを表し法線マップのTBN構築で従法線の符号に使う
		float tangentSign = 1.0f;
		Vector2 uv = Vector2::AnyInit(0.0f);

		Vector4 position = Vector4(0.0f, 0.0f, 0.0f, 1.0f);
	};
	// 描画時に読む圧縮頂点データ
	struct MeshPackedVertex {

		// 法線をOctahedral Encodingで32bitに圧縮した値
		uint32_t normalOct = 0;
		// 接線をOctahedral Encodingで32bitに圧縮した値
		uint32_t tangentOct = 0;
		// 接線の利き手で圧縮頂点経路でもTBN構築用に保持する
		float tangentSign = 1.0f;
		Vector2 uv = Vector2::AnyInit(0.0f);
		Vector4 position = Vector4(0.0f, 0.0f, 0.0f, 1.0f);
	};
	// StructuredBufferのstrideをHLSL側のtight packingと完全一致させる
	// 不一致になると頂点読み出しが全体的に崩れるためサイズで固定する
	static_assert(sizeof(MeshVertex) == 52,
		"MeshVertex must match HLSL layout: normal,tangent,tangentSign,uv,position");
	static_assert(sizeof(MeshPackedVertex) == 36,
		"MeshPackedVertex must match HLSL layout: normalOct,tangentOct,tangentSign,uv,position");

	// キーフレーム
	template <typename TValue>
	struct Keyframe {

		float time = 0.0f;
		TValue value{};
	};
	using KeyframeVector3 = Keyframe<Vector3>;
	using KeyframeQuaternion = Keyframe<Quaternion>;

	// アニメーションカーブ
	template <typename TValue>
	struct AnimationCurve {

		std::vector<Keyframe<TValue>> keyframes{};
	};

	// 骨のノードアニメーション
	struct NodeAnimation {

		AnimationCurve<Vector3> scale{};
		AnimationCurve<Quaternion> rotate{};
		AnimationCurve<Vector3> translate{};
	};

	// アニメーションデータ
	struct AnimationData {

		float duration = 0.0f;
		// 内部ノードパスからノードアニメーションを検索する
		std::unordered_map<std::string, NodeAnimation> nodeAnimations{};
	};

	// ジョイント(骨)データ
	struct Joint {

		NodeTransform transform{};
		bool isParentTransform = false;
		bool isSkinBone = false;

		Matrix4x4 localMatrix = Matrix4x4::Identity();
		Matrix4x4 skeletonSpaceMatrix = Matrix4x4::Identity();

		std::string name{};
		std::string nodePath{};
		std::vector<int32_t> children{};
		int32_t index = -1;
		std::optional<int32_t> parent{};
	};

	// スケルトンデータ
	struct Skeleton {

		int32_t root = -1;
		std::unordered_map<std::string, int32_t> jointMap{};
		std::unordered_map<std::string, int32_t> jointPathMap{};
		std::vector<Joint> joints{};
		std::string name{};
	};

	// 1頂点あたりの最大影響ジョイント数
	static constexpr uint32_t kNumMaxInfluence = 4;
	struct VertexInfluence {

		std::array<float, kNumMaxInfluence> weights = { 0.0f,0.0f,0.0f,0.0f };
		std::array<int32_t, kNumMaxInfluence> jointIndices = { -1,-1,-1,-1 };
	};
	// GPU上でのウェルデータ
	struct WellForGPU {

		Matrix4x4 skeletonSpaceMatrix = Matrix4x4::Identity();
		Matrix4x4 skeletonSpaceInverseTransposeMatrix = Matrix4x4::Identity();
	};
	// スキンクラスター
	struct SkinCluster {

		std::vector<Matrix4x4> inverseBindPoseMatrices{};
	};

	// メッシュのテクスチャセット
	struct ImportedMeshTextureSet {

		std::string baseColorTexturePath;
		std::string normalTexturePath;
		std::string metallicRoughnessTexturePath;
		std::string metallicTexturePath;
		std::string roughnessTexturePath;
		std::string displacementTexturePath;
		std::string specularTexturePath;
		std::string opacityTexturePath;
		std::string emissiveTexturePath;
		std::string occlusionTexturePath;
	};
	// path -> AssetID解決後の結果
	struct ImportedMeshTextureAssetSet {

		AssetID baseColorTexture{};
		AssetID normalTexture{};
		AssetID metallicRoughnessTexture{};
		AssetID metallicTexture{};
		AssetID roughnessTexture{};
		AssetID displacementTexture{};
		AssetID specularTexture{};
		AssetID emissiveTexture{};
		AssetID occlusionTexture{};
		AssetID opacityTexture{};
	};
	// メッシュレット情報
	struct MeshletDesc {

		// メッシュレット内で参照する頂点Index配列の範囲
		uint32_t vertexOffset = 0;
		uint32_t vertexCount = 0;

		// メッシュレット内のPrimitiveIndex配列の範囲
		uint32_t primitiveOffset = 0;
		uint32_t primitiveCount = 0;

		// このメッシュレットが属するサブメッシュ
		uint32_t subMeshIndex = 0;
		uint32_t _pad[3] = { 0, 0, 0 };

		// フラスタム/Contribution判定に使用するローカル空間Bounds
		Vector3 boundsCenter = Vector3::AnyInit(0.0f);
		float boundsRadius = 0.0f;
		// NormalConeカリングに使用する平均法線方向
		Vector3 coneAxis = Vector3(0.0f, 0.0f, 1.0f);
		// 0未満なら無効、0.5以上ならMeshShader側で判定する
		float coneCutoff = -1.0f;
	};
	// MeshShader出力用に必要な範囲だけをまとめた軽量Desc
	struct MeshletDrawDesc {

		uint32_t vertexOffset = 0;
		uint32_t vertexCount = 0;
		uint32_t primitiveOffset = 0;
		uint32_t primitiveCount = 0;
		uint32_t subMeshIndex = 0;
	};
	// カリング用にBoundsだけを分離したバッファ要素
	struct MeshletBounds {

		Vector3 center = Vector3::AnyInit(0.0f);
		float radius = 0.0f;
		Vector3 coneAxis = Vector3(0.0f, 0.0f, 1.0f);
		float coneCutoff = -1.0f;
		Vector3 extents = Vector3::AnyInit(0.0f);
		float padding = 0.0f;
	};
	static_assert(sizeof(MeshletBounds) == 48);

	// サブメッシュの情報
	struct SubMeshDesc {

		uint32_t indexOffset = 0;
		uint32_t indexCount = 0;

		// subMesh -> meshlet範囲
		uint32_t meshletOffset = 0;
		uint32_t meshletCount = 0;

		// 表示/識別用
		std::string name;
		std::string materialName;

		// デフォルトのテクスチャセット
		ImportedMeshTextureSet defaultTextures{};
		ImportedMeshTextureAssetSet defaultTextureAssets{};
		// 元のマテリアルがベースカラーテクスチャを宣言していたか(解決可否は問わない)
		// 解決後AssetIDが空のとき、未設定(白)か設定済みだが見つからない(エラー)かを区別するために使う
		bool hasBaseColorTexture = false;
		// デフォルトのベースカラー
		Color4 baseColor = Color4::White();
		// モデルマテリアルから読み取った表面方式
		MaterialSurfaceMode surfaceMode = MaterialSurfaceMode::Auto;
		// Masked描画のα破棄閾値
		float alphaCutoff = 0.5f;
		// 投影候補をSubMesh単位で選別する境界球
		Vector3 boundsCenter{};
		float boundsRadius = 0.0f;
		uint32_t vertexCount = 0;
	};
	// workerで構築した描画用配列
	struct OrderedClusterBounds {
		Vector3 center;
		uint32_t firstIndex;
		Vector3 extents;
		uint32_t padding;
	};
	static_assert(sizeof(OrderedClusterBounds) == 32);

	struct MeshUploadData {

		std::shared_ptr<const MeshSurfaceGeometry> probeSurface;

		Vector3 boundsCenter{};
		float boundsRadius = 0.0f;
		bool useIndex16 = false;
		bool usePackedMeshletIndices = false;
		std::vector<Vector4> subMeshBounds;
		std::vector<MeshPackedVertex> packedVertices;
		std::vector<Vector4> vertexColors;
		bool hasVertexColors = false;
		std::vector<uint16_t> indices16;
		std::vector<uint16_t> clusterIndices16;
		std::vector<uint32_t> clusterIndices32;
		std::vector<OrderedClusterBounds> orderedClusters;
		std::vector<uint32_t> primitiveSubMeshIndices;
		std::vector<MeshletDrawDesc> meshletDraws;
		std::vector<MeshletBounds> meshletBounds;
		std::vector<uint32_t> packedMeshletIndices;
	};
	// 読みこまれたメッシュアセットの情報
	struct ImportedMeshAsset {

		// アセットID
		AssetID assetID{};
		// 公開まで変更しない描画用配列
		std::shared_ptr<const MeshUploadData> uploadData;
		// ソースファイルのパス
		std::string sourcePath;

		// 頂点データ
		std::vector<MeshVertex> vertices;
		std::vector<Vector4> vertexColors;
		std::vector<uint32_t> indices;
		std::vector<SubMeshDesc> subMeshes;

		// 頂点がどのサブメッシュに属するかの情報
		std::vector<uint32_t> vertexSubMeshIndices;

		// メッシュレット化済みデータ
		std::vector<MeshletDesc> meshlets;
		std::vector<uint32_t> meshletVertexIndices;
		// メッシュレット内の三角形を構成するPrimitiveIndex配列
		std::vector<uint32_t> meshletPrimitiveIndices;

		MeshNode rootNode{};

		// スキニング情報
		bool isSkinned = false;
		uint32_t boneCount = 0;
		std::vector<VertexInfluence> vertexInfluences{};
	};
	// 静的メッシュのBufferとSRV番号を所有する
	template <typename T>
	struct MeshStructuredHandle {

		MeshStructuredHandle() = default;
		~MeshStructuredHandle() { Release(); }
		MeshStructuredHandle(const MeshStructuredHandle&) = delete;
		MeshStructuredHandle& operator=(const MeshStructuredHandle&) = delete;
		MeshStructuredHandle(MeshStructuredHandle&& other) noexcept { Swap(other); }
		MeshStructuredHandle& operator=(MeshStructuredHandle&& other) noexcept {

			if (this != &other) {
				Release();
				Swap(other);
			}
			return *this;
		}

		std::unique_ptr<DxImmutableStructuredBuffer<T>> buffer;
		uint32_t srvIndex = UINT32_MAX;
		D3D12_GPU_DESCRIPTOR_HANDLE srvGPUHandle{};

		// BufferとSRVの作成後に公開する
		void Create(ID3D12Device* device, BufferUploadService& uploadService, SRVDescriptor& descriptor,
			std::span<const T> data, const wchar_t* debugName) {

			if (data.empty()) return;
			// 途中失敗した候補も所有元の破棄で回収する
			MeshStructuredHandle candidate;
			candidate.descriptor_ = &descriptor;
			candidate.buffer = std::make_unique<DxImmutableStructuredBuffer<T>>();
			candidate.buffer->Create(device, uploadService, data);
			candidate.buffer->GetResource()->SetName(debugName);
			descriptor.CreateSRV(candidate.srvIndex, candidate.buffer->GetResource(), candidate.buffer->GetSRVDesc());
			candidate.srvGPUHandle = descriptor.GetGPUHandle(candidate.srvIndex);
			Swap(candidate);
		}

		// GPU完了までBufferとSRV番号を保持する
		void Release() {

			if (srvIndex != UINT32_MAX) {
				// 番号とBuffer本体を回収する領域を先に確保する
				descriptor_->GetRetirementQueue().ReservePending(2);
				descriptor_->Retire(srvIndex, {});
			}
			srvIndex = UINT32_MAX;
			srvGPUHandle = {};
			buffer.reset();
			descriptor_ = nullptr;
		}
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- variables ----------------------------------------------------

		SRVDescriptor* descriptor_ = nullptr;

		//--------- functions ----------------------------------------------------

		// Bufferと番号の所有をまとめて交換する
		void Swap(MeshStructuredHandle& other) noexcept {

			using std::swap;
			swap(buffer, other.buffer);
			swap(srvIndex, other.srvIndex);
			swap(srvGPUHandle, other.srvGPUHandle);
			swap(descriptor_, other.descriptor_);
		}
	};
	// GPU上のメッシュリソース
	struct SubMeshMaterial;
	struct MeshGPUResource {

		mutable std::shared_ptr<const std::vector<SubMeshMaterial>> importedMaterials;

		std::shared_ptr<const MeshSurfaceGeometry> probeSurface;

		// アセットID
		AssetID assetID{};
		// ホットリロード世代、リロードで増えるのでBLAS等のキャッシュ無効化に使う
		uint32_t reloadGeneration = 0;

		// バッファ
		MeshStructuredHandle<MeshVertex> vertexSRV;
		// MeshShader経路で読む圧縮頂点SRV
		MeshStructuredHandle<MeshPackedVertex> packedVertexSRV;
		MeshStructuredHandle<Vector4> vertexColorSRV;
		MeshStructuredHandle<uint32_t> indexSRV;
		MeshStructuredHandle<uint32_t> vertexSubMeshIndexSRV;

		// PrimitiveIndex()->サブメッシュインデックス参照用
		MeshStructuredHandle<uint32_t> primitiveSubMeshIndexSRV;

		// AS/MSで必要な範囲情報だけを読むための軽量メッシュレットDesc
		MeshStructuredHandle<MeshletDrawDesc> meshletDrawSRV;
		// ASでメッシュレット単位カリングを行うためのBounds
		MeshStructuredHandle<MeshletBounds> meshletBoundsSRV;
		MeshStructuredHandle<uint32_t> meshletVertexIndexSRV;
		// 圧縮頂点SRVに直接アクセスするためのIndex
		MeshStructuredHandle<uint32_t> packedMeshletVertexIndexSRV;
		MeshStructuredHandle<uint32_t> meshletPrimitiveIndexSRV;

		// スキニング
		MeshStructuredHandle<VertexInfluence> skinInfluenceSRV;

		ImmutableIndexBuffer indexBuffer;
		ImmutableIndexBuffer clusterIndexBuffer;
		MeshStructuredHandle<OrderedClusterBounds> orderedClusterSRV;

		uint32_t vertexCount = 0;
		bool hasVertexColors = false;
		float minHeight = 0.0f, maxHeight = 0.0f;
		uint32_t indexCount = 0;
		uint32_t meshletCount = 0;
		// packedMeshletVertexIndexSRVを使える場合だけtrueにする
		bool usePackedMeshletVertexIndices = false;
		std::vector<SubMeshDesc> subMeshes;

		Vector3 boundsCenter = Vector3::AnyInit(0.0f);
		// インスタンス単位カリングで使用するメッシュ全体のローカルBounds
		float boundsRadius = 0.0f;

		// 描画に必要なGPU資源が揃っているか確認する
		bool IsValid() const {
			return assetID && vertexCount > 0u && indexCount > 0u &&
				indexBuffer.IsCreatedResource();
		}

		// スキニングするか
		bool isSkinned = false;
		// 骨の数
		uint32_t boneCount = 0;
		// TLASから参照する頂点とIndexの回収を防ぐ
		std::shared_ptr<const uint8_t> ownership;
	};
} // Engine
