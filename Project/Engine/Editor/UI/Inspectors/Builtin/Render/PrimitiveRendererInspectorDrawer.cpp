#include "PrimitiveRendererInspectorDrawer.h"
#include "PrimitiveMeshShapeFields.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Inspectors/Common/RendererRenderSettingsFields.h>
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Materials/MaterialParameter.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLayout.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Pipelines/Stage/ShaderReflection.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>

// c++
#include <algorithm>
#include <filesystem>
#include <variant>
#include <vector>

//============================================================================
//	PrimitiveRendererInspectorDrawer internal
//============================================================================
namespace {

	// 描画空間に応じた既定マテリアルを返す
	Engine::AssetID EffectiveDefaultMaterial(const Engine::EditorPanelContext& context,
		const Engine::PrimitiveRendererComponent& component) {

		const Engine::DefaultMaterialSlot slot = Engine::IsPrimitiveScreen2D(component) ?
			Engine::DefaultMaterialSlot::Primitive2D : Engine::DefaultMaterialSlot::Primitive;
		return Engine::InspectorDrawerCommon::ResolveDefaultMaterial(context, slot);
	}

}

//============================================================================
//	PrimitiveRendererInspectorDrawer classMethods
//============================================================================
void Engine::PrimitiveRendererInspectorDrawer::DrawFields(const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();

	if (!IsPrimitiveScreen2D(draft)) {
		ImGui::TextUnformatted("3D形状はMesh FilterとMesh Rendererで設定してください");
		return;
	}
	DrawField(anyItemActive, [&]() {
		ValueEditResult result{};
		if (!MyGUI::BeginPropertyRow("形状")) return result;
		const char* const names[] = {"Plane", "Ring"};
		int selected = draft.type == PrimitiveType::Ring ? 1 : 0;
		result.valueChanged = ImGui::Combo("##PrimitiveShape", &selected, names, 2);
		result.editFinished = result.valueChanged;
		result.anyItemActive = ImGui::IsItemActive();
		if (result.valueChanged) draft.type = selected == 1 ? PrimitiveType::Ring : PrimitiveType::Plane;
		MyGUI::EndPropertyRow();
		return result;
	});
	// マテリアル
	{
		DrawField(anyItemActive, [&]() {
			AssetEditSetting setting{};
			setting.defaultAssetID = EffectiveDefaultMaterial(context, draft);
			return MyGUI::AssetReferenceField("マテリアル", draft.material,
				context.editorContext->assetDatabase, { AssetType::Material }, setting);
			});
	}
	PushEditResult(MaterialParameterEditor::DrawReload(draft.materialInstance), anyItemActive);
	PushEditResult(DrawRendererRenderSettingsFields(draft.renderSettings), anyItemActive);
	// 描画パラメータ
	InspectorDrawerCommon::DrawCommonRenderFields(context,
		[&](auto&& f) { DrawField(anyItemActive, std::forward<decltype(f)>(f)); },
		draft.layer, draft.order, draft.blendMode, draft.queue);
	// 影/反射などのフラグ
	{
		const auto drawFlag = [&](const char* label, MeshRenderFlags flag) {
			DrawField(anyItemActive, [&]() {
				bool value = HasMeshRenderFlag(draft.renderFlags, flag);
				ValueEditResult result = InspectorDrawerCommon::DrawCheckboxField(label, value);
				if (result.valueChanged) {
					SetMeshRenderFlag(draft.renderFlags, flag, value);
				}
				return result;
				});
			};
		drawFlag("ライティング", MeshRenderFlags::Lighting);

		DrawField(anyItemActive, [&]() { return InspectorDrawerCommon::DrawCheckboxField("デカールを受ける", draft.receiveDecals); });
		drawFlag("影を落とす", MeshRenderFlags::CastShadow);
		drawFlag("影を受ける", MeshRenderFlags::ReceiveShadow);
		drawFlag("反射に映る", MeshRenderFlags::CastReflection);
		drawFlag("反射を受ける", MeshRenderFlags::ReceiveReflection);
	}

	ImGui::SeparatorText("形状別パラメータ");

	// 形状ごとのパラメータ
	PrimitiveMeshShapeFields::DrawParameters(draft, [&](auto&& field) { DrawField(anyItemActive, field); });

	// マテリアルのPBRパラメータをシェーダーreflection駆動で編集する
	DrawReflectedParameters(context, draft, anyItemActive);
}

void Engine::PrimitiveRendererInspectorDrawer::DrawReflectedParameters(
	const EditorPanelContext& context, PrimitiveRendererComponent& draft, bool& anyItemActive) {

	const ShaderReflectionInfo* reflection = materialReflection_.EnsureReflection(context, draft.material, EffectiveDefaultMaterial(context, draft));
	if (!reflection) {
		return;
	}
	MaterialParameterLayout layout{};
	layout.Build(*reflection, MaterialParameterCBuffer::kSurface);
	if (!layout.IsValid()) {
		return;
	}

	ImGui::SeparatorText("シェーダーパラメータ");

	// ID順のランタイムレイアウトとは分離し、標準PBRの編集順で表示する
	std::vector<const ShaderConstantBufferVariable*> scalarVariables;
	std::vector<const ShaderConstantBufferVariable*> textureVariables;
	for (const ShaderConstantBufferVariable& var : layout.GetVariables()) {

		if (!var.used ||
			!MaterialParameterEditor::IsExposedParameter(var)) {
			continue;
		}
		if (MaterialParameterEditor::IsReflectedTextureParam(
			var, *reflection)) {
			textureVariables.emplace_back(&var);
		} else {
			scalarVariables.emplace_back(&var);
		}
	}
	MaterialParameterEditor::SortScalarParametersForDisplay(
		scalarVariables);
	MaterialParameterEditor::SortTextureParametersForDisplay(
		textureVariables);

	for (const ShaderConstantBufferVariable* var : scalarVariables) {

		MaterialParameterValue value = materialReflection_.ResolveValue(draft.materialInstance, *var);
		const FloatEditSetting floatSetting{};
		DrawField(anyItemActive, [&]() {

			// valueChangedでプレビュー更新、editFinishedでcommitされUndo/dirtyに乗る
			ValueEditResult result = MaterialParameterEditor::DrawValueEdit(*var, value, floatSetting);
			if (result.valueChanged) {
				draft.materialInstance.Set(var->parameterID,
					var->name, var->semantic, value);
			}
			return result;
			});
	}

	const auto drawTexture = [&](MaterialParameterID parameterID,
		MaterialParameterSemantic semantic, std::string_view displayName,
		AssetID textureID) {

		DrawField(anyItemActive, [&]() {

			AssetEditSetting setting{};
			setting.graphicsCore = context.graphicsCore;
			const auto labelContextMenu = MaterialParameterEditor::MakeLabelContextMenu(parameterID, displayName);
			ValueEditResult result = MyGUI::AssetReferenceField(
				displayName.data(), textureID,
				context.editorContext->assetDatabase,
				{ AssetType::Texture, AssetType::RenderTexture }, setting);
			if (result.valueChanged) {
				MaterialParameterValue value{};
				value.value = textureID;
				draft.materialInstance.Set(
					parameterID, displayName, semantic, value);
			}
			return result;
			});
		};

	for (const ShaderConstantBufferVariable* variable : textureVariables) {
		AssetID textureID{};
		const MaterialParameterValue value =
			materialReflection_.ResolveValue(draft.materialInstance, *variable);
		if (const AssetID* resolved =
			std::get_if<AssetID>(&value.value)) {
			textureID = *resolved;
		}
		drawTexture(variable->parameterID, variable->semantic,
			variable->name, textureID);
	}

	// space2のテクスチャSRVをレンダラー個別の上書きとして下にまとめて出す、表示順を整える
	std::vector<const ShaderResourceBinding*> textures;
	for (const ShaderResourceBinding& resource : reflection->resources) {

		if (!MaterialParameterEditor::IsExposedTextureResource(resource, *reflection)) {
			continue;
		}
		if (const ShaderConstantBufferVariable* variable =
			MaterialParameterEditor::FindReflectedTextureParameter(
				resource, *reflection)) {
			if (MaterialParameterEditor::IsReflectedTextureParam(
				*variable, *reflection)) {
				continue;
			}
		}
		textures.push_back(&resource);
	}
	std::stable_sort(textures.begin(), textures.end(),
		[](const ShaderResourceBinding* lhs, const ShaderResourceBinding* rhs) {
			return MaterialParameterEditor::GetTextureDisplayRank(
				lhs->semantic, lhs->name) <
				MaterialParameterEditor::GetTextureDisplayRank(
					rhs->semantic, rhs->name);
		});

	for (const ShaderResourceBinding* resource : textures) {

		const MaterialParameterID parameterID =
			MaterialParameterEditor::GetReflectedTextureParameterID(
				*resource, *reflection);
		const MaterialParameterSemantic semantic =
			MaterialParameterEditor::GetReflectedTextureSemantic(
				*resource, *reflection);
		const std::string_view displayName =
			MaterialParameterEditor::GetReflectedTextureDisplayName(
				*resource, *reflection);
		const auto resolveTexture = [parameterID, semantic, displayName](
			const MaterialParameterSet& parameters) -> AssetID {

			const MaterialParameterValue* parameter =
				parameters.Find(parameterID);
			if (!parameter && semantic != MaterialParameterSemantic::None) {
				parameter = parameters.Find(semantic);
			}
			if (!parameter) {
				parameter = parameters.FindByName(displayName);
			}
			if (parameter) {
				if (const AssetID* textureID =
					std::get_if<AssetID>(&parameter->value)) {
					return *textureID;
				}
			}
			return AssetID{};
			};
		AssetID textureID = resolveTexture(draft.materialInstance);
		if (!textureID) {
			textureID = resolveTexture(materialReflection_.GetMaterial().parameters);
		}
		drawTexture(parameterID, semantic, displayName, textureID);
	}
}
