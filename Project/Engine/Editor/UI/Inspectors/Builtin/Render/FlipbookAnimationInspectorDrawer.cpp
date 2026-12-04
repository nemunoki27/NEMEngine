#include "FlipbookAnimationInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Inspectors/Common/TimeSourceFields.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Foundation/Utility/Flipbook/FlipbookTileLayout.h>

//============================================================================
//	FlipbookAnimationInspectorDrawer classMethods
//============================================================================
void Engine::FlipbookAnimationInspectorDrawer::DrawFields([[maybe_unused]] const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	DrawField(anyItemActive, [&] { return DrawTimeSourceField(context, world, entity, draft.timeSource); });
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField(Engine::GetInspectorLabel(Engine::InspectorFieldID::PlayInEditMode), draft.playInEditMode);
		});

	// 再生設定
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField(Engine::GetInspectorLabel(Engine::InspectorFieldID::Loop), draft.loop);
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat("Loop Interval", draft.loopInterval,
			{ .dragSpeed = 0.01f,.minValue = 0.0f,.maxValue = 600.0f });
		});
	DrawField(anyItemActive, [&]() {
		return InspectorDrawerCommon::DrawCheckboxField("Hide at End", draft.endAnimUnDisplay);
		});

	// アニメーション設定
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragFloat(GetInspectorLabel(InspectorFieldID::Duration), draft.duration, { .dragSpeed = 0.01f,.minValue = 0.001f,.maxValue = 600.0f });
		});
	DrawField(anyItemActive, [&]() {
		return MyGUI::DragInt("Rows", draft.tilesY, { .minValue = 1,.maxValue = 256 });
		});
	NormalizeFlipbookTileLayout(tileColumnDraft_, draft.tilesY);
	// 縦の分割数だけXタイル数を設定する
	for (int32_t index = 0; index < draft.tilesY; ++index) {

		ImGui::PushID(index);
		DrawField(anyItemActive, [&]() {
			ValueEditResult result = MyGUI::DragInt("Columns", tileColumnDraft_[index],
				{ .minValue = 1, .maxValue = 16384 });
			tileColumnDraft_[index] = (std::max)(tileColumnDraft_[index], 1);
			return result;
			});
		ImGui::PopID();
	}
	DrawField(anyItemActive, [&]() {
		return MyGUI::EnumCombo("Easing", draft.easingType);
		});
	const auto* runtime = world.TryGetComponent<FlipbookAnimationRuntimeComponent>(entity);
	MyGUI::TextFloat("Playback Time", runtime ? runtime->elapsed : 0.0f);
	const bool playing = runtime && runtime->playing && draft.enabled && (context.IsPlaying() || draft.playInEditMode);
	MyGUI::Text(GetInspectorLabel(InspectorFieldID::PlaybackState),
		GetInspectorPlaybackState(playing, false, runtime && runtime->animationFinished));
}

void Engine::FlipbookAnimationInspectorDrawer::OnSyncDraftFromWorld(
	ECSWorld& world, const Entity& entity,
	[[maybe_unused]] const FlipbookAnimationComponent& component) {

	// 行ごとのタイル数を編集値へコピー
	const std::span<const int32_t> columns = GetFlipbookTileValues(world, entity);
	tileColumnDraft_.assign(columns.begin(), columns.end());
	if (tileColumnDraft_.empty()) {
		tileColumnDraft_.emplace_back(1);
	}
}

void Engine::FlipbookAnimationInspectorDrawer::SerializeDraft(
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity,
	const FlipbookAnimationComponent& component,
	nlohmann::json& out) const {

	// 再生設定と行ごとのタイル数を保存
	SerializeFlipbookAnimation(component, tileColumnDraft_, out);
}

void Engine::FlipbookAnimationInspectorDrawer::ApplyPreview(
	ECSWorld& world, const Entity& entity,
	const FlipbookAnimationComponent& previewComponent) {

	if (!world.IsAlive(entity) || !world.HasComponent<FlipbookAnimationComponent>(entity)) {
		return;
	}
	// 再生設定とタイル数を表示へ反映
	world.GetComponent<FlipbookAnimationComponent>(entity) = previewComponent;
	SetFlipbookTileColumns(world, entity, tileColumnDraft_);
	world.MarkComponentModified<FlipbookAnimationComponent>(entity);
}
