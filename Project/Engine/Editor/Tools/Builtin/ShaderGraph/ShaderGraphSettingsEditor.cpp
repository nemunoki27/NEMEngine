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
	editSession_.MarkDirty(MyGUI::InputText("名前", editSession_.GetDraft().name).valueChanged);
	ImGui::Text("種類: %s", EnumAdapter<ShaderGraphDomain>::ToString(editSession_.GetDraft().domain));
	editSession_.MarkDirty(MyGUI::EnumCombo("既定精度", editSession_.GetDraft().defaultPrecision).valueChanged);
	if (editSession_.GetDraft().domain != ShaderGraphDomain::Surface) {
		return false;
	}

	bool targetChanged = false;
	ShaderGraphTarget target = editSession_.GetDraft().target;
	if (ShaderGraphWidgets::SurfaceTargetCombo("描画対象", target)) {

		targetChanged = editSession_.ChangeTarget(target);
	}

	if (target == ShaderGraphTarget::Decal) return targetChanged;
	if (IsShaderGraph3DTarget(target) || IsShaderGraphSpriteTarget(target)) {
		const auto& graph = editSession_.GetDraft();
		const auto output = std::ranges::find(graph.nodes, graph.outputNode, &ShaderGraphNode::id);
		auto lighting = output != graph.nodes.end() && output->kind == ShaderGraphNodeKind::UnlitOutput ?
			ShaderGraphLightingModel::Unlit : ShaderGraphLightingModel::Lit;
		if (MyGUI::EnumCombo("ライティング", lighting).valueChanged) {
			targetChanged |= editSession_.ChangeLightingModel(lighting);
		}
	}

	if (UsesShaderGraphSurfaceBlend(editSession_.GetDraft()))
		editSession_.MarkDirty(MyGUI::Checkbox("Allow Material Override", editSession_.GetDraft().renderState.allowMaterialOverride));

	// 描画条件の変更を編集sessionへ通知する
	editSession_.MarkDirty(MyGUI::EnumCombo("サーフェス", editSession_.GetDraft().surfaceMode).valueChanged);
	if (UsesShaderGraphSurfaceBlend(editSession_.GetDraft())) {
		if (editSession_.GetDraft().surfaceMode == ShaderGraphSurfaceMode::Transparent) {
			editSession_.MarkDirty(ShaderGraphWidgets::DrawSurfaceBlendMode("Blending Mode", editSession_.GetDraft().renderState.blendMode).valueChanged);
		}
	} else {
		editSession_.MarkDirty(MyGUI::EnumCombo(GetInspectorLabel(InspectorFieldID::BlendMode), editSession_.GetDraft().renderState.blendMode).valueChanged);
	}
	editSession_.MarkDirty(D3D12EnumCombo("塗りモード", editSession_.GetDraft().renderState.fillMode).valueChanged);
	editSession_.MarkDirty(D3D12EnumCombo("カリング", editSession_.GetDraft().renderState.cullMode).valueChanged);
	editSession_.MarkDirty(MyGUI::Checkbox("前面反時計回り", editSession_.GetDraft().renderState.frontCounterClockwise));
	editSession_.MarkDirty(MyGUI::Checkbox("深度クリップ", editSession_.GetDraft().renderState.depthClipEnable));
	editSession_.MarkDirty(MyGUI::EnumCombo("Depth Write", editSession_.GetDraft().renderState.depthWriteMode).valueChanged);
	editSession_.MarkDirty(MyGUI::Checkbox("深度テスト", editSession_.GetDraft().renderState.depthTest));
	editSession_.MarkDirty(D3D12EnumCombo("深度比較", editSession_.GetDraft().renderState.depthFunc).valueChanged);
	editSession_.MarkDirty(MyGUI::Checkbox("ステンシル", editSession_.GetDraft().renderState.stencilEnable));
	editSession_.MarkDirty(MyGUI::Checkbox("アルファクリップ", editSession_.GetDraft().renderState.alphaClipping));
	if (IsShaderGraph3DTarget(editSession_.GetDraft().target)) {
		editSession_.MarkDirty(MyGUI::Checkbox("影を落とす", editSession_.GetDraft().renderState.castShadows));
		editSession_.MarkDirty(MyGUI::Checkbox("影を受ける", editSession_.GetDraft().renderState.receiveShadows));
	}
	return targetChanged;
}
