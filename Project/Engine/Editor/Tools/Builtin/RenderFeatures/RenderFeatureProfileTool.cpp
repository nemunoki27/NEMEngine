#include "RenderFeatureProfileTool.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Utility/EditorDiagnosticText.h>
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileSerializer.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileService.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureRuntimeOverrides.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Rendering/PostProcess/Bloom/BloomSettings.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>

// c++
#include <algorithm>

// imgui
#include <imgui.h>

//============================================================================
//	RenderFeatureProfileTool classMethods
//============================================================================

void Engine::RenderFeatureProfileTool::OpenEditorTool() {

	openWindow_ = true;
	requestCameraProfile_ = true;
}

void Engine::RenderFeatureProfileTool::OpenAsset(AssetID assetID) {

	// Projectから開いたAssetはCameraの設定へ切り替えない
	requestCameraProfile_ = false;
	RequestAssetSwitch(assetID);
	openWindow_ = true;
}

bool Engine::RenderFeatureProfileTool::HasPendingEdits() const {

	return RenderFeatureProfileService::GetInstance().IsDirty();
}

void Engine::RenderFeatureProfileTool::RequestResolvePendingEdits() {

	// Editor終了時も同じ確認画面を開く
	resolvePendingEdits_ = true;
	closeResult_ = EditorToolCloseResult::None;
	pendingClose_ = true;
	openWindow_ = true;
}

Engine::EditorToolCloseResult Engine::RenderFeatureProfileTool::ConsumePendingEditCloseResult() {

	const EditorToolCloseResult result = closeResult_;
	closeResult_ = EditorToolCloseResult::None;
	return result;
}

void Engine::RenderFeatureProfileTool::DrawEditorTool(const EditorToolContext& context) {

	if (requestCameraProfile_ && context.panelContext && context.panelContext->renderPipeline) {
		// メニューから開くときは描画中のCameraに合わせる
		const auto& view = context.panelContext->renderPipeline->GetResolvedView(RenderViewKind::Game);
		if (const auto* camera = view.FindOutputCamera()) {
			RequestAssetSwitch(camera->renderPasses);
		}
		requestCameraProfile_ = false;
	}
	if (openWindow_) {
		DrawWindow(context);
	}
	editSession_.SynchronizePreview(context);
}

void Engine::RenderFeatureProfileTool::DrawWindow(const EditorToolContext& context) {

	const bool wasOpen = openWindow_;
	if (!Engine::EditorWindowPresentation::Begin(MakeWindowName("Render Passes").c_str(), &openWindow_)) {
		if (wasOpen && !openWindow_ && RenderFeatureProfileService::GetInstance().IsDirty()) {
			openWindow_ = true;
			pendingClose_ = true;
		}
		DrawUnsavedChangesPopup(context);
		ImGui::End();
		return;
	}
	if (wasOpen && !openWindow_ && RenderFeatureProfileService::GetInstance().IsDirty()) {
		openWindow_ = true;
		pendingClose_ = true;
	}
	DrawUnsavedChangesPopup(context);

	RenderFeatureProfileService& service = RenderFeatureProfileService::GetInstance();
	service.EnsureLoaded();
	AssetID profileAsset = editSession_.GetProfileID();
	AssetEditSetting assetSetting{};
	if (MyGUI::AssetReferenceField(
			"Profile", profileAsset, context.toolContext.assetDatabase, {AssetType::RenderPasses}, assetSetting)
			.valueChanged) {

		RequestAssetSwitch(profileAsset);
	}

	if (context.panelContext && context.panelContext->renderPipeline) {
		// 編集対象とCameraの参照先を区別する
		const auto& view = context.panelContext->renderPipeline->GetResolvedView(RenderViewKind::Game);
		const auto* camera = view.FindOutputCamera();
		const AssetID cameraProfile = camera ? camera->renderPasses : AssetID{};
		AssetDatabase* database = context.toolContext.assetDatabase;
		const AssetMeta* meta = database ? database->Find(cameraProfile) : nullptr;
		MyGUI::Text("Game View Settings", meta ? meta->assetPath : cameraProfile ? ToString(cameraProfile) : "None");
		if (editSession_.GetProfileID() && editSession_.GetProfileID() != cameraProfile) {
			ImGui::TextWrapped("The main Game View camera does not use these settings.");
			if (cameraProfile && ImGui::Button("Open Camera Settings in Use")) {
				RequestAssetSwitch(cameraProfile);
			}
		}
		if (camera && !camera->postProcessEnabled) {
			ImGui::TextDisabled("Post-processing is disabled on this camera.");
		}
	}

	if (!editSession_.GetProfileID()) {
		ImGui::TextDisabled("Select a render pass from the Project panel.");
		ImGui::End();
		return;
	}
	if (editSession_.IsReadOnly(context.toolContext.assetDatabase)) {
		ImGui::TextWrapped("Engine Render Passes are read-only. Create a Render Passes asset in GameAssets to edit these settings.");
		for (const auto& pass : service.GetProfile().passes) ImGui::TextUnformatted(pass.name.c_str());
		ImGui::End();
		return;
	}
	if (context.IsPlaying()) {
		ImGui::TextDisabled("Changes made during playback are discarded when playback stops.");
		RenderFeatureRuntimeOverrides& overrides = RenderFeatureRuntimeOverrides::GetInstance();
		const RenderFeatureProfileAsset& runtimeProfile = service.GetProfile();
		bool gameView = overrides.IsViewEnabled(editSession_.GetProfileID(), false, runtimeProfile.gameView);
		bool sceneView = overrides.IsViewEnabled(editSession_.GetProfileID(), true, runtimeProfile.sceneView);
		bool viewChanged = MyGUI::Checkbox("Game View Output", gameView);
		viewChanged |= MyGUI::Checkbox("Scene View Output", sceneView);
		if (viewChanged) overrides.SetViewEnabled(editSession_.GetProfileID(), gameView, sceneView);
		for (const RenderFeaturePassSettings& pass : runtimeProfile.passes) {
			ImGui::PushID(static_cast<int32_t>(pass.id.value));
			bool enabled = overrides.IsEnabled(pass.id, pass.enabled);
			if (ImGui::Checkbox("##Enabled", &enabled)) {
				overrides.SetEnabled(pass.id, enabled);
			}
			ImGui::SameLine();
			ImGui::TextUnformatted(pass.name.c_str());
			if (pass.type == RenderFeaturePassType::Bloom) {
				MaterialParameterSet parameters = pass.parameterOverrides;
				DrawBloomSettings(context, pass, parameters);
			}
			ImGui::PopID();
		}
		ImGui::End();
		return;
	}

	AssetID importSource{};
	AssetEditSetting importSetting{};
	importSetting.allowDelete = false;
	if (MyGUI::AssetReferenceField(
			"Import Settings", importSource, context.toolContext.assetDatabase, {AssetType::RenderPasses}, importSetting)
			.valueChanged) {

		ImportProfileSettings(context, importSource);
	}

	// 全パスの出力先をまとめて切り替える
	bool viewChanged = MyGUI::Checkbox("Game View Output", service.GetProfile().gameView);
	viewChanged |= MyGUI::Checkbox("Scene View Output", service.GetProfile().sceneView);
	if (viewChanged) editSession_.SetDirty();

	const float buttonWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
	if (ImGui::Button("Save", ImVec2(buttonWidth, 0.0f))) {
		editSession_.Save(context.toolContext.assetDatabase);
	}
	ImGui::SameLine();
	if (ImGui::Button("Reload", ImVec2(buttonWidth, 0.0f))) {
		editSession_.Reload();
		ClearSelection();
	}
	if (!editSession_.GetStatusMessage().empty()) {
		ImGui::TextColored(editSession_.HasError() ? Engine::EditorPalette::Get("Panels.error") : Engine::EditorPalette::Get("Panels.success"), "%s",
			editSession_.GetStatusMessage().c_str());
	}
	if (!service.GetRuntime().GetDiagnostic().empty()) {
		ImGui::TextColored(Engine::EditorPalette::Get("Panels.error"), "%s", FormatEditorDiagnostic(service.GetRuntime().GetDiagnostic()).c_str());
	}

	const float listWidth = (std::max)(220.0f, ImGui::GetContentRegionAvail().x * 0.28f);
	if (ImGui::BeginChild(
			"RenderFeaturePassList", ImVec2(listWidth, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX)) {
		DrawPassList(context);
	}
	ImGui::EndChild();
	ImGui::SameLine();
	if (ImGui::BeginChild("RenderFeaturePassDetail", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) {
		DrawPassDetail(context);
	}
	ImGui::EndChild();
	ImGui::End();
}

void Engine::RenderFeatureProfileTool::DrawUnsavedChangesPopup(const EditorToolContext& context) {

	if (!pendingClose_ && !pendingAsset_) {
		return;
	}
	ImGui::OpenPopup("Unsaved Render Passes###レンダーパスの未保存編集");
	if (!MyGUI::BeginPopupModal("Unsaved Render Passes###レンダーパスの未保存編集", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}
	ImGui::TextWrapped("%s", "Save changes?");
	const auto finish = [&]() {
		if (pendingAsset_) {
			editSession_.SelectProfile(context, *pendingAsset_);
			if (editSession_.HasError()) {
				return;
			}
			ClearSelection();
		}
		if (pendingClose_ && !resolvePendingEdits_) {
			openWindow_ = false;
		}
		pendingAsset_.reset();
		pendingClose_ = false;
		if (resolvePendingEdits_) {
			closeResult_ = EditorToolCloseResult::Accepted;
			resolvePendingEdits_ = false;
		}
		ImGui::CloseCurrentPopup();
	};
	if (ImGui::Button("Save")) {
		editSession_.Save(context.toolContext.assetDatabase);
		if (!editSession_.HasError()) {
			finish();
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Discard")) {
		editSession_.Reload();
		if (!editSession_.HasError()) {
			finish();
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Cancel")) {
		pendingAsset_.reset();
		pendingClose_ = false;
		openWindow_ = true;
		if (resolvePendingEdits_) {
			closeResult_ = EditorToolCloseResult::Cancelled;
			resolvePendingEdits_ = false;
		}
		ImGui::CloseCurrentPopup();
	}
	if (editSession_.HasError()) {
		ImGui::TextWrapped("%s", editSession_.GetStatusMessage().c_str());
	}
	ImGui::EndPopup();
}

void Engine::RenderFeatureProfileTool::RequestAssetSwitch(AssetID assetID) {

	if (assetID == editSession_.GetProfileID()) {
		pendingAsset_.reset();
		editSession_.RequestProfile(assetID);
		return;
	}
	if (RenderFeatureProfileService::GetInstance().IsDirty()) {
		pendingAsset_ = assetID;
		return;
	}
	editSession_.RequestProfile(assetID);
}

void Engine::RenderFeatureProfileTool::DrawPassDetail(const EditorToolContext& context) {

	RenderFeatureProfileAsset& profile = RenderFeatureProfileService::GetInstance().GetProfile();
	if (!selectedPass_) {
		if (selectedGroup_) {
			DrawSelectedGroupDetail(context, profile);
			return;
		}
		ImGui::TextDisabled("Select a pass to edit.");
		return;
	}
	if (!DrawSelectedPassControls(profile)) {
		return;
	}
	const auto selected = std::find_if(profile.passes.begin(), profile.passes.end(),
		[&](const RenderFeaturePassSettings& pass) { return pass.id == selectedPass_; });
	if (selected == profile.passes.end()) {
		ClearSelection();
		return;
	}

	bool changed = false;
	RenderFeaturePassSettings& editablePass = *selected;
	changed |= MyGUI::InputText("Name", editablePass.name).valueChanged;
	if (MyGUI::EnumCombo("Type", editablePass.type).valueChanged) {
		changed = true;
		if (editablePass.type == RenderFeaturePassType::Bloom) {
			// Bloomの入出力は内部で一組として管理する
			editablePass.material = {};
			editablePass.materialPass = MaterialPassKind::PostProcess;
			editablePass.anchor = RenderFeatureAnchor::AfterTransparent;
			editablePass.outputs = {RenderFeatureOutputSettings{}};
			editablePass.adaptiveResolution = false;
			editablePass.parameterOverrides.clear();
			editablePass.passInputs.clear();
			editablePass.sceneInputs.clear();
			editablePass.textureOverrides.clear();
			editablePass.samplerOverrides.clear();
			WriteBloomSettings(editablePass.parameterOverrides, BloomSettings{});
		}
	}
	const bool bloom = editablePass.type == RenderFeaturePassType::Bloom;
	changed |= bloom ? DrawBloomAnchor(editablePass.anchor) : MyGUI::EnumCombo("Injection Point", editablePass.anchor).valueChanged;
	if (editablePass.anchor == RenderFeatureAnchor::AfterToneMap) {
		ImGui::TextDisabled("Draws after tone mapping and before screen UI.");
	}
	changed |= DrawSelectedPassApplicationSettings(context, profile, editablePass);

	if (!bloom) {
		AssetEditSetting setting{};
		AssetID selectedAsset = editablePass.material;
		if (MyGUI::AssetReferenceField(
				"Material", selectedAsset, context.toolContext.assetDatabase, {AssetType::Material, AssetType::Shader}, setting)
				.valueChanged) {

			if (!selectedAsset) {
				editablePass.material = {};
				changed = true;
			} else {
				const AssetMeta* meta =
					context.toolContext.assetDatabase ? context.toolContext.assetDatabase->Find(selectedAsset) : nullptr;
				const AssetType assetType = meta ? meta->type : AssetType::Unknown;
				const std::string_view assetPath = meta ? std::string_view(meta->assetPath) : std::string_view{};
				const AssetID materialID = editSession_.ResolvePassMaterial(context, selectedAsset, assetType, assetPath);
				if (materialID) {
					editablePass.material = materialID;
					if (assetType == AssetType::Shader) {
						editablePass.type = RenderFeaturePassType::Compute;
						editablePass.materialPass = MaterialPassKind::PostProcess;
					}
					changed = true;
				}
			}
		}
		changed |= MyGUI::EnumCombo("Material Pass", editablePass.materialPass).valueChanged;
		if (editablePass.type == RenderFeaturePassType::RayTracing) {
			int32_t rayGeneration = static_cast<int32_t>(editablePass.rayGenerationIndex);
			if (MyGUI::DragInt("Ray Generation Shader", rayGeneration, {.minValue = 0}).valueChanged) {

				editablePass.rayGenerationIndex = static_cast<uint32_t>(rayGeneration);
				changed = true;
			}
		}

	}
	const char* sceneColorLabel = editablePass.anchor == RenderFeatureAnchor::BeforeLighting ?
		"GBuffer Albedo" : "Scene Color";
	const auto sourceKindLabel = [&](RenderFeatureSourceKind kind) {
		switch (kind) {
		case RenderFeatureSourceKind::PreviousPass:
			return "Previous Pass";
		case RenderFeatureSourceKind::SceneColor:
			return sceneColorLabel;
		case RenderFeatureSourceKind::PassOutput:
			return "Specified Pass";
		}
		return "Unknown";
	};
	const std::vector<std::string> sourceItems{"Previous Pass", sceneColorLabel, "Specified Pass"};
	std::string selectedSource = sourceKindLabel(editablePass.sourceKind);
	if (MyGUI::StringCombo("Main Input", selectedSource, sourceItems).valueChanged) {

		if (selectedSource == sourceItems[0]) {
			editablePass.sourceKind = RenderFeatureSourceKind::PreviousPass;
		} else if (selectedSource == sourceItems[1]) {
			editablePass.sourceKind = RenderFeatureSourceKind::SceneColor;
		} else {
			editablePass.sourceKind = RenderFeatureSourceKind::PassOutput;
		}
		if (editablePass.sourceKind != RenderFeatureSourceKind::PassOutput) {
			editablePass.source = {};
		}
		changed = true;
	}
	if (editablePass.sourceKind == RenderFeatureSourceKind::PassOutput) {
		changed |= DrawOutputReferenceCombo("Referenced Output", profile, editablePass, editablePass.source, "None");
	}

	if (changed) {
		editSession_.SetDirty();
	}
	ImGui::Separator();
	if (bloom) {
		DrawBloomSettings(context, editablePass, editablePass.parameterOverrides);
		return;
	}
	DrawOutputs(editablePass);
	DrawResources(context, editablePass);

	bool gpuChanged = false;
	if (MyGUI::CollapsingHeader("GPU Quality", false)) {
		MyGUI::ScopedPropertyLabelWidth width("RenderFeatureGPUQuality");
		gpuChanged |= MyGUI::Checkbox("Dynamic Resolution", editablePass.adaptiveResolution);
		gpuChanged |=
			MyGUI::DragFloat("GPU Budget (ms)", editablePass.gpuBudgetMs, {.minValue = 0.1f, .maxValue = 33.0f}).valueChanged;
		gpuChanged |= MyGUI::DragFloat("Min Scale", editablePass.minResolutionScale, {.minValue = 0.25f, .maxValue = 1.0f})
						  .valueChanged;
		gpuChanged |= MyGUI::DragFloat("Max Scale", editablePass.maxResolutionScale, {.minValue = 0.25f, .maxValue = 1.0f})
						  .valueChanged;
		gpuChanged |=
			MyGUI::DragFloat("Adjustment Step", editablePass.resolutionStep, {.minValue = 0.05f, .maxValue = 0.5f}).valueChanged;
		int32_t interval = static_cast<int32_t>(editablePass.adjustmentIntervalFrames);
		if (MyGUI::DragInt("Adjustment Interval", interval, {.minValue = 1, .maxValue = 240}).valueChanged) {

			editablePass.adjustmentIntervalFrames = static_cast<uint32_t>(interval);
			gpuChanged = true;
		}
	}
	if (gpuChanged) {
		editSession_.SetDirty();
	}
}

void Engine::RenderFeatureProfileTool::ClearSelection() {

	selectedPass_ = {};
	selectedGroup_ = {};
	selectedPasses_.clear();
}

void Engine::RenderFeatureProfileTool::Tick(ToolContext& context) {

	if (editSession_.Tick(context)) {
		ClearSelection();
	}
}

bool Engine::RenderFeatureProfileTool::ImportProfileSettings(const EditorToolContext& context, AssetID sourceProfile) {

	if (!editSession_.ImportProfileSettings(context, sourceProfile)) {
		return false;
	}
	ClearSelection();
	return true;
}
