#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/ECS/Entity/Entity.h>
#include <Engine/Core/Foundation/Math/Matrix4x4.h>
#include <Engine/Core/Foundation/Math/Vector2.h>

// c++
#include <unordered_map>
#include <array>
#include <memory>
#include <vector>
#include <cstdint>

namespace Engine {

	// front
	class ECSWorld;
	class ECSWorldLifetime;

	//============================================================================
	//	UIRuntimeService structures
	//	Canvas配下のTransformをスクリーン座標へ変換して描画と入力で共有する
	//============================================================================
	struct UIElementRuntime {

		Entity entity = Entity::Null();
		Entity canvas = Entity::Null();
		Matrix4x4 screenMatrix = Matrix4x4::Identity();
		int32_t canvasSortingLayer = 0;
		int32_t canvasOrder = 0;
		uint32_t hierarchyOrder = 0;
	};

	// 前回の画面配置から変わった要素
	struct UIElementChange {

		Entity entity;
		int32_t previousLayer = 0;
		int32_t previousOrder = 0;
	};

	struct UIRenderChanges {

		uint64_t revision = 0;
		std::vector<UIElementChange> elements;
	};

	class UIRuntimeService {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		// Canvas配下のスクリーン行列を再構築する
		void Build(ECSWorld& world, const Vector2& viewportSize);
		// 指定ワールドのランタイムキャッシュを破棄する
		void Clear(ECSWorld& world);
		// スクリーン座標をCanvasローカル座標へ変換する
		bool TryScreenToLocalPoint(const ECSWorld& world, Entity canvas,
			const Vector2& screenPosition, Vector2& outLocalPosition) const;

		//--------- accessor -----------------------------------------------------

		const UIRenderChanges* GetRenderChanges(const ECSWorld& world) const;
		const UIElementRuntime* Find(const ECSWorld& world, Entity entity) const;
		const std::vector<UIElementRuntime>& GetElements(const ECSWorld& world) const;
		Vector2 GetViewportSize(const ECSWorld& world) const;

		void SetGameplayInputBlocked(uint32_t playerIndex, bool blocked);
		bool IsGameplayInputBlocked(uint32_t playerIndex) const;
		void ClearGameplayInputBlocks();

		static UIRuntimeService& GetInstance();
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		struct CanvasLayout {

			Entity entity;
			int32_t layer = 0;
			int32_t order = 0;
			Matrix4x4 matrix;
			bool operator==(const CanvasLayout&) const = default;
		};

		struct WorldState {

			std::shared_ptr<const ECSWorldLifetime> lifetime;
			Vector2 viewportSize{};
			uint64_t emptyWorldRevision = 0;
			std::vector<CanvasLayout> canvases;
			std::vector<CanvasLayout> sortedCanvases;
			std::vector<Matrix4x4> worldMatrices;
			std::vector<UIElementRuntime> elements;
			UIRenderChanges changes;
			std::vector<UIElementChange> pending;
			std::unordered_map<uint64_t, size_t> lookup{};
		};

		std::unordered_map<const ECSWorld*, WorldState> worlds_{};
		std::array<bool, 4> gameplayInputBlocked_{};

		// 終了したWorldのcacheを除外する
		const WorldState* FindWorld(const ECSWorld& world) const;
	};
} // Engine
