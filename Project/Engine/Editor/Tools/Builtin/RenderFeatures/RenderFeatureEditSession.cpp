#include "RenderFeatureEditSession.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessAssetGenerator.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileSerializer.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileService.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureRuntimeOverrides.h>
#include <Engine/Editor/Tools/Core/IEditorTool.h>
#include <Engine/Editor/Assets/Project/ProjectAssetIndex.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>

// c++
#include <filesystem>
#include <utility>

//============================================================================
//	RenderFeatureEditSession classMethods
//============================================================================
bool Engine::RenderFeatureEditSession::IsPassMaterialSource(AssetType assetType, std::string_view assetPath) {

	return assetType == AssetType::Material ||
		   (assetType == AssetType::Shader && PostProcessAssetGenerator::IsComputeShaderSourcePath(assetPath));
}

Engine::AssetID Engine::RenderFeatureEditSession::ResolvePassMaterial(
	const EditorToolContext& context, AssetID assetID, AssetType assetType, std::string_view assetPath) {

	AssetDatabase* database = context.toolContext.assetDatabase;
	if (!database || !assetID) {
		statusMessage_ = "Could not load the asset.";
		statusError_ = true;
		return {};
	}

	const AssetMeta* meta = database->Find(assetID);
	if (assetType == AssetType::Unknown && meta) {
		assetType = meta->type;
	}
	if (assetPath.empty() && meta) {
		assetPath = meta->assetPath;
	}
	if (assetType == AssetType::Material) {
		return assetID;
	}
	if (!IsPassMaterialSource(assetType, assetPath)) {
		statusMessage_ = "Select a material or a .cs.hlsl file.";
		statusError_ = true;
		return {};
	}

	const AssetID materialID = PostProcessAssetGenerator::EnsureUserAsset(database, std::string(assetPath));
	if (!materialID) {
		statusMessage_ = "Could not generate compute shader assets.";
		statusError_ = true;
		return {};
	}
	statusMessage_ = "Generated compute shader assets.";
	statusError_ = false;
	return materialID;
}

void Engine::RenderFeatureEditSession::SetDirty() {

	RenderFeatureProfileService& service = RenderFeatureProfileService::GetInstance();
	service.MarkDirty();
	service.RebuildRuntime();
}

bool Engine::RenderFeatureEditSession::Tick(ToolContext& context) {

	if (requestedProfile_) {
		// 空のAssetも選択解除として反映する
		const AssetID requested = *requestedProfile_;
		requestedProfile_.reset();
		if (!RenderFeatureProfileService::GetInstance().SetActiveProfileAsset(requested, context.assetDatabase)) {
			SetStatusMessage("Could not load Render Passes.", true);
			return false;
		}
		observedProfile_ = requested;
		SetStatusMessage("", false);
		return true;
	}
	return false;
}

void Engine::RenderFeatureEditSession::RequestProfile(AssetID assetID) {

	// 現在の選択へ戻したときは古い予約を取り消す
	requestedProfile_ = assetID == observedProfile_ ? std::nullopt : std::optional<AssetID>{assetID};
}

bool Engine::RenderFeatureEditSession::ImportProfileSettings(const EditorToolContext& context, AssetID sourceProfile) {

	AssetDatabase* database = context.toolContext.assetDatabase;
	if (!database || !observedProfile_ || !sourceProfile || IsReadOnly(database)) {
		statusMessage_ = "Could not load the source profile.";
		statusError_ = true;
		return false;
	}
	if (sourceProfile == observedProfile_) {
		statusMessage_ = "Cannot import the active profile.";
		statusError_ = true;
		return false;
	}

	const AssetMeta* sourceMeta = database->Find(sourceProfile);
	if (!sourceMeta || sourceMeta->type != AssetType::RenderPasses) {
		statusMessage_ = "Select a render pass.";
		statusError_ = true;
		return false;
	}

	RenderFeatureProfileAsset source{};
	const std::filesystem::path sourcePath = database->ResolveFullPath(sourceProfile);
	if (sourcePath.empty() || !RenderFeatureProfileSerializer::Load(sourcePath, source)) {

		statusMessage_ = "Could not load the source profile.";
		statusError_ = true;
		return false;
	}
	RenderFeatureProfileService& service = RenderFeatureProfileService::GetInstance();
	RenderFeatureRuntimeOverrides::GetInstance().ResetAll();
	CopyRenderFeatureProfileSettings(service.GetProfile(), source);
	SetDirty();
	statusMessage_ = "Settings imported. Save to apply them.";
	statusError_ = false;
	return true;
}

void Engine::RenderFeatureEditSession::SelectProfile(const EditorToolContext& context, AssetID profileAsset) {

	RenderFeatureProfileService& service = RenderFeatureProfileService::GetInstance();
	requestedProfile_.reset();
	if (!service.SetActiveProfileAsset(profileAsset, context.toolContext.assetDatabase)) {
		SetStatusMessage("Could not load Render Passes.", true);
		return;
	}
	observedProfile_ = profileAsset;
	SetStatusMessage("", false);
}

bool Engine::RenderFeatureEditSession::IsReadOnly(const AssetDatabase* database) const {

	const auto* meta = database ? database->Find(observedProfile_) : nullptr;
	return !meta ||
		(meta->assetPath.starts_with("Engine/Assets/") && !ProjectAssetIndex::CanBrowseSource(ProjectAssetSource::Engine)) ||
		!RuntimePaths::CanWritePath(database->ResolveFullPath(observedProfile_));
}

void Engine::RenderFeatureEditSession::Save(const AssetDatabase* database) {

	if (IsReadOnly(database)) {
		SetStatusMessage("Create a Render Passes asset in GameAssets to edit these settings.", true);
		return;
	}
	RenderFeatureProfileService& service = RenderFeatureProfileService::GetInstance();
	service.RebuildRuntime();
	statusError_ = !service.GetRuntime().GetDiagnostic().empty() || !service.Save();
	if (!statusError_) {
		service.ClearDirty();
	}
	statusMessage_ = statusError_ ? "Could not save." : "Saved";
}

void Engine::RenderFeatureEditSession::Reload() {

	statusError_ = !RenderFeatureProfileService::GetInstance().Reload();
	statusMessage_ = statusError_ ? "Could not reload." : "Reloaded";
}

void Engine::RenderFeatureEditSession::SetStatusMessage(const std::string& message, bool error) {

	statusMessage_ = message;
	statusError_ = error;
}

void Engine::RenderFeatureEditSession::SynchronizePreview(const EditorToolContext& context) {

	if (!context.panelContext || !context.panelContext->renderPipeline) {
		return;
	}
	RenderAssetLibrary& library = context.panelContext->renderPipeline->GetRenderAssetLibrary();
	const AssetID assetID = GetProfileID();
	const bool readOnly = assetID && IsReadOnly(context.toolContext.assetDatabase);
	RenderFeatureProfileService& service = RenderFeatureProfileService::GetInstance();
	if (previewAsset_ && (previewAsset_ != assetID || readOnly)) {
		// 切替前の編集を別のCameraへ残さない
		library.DiscardPreviewRenderPasses(previewAsset_);
		previewAsset_ = {};
		previewGeneration_ = 0;
	}
	if (!assetID || readOnly || context.IsPlaying() ||
		(previewAsset_ == assetID && previewGeneration_ == service.GetRuntimeGeneration() &&
			library.HasPreviewRenderPasses(assetID))) {
		return;
	}
	// 未保存値を含む完成した構成を公開する
	const RenderFeatureProfileAsset& profile = service.GetProfile();
	RenderPassesAsset preview{};
	preview.guid = assetID;
	preview.name = profile.name;
	preview.gameView = profile.gameView;
	preview.sceneView = profile.sceneView;
	preview.passes = profile.passes;
	preview.hierarchy = profile.hierarchy;
	library.RegisterPreviewRenderPasses(std::move(preview));
	previewAsset_ = assetID;
	previewGeneration_ = service.GetRuntimeGeneration();
}
