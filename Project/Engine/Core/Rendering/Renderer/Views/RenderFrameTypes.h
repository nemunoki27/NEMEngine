#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Views/RenderViewTypes.h>
#include <Engine/Core/Rendering/Core/RenderingFeatureTypes.h>
#include <Engine/Core/Foundation/Identity/UUID.h>

// c++
#include <array>
#include <cstdint>

namespace Engine {

	// front
	class SceneInstanceManager;
	class ECSWorld;
	class AssetDatabase;
	struct SceneHeader;
	struct SystemContext;

	//============================================================================
	//	RenderFrame structures
	//============================================================================
	// 描画ビューがどのカメラソースを使うか
	enum class RenderViewSourceKind :
		uint8_t {

		WorldCamera,
		ManualCamera,
	};

	// 1つの描画ビューに対する要求
	struct RenderViewRequest {

		// ビューの種類
		RenderViewKind kind = RenderViewKind::Game;

		// 有効かどうか
		bool enabled = true;
		// 有効なビューの描画をこのフレームに実行するか
		bool renderThisFrame = true;
		// 既定の画面出力をこのフレームに描画するか
		bool renderDefaultSurfaceThisFrame = true;
		bool wireframe = false;
		// 表示先の出力設定
		DisplayOutputSettings displayOutput{};

		// 出力サイズ
		uint32_t width = 0;
		uint32_t height = 0;
		// カメラと画面座標の基準サイズ、0なら出力サイズを使う
		uint32_t referenceWidth = 0;
		uint32_t referenceHeight = 0;

		// どのカメラソースからビューを解決するか
		RenderViewSourceKind sourceKind = RenderViewSourceKind::WorldCamera;

		// WorldCamera使用時に優先するカメラ
		UUID preferredOrthographicCameraUUID{};
		UUID preferredPerspectiveCameraUUID{};
		// ManualCamera使用時の状態
		ManualRenderCameraState manualCamera{};

		uint32_t GetReferenceWidth() const { return referenceWidth ? referenceWidth : width; }
		uint32_t GetReferenceHeight() const { return referenceHeight ? referenceHeight : height; }

		// 出力先と描画要求から実行対象を判定する
		bool ShouldRender(const ResolvedRenderView& view) const;
	};

	// 1フレーム分の描画要求
	struct RenderFrameRequest {

		// シーンとワールド
		const SceneInstanceManager* sceneInstances = nullptr;
		const SceneHeader* header = nullptr;
		UUID activeSceneInstanceID{};
		ECSWorld* world = nullptr;
		const SystemContext* systemContext = nullptr;
		AssetDatabase* assetDatabase = nullptr;

		// 描画ビューの要求種類
		std::array<RenderViewRequest, 2> views = {
			RenderViewRequest{
				.kind = RenderViewKind::Game,
				.enabled = true,
				.renderThisFrame = true,
				.sourceKind = RenderViewSourceKind::WorldCamera,
			},
			RenderViewRequest{
				.kind = RenderViewKind::Scene,
				.enabled = true,
				.renderThisFrame = true,
				.sourceKind = RenderViewSourceKind::ManualCamera,
			}
		};

		// SceneViewのデフォルトグリッドを描画する
		bool drawSceneViewDefaultGrid = false;
		bool drawSceneViewSelectionOutline = true;
		// SceneViewへ現在の2Dゲームカメラ範囲を描画する
		bool drawSceneView2DCameraBounds = false;

		// ビューを種類から検索
		const RenderViewRequest* FindView(RenderViewKind kind) const;
		RenderViewRequest* FindView(RenderViewKind kind);
	};
} // Engine
