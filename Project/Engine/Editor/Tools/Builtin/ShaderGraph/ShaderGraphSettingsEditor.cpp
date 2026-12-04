#include "ShaderGraphSettingsEditor.h"

//============================================================================
//	include
//============================================================================
#include "ShaderGraphEditSession.h"
#include "ShaderGraphEnumWidget.h"
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorPresentation.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>

// c++
#include <algorithm>

using Engine::ShaderGraphWidgets::D3D12EnumCombo;

Engine::ShaderGraphSettingsEditor::ShaderGraphSettingsEditor(
	ShaderGraphEditSession& session)
	: editSession_(session) {
}

bool Engine::ShaderGraphSettingsEditor::Draw() {

	// Graphの名前と精度を編集する
	MyGUI::ScopedPropertyLabelWidth labelWidth("ShaderGraphSettings");
	editSession_.MarkDirty(MyGUI::InputText("Name", editSession_.GetDraft().name).valueChanged);
	ImGui::Text("Type: %s", EnumAdapter<ShaderGraphDomain>::ToString(editSession_.GetDraft().domain));
	editSession_.MarkDirty(MyGUI::EnumCombo("Default Precision", editSession_.GetDraft().defaultPrecision).valueChanged);
	if (editSession_.GetDraft().domain != ShaderGraphDomain::Surface) {
		return false;
	}

	bool targetChanged = false;
	ShaderGraphTarget target = editSession_.GetDraft().target;
	if (ShaderGraphWidgets::SurfaceTargetCombo("Render Target", target)) {

		targetChanged = editSession_.ChangeTarget(target);
	}

	if (target == ShaderGraphTarget::Decal) return targetChanged;
	if (IsShaderGraph3DTarget(target) || IsShaderGraphSpriteTarget(target)) {
		const auto& graph = editSession_.GetDraft();
		const auto output = std::ranges::find(graph.nodes, graph.outputNode, &ShaderGraphNode::id);
		auto lighting = output != graph.nodes.end() && output->kind == ShaderGraphNodeKind::UnlitOutput ?
			ShaderGraphLightingModel::Unlit : ShaderGraphLightingModel::Lit;
		if (MyGUI::EnumCombo("Lighting", lighting).valueChanged) {
			targetChanged |= editSession_.ChangeLightingModel(lighting);
		}
	}

	if (UsesShaderGraphSurfaceBlend(editSession_.GetDraft()))
		editSession_.MarkDirty(MyGUI::Checkbox("Allow Material Override", editSession_.GetDraft().renderState.allowMaterialOverride));

	// 描画条件の変更を編集sessionへ通知する
	editSession_.MarkDirty(MyGUI::EnumCombo("Surface", editSession_.GetDraft().surfaceMode).valueChanged);
	if (UsesShaderGraphSurfaceBlend(editSession_.GetDraft())) {
		if (editSession_.GetDraft().surfaceMode == ShaderGraphSurfaceMode::Transparent) {
			editSession_.MarkDirty(ShaderGraphWidgets::DrawSurfaceBlendMode("Blending Mode", editSession_.GetDraft().renderState.blendMode).valueChanged);
		}
	} else {
		editSession_.MarkDirty(MyGUI::EnumCombo(GetInspectorLabel(InspectorFieldID::BlendMode), editSession_.GetDraft().renderState.blendMode).valueChanged);
	}
	editSession_.MarkDirty(D3D12EnumCombo("Fill Mode", editSession_.GetDraft().renderState.fillMode).valueChanged);
	editSession_.MarkDirty(D3D12EnumCombo("Culling", editSession_.GetDraft().renderState.cullMode).valueChanged);
	editSession_.MarkDirty(MyGUI::Checkbox("Counterclockwise Front Face", editSession_.GetDraft().renderState.frontCounterClockwise));
	editSession_.MarkDirty(MyGUI::Checkbox("Depth Clip", editSession_.GetDraft().renderState.depthClipEnable));
	editSession_.MarkDirty(MyGUI::EnumCombo("Depth Write", editSession_.GetDraft().renderState.depthWriteMode).valueChanged);
	editSession_.MarkDirty(MyGUI::Checkbox("Depth Test", editSession_.GetDraft().renderState.depthTest));
	editSession_.MarkDirty(D3D12EnumCombo("Depth Comparison", editSession_.GetDraft().renderState.depthFunc).valueChanged);
	editSession_.MarkDirty(MyGUI::Checkbox("Stencil", editSession_.GetDraft().renderState.stencilEnable));
	editSession_.MarkDirty(MyGUI::Checkbox("Alpha Clipping", editSession_.GetDraft().renderState.alphaClipping));
	if (IsShaderGraph3DTarget(editSession_.GetDraft().target)) {
		editSession_.MarkDirty(MyGUI::Checkbox("Cast Shadows", editSession_.GetDraft().renderState.castShadows));
		editSession_.MarkDirty(MyGUI::Checkbox("Receive Shadows", editSession_.GetDraft().renderState.receiveShadows));
	}
	return targetChanged;
}
