#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/ECS/Components/Registry/ComponentTypeRegistry.h>
#include <Engine/Core/Assets/RenderComponentTypes.h>
#include <Engine/Core/Assets/AssetTypes.h>
#include <Engine/Core/Assets/RendererRenderSettings.h>
#include <Engine/Core/Foundation/Identity/UUID.h>
#include <Engine/Core/Foundation/Math/Vector2.h>
#include <Engine/Core/Foundation/Math/Vector3.h>
#include <Engine/Core/Foundation/Math/Matrix4x4.h>

// c++
#include <span>
#include <unordered_map>

namespace Engine {

	//============================================================================
	//	MeshRendererComponent struct
	//============================================================================
	// ライティングや影の適用をビット単位で切り替えるフラグ
	enum class MeshRenderFlags : uint32_t {

		None = 0,
		// ライティングを行うか
		Lighting = 1 << 0,
		// 他のメッシュへ影を落とすか
		CastShadow = 1 << 1,
		// 平行光源の影を受けるか
		ReceiveShadow = 1 << 2,
		// SkyboxのIBL環境光を受けるか
		ReceiveIBL = 1 << 3,
		// 他のメッシュの反射に映るか
		CastReflection = 1 << 4,
		// レイトレ反射を受けるか
		ReceiveReflection = 1 << 5,
		// 通常描画の既定フラグ
		Default = Lighting | CastShadow | ReceiveShadow | ReceiveIBL | CastReflection | ReceiveReflection,
	};

	MeshRenderFlags operator|(MeshRenderFlags lhs, MeshRenderFlags rhs);

	bool HasMeshRenderFlag(MeshRenderFlags flags, MeshRenderFlags target);

	void SetMeshRenderFlag(MeshRenderFlags& flags, MeshRenderFlags target, bool enabled);

	// MeshRenderFlagsのjson入出力、名前付きbool群で保存しMesh/Primitiveで共用する
	void ReadMeshRenderFlags(const nlohmann::json& in, MeshRenderFlags& flags);
	void WriteMeshRenderFlags(nlohmann::json& out, MeshRenderFlags flags);

	struct SubMeshMaterial {

		static constexpr ComponentStorageKind kStorageKind = ComponentStorageKind::Buffer;
		static constexpr uint32_t kInternalBufferCapacity = 0;
		static constexpr bool kSerializable = false;
		static constexpr ComponentChangeChannel kChangeChannels = ComponentChangeChannel::Render;

		// 表示用の名前
		std::string name;

		// 元のサブメッシュインデックス
		UUID stableID{};
		// 元メッシュ内でのインデックス
		uint32_t sourceSubMeshIndex = 0;
		// サブメッシュ単位の表示
		bool visible = true;
		// サブメッシュ固有マテリアル、未設定時はRendererのマテリアルを使う
		AssetID material{};
		// ユーザー指定の表面方式、Autoはマテリアルとモデル情報から解決する
		MaterialSurfaceMode surfaceMode = MaterialSurfaceMode::Auto;
		// モデルファイルから読み取った表面方式
		MaterialSurfaceMode sourceSurfaceMode = MaterialSurfaceMode::Auto;
		// Masked描画のα破棄閾値
		float alphaCutoff = 0.5f;

		// シェーダーごとのマテリアルパラメータ
		MaterialInstanceParameters materialInstance{};
		RendererMaterialOverrides materialOverrides{};
		MaterialInstanceParameters propertyBlock{};

		// UV
		Vector2 uvPos = Vector2::AnyInit(0.0f);
		float uvRotation = 0.0f;
		Vector2 uvScale = Vector2::AnyInit(1.0f);

		// ローカル変換(Entityが親)
		Vector3 localPos = Vector3::AnyInit(0.0f);
		Vector3 localRotation = Vector3::AnyInit(0.0f);
		Vector3 localScale = Vector3::AnyInit(1.0f);

		// 頂点座標から計算したピボット
		Vector3 sourcePivot = Vector3::AnyInit(0.0f);
	};

	// メッシュ描画
	struct MeshRendererComponent {

		static constexpr bool kHasECSHooks = true;
		static constexpr ComponentChangeChannel kChangeChannels = ComponentChangeChannel::Render;
		static constexpr ComponentChangeChannel kTransformChannels = ComponentChangeChannel::Render;

		// メッシュ
		AssetID mesh{};
		// マテリアル
		AssetID material{};
		// 全サブメッシュの描画に使う共通マテリアル
		bool enableSharedMaterial = false;
		AssetID sharedMaterial{};
		RendererMaterialOverrides materialOverrides{};
		// Viewからサブメッシュを直接選択するか
		bool enableSubMeshViewSelection = false;

		bool HasSharedMaterial() const { return enableSharedMaterial && static_cast<bool>(sharedMaterial); }

		MaterialInstanceParameters propertyBlock{};

		// 描画レイヤー
		int32_t layer = 0;
		// 描画レイヤー内の中での順序
		int32_t order = 0;
		// 表示フラグ
		bool visible = true;
		// マテリアルから継承する描画設定
		RendererRenderSettings renderSettings{};

		// ブレンドモード
		BlendMode blendMode = BlendMode::Normal;
		// 描画キュー
		RenderPhase queue = RenderPhase::Opaque;

		// Zプリパスを有効にするか
		bool enableZPrepass = true;

		// ライティングや影の適用を切り替えるフラグ
		MeshRenderFlags renderFlags = MeshRenderFlags::Default;
		// 選択的PostProcessなど描画機能が対象を絞るためのマスク
		uint32_t renderingLayerMask = 1u;
		// 投影デカールを受けるか
		bool receiveDecals = true;

		bool operator==(const MeshRendererComponent& other) const;

		// Registryから呼ばれるワールド依存Storageフック
		static void OnAdded(ECSWorld& world, const Entity& entity, MeshRendererComponent& component);
		static void OnRemoved(ECSWorld& world, const Entity& entity);
		static void InitializeStorage(ECSWorld& world, const Entity& entity, MeshRendererComponent& component);
		static void ReleaseStorage(ECSWorld& world, const Entity& entity, MeshRendererComponent& component);
		static void DeserializeECS(ECSWorld& world, const Entity& entity, const nlohmann::json& in, MeshRendererComponent& component);
		static void SerializeECS(const ECSWorld& world, const Entity& entity, const MeshRendererComponent& component, nlohmann::json& out);
	};

	// json変換
	void from_json(const nlohmann::json& in, SubMeshMaterial& subMeshMaterial);
	void to_json(nlohmann::json& out, const SubMeshMaterial& subMeshMaterial);
	void from_json(const nlohmann::json& in, MeshRendererComponent& component);
	void to_json(nlohmann::json& out, const MeshRendererComponent& component);
	// Entityに付随するサブメッシュ編集データ
	std::span<SubMeshMaterial> GetMeshSubMeshes(ECSWorld& world, const Entity& entity);
	std::span<const SubMeshMaterial> GetMeshSubMeshes(const ECSWorld& world, const Entity& entity);
	bool SetMeshSubMesh(ECSWorld& world, const Entity& entity,
		uint32_t subMeshIndex, const SubMeshMaterial& subMesh);
	void SetMeshSubMeshes(ECSWorld& world, const Entity& entity, std::span<const SubMeshMaterial> subMeshes);
	// サブメッシュを含む保存データへ変換する
	void SerializeMeshRenderer(const MeshRendererComponent& component, std::span<const SubMeshMaterial> subMeshes, nlohmann::json& out);

	MaterialParameterSet ResolveMeshMaterialParameters(const MeshRendererComponent* renderer, const SubMeshMaterial& subMesh);

	// helpers
	namespace MeshSubMeshRuntime {

		// 行列の構築
		Matrix4x4 BuildUVMatrix(const SubMeshMaterial& subMesh);
		Matrix4x4 BuildLocalMatrix(const SubMeshMaterial& subMesh);
		Matrix4x4 BuildRenderLocalMatrix(const SubMeshMaterial& subMesh);
	}
} // Engine
