#include "UITextButtonInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/World/Components/Rendering/TextRendererComponent.h>

//============================================================================
//	UITextButtonInspectorDrawer classMethods
//============================================================================

Engine::UITextButtonInspectorDrawer::UITextButtonInspectorDrawer()
	: SerializedComponentInspectorDrawer("UI Text Button", "UITextButton") {
}

void Engine::UITextButtonInspectorDrawer::DrawFields(
	[[maybe_unused]] const EditorPanelContext& context, ECSWorld& world, const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	DrawField(anyItemActive, [&]() { return MyGUI::InputText("Action Name", draft.actionName); });
	if (!world.HasComponent<TextRendererComponent>(entity)) {
		Engine::MyGUI::Text("Requires a Text Renderer.");
	}
}
