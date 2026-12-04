#include "ShaderGraphToolbar.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Utility/EditorDiagnosticText.h>
#include "ShaderGraphEditSession.h"
#include "ShaderGraphEnumWidget.h"
#include <Engine/Editor/Tools/Core/EditorToolContext.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

void Engine::ShaderGraphToolbar::Draw(
	const EditorToolContext& context, ShaderGraphEditSession& session, IShaderGraphToolbarActions& actions) {

	AssetDatabase* assetDatabase = context.toolContext.assetDatabase;
	if (MyGUI::CollapsingHeader("Graph Actions", true)) {

		MyGUI::ScopedPropertyLabelWidth labelWidth("ShaderGraphToolbar");
		AssetID selected = session.GetAssetID();
		if (MyGUI::AssetReferenceField("Graph", selected, assetDatabase, {AssetType::ShaderGraph}).valueChanged) {

			actions.RequestGraphSwitch(context, selected);
		}

		AssetID importSource{};
		AssetEditSetting importSetting{};
		importSetting.allowDelete = false;
		ImGui::BeginDisabled(!session.IsLoaded());
		if (MyGUI::AssetReferenceField(
				"Import Settings", importSource, assetDatabase, {AssetType::Material, AssetType::ShaderGraph}, importSetting)
				.valueChanged) {
			actions.ImportGraphSettings(context, importSource);
		}
		ImGui::EndDisabled();

		MyGUI::EnumCombo("Creation Type", creation_.domain);
		if (creation_.domain == ShaderGraphDomain::Surface) {
			ShaderGraphWidgets::SurfaceTargetCombo("Target", creation_.target);
			if (IsShaderGraph3DTarget(creation_.target) || IsShaderGraphSpriteTarget(creation_.target)) MyGUI::EnumCombo("Lighting", creation_.lighting);
		}
	}
	const float buttonWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2.0f) / 3.0f;
	if (ImGui::Button("Create New", ImVec2(buttonWidth, 0.0f))) {
		creationDialog_.Open();
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(!session.IsLoaded());
	if (ImGui::Button("Save", ImVec2(buttonWidth, 0.0f))) {
		actions.SaveGraph(context);
	}
	ImGui::SameLine();
	if (ImGui::Button("Save and Compile", ImVec2(buttonWidth, 0.0f))) {

		actions.SaveAndCompile(context);
	}
	ImGui::EndDisabled();
	creationDialog_.Draw("Create Shader Graph###シェーダーグラフを作成", ProjectAssetFileKind::ShaderGraph,
		[&](const std::string& path, std::string& diagnostic) {
			creation_.path = path;
			const bool success = actions.RequestGraphCreation(context);
			diagnostic = session.GetStatusMessage();
			return success;
		});

	if (!session.GetStatusMessage().empty()) {
		ImGui::TextUnformatted(FormatEditorDiagnostic(session.GetStatusMessage()).c_str());
	}
}
