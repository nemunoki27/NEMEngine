#include "UIImageButtonInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/World/Components/Rendering/SpriteRendererComponent.h>

//============================================================================
//	UIImageButtonInspectorDrawer classMethods
//============================================================================

Engine::UIImageButtonInspectorDrawer::UIImageButtonInspectorDrawer()
	: SerializedComponentInspectorDrawer("UI Image Button", "UIImageButton") {
}

void Engine::UIImageButtonInspectorDrawer::DrawFields(
	[[maybe_unused]] const EditorPanelContext& context, ECSWorld& world, const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	DrawField(anyItemActive, [&]() { return MyGUI::InputText("Action Name", draft.actionName); });
	if (!world.HasComponent<SpriteRendererComponent>(entity)) {
		Engine::MyGUI::Text("Requires a Sprite Renderer.");
	}
}
