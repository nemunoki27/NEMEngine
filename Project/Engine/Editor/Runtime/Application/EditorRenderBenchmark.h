#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Runtime/Framework/EngineFramework.h>
#include <Engine/Core/Rendering/Core/RenderingFeatureTypes.h>
#include <filesystem>
#include <chrono>
#include <fstream>
#include <map>
#include <vector>

// DirectX
#include <d3d12sdklayers.h>
#include <wrl/client.h>

#include <json.hpp>

namespace Engine {

	class GraphicsFeatureController;
	class EngineApplication;
	class ECSWorld;

	//============================================================================
	//	EditorRenderBenchmark class
	//	同じEditorで描画機能の定常フレームを比較する
	//============================================================================
	class EditorRenderBenchmark final : public IEngineApplication {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		EditorRenderBenchmark(std::unique_ptr<EngineApplication> application, std::filesystem::path output);
		~EditorRenderBenchmark() override;
		void Init(GraphicsCore& graphicsCore) override;
		void Tick(GraphicsCore& graphicsCore, float deltaTime) override;
		void Render(GraphicsCore& graphicsCore) override;
		void RenderPlatformWindows(GraphicsCore& graphicsCore) override;
		void Finalize() override;
		bool ConsumeFrameDeltaResetRequest() override;
		bool UsesEditorUI() const override { return true; }

	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- structure ----------------------------------------------------

		enum class CaptureMode {

			None,
			Final,
			Intermediate,
			HDR
		};

		//--------- variables ----------------------------------------------------

		// 通常Editorへの委譲先と結果の保存先
		std::unique_ptr<EngineApplication> application_;
		std::filesystem::path output_;
		// Debug Layerの診断を計測ログへ接続
		Microsoft::WRL::ComPtr<ID3D12InfoQueue1> diagnostics_;
		DWORD diagnosticsCookie_ = 0;
		// 計測終了時に元の描画設定へ戻す
		GraphicsFeatureController* features_ = nullptr;
		bool originalMeshShader_ = false;
		GraphicsFeaturePreferences originalAntialiasingPreferences_{};
		// 計測用のFPS上限を終了時に戻す
		uint32_t originalTargetFps_ = 0;
		uint32_t originalEditorTargetFps_ = 0;
		bool overridesFrameRate_ = false;
		bool quickCheck_ = false;
		// デバッガ接続後に通常のPlay要求を送る
		std::filesystem::path playGate_;
		bool playRequested_ = false;
		CaptureMode captureMode_ = CaptureMode::Final;
		bool captureStartup_ = false;
		// 起動から全frameを一秒単位で集計する
		bool continuousCapture_ = false;
		uint64_t capturedGPUFrameID_ = 0;
		uint64_t captureFirstCPUFrameID_ = 0;
		uint64_t captureFirstGPUFrameID_ = 0;
		uint32_t captureBucket_ = 0;
		std::map<std::string, std::vector<double>> captureTimes_;
		// 画像比較時だけScene内の時刻を固定する
		bool freezeAnimation_ = false;
		bool measureSceneMotion_ = false;
		float sceneOriginX_ = 0.0f;
		float sceneOriginYaw_ = 0.0f;
		// 切替後の読込とフレーム安定を待つ
		uint32_t phase_ = 0;
		uint32_t phaseCount_ = 3;
		uint32_t sampleFrameCount_ = 0;
		uint32_t captureFrameCount_ = 0;
		uint32_t holdSeconds_ = 0;
		nlohmann::json sceneSequence_ = nlohmann::json::array();
		// 通常Editorと同じ非同期Scene切替を計測する
		bool sceneReadPending_ = false;
		std::chrono::steady_clock::time_point sceneReadStarted_;
		double scenePreparationMaxTickMs_ = 0.0;
		uint32_t warmFrames_ = 0;
		uint64_t textureRevision_ = 0;
		std::chrono::steady_clock::time_point phaseStarted_;
		nlohmann::json report_;
		nlohmann::json frames_ = nlohmann::json::array();
		std::ofstream frameLog_;
		uint64_t capturedIntervalCount_ = 0;

		//--------- functions ----------------------------------------------------

		// 描画経路を切り替えて計測待機を開始する
		void BeginPhase(GraphicsCore& graphicsCore);
		// 比較する機能と段階数を検証環境から読み込む
		void InitComparisonConditions();
		void ApplyObjectEdits();
		void ApplyMaterialDrag();
		std::chrono::steady_clock::time_point lastEditFrame_{};
		// 表示出力を通常の設定窓口から切り替える
		void BeginDisplayOutputPhase(GraphicsCore& graphicsCore);
		// 検証前の表示設定へ戻す
		void RestoreDisplayOutput();
		// アンチエイリアスの比較条件を検証する
		void InitAntialiasingConditions();
		// 比較中だけAAと描画機能の希望値を切り替える
		void BeginAntialiasingPhase(GraphicsCore& graphicsCore);
		// 保存しないCamera設定を比較条件へ合わせる
		// 希望値と実行中のView別の状態を記録する
		nlohmann::json CaptureAntialiasingState() const;
		// 比較前の設定へ戻して保存の抑止を解除する
		void RestoreAntialiasing();
		// 画像と数値の保存範囲を指定する
		void InitCaptureSettings();
		// 今回の結果を保存して次の描画経路へ進む
		void FinishPhase(GraphicsCore& graphicsCore);
		// 描画済みのViewを画像へ保存する
		void CaptureViews(GraphicsCore& graphicsCore, const char* prefix = "");
		// 読込中も連続記録し短い停止を残す
		void CaptureContinuousFrame(GraphicsCore& graphicsCore, float deltaTime);
	};
}
