#include "ShineHighlightInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

//============================================================================
//	ShineHighlightInspectorDrawer classMethods
//============================================================================
void Engine::ShineHighlightInspectorDrawer::DrawFields(const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Position", draft.position, { .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f }); });
	DrawField(anyItemActive, [&] { return MyGUI::ColorEdit("Color", draft.color); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Strength", draft.intensity, { .dragSpeed = 0.01f, .minValue = 0.0f }); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Angle", draft.angle, { .dragSpeed = 0.5f }); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Width", draft.width, { .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f }); });
	DrawField(anyItemActive, [&] { return MyGUI::DragFloat("Blur", draft.softness, { .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f }); });
	DrawField(anyItemActive, [&] {
		return MyGUI::AssetReferenceField("Ramp Texture", draft.rampTexture,
			context.editorContext->assetDatabase, { AssetType::Texture });
	});
}
