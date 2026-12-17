#include "EditorRenderBenchmark.h"
#include "EngineApplication.h"
#include "EditorRenderRequestBuilder.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileService.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/CameraSurfacePipeline.h>
#include <Engine/Core/Rendering/Renderer/RenderPath/Passes/RenderFeatureResourceUtility.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>
#include <Engine/Core/Foundation/Time/FrameRateSettings.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>
#include <Engine/Core/Platform/Windows/Win32Window.h>
#include <Engine/Core/World/Components/Camera/CameraComponent.h>
#include <Engine/Core/World/Components/Lighting/DirectionalLightComponent.h>
#include <Engine/Core/World/Components/Rendering/SkyboxRendererComponent.h>
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/World/Systems/Hierarchy/HierarchySystem.h>
#include <Engine/Editor/Utility/AssetEntityFactory.h>
#include <Engine/Core/World/Components/Scene/NameComponent.h>
#include <Engine/Editor/Commands/Entity/CloneEntityTreesCommand.h>
#include <Engine/Editor/Commands/Transform/SetTransformCommand.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanel.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <psapi.h>

//============================================================================
//	EditorRenderBenchmark classMethods
//============================================================================
Engine::EditorRenderBenchmark::EditorRenderBenchmark(std::unique_ptr<EngineApplication> application,
	std::filesystem::path output) : application_(std::move(application)), output_(std::move(output)) {
}

Engine::EditorRenderBenchmark::~EditorRenderBenchmark() = default;

void Engine::EditorRenderBenchmark::Init(GraphicsCore& graphicsCore) {

	features_ = &graphicsCore.GetDXObject().GetFeatureController();
	originalMeshShader_ = features_->GetPreferences().allowMeshShader;
	// 短い確認は性能比較と区別して記録
	wchar_t quick[2]{};
	quickCheck_ = GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_QUICK", quick, 2) == 1 && quick[0] == L'1';
	wchar_t continuous[2]{};
	continuousCapture_ = GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_CONTINUOUS", continuous, 2) == 1 && continuous[0] == L'1';
	// Debug Layerの停止前に原因をログへ残す
	if (SUCCEEDED(graphicsCore.GetDXObject().GetDevice()->QueryInterface(IID_PPV_ARGS(&diagnostics_)))) {

		diagnostics_->RegisterMessageCallback([](D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity,
			D3D12_MESSAGE_ID id, LPCSTR text, void*) {

			if (severity > D3D12_MESSAGE_SEVERITY_ERROR) return;
			Logger::Output(LogType::Engine, spdlog::level::err, "D3D12 ERROR id={} {}", static_cast<uint32_t>(id), text);
		}, D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr, &diagnosticsCookie_);
	}
	// 計測の解像度だけ変更しProject設定へ保存しない
	wchar_t width[32]{}, height[32]{};
	if (GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_WIDTH", width, 32) > 0 &&
		GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_HEIGHT", height, 32) > 0) {
		graphicsCore.GetContext().SetGameSize(Vector2I(
			static_cast<int32_t>(std::clamp(std::wcstoul(width, nullptr, 10), 1ul, 8192ul)),
			static_cast<int32_t>(std::clamp(std::wcstoul(height, nullptr, 10), 1ul, 8192ul))));
	}
	application_->Init(graphicsCore);
	GPUFrameProfiler::GetInstance().EnableDetails(true);
	wchar_t captureOcclusion[2]{};
	if (GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_OCCLUSION", captureOcclusion, 2) == 1 && captureOcclusion[0] == L'1') {
		GPUFrameProfiler::GetInstance().GetOcclusionDiagnostics().Configure(true, RenderViewKind::Game, 1u);
	}
	// 固定解像度の比較も通常Editorと同じ描画経路で行う
	wchar_t fixedResolution[2]{};
	application_->editorManager_.SetFitViewportResolution(
		!(GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_FIXED_RESOLUTION", fixedResolution, 2) == 1 && fixedResolution[0] == L'1'));
	playGate_ = Algorithm::GetEnvironmentPath(L"NEM_RENDER_BENCHMARK_PLAY_GATE");
	if (!playGate_.empty()) {
		std::ofstream ready(playGate_.wstring() + L".ready");
		ready << GetCurrentProcessId();
	}
	// Project設定を保存せず、計測プロセスだけFPS上限を変更する
	wchar_t fps[32]{};
	if (GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_FPS", fps, 32) > 0) {
		auto& frameRate = FrameRateSettings::GetInstance();
		originalTargetFps_ = frameRate.GetTargetFps();
		originalEditorTargetFps_ = frameRate.GetEditorTargetFps();
		overridesFrameRate_ = true;
		const auto target = static_cast<uint32_t>(std::wcstoul(fps, nullptr, 10));
		frameRate.SetTargetFps(target);
		frameRate.SetEditorTargetFps(target);
	}
	// 長時間確認とScene反復は専用プロセスだけで行う
	wchar_t setting[32]{};
	if (GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_SAMPLE_FRAMES", setting, 32) > 0u) {
		sampleFrameCount_ = static_cast<uint32_t>(std::clamp(std::wcstoul(setting, nullptr, 10), 1ul, 10000ul));
	}
	if (GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_CAPTURE_FRAMES", setting, 32) > 0u) {
		captureFrameCount_ = static_cast<uint32_t>(std::min(std::wcstoul(setting, nullptr, 10), 256ul));
	}
	if (GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_PHASE_COUNT", setting, 32) > 0u) {
		phaseCount_ = static_cast<uint32_t>(std::clamp(std::wcstoul(setting, nullptr, 10), 1ul, 128ul));
	}
	if (GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_HOLD_SECONDS", setting, 32) > 0u) {
		holdSeconds_ = static_cast<uint32_t>(std::min(std::wcstoul(setting, nullptr, 10), 3600ul));
	}
	if (continuousCapture_ && holdSeconds_ == 0) holdSeconds_ = 900;
	const auto scenes = Algorithm::GetEnvironmentPath(L"NEM_RENDER_BENCHMARK_SCENES");
	if (!scenes.empty()) {

		sceneSequence_ = JsonFile::Load(scenes, false);
		if (!sceneSequence_.is_array() || sceneSequence_.empty()) throw std::runtime_error("Scene反復の指定が不正です");
	}
	wchar_t freeze[2]{};
	freezeAnimation_ = GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_FREEZE", freeze, 2) == 1 && freeze[0] == L'1';
	// 入力とウィンドウ移動による条件変化を避ける
	if (GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_VISIBLE", continuous, 2) != 1 || continuous[0] != L'1') {
		ShowWindow(WinApp::GetHwnd(), SW_HIDE);
	}
	const auto& settings = graphicsCore.GetContext().GetWindowSetting();
	bool gpuValidation = false;
#if defined(_DEBUG)
	gpuValidation = quick[0] == L'1';
#elif defined(_DEVELOPBUILD)
	wchar_t validation[2]{};
	gpuValidation = quick[0] == L'1' && GetEnvironmentVariableW(L"NEM_D3D12_VALIDATION", validation, 2) == 1 && validation[0] == L'1';
#endif
	report_ = { { "adapter", features_->GetAdapterInfo().adapterName },
		{ "driverVersion", features_->GetAdapterInfo().driverVersion }, { "d3d12HeaderVersion", D3D12_SDK_VERSION },
		{ "shaderModel", GraphicsFeatureText::ToString(features_->GetSupport().highestShaderModel) },
		{ "raytracingTier", GraphicsFeatureText::ToString(features_->GetSupport().raytracingTier) },
		{ "raytracingTierValue", static_cast<uint32_t>(features_->GetSupport().raytracingTier) },
		{ "width", settings.gameSize.x }, { "height", settings.gameSize.y },
		{ "fitViewportResolution", application_->editorManager_.GetEditorState().fitViewportResolution },
		{ "graphicsFrameCount", GraphicsFrameState::GetActiveCount() },
		{ "frameRateLimit", FrameRateSettings::GetInstance().GetPresentTargetFps() },
		{ "freezeAnimation", freezeAnimation_ },
		{ "comparison", sceneSequence_.empty() ? "MeshShader" : "SceneSwitch" },
		{ "quickCheck", quickCheck_ }, { "gpuValidation", gpuValidation },
		{ "phaseCount", phaseCount_ }, { "holdSeconds", holdSeconds_ }, { "sceneSequence", sceneSequence_ },
		{ "cpuSamples", "FrameProfiler rolling category averages" },
		{ "gpuSamples", "latest completed GPU frame, no additional wait" },
		{ "phases", nlohmann::json::array() } };
	if (continuousCapture_) report_["cpuSamples"] = "completed CPU frame distributions, GPU frame IDs recorded separately";
	if (const auto camera = Algorithm::GetEnvironmentPath(L"NEM_RENDER_BENCHMARK_SCENE_CAMERA"); !camera.empty()) {
		report_["sceneViewCamera"] = Algorithm::PathToUTF8(camera);
	}
	if (GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_ANIMATION_FPS", setting, 32) > 0) {
		report_["animationFrameRate"] = std::clamp(std::wcstoul(setting, nullptr, 10), 1ul, 240ul);
	}
	InitComparisonConditions();
	measureSceneMotion_ = GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_SCENE_MOTION", setting, 32) == 1 && setting[0] == L'1';
	if (measureSceneMotion_) {
		if (!GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_PHASE_COUNT", setting, 32)) phaseCount_ = 8u;
		report_["phaseCount"] = phaseCount_;
		const auto& transform = application_->editorManager_.GetSceneViewCameraState().transform3D;
		sceneOriginX_ = transform.pos.x;
		sceneOriginYaw_ = transform.rotation.y;
		report_["comparison"] = "SceneCameraMotion";
	}
	BeginPhase(graphicsCore);
}

void Engine::EditorRenderBenchmark::BeginPhase(GraphicsCore& graphicsCore) {

	BeginDisplayOutputPhase(graphicsCore);
	BeginAntialiasingPhase(graphicsCore);

	// 通常の切替要求を使って再起動なしの描画を比較する
	if (report_.contains("frameContextSequence")) {
		graphicsCore.RequestDoubleBuffering(report_["frameContextSequence"][phase_].get<uint32_t>() == 2);
	}

	if (!sceneSequence_.empty()) {

		const std::string path = sceneSequence_[phase_ % sceneSequence_.size()].get<std::string>();
		const auto* meta = application_->assetDatabase_.FindByPath(path);
		if (!meta) throw std::runtime_error("反復対象のSceneがありません: " + path);
		sceneReadStarted_ = std::chrono::steady_clock::now();
		scenePreparationMaxTickMs_ = 0.0;
		application_->QueueEditScene(meta->guid);
		if (!application_->pendingSceneRead_.valid()) throw std::runtime_error("Sceneの準備を開始できません: " + path);
		sceneReadPending_ = true;
		report_["cameraMotionOrigins"] = nlohmann::json::object();
	}

	if (report_.contains("shadowSequence") && phase_ < phaseCount_) {

		const auto& settings = report_["shadowSequence"][phase_];
		features_->SetAllowInlineRayTracing(settings.value("enabled", true));
		features_->SetSoftShadowSampleCount(settings.value("samples", 4u));
		if (settings.contains("reflectionEnabled")) {
			auto preferences = features_->GetPreferences();
			preferences.reflectionEnabled = settings.at("reflectionEnabled").get<bool>();
			features_->ApplyRuntimePreferences(preferences);
		}
	}
	if (report_.contains("ambientOcclusionSequence")) {
		const auto& settings = report_["ambientOcclusionSequence"][phase_];
		auto preferences = features_->GetPreferences();
		preferences.ambientOcclusionEnabled = settings.at("enabled").get<bool>();
		preferences.ambientOcclusionRadius = settings.at("radius").get<float>();
		preferences.ambientOcclusionIntensity = settings.at("intensity").get<float>();
		preferences.ambientOcclusionQuality = settings.value("quality", 1);
		features_->ApplyRuntimePreferences(preferences);
	}
	// 同じSceneで機能の切替前後を計測
	const bool compareMeshShader = sceneSequence_.empty() && !report_.contains("ambientOcclusionSequence") &&
		!report_.contains("shadowSequence") && !report_.contains("transformSequence") &&
		!report_.contains("frameContextSequence") && !report_.contains("displayOutputSequence") &&
		!report_.contains("antialiasingSequence") && !report_.contains("objectEdits") &&
		!report_.contains("materialDrag");
	const bool meshShader = compareMeshShader ? phase_ != 1 : originalMeshShader_;
	features_->SetAllowMeshShader(measureSceneMotion_ ? phase_ < 4u : meshShader);
	warmFrames_ = 0;
	frames_ = nlohmann::json::array();
	capturedIntervalCount_ = 0;
	if (continuousCapture_ && holdSeconds_ >= 300u) {
		// 長時間計測の全標本はファイルへ逐次保存する
		const auto path = output_.parent_path() /
			(output_.stem().string() + ".phase" + std::to_string(phase_) + ".frames.jsonl");
		frameLog_.open(path, std::ios::out | std::ios::trunc);
		if (!frameLog_) throw std::runtime_error("連続計測ファイルを開けません");
		report_["sampleFiles"].push_back(path.filename().string());
	}
	phaseStarted_ = std::chrono::steady_clock::now();
	Logger::Output(LogType::Engine, spdlog::level::info,
		"描画比較を開始します phase={} MeshShader={}", phase_, features_->ShouldUseMeshShader());
}

void Engine::EditorRenderBenchmark::Tick(GraphicsCore& graphicsCore, float deltaTime) {

	// 実行中の描画設定だけを変更する
	if (report_.contains("ambientOcclusionSequence") && phase_ < phaseCount_) {
		if (auto* world = application_->GetActiveWorld()) {
			const auto& settings = report_["ambientOcclusionSequence"][phase_];
			// 環境光だけの比較も隔離したWorldで行う
			if (settings.contains("iblIntensity")) {
				world->ForEach<SkyboxRendererComponent>([&](Entity, SkyboxRendererComponent& skybox) {
					skybox.iblIntensity = settings.at("iblIntensity").get<float>();
					skybox.materialInstance.Set("color", MaterialParameterValue{.value = Color4::White()});
				});
			}
			if (settings.contains("directLightIntensity")) {
				world->ForEach<DirectionalLightComponent>([&](Entity, DirectionalLightComponent& light) {
					light.intensity = settings.at("directLightIntensity").get<float>();
				});
			}
		}
	}
	// 描画速度に依存せず静止、移動、回転、両方の順に同じ経路を通る
	if (measureSceneMotion_) {
		auto& transform = application_->editorManager_.GetSceneViewCameraState().transform3D;
		const float offset = std::sin(static_cast<float>(frames_.size()) * 0.0314159265f);
		transform.pos.x = sceneOriginX_ + ((phase_ & 1u) ? 90.0f * offset : 0.0f);
		transform.rotation.y = sceneOriginYaw_ + ((phase_ & 2u) ? 24.0f * offset : 0.0f);
	}
	// 移動確認は隔離したEditorのGame Cameraだけへ適用
	if (const auto name = report_.find("sceneViewCamera"); name != report_.end()) {
		auto& selection = application_->editorManager_.GetSceneViewCameraSelection();
		if (auto* world = application_->GetActiveWorld(); world && !selection.perspectiveCameraUUID) {
			world->ForEach<NameComponent, PerspectiveCameraComponent>([&](Entity entity,
				const NameComponent& object, const PerspectiveCameraComponent& camera) {
				if (camera.common.enabled && object.name == name->get_ref<const std::string&>()) {
					selection.mode = SceneViewCameraMode::SelectedEntityCamera;
					selection.perspectiveCameraUUID = world->GetUUID(entity);
				}
			});
		}
	}
	wchar_t motion[2]{};
	if (GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK_CAMERA_MOTION", motion, 2) == 1 && motion[0] == L'1') {
		if (auto* world = application_->GetActiveWorld()) {
			world->ForEach<PerspectiveCameraComponent, TransformComponent>([&](Entity entity,
				PerspectiveCameraComponent& camera, TransformComponent& transform) {

				if (!camera.common.enabled) return;
				const std::string key = std::to_string(entity.index);
				auto& origins = report_["cameraMotionOrigins"];
				if (!origins.contains(key)) origins[key] = transform.localPos.x;
				const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - phaseStarted_).count();
				const float position = origins[key].get<float>() + (phase_ == 1u || report_.contains("antialiasingSequence") ?
					0.5f * std::sin(float(seconds) * 1.5f) : 0.0f);
				if (transform.localPos.x != position) {
					transform.localPos.x = position;
					MarkTransformSubtreeDirty(*world, entity);
				}
			});
		}
	}
	const auto tickStarted = std::chrono::steady_clock::now();
	const bool preparingScene = sceneReadPending_ && application_->pendingSceneRead_.valid() &&
		application_->pendingSceneRead_.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
	// 画質比較ではウォームアップ後に同じ時刻からアニメーションを開始する
	float animationDelta = deltaTime;
	if (const auto rate = report_.find("animationFrameRate"); rate != report_.end()) {
		animationDelta = frames_.empty() ? 0.0f : 1.0f / rate->get<float>();
	}
	application_->Tick(graphicsCore, freezeAnimation_ ? 0.0f : animationDelta);
	if (captureStartup_ && RenderFeatureProfileService::GetInstance().FindReflectionVariables(
		BuiltinAssets::Materials::RaytracingReflection, MaterialPassKind::RayTracing) &&
		application_->GetRenderedViewTexture(RenderViewKind::Game,
		RenderFeatureResourceUtility::MakeOutputAlias({ CameraSurfacePassIDs::ReflectionTrace, "Raw" }))) {
		CaptureViews(graphicsCore, "startup-");
		captureStartup_ = false;
	}
	if (!playGate_.empty()) {

		// 接続確認までは編集Worldを保つ
		if (!playRequested_ && std::filesystem::exists(playGate_)) {
			application_->editorManager_.RequestPlayToggle();
			playRequested_ = true;
		} else if (playRequested_ && !std::filesystem::exists(playGate_)) {
			PostQuitMessage(0);
		} else if (application_->worldManager_.IsPlaying()) {

			// Play中の両Viewを、連番の要求ファイルが置かれたフレームで読み戻す
			const auto request = playGate_.wstring() + L".capture" + std::to_wstring(phase_);
			if (std::filesystem::exists(request)) {
				CaptureViews(graphicsCore, "play-");
				++phase_;
			}
		}
		return;
	}
	// Editorの操作受付を開始してから変更を確定する
	if (report_.contains("transformSequence") && phase_ < phaseCount_ &&
		report_.value("appliedTransformPhase", UINT32_MAX) != phase_) {
		if (auto* world = application_->GetActiveWorld(); world && application_->editScenes_.GetActive()) {

			const auto& settings = report_["transformSequence"][phase_];
			const uint32_t motionFrames = settings.value("motionFrames", 0u);
			auto& updates = report_["transformUpdates"][std::to_string(phase_)];
			const uint32_t update = updates.is_number_unsigned() ? updates.get<uint32_t>() : 0u;
			const float progress = motionFrames > 0 ? std::min(float(update) / motionFrames, 1.0f) : 1.0f;
			// 実際のドラッグ配置と同じ生成処理を使う
			for (const auto& target : settings.at("targets")) {

				const bool duplicate = target.contains("duplicate");
				const std::string path = target.at(duplicate ? "duplicate" : "asset").get<std::string>();
				auto& reference = report_["transformTargets"][path];
				if (reference.is_null() && duplicate) {

					std::vector<Entity> sources;
					world->ForEach<NameComponent>([&](Entity entity, const NameComponent& name) {
						if (name.name == path) sources.push_back(entity);
					});
					if (sources.size() != 1 || !application_->editorManager_.ExecuteEditorCommand(
						std::make_unique<CloneEntityTreesCommand>(std::move(sources)))) {
						throw std::runtime_error("SRT比較のオブジェクトを複製できません: " + path);
					}
					const auto& selected = application_->editorManager_.GetEditorState().GetSelectedEntities();
					if (selected.size() != 1) throw std::runtime_error("複製先を選択できません");
					reference = { {"index", selected.front().index}, {"generation", selected.front().generation} };
				} else if (reference.is_null()) {

					const auto* meta = application_->assetDatabase_.FindByPath(path);
					if (!meta) throw std::runtime_error("SRT比較のAssetがありません: " + path);
					EditorAssetDragDropPayload payload;
					payload.assetID = meta->guid;
					payload.assetType = meta->type;
					strcpy_s(payload.assetPath, path.c_str());
					HierarchySystem hierarchy;
					const auto spawn = AssetEntityFactory::Spawn(*world, application_->assetDatabase_, graphicsCore,
						hierarchy, payload, application_->editScenes_.GetActive()->instanceID);
					if (!spawn.valid) throw std::runtime_error("SRT比較のEntityを生成できません");
					reference = { {"index", spawn.root.index}, {"generation", spawn.root.generation} };
				}
				const Entity entity{reference.at("index").get<uint32_t>(), reference.at("generation").get<uint32_t>()};
				auto transform = world->GetComponent<TransformComponent>(entity);
				const auto readVector = [](const nlohmann::json& value) {
					return Vector3(value.at(0).get<float>(), value.at(1).get<float>(), value.at(2).get<float>());
				};
				transform.localPos = readVector(target.at("position"));
				// 連続操作で更新した探索構造も比較する
				transform.localPos.x += std::sin(progress * 6.2831853f) * 100.0f;
				transform.localScale = readVector(target.at("scale"));
				transform.localRotation = Quaternion::EulerToQuaternion(readVector(target.at("rotation")));
				const auto& before = world->GetComponent<TransformComponent>(entity);
				if (!SetTransformCommand::NearlyEqualTransform(before, transform) &&
					!application_->editorManager_.ExecuteEditorCommand(std::make_unique<SetTransformCommand>(entity, before, transform))) {
					throw std::runtime_error("SRT比較の編集を確定できません");
				}
			}
			updates = update + 1u;
			if (update >= motionFrames) report_["appliedTransformPhase"] = phase_;
		}
	}
	if (sceneReadPending_) {

		const double tickMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tickStarted).count();
		if (preparingScene) scenePreparationMaxTickMs_ = (std::max)(scenePreparationMaxTickMs_, tickMs);
		if (application_->pendingSceneRead_.valid()) return;
		const std::string path = sceneSequence_[phase_ % sceneSequence_.size()].get<std::string>();
		const auto* meta = application_->assetDatabase_.FindByPath(path);
		if (!meta || application_->activeScene_ != meta->guid) throw std::runtime_error("Sceneの非同期切替に失敗しました: " + path);
		report_["sceneLoads"].push_back({ { "phase", phase_ }, { "path", path },
			{ "seconds", std::chrono::duration<double>(std::chrono::steady_clock::now() - sceneReadStarted_).count() },
			{ "preparationMaxTickMs", scenePreparationMaxTickMs_ }, { "commitTickMs", tickMs } });
		sceneReadPending_ = false;
		phaseStarted_ = std::chrono::steady_clock::now();
	}
	if (continuousCapture_ && phase_ < phaseCount_) {
		CaptureContinuousFrame(graphicsCore, deltaTime);
		return;
	}
	if (phase_ >= phaseCount_) {
		return;
	}
	// Meshと画像のGPU公開が終わってから安定待ちを始める
	const bool editStarted = report_.contains("objectEdits") && !frames_.empty();
	if (!editStarted && (!application_->AreSceneMeshesReady() || graphicsCore.GetTextureUploadService().HasPendingRequests())) {

		warmFrames_ = 0;
		frames_ = nlohmann::json::array();
		phaseStarted_ = std::chrono::steady_clock::now();
		return;
	}
	const uint64_t revision = graphicsCore.GetTextureUploadService().GetContentRevision();
	if (!editStarted && revision != textureRevision_) {
		textureRevision_ = revision;
		warmFrames_ = 0;
		frames_ = nlohmann::json::array();
		phaseStarted_ = std::chrono::steady_clock::now();
	}
	const auto elapsed = std::chrono::steady_clock::now() - phaseStarted_;
	// 読込後の安定待ちを計測対象から外す
	if (++warmFrames_ <= (quickCheck_ ? 30u : 180u) || elapsed < std::chrono::seconds(quickCheck_ ? 5 : 30)) {
		return;
	}
	if (report_.contains("objectEdits")) {
		const auto now = std::chrono::steady_clock::now();
		if (frames_.empty()) {
			ApplyObjectEdits();
		} else {
			report_["objectFrameMs"][std::to_string(phase_)].push_back(
				std::chrono::duration<double, std::milli>(now - lastEditFrame_).count());
		}
		lastEditFrame_ = now;
	}
	auto& profiler = FrameProfiler::GetInstance();
	const double seconds = std::chrono::duration<double>(elapsed).count();
	if (sampleFrameCount_ && (!profiler.HasGPUData() || profiler.GetGPUPassTimes().empty() ||
		(!frames_.empty() && frames_.back().at("gpuFrameID") == profiler.GetGPUFrameID()))) return;
	if (holdSeconds_ > 0u && !frames_.empty() && seconds - frames_.back().at("elapsedSeconds").get<double>() < 1.0) return;
	nlohmann::json sample = { { "frameMs", deltaTime * 1000.0f },
		{ "elapsedSeconds", seconds },
		{ "updateMs", profiler.GetAverageMs(FrameProfiler::Category::Update) },
		{ "drawMs", profiler.GetAverageMs(FrameProfiler::Category::Draw) },
		{ "drawCPUMs", profiler.GetAverageMs(FrameProfiler::Category::DrawCPU) },
		{ "presentCPUMs", profiler.GetAverageMs(FrameProfiler::Category::PresentCPU) },
		{ "fpsWaitMs", profiler.GetAverageMs(FrameProfiler::Category::FPSWait) },
		{ "gpuWaitMs", profiler.GetAverageMs(FrameProfiler::Category::GPUWait) },
		{ "meshBuildMs", profiler.GetAverageMs(FrameProfiler::Category::MeshBatchBuild) },
		{ "meshMaterialMs", profiler.GetAverageMs(FrameProfiler::Category::MeshMaterialBuild) },
		{ "meshTransferBytes", profiler.GetRenderingStatistics().meshTransferBytes },
		{ "commandCloseCPUMs", profiler.GetAverageMs(FrameProfiler::Category::CommandCloseCPU) },
		{ "commandSubmitCPUMs", profiler.GetAverageMs(FrameProfiler::Category::CommandSubmitCPU) },
		{ "bufferSubmitCPUMs", profiler.GetAverageMs(FrameProfiler::Category::BufferSubmitCPU) },
		{ "uploadContextWaitMs", profiler.GetAverageMs(FrameProfiler::Category::UploadContextWaitCPU) },
		{ "gpuValid", profiler.HasGPUData() }, { "gpuMs", profiler.GetGPUTotalMs() },
		{ "passes", nlohmann::json::array() } };
	// 描画時間とGPUメモリの圧迫を対応付ける
	if (sampleFrameCount_) sample["gpuFrameID"] = profiler.GetGPUFrameID();
	const auto& occlusion = GPUFrameProfiler::GetInstance().GetOcclusionDiagnostics();
	if (occlusion.IsEnabled()) {
		const auto& snapshot = occlusion.GetSnapshot();
		if (snapshot.serial != UINT64_MAX) {
			sample["occlusion"] = {{"frameID", snapshot.serial}, {"clusters", snapshot.counts}, {"triangles", snapshot.triangles}};
		}
	}
	auto& platform = graphicsCore.GetDXObject();
	Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter;
	DXGI_QUERY_VIDEO_MEMORY_INFO memory{};
	const bool memoryValid = SUCCEEDED(platform.GetDxgiFactory()->EnumAdapterByLuid(
		platform.GetDevice()->GetAdapterLuid(), IID_PPV_ARGS(&adapter))) &&
		SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &memory));
	sample["gpuMemoryValid"] = memoryValid;
	sample["gpuMemoryUsage"] = memory.CurrentUsage;
	sample["gpuMemoryBudget"] = memory.Budget;
	sample["retirementPending"] = platform.GetResourceRetirement().GetPendingCount();
	sample["srvDescriptors"] = graphicsCore.GetSRVDescriptor().GetUseDescriptorCount();
	const auto& uploads = graphicsCore.GetBufferUploadService().GetStatistics();
	sample["uploadStagingBytes"] = uploads.pooledBytes + uploads.largePooledBytes;
	sample["uploadPendingBytes"] = uploads.pendingBytes;
	sample["uploadStagingCreates"] = uploads.stagingCreationCount;
	sample["uploadStagingReuses"] = uploads.stagingReuseCount;
	const auto& pipeline = *application_->renderPipeline_;
	sample["staticBLASOriginalBytes"] = pipeline.GetStaticBLASOriginalBytes();
	sample["staticBLASPublishedBytes"] = pipeline.GetStaticBLASPublishedBytes();
	sample["shadowAnalysisCount"] = pipeline.GetShadowAnalysisCount();
	sample["renderTextures"] = pipeline.GetViewportRenderService().GetRenderTextureCount();
	sample["collectedRenderTextures"] = pipeline.GetViewportRenderService().GetCollectedRenderTextureCount();
	const auto& rendering = profiler.GetRenderingStatistics();
	sample["graphicsSubmissions"] = rendering.graphicsSubmissionCount;
	sample["bufferSubmissions"] = rendering.bufferSubmissionCount;
	sample["barrierCalls"] = rendering.barrierCallCount;
	sample["transitionBarriers"] = rendering.transitionBarrierCount;
	sample["uavBarriers"] = rendering.uavBarrierCount;
	sample["blasGeometries"] = rendering.blasGeometryCount;
	sample["tlasInstances"] = rendering.tlasInstanceCount;
	sample["blasBuilds"] = rendering.blasBuildCount;
	sample["blasRefits"] = rendering.blasRefitCount;
	sample["blasSkips"] = rendering.blasSkipCount;
	sample["tlasBuilds"] = rendering.tlasBuildCount;
	sample["tlasRefits"] = rendering.tlasRefitCount;
	sample["tlasSkips"] = rendering.tlasSkipCount;
	if (const auto* world = application_->GetActiveWorld()) {
		sample["entityRecords"] = world->GetRecordCount();
		sample["archetypes"] = world->GetArchetypeCount();
	}
	if (frames_.empty()) {

		PROCESS_MEMORY_COUNTERS_EX processMemory{};
		processMemory.cb = sizeof(processMemory);
		if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&processMemory), sizeof(processMemory))) {
			sample["privateBytes"] = processMemory.PrivateUsage;
			sample["workingSetBytes"] = processMemory.WorkingSetSize;
		}
		if (auto* albedo = application_->renderPipeline_->GetViewGBufferTexture(RenderViewKind::Game, GBufferAttachment::Albedo)) {
			sample["albedoFormat"] = uint32_t(albedo->GetResource()->GetDesc().Format);
		}
		const auto textures = graphicsCore.GetTextureUploadService().GetCacheStatistics();
		sample["textures"] = { { "count", textures.textureCount }, { "allocationBytes", textures.allocationBytes },
			{ "queuedCount", textures.queuedCount }, { "decodedBytes", textures.decodedBytes } };
	}
	for (const auto& pass : profiler.GetGPUPassTimes()) {
		sample["passes"].push_back({ { "name", pass.name }, { "ms", pass.milliseconds },
			{ "viewID", pass.viewID }, { "frameID", pass.frameID } });
	}
	for (const auto& counter : GPUFrameProfiler::GetInstance().GetCounters()) {
		sample["counters"].push_back({ { "name", counter.name }, { "count", counter.value }, { "viewID", counter.viewID } });
	}
	for (const auto& detail : GPUFrameProfiler::GetInstance().GetDetails()) {
		sample["details"].push_back({ { "name", detail.name }, { "ms", detail.milliseconds }, { "viewID", detail.viewID } });
	}
	ApplyMaterialDrag();
	if (measureSceneMotion_) {
		const auto& transform = application_->editorManager_.GetSceneViewCameraState().transform3D;
		sample["sceneX"] = transform.pos.x;
		sample["sceneYaw"] = transform.rotation.y;
	}
	frames_.push_back(std::move(sample));
	if (frames_.size() <= captureFrameCount_) {
		const auto prefix = std::to_string(frames_.size()) + "-";
		CaptureViews(graphicsCore, prefix.c_str());
	}
	if ((holdSeconds_ == 0u && frames_.size() == (sampleFrameCount_ ? sampleFrameCount_ : (quickCheck_ ? 30u : 180u))) ||
		(holdSeconds_ > 0u && seconds >= 30.0 + double(holdSeconds_))) {
		FinishPhase(graphicsCore);
	}
}

void Engine::EditorRenderBenchmark::FinishPhase(GraphicsCore& graphicsCore) {

	if (frameLog_.is_open()) {
		frameLog_.flush();
		if (!frameLog_) throw std::runtime_error("連続計測ファイルを保存できません");
		frameLog_.close();
	}
	// 空SceneやGPU計測の欠落を性能結果として採用しない
	if (std::none_of(frames_.begin(), frames_.end(), [](const auto& frame) {
		return frame.at("gpuValid").template get<bool>() && !frame.at("passes").empty();
	})) {
		throw std::runtime_error("描画比較に有効なGPU計測がありません");
	}
	report_["phases"].push_back({ { "phase", phase_ },
		{ "meshShader", features_->ShouldUseMeshShader() },
		{ "frameContextCount", GraphicsFrameState::GetActiveCount() },
		{ "displayOutput", {{"mode", static_cast<uint32_t>(graphicsCore.GetDisplayOutputSettings().mode)},
			{"format", static_cast<uint32_t>(graphicsCore.GetBackBufferRenderTarget().format)},
			{"paperWhiteNits", graphicsCore.GetDisplayOutputSettings().paperWhiteNits},
			{"maxLuminanceNits", graphicsCore.GetDisplayOutputSettings().maxLuminanceNits},
			{"uiWhiteNits", graphicsCore.GetDisplayOutputState().GetUIWhiteNits()}} },
		{ "frames", std::move(frames_) } });
	if (report_.contains("antialiasingSequence")) report_["phases"].back()["antialiasing"] = CaptureAntialiasingState();
	if (continuousCapture_) report_["intervalCount"] = capturedIntervalCount_;
	report_.erase("continuousFrames");
	if (sceneSequence_.empty() || phase_ == 0u || phase_ + 1u == phaseCount_) CaptureViews(graphicsCore);
	if (!JsonFile::Save(output_, report_)) {
		throw std::runtime_error("描画比較結果を保存できません");
	}
	if (++phase_ < phaseCount_) {
		BeginPhase(graphicsCore);
	} else {
		// 確認専用プロセスを通常の終了処理へ進める
		PostQuitMessage(0);
	}
}

void Engine::EditorRenderBenchmark::Render(GraphicsCore& graphicsCore) {

	application_->Render(graphicsCore);
}

void Engine::EditorRenderBenchmark::RenderPlatformWindows(GraphicsCore& graphicsCore) {

	application_->RenderPlatformWindows(graphicsCore);
}

void Engine::EditorRenderBenchmark::Finalize() {

	if (overridesFrameRate_) {
		auto& frameRate = FrameRateSettings::GetInstance();
		frameRate.SetTargetFps(originalTargetFps_);
		frameRate.SetEditorTargetFps(originalEditorTargetFps_);
		overridesFrameRate_ = false;
	}
	if (features_) {
		features_->SetAllowMeshShader(originalMeshShader_);
	}
	if (measureSceneMotion_) {
		auto& transform = application_->editorManager_.GetSceneViewCameraState().transform3D;
		transform.pos.x = sceneOriginX_;
		transform.rotation.y = sceneOriginYaw_;
	}
	RestoreDisplayOutput();
	RestoreAntialiasing();
	application_->Finalize();
	if (diagnostics_) diagnostics_->UnregisterMessageCallback(diagnosticsCookie_);
	diagnostics_.Reset();
}

bool Engine::EditorRenderBenchmark::ConsumeFrameDeltaResetRequest() {

	return application_->ConsumeFrameDeltaResetRequest();
}
