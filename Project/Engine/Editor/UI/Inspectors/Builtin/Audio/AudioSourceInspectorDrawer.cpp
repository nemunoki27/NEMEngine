#include "AudioSourceInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Common/EditorIconButton.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

// c++
#include <filesystem>

//============================================================================
//	AudioSourceInspectorDrawer classMethods
//============================================================================
void Engine::AudioSourceInspectorDrawer::SyncPreviewOwner(ECSWorld* world, const Entity& entity) {

	SerializedComponentInspectorDrawer<AudioSourceComponent>::SyncPreviewOwner(world, entity);
	auto lifetime = world ? world->GetLifetime() : nullptr;
	if (previewWorld_.lock() != lifetime || previewEntity_ != entity ||
		(world && !world->HasComponent<AudioSourceComponent>(entity))) {
		EndPreview();
	}
	previewWorld_ = lifetime;
	previewEntity_ = entity;
}

void Engine::AudioSourceInspectorDrawer::EndPreview() {

	SerializedComponentInspectorDrawer<AudioSourceComponent>::EndPreview();
	preview_.Stop();
}

void Engine::AudioSourceInspectorDrawer::DrawFields(const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	// ドラフトコンポーネントを参照
	auto& draft = GetDraft();
	if (previewClip_ != draft.clip) {
		preview_.Stop();
		previewClip_ = draft.clip;
	}

	//============================================================================
	//	再生対象
	//============================================================================
	{
		DrawField(anyItemActive, [&]() {
			return MyGUI::AssetReferenceField("Clip", draft.clip,
				context.editorContext->assetDatabase, { AssetType::Audio });
			});
	}

	//============================================================================
	//	再生設定
	//============================================================================
	{
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField(Engine::GetInspectorLabel(Engine::InspectorFieldID::PlayOnStart), draft.playOnAwake);
			});
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField(Engine::GetInspectorLabel(Engine::InspectorFieldID::Loop), draft.loop);
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat("Volume", draft.volume,
				{ .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f });
			});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat("Spatial Blend", draft.spatialBlend,
				{ .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f });
		});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat("Pitch", draft.pitch,
				{ .dragSpeed = 0.01f, .minValue = -3.0f, .maxValue = 3.0f });
		});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat("Min Distance", draft.minDistance,
				{ .dragSpeed = 0.1f, .minValue = 0.0001f, .maxValue = 100000.0f });
		});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat("Max Distance", draft.maxDistance,
				{ .dragSpeed = 1.0f, .minValue = draft.minDistance, .maxValue = 100000.0f });
		});
		DrawField(anyItemActive, [&]() {
			return MyGUI::EnumCombo("Falloff", draft.rolloffMode);
		});
	}

	//============================================================================
	//	エディター確認用
	//============================================================================
	if (context.editorContext && context.editorContext->assetDatabase && draft.clip) {

		const AssetDatabase* database = context.editorContext->assetDatabase;
		const std::filesystem::path fullPath = database->ResolveFullPath(draft.clip);
		const ImVec2 buttonSize(MyGUI::CalcEqualItemWidth(2), ImGui::GetFrameHeight());

		if (EditorIconButton::Draw("AudioPlay", EditorIconButton::Playback::Play, "Play Preview", false, buttonSize)) {

			preview_.Play(fullPath, draft.loop, draft.volume, draft.pitch);
		}
		ImGui::SameLine();
		if (EditorIconButton::Draw("AudioStop", EditorIconButton::Playback::Stop, "Stop Preview", false, buttonSize)) {

			preview_.Stop();
		}
		ImGui::Separator();
	}
}
