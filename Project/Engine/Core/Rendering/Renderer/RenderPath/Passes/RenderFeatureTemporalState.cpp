#include "RenderFeatureTemporalState.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Rendering/Renderer/RenderTargets/MultiRenderTarget.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>
#include <algorithm>

float Engine::RenderFeatureTemporalState::UpdateResolution(const RenderFeaturePassSettings& pass,
	const std::string& stateKey, const std::string& viewID) {

	AdaptiveResolutionState& state =
		adaptiveResolutionStates_[stateKey];
	const float minScale = std::clamp(
		pass.minResolutionScale, 0.25f, 1.0f);
	const float maxScale = std::clamp(
		pass.maxResolutionScale, minScale, 1.0f);
	state.scale = std::clamp(state.scale, minScale, maxScale);
	const uint64_t frameSerial = GraphicsFrameState::GetFrameSerial();
	const uint64_t interval = (std::max)(
		1u, pass.adjustmentIntervalFrames);
	if (frameSerial >= state.lastAdjustmentFrame + interval) {

		const float gpuMs = FrameProfiler::GetInstance().
			FindGPUPassMs(viewID, pass.id.value);
		const float step = std::clamp(
			pass.resolutionStep, 0.05f, 0.5f);
		if (gpuMs > 0.0f) {

			state.filteredGPUMs = state.filteredGPUMs <= 0.0f ?
				gpuMs : state.filteredGPUMs +
				(gpuMs - state.filteredGPUMs) * 0.25f;
			if (state.filteredGPUMs > pass.gpuBudgetMs * 1.10f) {

				++state.overBudgetSamples;
				state.underBudgetSamples = 0;
			} else if (state.filteredGPUMs < pass.gpuBudgetMs * 0.55f) {

				++state.underBudgetSamples;
				state.overBudgetSamples = 0;
			} else {

				state.overBudgetSamples = 0;
				state.underBudgetSamples = 0;
			}

			// 解像度変更は履歴を破棄するため、負荷が継続した場合のみ変更する
			if (2 <= state.overBudgetSamples) {

				state.scale = (std::max)(
					minScale, state.scale - step);
				state.overBudgetSamples = 0;
				state.underBudgetSamples = 0;
			} else if (6 <= state.underBudgetSamples) {

				state.scale = (std::min)(
					maxScale, state.scale + step);
				state.overBudgetSamples = 0;
				state.underBudgetSamples = 0;
			}
		}
		state.lastAdjustmentFrame = frameSerial;
	}
	return state.scale;
}

void Engine::RenderFeatureTemporalState::PrepareHistory(GraphicsCore& graphicsCore,
	MultiRenderTarget* previous, const std::string& historyKey, uint32_t width, uint32_t height,
	uint64_t runtimeGeneration, uint64_t materialGeneration) {

	HistoryState& state = historyStates_[historyKey];
	// ワールド空間の履歴は連続描画中のGPU待機や読戻しでは失効しない
	const bool expired = worldSpaceHistory_ ? HasExpiredGraphicsResource(state.lastWrittenFrame, GraphicsFrameState::GetFrameSerial()) :
		std::chrono::steady_clock::now() - state.lastWrittenTime > std::chrono::milliseconds(250);
	const bool resetHistory = !state.valid || expired || state.width != width ||
		state.height != height ||
		state.runtimeGeneration != runtimeGeneration ||
		state.raytracingMaterialGeneration !=
			materialGeneration;
	if (resetHistory) {
		previous->TransitionForRender(
			*graphicsCore.GetDXObject().GetDxCommand());
		previous->Clear(
			*graphicsCore.GetDXObject().GetDxCommand(),
			MultiRenderTargetClearDesc{
				.clearColor = true,
				.clearColorValue = Color4::Black(),
			});
		state.width = width;
		state.height = height;
		state.runtimeGeneration = runtimeGeneration;
		state.raytracingMaterialGeneration =
			materialGeneration;
		state.valid = false;
	}
}

void Engine::RenderFeatureTemporalState::MarkWritten(const std::string& historyKey) {

	HistoryState& state = historyStates_[historyKey];
	state.valid = true;
	state.lastWrittenTime = std::chrono::steady_clock::now();
	state.lastWrittenFrame = GraphicsFrameState::GetFrameSerial();
	// 実際に描画した回だけ履歴を交代する
	state.writeIndex = 1u - state.writeIndex;
}

uint32_t Engine::RenderFeatureTemporalState::GetHistoryWriteIndex(const std::string& historyKey) const {

	const auto found = historyStates_.find(historyKey);
	return found != historyStates_.end() ? found->second.writeIndex : 0u;
}

void Engine::RenderFeatureTemporalState::RetainViews(const std::unordered_set<std::string>& activeViews) {

	// Cameraごとの履歴と解像度状態を回収する
	const auto unused = [&activeViews](const auto& entry) {
		return !activeViews.contains(entry.first.substr(0, entry.first.find('|')));
	};
	std::erase_if(historyStates_, unused);
	std::erase_if(adaptiveResolutionStates_, unused);
}
