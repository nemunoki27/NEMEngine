#include "EditorGraphicsMenu.h"

//============================================================================
//	include
//============================================================================
#include "EditorMeasurementDisplay.h"
#include <Engine/Editor/UI/Inspectors/Common/CameraSurfaceSettingsEditor.h>
#include "EditorAntialiasingMenu.h"
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Editor/Core/ViewportPanelSettings.h>
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Core/Rendering/Core/RenderingPlatform.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Core/GraphicsFeatureSelection.h>
#include <Engine/Core/Foundation/Time/FrameRateSettings.h>
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <algorithm>

namespace {

	// FPS上限の候補から設定値を選ぶ
	bool DrawFrameRateOptions(const char* label, uint32_t& fps) {

		if (!ImGui::BeginMenu(label)) {
			return false;
		}
		struct FrameRateItem {

			const char* label;
			uint32_t fps;
		};
		constexpr FrameRateItem kItems[] = {
			{"30 FPS", 30u}, {"60 FPS", 60u}, {"120 FPS", 120u}, {"Unlimited", 0u}
		};
		bool changed = false;
		for (const auto& item : kItems) {
			if (ImGui::MenuItem(item.label, nullptr, fps == item.fps) && fps != item.fps) {
				fps = item.fps;
				changed = true;
			}
		}
		ImGui::EndMenu();
		return changed;
	}

	// 直前の設定項目に説明を表示する
	void DrawGraphicsTooltip(const char* text) {

		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("%s", text);
		}
	}
}

//============================================================================
//	EditorGraphicsMenu functions
//============================================================================

void Engine::EditorGraphicsMenu::Draw(const EditorPanelContext& context) {

	bool measurementVisible = false;
	if (ImGui::BeginMenu("Graphics Settings")) {

		ImGui::SetWindowFontScale(0.8f);

		// GPUの対応状況と希望設定を取得
		auto& featureController = context.graphicsPlatform->GetFeatureController();
		const auto& adapterInfo = featureController.GetAdapterInfo();
		const auto& support = featureController.GetSupport();
		const auto& preferences = featureController.GetPreferences();
		const auto& runtime = featureController.GetRuntimeFeatures();
		const double vramGB = static_cast<double>(adapterInfo.dedicatedVideoMemoryBytes) / (1024.0 * 1024.0 * 1024.0);

		// 使用中のGPUと対応機能を表示
		if (ImGui::BeginMenu("GPU Information")) {
			ImGui::TextWrapped("Adapter: %s", adapterInfo.adapterName.empty() ? "Unknown" : adapterInfo.adapterName.c_str());
			ImGui::Text("Feature Level : %s", GraphicsFeatureText::ToString(adapterInfo.featureLevel));
			ImGui::Text("Shader Model  : %s", GraphicsFeatureText::ToString(support.highestShaderModel));
			ImGui::Text("Dedicated VRAM: %.2f GB", vramGB);
			ImGui::Separator();
			ImGui::Text("Mesh Shader Tier: %s", GraphicsFeatureText::ToString(support.meshShaderTier));
			ImGui::Text("RayTracing Tier : %s", GraphicsFeatureText::ToString(support.raytracingTier));
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Performance Metrics")) {
			measurementVisible = true;
			auto& state = *context.editorState;
			bool changed = MyGUI::Checkbox("Show FPS in Scene View", state.showSceneViewFPS);
			changed |= MyGUI::Checkbox("Show Delta Time in Scene View", state.showSceneViewDeltaTime);
			if (changed) {
				ViewportPanelSettings::Save(state);
			}
			ImGui::Separator();
			EditorMeasurementDisplay::DrawData();
			ImGui::EndMenu();
		}

		// エディターと製品の上限を個別に設定して保存する
		if (ImGui::BeginMenu("Frame Rate Limit")) {
			auto& frameRate = FrameRateSettings::GetInstance();
			uint32_t editorFPS = frameRate.GetEditorTargetFps();
			uint32_t gameFPS = frameRate.GetTargetFps();
			bool changed = false;
			if (DrawFrameRateOptions("Editor", editorFPS)) {
				frameRate.SetEditorTargetFps(editorFPS);
				changed = true;
			}
			if (DrawFrameRateOptions("Player", gameFPS)) {
				frameRate.SetTargetFps(gameFPS);
				changed = true;
			}
			if (changed) {
				frameRate.Save();
			}
			ImGui::Separator();
			// 次のフレーム境界で実行用資源を切り替える
			bool doubleBuffering = context.graphicsCore->IsDoubleBufferingEnabled();
			if (ImGui::Checkbox("Double Buffering", &doubleBuffering)) {
				context.graphicsCore->RequestDoubleBuffering(doubleBuffering);
			}
			ImGui::EndMenu();
		}

		// 希望するMeshの描画経路を設定
		if (ImGui::BeginMenu("Render Pass")) {
			bool allowMeshShader = preferences.allowMeshShader;
			if (ImGui::Checkbox("Use Mesh Shaders", &allowMeshShader)) {
				featureController.SetAllowMeshShader(allowMeshShader);
			}
			DrawGraphicsTooltip("Uses mesh shaders on supported GPUs.");

			if (!support.SupportsMeshShaderPath()) {
				ImGui::TextDisabled("Falls back to vertex shaders at runtime on unsupported GPUs.");
			}
			ImGui::Text("Active Mesh Path: %s", runtime.useMeshShader ? "Mesh Shader" : "Vertex Shader");
			ImGui::EndMenu();
		}

		// 表示出力の形式と輝度を設定
		if (ImGui::BeginMenu("Display Output")) {
			Color4 clearColor = EngineContext::GetProjectSceneClearColor();
			if (MyGUI::ColorEdit("Clear Color", clearColor, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoAlpha).valueChanged &&
				!EngineContext::SetSceneClearColor(clearColor)) {
				Logger::Output(LogType::Engine, spdlog::level::warn, "クリアカラーをProject設定へ保存できません");
			}
			ImGui::Separator();
			const char* outputModeLabels[] = {"SDR", "HDR10", "scRGB"};
			int outputMode = static_cast<int>(preferences.displayOutput.mode);
			if (ImGui::Combo("Output Mode", &outputMode, outputModeLabels, 3)) {
				featureController.SetDisplayOutputMode(static_cast<DisplayOutputMode>(outputMode));
			}
			DrawGraphicsTooltip("Changes the display output for the Editor and the Player.");

			float paperWhiteNits = preferences.displayOutput.paperWhiteNits;
			float maxLuminanceNits = preferences.displayOutput.maxLuminanceNits;
			if (ImGui::DragFloat("Paper White", &paperWhiteNits, 1.0f, 80.0f, 1000.0f, "%.0f nits")) {
				featureController.SetDisplayLuminance(paperWhiteNits, (std::max)(paperWhiteNits, maxLuminanceNits));
			}
			DrawGraphicsTooltip("Display luminance used for diffuse white.");
			if (ImGui::DragFloat("Peak Luminance", &maxLuminanceNits, 1.0f, paperWhiteNits, 10000.0f, "%.0f nits")) {
				featureController.SetDisplayLuminance(paperWhiteNits, maxLuminanceNits);
			}
			DrawGraphicsTooltip("Used for HDR10 metadata and final output conversion.");
			const auto& display = context.graphicsCore->GetDisplayOutputState();
			ImGui::Text("Active Output: %s", outputModeLabels[static_cast<int>(display.GetSettings().mode)]);
			if (display.GetFallback() == DisplayOutputFallback::HDRUnavailable) {
				ImGui::TextDisabled("HDR is unavailable on this display. Check Windows HDR settings.");
			} else if (display.GetFallback() == DisplayOutputFallback::ReconfigurationFailed) {
				ImGui::TextDisabled("The selected output is unavailable. Keeping the current output.");
			} else if (display.GetFallback() != DisplayOutputFallback::None) {
				ImGui::TextDisabled("The selected output is unavailable on this display. Using SDR.");
			}
			ImGui::EndMenu();
		}

		// 描画対象を絞る条件を設定
		if (ImGui::BeginMenu("Culling")) {
			bool allowFrustumCulling = preferences.allowFrustumCulling;
			if (ImGui::Checkbox("Frustum Culling", &allowFrustumCulling)) {
				featureController.SetAllowFrustumCulling(allowFrustumCulling);
			}
			DrawGraphicsTooltip("Skips instances outside the camera frustum.");

			bool allowOcclusionCulling = preferences.allowOcclusionCulling;
			if (ImGui::Checkbox("Occlusion Culling", &allowOcclusionCulling)) {
				featureController.SetAllowOcclusionCulling(allowOcclusionCulling);
			}
			DrawGraphicsTooltip("Tests meshlets and indexed mesh clusters against the depth pyramid.");

			auto& diagnostics = GPUFrameProfiler::GetInstance().GetOcclusionDiagnostics();
			bool visualize = diagnostics.IsEnabled();
			if (ImGui::Checkbox("Visualize Occlusion", &visualize)) {
				diagnostics.Configure(visualize, diagnostics.GetView(), diagnostics.GetPass());
			}
			if (visualize) {
				bool frozen = diagnostics.IsFrozen();
				if (ImGui::Checkbox("Freeze Culling", &frozen)) diagnostics.SetFrozen(frozen);
				DrawGraphicsTooltip("Freeze the captured camera and GPU decisions while navigating the Scene View.");
				int view = static_cast<int>(diagnostics.GetView());
				int pass = static_cast<int>(diagnostics.GetPass());
				const char* viewNames[] = {"Game View", "Scene View"};
				const char* passNames[] = {"Z Prepass", "Opaque", "Masked", "Transparent"};
				if (ImGui::Combo("Capture View", &view, viewNames, IM_ARRAYSIZE(viewNames))) {
					diagnostics.Configure(true, static_cast<RenderViewKind>(view), diagnostics.GetPass());
				}
				if (ImGui::Combo("Capture Pass", &pass, passNames, IM_ARRAYSIZE(passNames))) {
					diagnostics.Configure(true, diagnostics.GetView(), static_cast<uint32_t>(pass));
				}
				const auto& snapshot = diagnostics.GetSnapshot();
				if (snapshot.serial == UINT64_MAX) ImGui::TextDisabled("Waiting for GPU capture...");
				else {
					const char* states[] = {"Early (green)", "Recovered (yellow)", "Occluded (red)", "Bypassed (gray)"};
					ImGui::TextDisabled("Frame %llu", static_cast<unsigned long long>(snapshot.serial));
					for (size_t i = 0; i < snapshot.counts.size(); ++i) {
						ImGui::Text("%s: %u / %u triangles", states[i], snapshot.counts[i], snapshot.triangles[i]);
						if (snapshot.bounds[i].size() < snapshot.counts[i]) ImGui::TextDisabled("  Showing %zu bounds", snapshot.bounds[i].size());
					}
				}
			}

			bool allowContributionCulling = preferences.allowContributionCulling;
			if (ImGui::Checkbox("Small Object Culling", &allowContributionCulling)) {
				featureController.SetAllowContributionCulling(allowContributionCulling);
			}
			DrawGraphicsTooltip("Skips meshes with a very small screen footprint.");

			bool allowNormalConeCulling = preferences.allowNormalConeCulling;
			if (ImGui::Checkbox("Normal Cone Culling", &allowNormalConeCulling)) {
				featureController.SetAllowNormalConeCulling(allowNormalConeCulling);
			}
			DrawGraphicsTooltip("Skips clusters whose triangles all face away from the culling camera.");

			bool useGameViewCameraForSceneCulling = preferences.useGameViewCameraForSceneCulling;
			if (ImGui::Checkbox("Use Game View Camera for Scene View Culling", &useGameViewCameraForSceneCulling)) {
				featureController.SetUseGameViewCameraForSceneCulling(useGameViewCameraForSceneCulling);
			}
			DrawGraphicsTooltip("Inspect geometry visible to the Game View camera. Turn off to cull from the Scene View camera.");

			ImGui::EndMenu();
		}

		EditorAntialiasingMenu::Draw(context);

		// レイトレーシングの影と反射を設定
		if (ImGui::BeginMenu("Ray Tracing")) {
			bool allowInlineRayTracing = preferences.allowInlineRayTracing;
			if (ImGui::Checkbox("Inline Shadows", &allowInlineRayTracing)) {
				featureController.SetAllowInlineRayTracing(allowInlineRayTracing);
			}
			DrawGraphicsTooltip("Enables shadows using ray queries.");

			const char* shadowSampleLabels[] = {"Low (1 Ray)", "Medium (2 Rays)", "High (4 Rays)"};
			int shadowSampleIndex = preferences.softShadowSampleCount <= 1u	  ? 0
									: preferences.softShadowSampleCount <= 2u ? 1
																			  : 2;
			ImGui::BeginDisabled(!allowInlineRayTracing);
			if (ImGui::Combo("Soft Shadow Quality", &shadowSampleIndex, shadowSampleLabels, 3)) {

				const uint32_t sampleCounts[] = {1u, 2u, 4u};
				featureController.SetSoftShadowSampleCount(sampleCounts[shadowSampleIndex]);
			}
			DrawGraphicsTooltip("Shadow rays per light. Per-pixel sampling keeps edges soft at one ray.");
			ImGui::EndDisabled();

			const bool reSTIRSupported = support.SupportsReSTIRDI();
			bool enableReSTIRDI = preferences.enableReSTIRDI;
			ImGui::BeginDisabled(!reSTIRSupported || !allowInlineRayTracing);
			if (ImGui::Checkbox("ReSTIR DI (Local Lights)", &enableReSTIRDI)) {
				auto settings = preferences;
				settings.enableReSTIRDI = enableReSTIRDI;
				featureController.SetProjectLighting(settings);
			}
			ImGui::EndDisabled();
			DrawGraphicsTooltip("Reuses point, spot, and rect light candidates across pixels and frames.");
			if (!reSTIRSupported) ImGui::TextDisabled("Requires DXR Tier 1.1 and Shader Model 6.6.");
			else if (!allowInlineRayTracing) ImGui::TextDisabled("Enable Inline Shadows first.");

			bool allowRaytracingDownsampling = preferences.allowRaytracingDownsampling;
			ImGui::BeginDisabled(!runtime.useDispatchRays);
			if (ImGui::Checkbox("Downsampling", &allowRaytracingDownsampling)) {

				featureController.SetAllowRaytracingDownsampling(allowRaytracingDownsampling);
			}
			DrawGraphicsTooltip("Runs DispatchRays and its filters at reduced resolution.");
			ImGui::EndDisabled();

			ImGui::Separator();
			if (ImGui::BeginMenu("Reflections")) {
				auto settings = preferences;
				const bool supported = GraphicsFeatureSelection::SupportsMaterialReflections(support);
				ImGui::BeginDisabled(!supported);
				const auto edit = CameraSurfaceSettingsEditor::DrawReflection(settings,
					context.renderPipeline ? &context.renderPipeline->GetRenderAssetLibrary() : nullptr);
				if (edit.editFinished || (edit.valueChanged && !edit.anyItemActive)) featureController.SetProjectLighting(settings);
				else if (edit.valueChanged) featureController.ApplyRuntimePreferences(settings);
				ImGui::EndDisabled();
				if (!supported) ImGui::TextDisabled("Unavailable");
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Ambient Occlusion")) {
				auto settings = preferences;
				const auto edit = CameraSurfaceSettingsEditor::DrawAmbientOcclusion(settings, context.graphicsCore);
				if (edit.editFinished || (edit.valueChanged && !edit.anyItemActive)) featureController.SetProjectLighting(settings);
				else if (edit.valueChanged) featureController.ApplyRuntimePreferences(settings);
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Global Illumination")) {
				auto settings = preferences;
				int quality = static_cast<int>(settings.dynamicGIQuality);
				int debug = static_cast<int>(settings.dynamicGIDebug);
				int speed = static_cast<int>(settings.giUpdateSpeed);
				ImGui::BeginDisabled(!support.SupportsDynamicGI());
				bool dragging = false;
				bool finished = false;
				bool changed = ImGui::Checkbox("Enable Dynamic GI", &settings.dynamicGI);
				ImGui::BeginDisabled(!settings.dynamicGI);
				changed |= ImGui::Combo("Quality", &quality, "Low\0Medium\0High\0");
				changed |= ImGui::DragFloat("Indirect Light Intensity", &settings.indirectIntensity, 0.01f, 0.0f, 65504.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
				dragging |= ImGui::IsItemActive();
				finished |= ImGui::IsItemDeactivatedAfterEdit();
				changed |= ImGui::DragFloat("Emission Contribution", &settings.emissiveContribution, 0.01f, 0.0f, 65504.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
				dragging |= ImGui::IsItemActive();
				finished |= ImGui::IsItemDeactivatedAfterEdit();
				changed |= ImGui::Combo("Update Rate", &speed, "Slow\0Medium\0Fast\0");
				changed |= ImGui::Combo("Debug View", &debug, "Default\0Indirect Lighting Only\0Cache Updates\0");
				ImGui::EndDisabled();
				ImGui::EndDisabled();
				if (!support.SupportsDynamicGI()) ImGui::TextDisabled("Unavailable");
				if (changed || finished) {
					settings.dynamicGIQuality = static_cast<DynamicGIQuality>(quality);
					settings.dynamicGIDebug = static_cast<DynamicGIDebug>(debug);
					settings.giUpdateSpeed = static_cast<uint32_t>(speed);
					if (finished || !dragging) featureController.SetProjectLighting(settings);
					else featureController.ApplyRuntimePreferences(settings);
				}
				ImGui::EndMenu();
			}
			if (!support.SupportsRayTracingPath()) {
				ImGui::TextDisabled("Ray tracing is disabled at runtime on unsupported GPUs.");
			}
			ImGui::Text("TLAS Build: %s", runtime.UsesAnyRayTracing() ? "Enabled" : "Disabled");
			ImGui::EndMenu();
		}

		// ビューのデバッグ表示を選択
		if (ImGui::BeginMenu("Debug View")) {
			if (context.editorState) {

				// GBufferの表示候補
				struct GBufferDebugItem {

					const char* label; // 表示名
					GBufferDebugView view; // 表示対象
				};
				static const GBufferDebugItem kItems[] = {
					{"Albedo", GBufferDebugView::Albedo},
					{"Normal", GBufferDebugView::Normal},
					{"World Pos", GBufferDebugView::Position},
					{"Material", GBufferDebugView::Material},
					{"Emissive", GBufferDebugView::Emissive},
					{"Depth", GBufferDebugView::Depth},
					{"AO", GBufferDebugView::AmbientOcclusion},
					{"Wireframe", GBufferDebugView::Wireframe},
				};

				GBufferDebugView& current = context.editorState->gbufferDebugView;
				for (const GBufferDebugItem& item : kItems) {

					bool checked = (current == item.view);
					if (ImGui::Checkbox(item.label, &checked)) {
						// 1つだけ選べるようにし、同じ項目を外したらNoneへ戻す
						current = checked ? item.view : GBufferDebugView::None;
					}
				}
				ImGui::Text("Active View: %s", current == GBufferDebugView::AmbientOcclusion ? "AO" : EnumAdapter<GBufferDebugView>::ToString(current));
			}
			ImGui::EndMenu();
		}

		ImGui::SetWindowFontScale(1.0f);

		ImGui::EndMenu();
	}
	if (!measurementVisible) {
		EditorMeasurementDisplay::UpdateHiddenData();
	}

}
