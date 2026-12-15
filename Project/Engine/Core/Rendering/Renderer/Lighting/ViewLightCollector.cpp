#include "ViewLightCollector.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/Scene/Runtime/SceneInstanceManager.h>

//============================================================================
//	ViewLightCollector classMethods
//============================================================================
namespace {

	// ライトが有効か
	template <typename T>
	bool IsLightVisibleToCamera(const T& item, const Engine::SceneVisibility& scenes,
		[[maybe_unused]] const Engine::ResolvedCameraView& camera) {

		// 常駐ライトも通常シーンの描画に含める
		if (!scenes.Contains(item.common.sceneInstanceID)) {
			return false;
		}
		// カメラドメインが一致しないライトは除外
		if (item.common.cameraDomain != Engine::RenderCameraDomain::Perspective) {
			return false;
		}
		return true;
	}
	// 有効なライトを追加
	template <typename T>
	void AppendVisibleLights(const std::vector<T>& source, const Engine::SceneVisibility& scenes,
		const Engine::ResolvedCameraView& camera, std::vector<const T*>& out,
		bool& hasShadowCastingLight) {

		out.reserve(out.size() + source.size());
		for (const T& item : source) {
			if (!IsLightVisibleToCamera(item, scenes, camera)) {
				continue;
			}
			out.emplace_back(&item);
			hasShadowCastingLight |= item.shadowStrength > 0.0f;
		}
	}
}

void Engine::ViewLightCollector::CollectForView(const FrameLightBatch& batch, const SceneInstance* sceneInstance,
	const ResolvedRenderView& view, PerViewLightSet& outSet) {

	// 出力セットを初期化
	outSet.Clear();
	outSet.view = &view;
	outSet.sourceWorld = batch.GetSourceWorld();
	outSet.sourceWorldLifetime = batch.GetSourceWorldLifetime();
	outSet.sceneInstanceID =
		sceneInstance ? sceneInstance->instanceID : UUID{};
	outSet.sourceRevision = batch.GetSourceRevision();
	if (!view.valid) {
		return;
	}

	// カメラを取得
	const ResolvedCameraView* camera = view.FindCamera(RenderCameraDomain::Perspective);
	if (!camera) {
		return;
	}

	// カメラをセット
	outSet.camera = camera;
	const auto scenes = view.scenes.ForScene(outSet.sceneInstanceID);
	// 有効なライトを追加
	AppendVisibleLights(batch.GetDirectionalLights(), scenes, *camera,
		outSet.directionalLights, outSet.hasShadowCastingLight);
	AppendVisibleLights(batch.GetPointLights(), scenes, *camera,
		outSet.pointLights, outSet.hasShadowCastingLight);
	AppendVisibleLights(batch.GetRectLights(), scenes, *camera,
		outSet.rectLights, outSet.hasShadowCastingLight);
	AppendVisibleLights(batch.GetSpotLights(), scenes, *camera,
		outSet.spotLights, outSet.hasShadowCastingLight);
}
