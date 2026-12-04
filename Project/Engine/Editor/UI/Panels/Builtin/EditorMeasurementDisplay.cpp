#include "EditorMeasurementDisplay.h"

//============================================================================
//	include
//============================================================================
#include "EditorGPUPassTooltip.h"
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Core/Foundation/Time/FrameProfiler.h>
#include <Engine/Core/Rendering/Profiling/GPUFrameProfiler.h>
#include <Engine/Core/Rendering/Renderer/Views/RenderViewTypes.h>
#include <Engine/Core/Platform/Input/InputSystem.h>
#include <Engine/Editor/Core/EditorState.h>

// c++
#include <algorithm>
#include <cstdio>

//============================================================================
//	EditorMeasurementDisplay functions
//============================================================================
void Engine::EditorMeasurementDisplay::UpdateHiddenData() {

	DrawEditorGPUPassTooltip(FrameProfiler::GetInstance(), false);
}

void Engine::EditorMeasurementDisplay::DrawData() {

	const Engine::FrameProfiler& profiler = Engine::FrameProfiler::GetInstance();

	ImGui::Text("FPS               : %.1f", profiler.GetFPS());
	ImGui::Text("DeltaTime         : %.3f ms", profiler.GetDeltaTimeSec() * 1000.0f);
	ImGui::Text("Time Since Startup: %.2f s", profiler.GetTotalTimeSec());

	ImGui::Separator();

	ImGui::Text("Total Update: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::Update));
	ImGui::Text("ECS Systems: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::ECS));
	if (ImGui::IsItemHovered()) {

		ImGui::BeginTooltip();
		if (profiler.HasECSSystemData()) {

			ImGui::TextUnformatted("System Timings (Execution Order)");
			ImGui::Separator();
			for (const Engine::FrameProfiler::NamedTime& system : profiler.GetECSSystemTimes()) {
				ImGui::Text("%-28s : %.3f ms", system.name.c_str(), system.milliseconds);
			}
		} else {

			ImGui::TextUnformatted("No system timings");
		}
		ImGui::EndTooltip();
	}
	const Engine::FrameProfiler::ECSStatistics& ecsStatistics = profiler.GetECSStatistics();
	ImGui::Text("Entity Count: %u", ecsStatistics.entityCount);
	auto& gpuProfiler = GPUFrameProfiler::GetInstance();
	gpuProfiler.RequestVertexCounts();
	const auto gameVertices = gpuProfiler.GetVertexCount(RenderViewKind::Game);
	const auto sceneVertices = gpuProfiler.GetVertexCount(RenderViewKind::Scene);
	ImGui::Text("Vertex Count: Game View %s / Scene View %s",
		gameVertices ? std::to_string(*gameVertices).c_str() : "—",
		sceneVertices ? std::to_string(*sceneVertices).c_str() : "—");
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("Counts submitted object vertices before GPU triangle culling.\n"
			"Excludes shadows, depth, picking, and debug draws. A dash means rendering or measurement is pending.");
	}
	ImGui::Text("C# Update: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::Script));

	// CPUの全体時間とGPUのパス計測を分けて表示する
	ImGui::Text("Total Draw CPU Time (with waits): %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::Draw));
	Engine::DrawEditorGPUPassTooltip(profiler, ImGui::IsItemHovered());
	ImGui::Text("  Draw CPU Time (without waits): %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::DrawCPU));
	ImGui::Text("    Command Submission CPU Time: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::CommandSubmitCPU));
	if (ImGui::IsItemHovered()) {
		// API提出とGPUでの実行時間を混同しない
		ImGui::BeginTooltip();
		const auto& submission = profiler.GetRenderingStatistics();
		ImGui::Text("Close Command Lists: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::CommandCloseCPU));
		ImGui::Text("Submit Buffer Transfers: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::BufferSubmitCPU));
		ImGui::Text("Wait for Upload Context: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::UploadContextWaitCPU));
		ImGui::Text("Submissions: Main %u / Buffer Upload %u", submission.graphicsSubmissionCount, submission.bufferSubmissionCount);
		ImGui::Text("Sync Calls %u / Transitions %u / UAV Barriers %u", submission.barrierCallCount,
			submission.transitionBarrierCount, submission.uavBarrierCount);
		ImGui::TextUnformatted("CPU times are averages. Counts are from the previous frame. GPU time is measured separately.");
		ImGui::TextUnformatted("Counts main drawing and buffer upload submissions, plus synchronization calls through DxCommand.");
		ImGui::EndTooltip();
	}

	// Mesh更新のCPU時間を表示し、内訳と更新量はツールチップで確認する
	ImGui::Text("    Mesh Batch Build and Upload: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::MeshBatchUpload));
	if (ImGui::IsItemHovered()) {
		ImGui::BeginTooltip();
		const auto& meshStats = profiler.GetRenderingStatistics();
		ImGui::Text("Build CPU Batches: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::MeshBatchBuild));
		ImGui::Text("Buffer Upload CPU Time: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::MeshBufferTransfer));
		ImGui::Text("Build Parameters: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::MeshMaterialBuild));
		ImGui::Text("Rebuilds %u / Transform Updates %u / Parameter Updates %u / Reuses %u",
			meshStats.meshRebuildCount, meshStats.meshTransformUpdateCount,
			meshStats.meshParameterUpdateCount, meshStats.meshReuseCount);
		ImGui::Text("Updated Instances %llu / Uploaded %.2f KiB",
			static_cast<unsigned long long>(meshStats.meshUpdatedInstances), meshStats.meshTransferBytes / 1024.0);
		ImGui::TextUnformatted("CPU times are averages. Counts cover all views and passes in the previous frame.");
		ImGui::TextUnformatted("Reuse counts batches kept intact, including those with transform or parameter updates.");
		ImGui::TextUnformatted("The total already includes the breakdown. These timings are CPU measurements.");
		ImGui::EndTooltip();
	}

	// 待機を含む区間は描画全体の内訳として表示する
	ImGui::Text("  Wait for GPU: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::GPUWait));
	ImGui::Text("  Present CPU Time (with waits): %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::PresentCPU));
	ImGui::Text("  Frame Rate Limit Wait: %.3f ms", profiler.GetAverageMs(Engine::FrameProfiler::Category::FPSWait));

	ImGui::Separator();

	const InputType inputType = Engine::Input::GetInstance()->GetType();
	ImGui::Text("Input Device: %s",
		inputType == InputType::GamePad ? "Gamepad" : "Keyboard");
}

void Engine::EditorMeasurementDisplay::DrawOverlay(const EditorState& state, const ImVec2& position, const ImVec2& size, float topInset) {

	if ((!state.showSceneViewFPS && !state.showSceneViewDeltaTime) || size.x <= 16.0f || size.y <= 16.0f) {
		return;
	}
	const auto& profiler = FrameProfiler::GetInstance();
	auto* draw = ImGui::GetWindowDrawList();
	draw->PushClipRect(position, ImVec2(position.x + size.x, position.y + size.y), true);
	float y = position.y + 8.0f + topInset;
	auto line = [&](const char* text) {
		const float x = (std::max)(position.x + 8.0f, position.x + size.x - 8.0f - ImGui::CalcTextSize(text).x);
		draw->AddText(ImVec2(x + 1.0f, y + 1.0f), Engine::EditorPalette::U32("Panels.Measurement.shadow"), text);
		draw->AddText(ImVec2(x, y), Engine::EditorPalette::U32("Panels.Measurement.text"), text);
		y += ImGui::GetTextLineHeightWithSpacing();
	};
	char text[64];
	if (state.showSceneViewFPS) {
		std::snprintf(text, sizeof(text), "FPS: %.1f", profiler.GetFPS());
		line(text);
	}
	if (state.showSceneViewDeltaTime) {
		std::snprintf(text, sizeof(text), "DeltaTime: %.3f ms", profiler.GetDeltaTimeSec() * 1000.0f);
		line(text);
	}
	draw->PopClipRect();
}
