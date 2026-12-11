#include "DebugOverlayPass.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/DebugDraw/SceneViewGuideColors.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/RenderPathResources.h>
#if defined(_DEBUG) || defined(_DEVELOPBUILD)
#include <Engine/Core/Rendering/DebugDraw/Lines/LineRenderer.h>
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>
#endif

// c++
#include <array>

//============================================================================
//	DebugOverlayPass classMethods
//============================================================================

void Engine::DebugOverlayPass::Execute([[maybe_unused]] GraphicsCore& graphicsCore,
	[[maybe_unused]] const RenderPassPhaseBuckets& passBuckets, [[maybe_unused]] SceneExecutionContext& context) {

#if defined(_DEBUG) || defined(_DEVELOPBUILD)
	// SceneViewのときだけグリッドやデバッグ線を最後に重ねる
	if (context.kind == RenderViewKind::Scene && context.defaultSurface && context.view) {

		if (context.drawSceneView2DCameraBounds && context.gameView &&
			context.gameView->orthographic.valid) {

			// GameViewのNDC四隅をワールドへ戻し、2Dゲームカメラの描画範囲を重ねる
			const std::array<Vector3, 4> kNdcCorners = {
				Vector3(-1.0f, 1.0f, ViewDepth::kNear),
				Vector3(1.0f, 1.0f, ViewDepth::kNear),
				Vector3(1.0f, -1.0f, ViewDepth::kNear),
				Vector3(-1.0f, -1.0f, ViewDepth::kNear),
			};
			const Matrix4x4 inverseViewProjection = Matrix4x4::Inverse(
				context.gameView->orthographic.matrices.viewProjectionMatrix);
			std::array<Vector2, 4> worldCorners{};
			for (size_t i = 0; i < kNdcCorners.size(); ++i) {
				const Vector3 world = Vector3::Transform(kNdcCorners[i], inverseViewProjection);
				worldCorners[i] = Vector2(world.x, world.y);
			}

			LineRenderer2D* renderer = LineRenderer::GetInstance()->Get2D();
			for (size_t i = 0; i < worldCorners.size(); ++i) {
				renderer->DrawLine(worldCorners[i], worldCorners[(i + 1) % worldCorners.size()],
					SceneViewGuideColors::Get().cameraBounds, 2.0f);
			}
		}

		auto& diagnostics = GPUFrameProfiler::GetInstance().GetOcclusionDiagnostics();
		const auto& snapshot = diagnostics.GetSnapshot();
		if (diagnostics.IsEnabled() && snapshot.serial != UINT64_MAX) {
			auto* lines = LineRenderer::GetInstance()->Get3D();
			const std::array colors{Color4::Green(), Color4::Yellow(), Color4::Red(), Color4(0.6f, 0.6f, 0.6f, 1.0f)};
			std::array<Vector3, 8> corners;
			const auto inverse = Matrix4x4::Inverse(snapshot.viewProjection);
			for (size_t i = 0; i < corners.size(); ++i) {
				corners[i] = Vector3::Transform({(i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f,
					(i & 4) ? ViewDepth::kFar : ViewDepth::kNear}, inverse);
			}
			lines->DrawOverlayBox(corners, Color4::Cyan());
			for (size_t state = 0; state < snapshot.bounds.size(); ++state) {
				for (const auto& bound : snapshot.bounds[state]) {
					for (size_t i = 0; i < corners.size(); ++i) {
						corners[i] = bound.center + Vector3{(i & 1) ? bound.extent.x : -bound.extent.x,
							(i & 2) ? bound.extent.y : -bound.extent.y, (i & 4) ? bound.extent.z : -bound.extent.z};
					}
					lines->DrawOverlayBox(corners, colors[state]);
				}
			}
		}

		// グリッドと3Dデバッグ線の深度テストにシーン深度を渡す
		DepthTexture2D* sceneDepth = (context.resources && context.resources->GetSceneMain()) ?
			context.resources->GetSceneMain()->GetDepthTexture() : nullptr;
		if (context.outputDepth) sceneDepth = context.outputDepth;
		LineRenderer::GetInstance()->RenderSceneView(
			graphicsCore, *context.view, *context.defaultSurface, context.drawSceneViewDefaultGrid, true, sceneDepth);
	}
#endif
}
