#include "EngineApplication.h"
#include <Engine/Core/Audio/AudioSystem.h>
#include "EditorRenderBenchmark.h"
#include <Engine/Editor/Git/GitWorkspaceGuard.h>
#include <Engine/Editor/Utility/ViewportImageFile.h>
#include <Engine/Editor/UI/Inspectors/Particle/ParticleEmitterDebugDraw.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>

//============================================================================
//	include
//============================================================================
#include "EditorRenderRequestBuilder.h"
#include "EditorPlaySession.h"
#include "SceneSaveController.h"
#include "PrefabEditSession.h"
#include <Engine/Core/Rendering/DebugDraw/Lines/LineRenderer.h>
#include <Engine/Core/Rendering/Materials/MaterialPaintMask.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>
#include <Engine/Core/Foundation/Time/StartupProfiler.h>
#include <Engine/Core/Scripting/Managed/Diagnostics/ScriptProfiler.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Line/LineImmediateBuffer.h>
#include <Engine/Core/Rendering/Renderer/Outline/EditorSelectionOutlineRequestService.h>
#include <Engine/Core/Foundation/Build/BuildConfig.h>
#include <Engine/Core/Scripting/Managed/ManagedScriptRuntime.h>
#include <Engine/Core/Scripting/Managed/Diagnostics/ManagedScriptExceptionStore.h>
#include <Engine/Core/Tools/Registry/ToolRegistry.h>
#include <Engine/Core/Runtime/Application/ApplicationPreloader.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Platform/Input/InputSystem.h>

// c++
#include <algorithm>
#include <cstdio>

using namespace Engine;

//============================================================================
//	EngineApplication classMethods
//============================================================================

void Engine::EngineApplication::PreloadReleaseResources(GraphicsCore& graphicsCore) {

	ApplicationPreloadContext context{assetDatabase_, sceneSystem_, *renderPipeline_, skinnedAnimationManager_,
		animationClipManager_, systemContext_, worldManager_, playScenes_, runtimeWorldBaker_, activeScene_,
		[this]() { RefreshActiveWorldContext(); }};
	if (ApplicationPreloader::Run(graphicsCore, context, true)) {
		requestFrameDeltaReset_ = true;
		playSession_->SetJustStarted();
	}
}

void Engine::EngineApplication::Tick(GraphicsCore& graphicsCore, float deltaTime) {

#if defined(_DEBUG) || defined(_DEVELOPBUILD)
	// フレームごとのデバッグラインをリセットする
	LineRenderer::GetInstance()->BeginFrame();
	// 選択アウトラインのtemporary requestもフレーム単位でリセットする
	EditorSelectionOutlineRequestService::GetInstance().BeginFrame();
#endif

	if constexpr (BuildConfig::kEditorEnabled) {

		// 完了した非同期保存をメインスレッドのAssetDatabaseと未保存状態へ反映する
		UpdateSceneSave();
		// SceneViewが非表示の間も、保存済みマスクを監視通知より先に登録する
		PublishMaterialPaintMasks(assetDatabase_, false);
		projectFiles_.Update(assetDatabase_, sceneSystem_.GetStorage(),
			!pendingSceneRead_.valid() && !pendingSceneSaveRequest_ && !sceneSaveController_->IsSaving() &&
			!closeRequestPending_ && !assetWatchService_.IsRebuilding() && !GitWorkspaceGuard::IsWriting());
	}

	// アセットの外部編集を非同期検知し、変更があればtexture/modelをホットリロードする
	if (gitConflictRevision_ != GitWorkspaceGuard::GetConflictRevision()) {
		gitConflictRevision_ = GitWorkspaceGuard::GetConflictRevision();
		GitWorkspaceGuard::ApplyConflictFilter(assetDatabase_);
		if (GitWorkspaceGuard::HasConflicts()) {
			for (const auto& scene : editScenes_.GetAll()) {
				if (GitWorkspaceGuard::IsConflicted(assetDatabase_.ResolveFullPath(scene.sceneAsset)))
					GitWorkspaceGuard::MarkStale(scene.sceneAsset);
				for (const auto dep : assetDatabase_.FindDependencies(scene.sceneAsset)) {
					const auto* meta = assetDatabase_.Find(dep);
					if (meta && meta->type == AssetType::Prefab && GitWorkspaceGuard::IsConflicted(assetDatabase_.ResolveFullPath(dep)))
						GitWorkspaceGuard::MarkStale(scene.sceneAsset);
				}
			}
		}
		assetWatchService_.RequestRebuild();
	}
	if (GitWorkspaceGuard::NeedsIndexRefresh() && !gitRescanRequested_ && !GitWorkspaceGuard::HasConflicts()) {
		assetWatchService_.RequestRebuild();
		gitRescanRequested_ = true;
	}
	assetWatchService_.Update(projectFiles_.IsWriting() || GitWorkspaceGuard::IsWriting(), GitWorkspaceGuard::HasConflicts());
	if (gitRescanRequested_ && !assetWatchService_.HasPendingRebuild()) {
		GitWorkspaceGuard::MarkIndexReady();
		gitRescanRequested_ = false;
	}
	ReloadGitSceneIfNeeded();

	// システムコンテキストの更新
	systemContext_.engineContext = &graphicsCore.GetContext();
	systemContext_.graphicsPlatform = &graphicsCore.GetDXObject();
	systemContext_.renderAssetLibrary = &renderPipeline_->GetRenderAssetLibrary();
	systemContext_.deltaTime = deltaTime;
	systemContext_.assetDatabase = &assetDatabase_;
	systemContext_.skinnedAnimationManager = &skinnedAnimationManager_;
	systemContext_.animationClipManager = &animationClipManager_;
	systemContext_.mode = worldManager_.IsPlaying() ? WorldMode::Play : WorldMode::Edit;

	if constexpr (BuildConfig::kEditorEnabled) {

		// 非同期build/reload状態機械を安全なフレーム境界で進める
		if (!GitWorkspaceGuard::IsWriting() && !GitWorkspaceGuard::HasConflicts()) {
			scriptBuildService_.Tick(worldManager_.IsPlaying(), GetActiveWorld(), &systemContext_);
		}
		if (scriptBuildService_.ConsumeStopPlayRequest()) {
			StopPlayWorld();
		}
		if (scriptBuildService_.ConsumeReloadPauseRequest()) {
			playSession_->PauseForScriptReloadFailure();
		}
	}

	// プレイモードの切り替え
	if (!projectFiles_.IsWriting() && !GitWorkspaceGuard::IsWriting() &&
		(worldManager_.IsPlaying() || !GitWorkspaceGuard::HasConflicts())) HandlePlayToggle();
	else (void)editorManager_.ConsumePlayToggleRequest();
	// Play中の一時停止、再開、1フレーム送りを処理する
	HandlePlayPauseRequests();
	// エディタから要求されたシーン操作
	if (!projectFiles_.IsWriting() && !GitWorkspaceGuard::IsWriting()) HandleEditorSceneRequests();
	// Play/Stopやシーン操作後のActive Worldを、このフレームの各Contextへ反映する
	RefreshActiveWorldContext();
	{
		// Play開始直後の最初の1フレームは進めず、貫通の原因になる大きなdeltaを捨てる
		const bool skipFirstAdvance = playSession_->ConsumeJustStarted();

		bool advancePlayTime = !skipFirstAdvance && ShouldAdvanceActiveWorld() && systemContext_.mode == WorldMode::Play;
		float rawDelta = (!skipFirstAdvance && ShouldAdvanceActiveWorld()) ? deltaTime : 0.0f;
		systemContext_.deltaTime = ManagedScriptRuntime::AdvanceTime(rawDelta, systemContext_.fixedDeltaTime, advancePlayTime);
		systemContext_.unscaledDeltaTime = rawDelta;
		const float timeDelta = systemContext_.mode == WorldMode::Play ? systemContext_.deltaTime : rawDelta;
		systemContext_.time += timeDelta;
		systemContext_.unscaledTime += rawDelta;
		if (0.0f < rawDelta) {
			const float smoothWeight = (std::clamp)(rawDelta * 8.0f, 0.0f, 1.0f);
			systemContext_.smoothDeltaTime =
				systemContext_.smoothDeltaTime <= 0.0f
					? timeDelta
					: systemContext_.smoothDeltaTime + (timeDelta - systemContext_.smoothDeltaTime) * smoothWeight;
		}
	}

	if constexpr (BuildConfig::kEditorEnabled) {

		// パネルをすべて非表示にする
		bool hidePanels = editorManager_.GetLayoutState().hidePanels;
		if (hidePanels) {

			const auto& windowSetting = graphicsCore.GetContext().GetWindowSetting();
			const DXGI_SWAP_CHAIN_DESC1& swapChainDesc = graphicsCore.GetSwapChainDesc();
			Input::GetInstance()->SetViewRect(InputViewArea::Game, Vector2(0.0f, 0.0f),
				Vector2(static_cast<float>(swapChainDesc.Width), static_cast<float>(swapChainDesc.Height)),
				windowSetting.gameSizeFloat);
		}

		// エディタのフレーム開始処理
		editorManager_.BeginFrame(graphicsCore, editorContext_);
		HandleCloseRequestResult();
	}

	// 即時ライン描画は1フレームで消えるので、スクリプトが発行する前にクリアする
	LineImmediateBuffer::GetInstance().BeginFrame();

	// プレファブ編集中はこのフレームのUIで作られたエンティティをプレファブの一部へ取り込む
	// ECS更新の前に行い、親子付け後のワールド行列が同フレームで正しく計算されるようにする
	if (IsPrefabEditing()) {
		SyncPrefabEditedEntities();
	}

	// ECSシステムの更新
	if (ShouldAdvanceActiveWorld()) {

		FrameProfiler::ScopedSample ecsSample(FrameProfiler::Category::ECS);
		// callback後の安全地点でScript例外によるPauseを反映する
		const bool playingThisTick = worldManager_.IsPlaying();
		const uint64_t sceneRevisionBeforeTick = playingThisTick ? playScenes_.GetRevision() : 0;
		const uint64_t scriptExceptionSequence = ManagedScriptExceptionStore::GetInstance().ReportSequence();
		const bool pauseOnScriptError =
			BuildConfig::kEditorEnabled && playingThisTick && editorManager_.GetLayoutState().pauseOnScriptError;
		// 更新中だけ例外の受入順を中断条件として接続する
		systemContext_.updateInterruption = {};
		if (pauseOnScriptError) {

			systemContext_.updateInterruption = [scriptExceptionSequence] {
				return ManagedScriptExceptionStore::GetInstance().ReportSequence() != scriptExceptionSequence;
			};
		}
		auto& scriptProfiler = ScriptProfiler::GetInstance();
		scriptProfiler.BeginFrame();
		scheduler_.Tick(GetActiveWorld(), systemContext_);
		systemContext_.updateInterruption = {};
		scriptProfiler.EndFrame();
		if (playingThisTick && sceneRevisionBeforeTick != playScenes_.GetRevision()) {

			// Scene変更後のEditor参照も同じframeで更新する
			RefreshActiveWorldContext();
			// 同期シーン読み込みに使った時間を次のPlayフレームへ持ち越さない
			requestFrameDeltaReset_ = true;
			scriptProfiler.Configure(scriptProfiler.IsEnabled(), {}, 0);
		}
		if (pauseOnScriptError && ManagedScriptExceptionStore::GetInstance().ReportSequence() != scriptExceptionSequence) {

			playSession_->PauseForScriptException();
		}
	}
#if defined(_DEBUG) || defined(_DEVELOPBUILD)
	if (auto* world = GetActiveWorld()) ParticleEmitterDebugDraw::DrawFieldBounds(*world);
#endif
	// Script例外による停止も、安全地点でゲーム音声へ反映する
	ApplicationPreloadContext preload{assetDatabase_, sceneSystem_, *renderPipeline_, skinnedAnimationManager_,
		animationClipManager_, systemContext_, worldManager_, playScenes_, runtimeWorldBaker_, activeScene_,
		[this]() { RefreshActiveWorldContext(); }};
	if (ApplicationPreloader::ProcessRequests(graphicsCore, preload)) {
		requestFrameDeltaReset_ = true;
	}
	Audio::GetInstance()->SetGamePauseReason(AudioPauseReason::Editor, worldManager_.IsPlaying() && playSession_->IsPaused());
	HandleApplicationQuitRequest();
	if (playSession_->IsFrameStepRequested()) {

		playSession_->FinishFrameStep();
		systemContext_.deltaTime = 0.0f;
	}

	if constexpr (BuildConfig::kEditorEnabled) {
		fontCharacterUpdates_.Tick(assetDatabase_, worldManager_.IsPlaying() ? nullptr : GetActiveWorld(),
			FontCharacterUpdates::Clock::now());
	}

	// C++ツールの更新、ECSシステム更新の後に行うことで衝突判定可視化等が更新後のワールド行列を参照する
	if constexpr (BuildConfig::kEditorEnabled) {
		if (!editorManager_.GetLayoutState().hidePanels) {

			// Toolの更新中はScene情報の世代を保持する
			ECSWorld* world = systemContext_.world;
			const auto sceneHeader = systemContext_.GetActiveSceneHeaderSnapshot();
			ToolContext toolContext{};
			toolContext.world = world;
			toolContext.assetDatabase = &assetDatabase_;
			toolContext.systemContext = &systemContext_;
			toolContext.sceneInstances = editorContext_.sceneInstances;
			toolContext.activeSceneHeader = sceneHeader.get();
			toolContext.activeSceneAsset = editorContext_.activeSceneAsset;
			toolContext.activeSceneInstanceID = editorContext_.activeSceneInstanceID;
			toolContext.activeScenePath = activeScenePath_;
			toolContext.isPlaying = worldManager_.IsPlaying();
			toolContext.canEditScene = !worldManager_.IsPlaying() && world;
			toolContext.deltaTime = deltaTime;
			ToolRegistry::GetInstance().Tick(toolContext);
		}
	}
}

bool Engine::EngineApplication::ConsumeFrameDeltaResetRequest() {

	const bool requested = requestFrameDeltaReset_;
	requestFrameDeltaReset_ = false;
	return requested;
}

void Engine::EngineApplication::Render(GraphicsCore& graphicsCore) {

	// テクスチャアップロードなど、描画前に確定したいGPUサービスを更新する
	graphicsCore.TickFrameServices();

	// バックバッファ描画クリア
	graphicsCore.Render();

	if constexpr (BuildConfig::kEditorEnabled) {

		if (!editorManager_.GetLayoutState().hidePanels) {

			// SceneViewに重ねる選択エンティティのデバッグラインを、SceneView描画前に積む
			editorManager_.DrawSceneDebugObjects(editorContext_, renderPipeline_->GetResolvedView(RenderViewKind::Scene));
		}
	}

	// ワールドを描画
	const auto request = BuildRenderFrameRequest(graphicsCore, GetActiveWorld(), GetActiveSceneHeader());
	renderPipeline_->Render(graphicsCore, request);

	if constexpr (BuildConfig::kEditorEnabled) {

		const bool hidePanels = editorManager_.GetLayoutState().hidePanels;
		if (hidePanels) {

			// エディターUIを経由せず、Release時と同じGameViewの全画面表示にする
			renderPipeline_->PresentViewToBackBuffer(graphicsCore, RenderViewKind::Game);
		} else {

			// シーンビューのメッシュピック処理
			editorManager_.ExecuteSceneMeshPicking(graphicsCore, editorContext_, *renderPipeline_);
		}

		// エディタのフレーム終了処理
		editorManager_.EndFrame(graphicsCore, editorContext_, &renderPipeline_->GetViewportRenderService(),
			&renderPipeline_->GetResolvedView(RenderViewKind::Scene), renderPipeline_.get());
		if (StartupProfiler::IsActive()) {
			const auto& layout = editorManager_.GetLayoutState();
			const auto& state = editorManager_.GetEditorState();
			const bool gameVisible = hidePanels || (layout.showGameView && state.gameViewportVisible);
			const bool sceneVisible = !hidePanels && layout.showSceneView && state.sceneViewportVisible;
			const bool assetsReady = AreSceneMeshesReady() && !graphicsCore.GetTextureUploadService().HasPendingRequests();
			const auto imageReady = [&](RenderViewKind kind) {
				const auto* view = request.FindView(kind);
				return assetsReady && view && view->renderDefaultSurfaceThisFrame &&
					renderPipeline_->GetViewportRenderService().GetDisplayTexture(kind);
			};
			StartupProfiler::SetFrame(!hidePanels, gameVisible, sceneVisible,
				imageReady(RenderViewKind::Game), imageReady(RenderViewKind::Scene));
		}
	} else {

		// エディタがない場合はゲームビューをバックバッファに描画する
		renderPipeline_->PresentViewToBackBuffer(graphicsCore, RenderViewKind::Game);
	}
}

void Engine::EngineApplication::RenderPlatformWindows([[maybe_unused]] GraphicsCore& graphicsCore) {

	if constexpr (BuildConfig::kEditorEnabled) {
		editorManager_.RenderPlatformWindows();
		if (const auto kind = editorManager_.ConsumeScreenshotRequest()) {
			try {
				const auto* texture = GetRenderedViewTexture(*kind);
				if (!texture || !texture->IsValid()) throw std::runtime_error("Viewの描画結果がありません");
				const auto path = ViewportImageFile::SaveScreenshot(graphicsCore, *kind, *texture);
				const auto assetPath = RuntimePaths::ToAssetPath(path);
				Logger::Output(LogType::Engine, "スクリーンショットを保存しました {}", assetPath);
				if (!assetDatabase_.ImportOrGet(assetPath, AssetType::Texture)) {
					Logger::Output(LogType::Engine, spdlog::level::warn, "画像のアセット登録に失敗しました {}", assetPath);
				}
			} catch (const std::exception& error) {
				Logger::Output(LogType::Engine, spdlog::level::err, "スクリーンショットの保存に失敗しました {}", error.what());
			}
		}
	}
}

const Engine::RenderTexture2D* Engine::EngineApplication::GetRenderedViewTexture(
	RenderViewKind kind, const std::string& attachment) const {

	return attachment.empty() ? renderPipeline_->GetViewportRenderService().GetDisplayTexture(kind)
							  : renderPipeline_->FindViewColorTexture(kind, attachment);
}

bool Engine::EngineApplication::AreSceneMeshesReady() const {

	return renderPipeline_->AreSceneMeshesReady();
}

int Engine::RunEditorApplication() {

	if constexpr (BuildConfig::kEditorEnabled) StartupProfiler::Begin();
	wchar_t benchmarkPath[32768]{};
	const DWORD benchmarkLength = GetEnvironmentVariableW(L"NEM_RENDER_BENCHMARK", benchmarkPath, 32768);
	const bool benchmarkRequested = benchmarkLength != 0 && benchmarkLength < 32768;
	auto reportFailure = [benchmarkRequested](const char* message) {
		// 自動計測はダイアログ待ちにせず終了コードと診断を返す
		if (benchmarkRequested) {
			std::fprintf(stderr, "%s\n", message);
			return 1;
		}
		return Framework::ReportFailure(message, true);
	};
	try {
		auto editor = std::make_unique<EngineApplication>();
		std::unique_ptr<IEngineApplication> application;
		if (benchmarkRequested) {
			application = std::make_unique<EditorRenderBenchmark>(std::move(editor), benchmarkPath);
		} else {
			application = std::move(editor);
		}
		Framework framework(std::move(application));
		framework.Run();
		return 0;
	} catch (const std::exception& error) {
		return reportFailure(error.what());
	} catch (...) {
		return reportFailure("Could not retrieve C++ exception details.");
	}
}

//============================================================================
//	EngineApplication classMethods
//============================================================================

void Engine::EngineApplication::EnterPrefabEdit(AssetID prefabAsset) {

	prefabSession_->EnterPrefabEdit(prefabAsset);
}

bool Engine::EngineApplication::ExitPrefabEdit() {

	return prefabSession_->ExitPrefabEdit();
}

void Engine::EngineApplication::ExitAllPrefabEdit() {

	prefabSession_->ExitAllPrefabEdit();
}

void Engine::EngineApplication::TogglePrefabInContextMode() {

	prefabSession_->TogglePrefabInContextMode();
}

bool Engine::EngineApplication::SaveCurrentPrefab() {

	return prefabSession_->SaveCurrentPrefab();
}

void Engine::EngineApplication::SyncPrefabEditedEntities() {

	prefabSession_->SyncPrefabEditedEntities();
}

ECSWorld* EngineApplication::GetActiveWorld() {

	return prefabSession_->GetActiveWorld();
}

SceneInstanceManager& EngineApplication::GetActiveScenes() {

	return prefabSession_->GetActiveScenes();
}

bool Engine::EngineApplication::IsPrefabEditing() const {

	return prefabSession_->IsEditing();
}

bool Engine::EngineApplication::SaveActiveEditScene() {

	return sceneSaveController_->SaveActiveEditScene();
}

Engine::SceneSaveOutcome Engine::EngineApplication::SaveAllEditScenes(
	const std::unordered_map<AssetID, UUID>& selectedInstances) {

	const SceneSaveOutcome outcome = sceneSaveController_->SaveAllEditScenes(selectedInstances);
	if (outcome == SceneSaveOutcome::Conflict) {
		const std::vector<SceneSaveConflictChoice> conflicts = sceneSaveController_->ConsumePendingConflicts();
		if (!conflicts.empty()) {
			// 保存元が決まるまでSceneファイルを書き換えない
			editorManager_.RequestSceneSaveConflict(conflicts);
		}
	}
	return outcome;
}

void Engine::EngineApplication::UpdateSceneSave() {

	sceneSaveController_->UpdateSceneSave();
}

bool Engine::EngineApplication::WaitForSceneSave() {

	return sceneSaveController_->WaitForSceneSave();
}

void Engine::EngineApplication::HandlePlayToggle() {

	playSession_->HandlePlayToggle();
	// ScriptのBuild待ちから古いScene読込を取り消す
	if (playSession_->IsStarting()) {
		pendingSceneAsset_ = {};
		nextSceneAsset_ = {};
	}
}

void Engine::EngineApplication::StopPlayWorld() {

	playSession_->StopPlayWorld();
}

bool Engine::EngineApplication::HandleApplicationQuitRequest() {

	return playSession_->HandleApplicationQuitRequest();
}

void Engine::EngineApplication::StartPlayWorld() {

	playSession_->StartPlayWorld();
}

void Engine::EngineApplication::HandlePlayPauseRequests() {

	playSession_->HandlePlayPauseRequests();
}

bool Engine::EngineApplication::ShouldAdvanceActiveWorld() const {

	return playSession_->ShouldAdvanceActiveWorld();
}

Engine::RenderFrameRequest Engine::EngineApplication::BuildRenderFrameRequest(
	GraphicsCore& graphicsCore, ECSWorld* world, const SceneHeader* header) {

	return renderRequestBuilder_->BuildRenderFrameRequest(graphicsCore, world, header, GetActiveScenes());
}

Engine::EngineApplication::EngineApplication() {

	prefabSession_ = std::make_unique<PrefabEditSession>(
		assetDatabase_, worldManager_, editScenes_, playScenes_, scheduler_, systemContext_, editorManager_);
	sceneSaveController_ = std::make_unique<SceneSaveController>(
		assetDatabase_, worldManager_, editScenes_, sceneSystem_, editorManager_, [this]() { RestoreEditModeUIVisuals(); });
	playSession_ = std::make_unique<EditorPlaySession>(
		assetDatabase_, worldManager_, editScenes_, playScenes_, sceneSystem_, scheduler_, systemContext_, editorManager_,
		runtimeWorldBaker_, scriptBuildService_, requestFrameDeltaReset_, [this]() { return IsPrefabEditing(); },
		[this]() { SaveScenesAndContinue({EditorSceneSaveAction::Play, {}}); }, [this]() { RefreshActiveWorldContext(); });
	renderRequestBuilder_ =
		std::make_unique<EditorRenderRequestBuilder>(systemContext_, assetDatabase_, editorManager_);
}

Engine::EngineApplication::~EngineApplication() = default;
