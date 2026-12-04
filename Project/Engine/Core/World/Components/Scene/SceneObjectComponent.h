#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/ECS/Components/Registry/ComponentTypeRegistry.h>
#include <Engine/Core/Assets/AssetTypes.h>

// c++
#include <string>

namespace Engine {

	// front
	struct Entity;
	class ECSWorld;

	//============================================================================
	//	SceneObjectComponent struct
	//============================================================================
	// 名前
	struct SceneObjectComponent {

		static constexpr ComponentChangeChannel kChangeChannels =
			ComponentChangeChannel::Render |
			ComponentChangeChannel::Lighting;

		// シーン、プレファブファイル内での永続ID
		UUID localFileID{};

		// 自分自身のアクティブ状態
		bool activeSelf = true;

		// ゲームプレイ用のタグ、固定リストから選ぶ
		std::string tag = "Untagged";

		// ランタイム使用用
		AssetID sourceAsset{};
		UUID sceneInstanceID{};
		// 親階層を含めたアクティブ状態
		bool activeInHierarchy = true;

		// カメラのカリングマスクと照合するレイヤー番号
		uint32_t layer = 0;
		uint32_t GetLayerMask() const { return 1u << layer; }
	};

	// json変換
	void from_json(const nlohmann::json& in, SceneObjectComponent& component);
	void to_json(nlohmann::json& out, const SceneObjectComponent& component);

	// helpers
	// 階層内でアクティブか
	bool IsEntityActiveInHierarchy(const ECSWorld& world, const Entity& entity);

} // Engine
