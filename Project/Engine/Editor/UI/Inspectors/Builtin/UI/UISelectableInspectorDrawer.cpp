#include "UISelectableInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/Core/EditorContext.h>

// c++
#include <utility>
#include <Engine/Editor/UI/Inspectors/Common/SimpleAnimationFields.h>

//============================================================================
//	UISelectableInspectorDrawer classMethods
//============================================================================

//============================================================================
//	UISelectableInspectorDrawer internal
//============================================================================

namespace {

	template <class DrawFieldFn>
	void DrawTransitionAnimationFields(DrawFieldFn&& drawField, [[maybe_unused]] const Engine::EditorPanelContext& context,
		Engine::UITransitionStyle& style, bool& anyItemActive) {

		drawField(anyItemActive, [&] { return Engine::InspectorDrawerCommon::DrawCheckboxField("Use Animation", style.animationEnabled); });
		if (!style.animationEnabled) return;
		ImGui::SeparatorText("Color");
		ImGui::PushID("ColorAnimation");
		drawField(anyItemActive, [&] { return Engine::SimpleAnimationFields::DrawSettings(style.colorAnimation, false); });
		ImGui::PopID();
		ImGui::SeparatorText("Scale");
		ImGui::PushID("ScaleAnimation");
		drawField(anyItemActive, [&] { return Engine::SimpleAnimationFields::DrawSettings(style.scaleAnimation, false); });
		ImGui::PopID();
	}

	template <class DrawFieldFn>
	void DrawTransitionTextureFields(DrawFieldFn&& drawField, const Engine::EditorPanelContext& context,
		Engine::UITransitionStyle& style, bool& anyItemActive) {

		drawField(anyItemActive,
			[&]() { return Engine::InspectorDrawerCommon::DrawCheckboxField("Override", style.overrideTexture); });
		if (style.overrideTexture && context.editorContext) {
			drawField(anyItemActive, [&]() {
				return Engine::MyGUI::AssetReferenceField(
					"Texture", style.texture, context.editorContext->assetDatabase, {Engine::AssetType::Texture});
			});
		}
	}

	template <class DrawFieldFn>
	void DrawTransitionSoundFields(DrawFieldFn&& drawField, const Engine::EditorPanelContext& context,
		Engine::UITransitionStyle& style, bool& anyItemActive) {

		if (context.editorContext) {
			drawField(anyItemActive, [&]() {
				return Engine::MyGUI::AssetReferenceField(
					"Audio Clip", style.sound, context.editorContext->assetDatabase, {Engine::AssetType::Audio});
			});
		}
		drawField(anyItemActive, [&]() {
			return Engine::MyGUI::DragFloat(
				"Volume", style.soundVolume, {.dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f});
		});
	}

	template <class DrawFieldFn>
	void DrawTransitionStyleFields(DrawFieldFn&& drawField, const Engine::EditorPanelContext& context,
		Engine::UITransitionStyle& style, bool& anyItemActive) {

		if (ImGui::BeginTabBar("##UITransitionStyleTabs")) {
			if (ImGui::BeginTabItem("Animation")) {
				DrawTransitionAnimationFields(drawField, context, style, anyItemActive);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Texture")) {
				DrawTransitionTextureFields(drawField, context, style, anyItemActive);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Sound")) {
				DrawTransitionSoundFields(drawField, context, style, anyItemActive);
				ImGui::EndTabItem();
			}
			ImGui::EndTabBar();
		}
	}

	template <class DrawFieldFn>
	void DrawTransitionStyle(DrawFieldFn&& drawField, const Engine::EditorPanelContext& context, const char* label,
		Engine::UITransitionStyle& style, bool& anyItemActive) {

		ImGui::Indent();
		if (!Engine::MyGUI::CollapsingHeader(label, false)) {
			ImGui::Unindent();
			return;
		}
		ImGui::PushID(label);
		DrawTransitionStyleFields(drawField, context, style, anyItemActive);
		ImGui::PopID();
		ImGui::Unindent();
	}
}

Engine::UISelectableInspectorDrawer::UISelectableInspectorDrawer()
	: SerializedComponentInspectorDrawer("UI Selectable", "UISelectable") {
}

void Engine::UISelectableInspectorDrawer::DrawFields(const EditorPanelContext& context, [[maybe_unused]] ECSWorld& world,
	[[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();

	DrawField(anyItemActive,
		[&]() { return InspectorDrawerCommon::DrawCheckboxField("Interactable", draft.interactable); });

	auto drawField = [&](bool& active, auto&& function) { DrawField(active, std::forward<decltype(function)>(function)); };
	// 状態ごとの表示と音声を編集する
	DrawTransitionStyle(drawField, context, "Normal", draft.normal, anyItemActive);
	DrawTransitionStyle(drawField, context, "Selection", draft.selected, anyItemActive);
	DrawTransitionStyle(drawField, context, "Submit", draft.submitted, anyItemActive);
	DrawTransitionStyle(drawField, context, "Disabled", draft.disabled, anyItemActive);
}

void Engine::UISelectableInspectorDrawer::ApplyPreview(
	ECSWorld& world, const Entity& entity, const UISelectableComponent& previewComponent) {

	if (!world.IsAlive(entity) || !world.HasComponent<UISelectableComponent>(entity)) {
		return;
	}
	// 実行状態を残して編集値だけを反映する
	ApplyUISelectableAuthoring(previewComponent, world.GetComponent<UISelectableComponent>(entity));
}
