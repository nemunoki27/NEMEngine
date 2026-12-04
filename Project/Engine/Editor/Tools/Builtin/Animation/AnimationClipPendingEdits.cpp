#include "AnimationClipTool.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

//============================================================================
//	AnimationClipTool pendingMethods
//============================================================================
bool Engine::AnimationClipTool::HasPendingEdits() const {

	return session_.GetClipDirty();
}

void Engine::AnimationClipTool::RequestResolvePendingEdits() {

	openWindow_ = true;
	pendingClose_ = true;
	resolvingClose_ = true;
	closeResult_ = EditorToolCloseResult::None;
}

Engine::EditorToolCloseResult Engine::AnimationClipTool::ConsumePendingEditCloseResult() {

	const auto result = closeResult_;
	closeResult_ = EditorToolCloseResult::None;
	return result;
}

void Engine::AnimationClipTool::EndScenePreview() {

	// 開始したWorldへ戻し、別Worldへ旧値を適用しない
	session_.EndPreviewAndRestore();
}

void Engine::AnimationClipTool::RequestClipSwitch(const EditorToolContext& context, AssetID assetID) {

	if (assetID == session_.GetClipAssetID()) return;
	if (session_.GetClipDirty()) {

		pendingClip_ = assetID;
		return;
	}
	session_.EndPreviewAndRestore();
	session_.GetClipAssetID() = assetID;
	session_.LoadClipFromSelectedAsset(context);
}

void Engine::AnimationClipTool::DrawPendingEdits(const EditorToolContext& context) {

	if (!pendingClose_ && !pendingClip_ && !pendingCreate_ && !pendingImport_) return;
	ImGui::OpenPopup("Unsaved Animation Clip###アニメーションクリップの未保存編集");
	if (!MyGUI::BeginPopupModal("Unsaved Animation Clip###アニメーションクリップの未保存編集", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
	ImGui::TextWrapped("%s", "Save changes?");
	const auto finish = [&]() {

		session_.EndPreviewAndRestore();
		if (pendingCreate_) {
			if (!session_.CreateClip(context, *pendingCreate_)) return;
		} else if (pendingImport_) {
			if (!session_.ImportSettings(context, *pendingImport_)) return;
		} else if (pendingClip_) {

			session_.GetClipAssetID() = *pendingClip_;
			session_.LoadClipFromSelectedAsset(context);
		}
		if (pendingClose_ && !resolvingClose_) openWindow_ = false;
		pendingClip_.reset();
		pendingCreate_.reset();
		pendingImport_.reset();
		pendingClose_ = false;
		if (resolvingClose_) closeResult_ = EditorToolCloseResult::Accepted;
		resolvingClose_ = false;
		ImGui::CloseCurrentPopup();
	};
	if (ImGui::Button("Save")) {

		session_.SaveClipToSelectedAsset(context);
		if (!session_.GetClipDirty() && session_.GetClipErrorText().empty()) finish();
	}
	ImGui::SameLine();
	if (ImGui::Button("Discard")) {

		// 作成と取り込みの失敗時は編集中の値へ戻れるようにする
		if (!pendingCreate_ && !pendingImport_) session_.RevertClipFromSelectedAsset(context);
		finish();
	}
	ImGui::SameLine();
	if (ImGui::Button("Cancel")) {

		pendingClip_.reset();
		pendingCreate_.reset();
		pendingImport_.reset();
		pendingClose_ = false;
		if (resolvingClose_) closeResult_ = EditorToolCloseResult::Cancelled;
		resolvingClose_ = false;
		ImGui::CloseCurrentPopup();
	}
	if (!session_.GetClipErrorText().empty()) ImGui::TextWrapped("%s", session_.GetClipErrorText().c_str());
	ImGui::EndPopup();
}
