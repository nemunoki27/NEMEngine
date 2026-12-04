#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLayout.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include "MaterialReflectionCache.h"
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <algorithm>
#include <vector>

namespace Engine {

	//============================================================================
	//	ReflectedMaterialParameterDrawer class
	//	Materialの描画パラメータを編集する
	//============================================================================
	class ReflectedMaterialParameterDrawer {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		ReflectedMaterialParameterDrawer() = default;
		~ReflectedMaterialParameterDrawer() = default;

		// Shaderの数値とTextureを編集する
		template <typename DrawFieldFn>
		void Draw(const EditorPanelContext& context, AssetID materialID, AssetID defaultMaterialID,
			MaterialParameterSet& parameters, DrawFieldFn&& drawField);
		// テクスチャの実効値を取得する
		AssetID ResolveTextureParameter(const EditorPanelContext& context,
			AssetID materialID, AssetID defaultMaterialID,
			const MaterialParameterSet& parameters,
			const std::string& name);
	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- variables ----------------------------------------------------

		// 既定値の読込と描画情報の解決
		MaterialReflectionCache materialReflection_{};

		//--------- functions ----------------------------------------------------

		// マテリアルのDrawパスreflectionを解決する
		const ShaderReflectionInfo* EnsureMaterialReflection(const EditorPanelContext& context,
			AssetID materialID, AssetID defaultMaterialID);
		// 数値の実効値を解決する
		MaterialParameterValue ResolveParamValue(
			const MaterialParameterSet& parameters,
			const ShaderConstantBufferVariable& variable) const;
		// テクスチャ最終値を解決する
		AssetID ResolveTextureValue(
			const MaterialParameterSet& parameters,
			MaterialParameterID parameterID,
			MaterialParameterSemantic semantic,
			std::string_view name) const;
	};
}

//============================================================================
//	ReflectedMaterialParameterDrawer classTemplateMethods
//============================================================================
template <typename DrawFieldFn>
inline void Engine::ReflectedMaterialParameterDrawer::Draw(const EditorPanelContext& context,
	AssetID materialID, AssetID defaultMaterialID,
	MaterialParameterSet& parameters, DrawFieldFn&& drawField) {

	ImGui::SeparatorText("Shader Parameters");

	const ShaderReflectionInfo* reflection = EnsureMaterialReflection(context, materialID, defaultMaterialID);
	if (const auto* exposed = materialReflection_.GetGraphParameters()) {
		drawField([&]() {
			return MaterialParameterEditor::DrawGraphOverrides(parameters, materialReflection_.GetMaterial().parameters,
				*exposed, context.editorContext->assetDatabase);
		});
		return;
	}
	if (!reflection && (materialID ? materialID : defaultMaterialID) == BuiltinAssets::Materials::DefaultBeam) {
		// 停止中も既定マテリアルの編集項目を表示する
		const auto& defaults = materialReflection_.GetMaterial().parameters;
		std::vector<MaterialParameterID> exposed;
		for (const auto& record : defaults.GetRecords()) exposed.push_back(record.id);
		drawField([&]() {
			return MaterialParameterEditor::DrawGraphOverrides(parameters, defaults, exposed, context.editorContext->assetDatabase);
		});
		return;
	}
	if (!reflection) {
		Engine::MyGUI::Text("Could not get material parameters.");
		return;
	}

	// 数値とTextureを分けて表示順を揃える
	bool hasParameter = false;
	MaterialParameterLayout layout{};
	layout.Build(*reflection, materialReflection_.GetMaterial().usage == MaterialUsage::Particle ?
		MaterialParameterCBuffer::kParticle : MaterialParameterCBuffer::kSurface);
	std::vector<const ShaderConstantBufferVariable*> scalarVariables;
	std::vector<const ShaderConstantBufferVariable*> textureVariables;
	if (layout.IsValid()) {

		for (const ShaderConstantBufferVariable& variable : layout.GetVariables()) {

			if (!variable.used ||
				!MaterialParameterEditor::IsExposedParameter(variable)) {
				continue;
			}
			if (MaterialParameterEditor::IsReflectedTextureParam(variable, *reflection)) {
				textureVariables.emplace_back(&variable);
			} else {
				scalarVariables.emplace_back(&variable);
			}
		}
	}
	MaterialParameterEditor::SortScalarParametersForDisplay(scalarVariables);
	MaterialParameterEditor::SortTextureParametersForDisplay(textureVariables);

	// 編集値を確定したときだけ設定へ戻す
	for (const ShaderConstantBufferVariable* variable : scalarVariables) {
		hasParameter = true;
		MaterialParameterValue value = ResolveParamValue(parameters, *variable);
		drawField([&]() {

			ValueEditResult result = MaterialParameterEditor::DrawValueEdit(*variable, value);
			if (result.valueChanged) {
				parameters.Set(variable->parameterID, variable->name, variable->semantic, value);
			}
			return result;
			});
	}

	const auto drawTexture = [&](MaterialParameterID parameterID,
		MaterialParameterSemantic semantic, std::string_view displayName) {

		hasParameter = true;
		AssetID textureID = ResolveTextureValue(parameters, parameterID, semantic, displayName);
		drawField([&]() {

			AssetEditSetting setting{};
			setting.graphicsCore = context.graphicsCore;
			// この欄の右クリック操作を有効にする
			const auto labelContextMenu = MaterialParameterEditor::MakeLabelContextMenu(parameterID, displayName);
			ValueEditResult result = MyGUI::AssetReferenceField(
				displayName.data(), textureID,
				context.editorContext->assetDatabase,
				{ AssetType::Texture, AssetType::RenderTexture }, setting);
			if (result.valueChanged) {
				MaterialParameterValue value{};
				value.value = textureID;
				parameters.Set(parameterID, displayName, semantic, value);
			}
			return result;
			});
		};

	for (const ShaderConstantBufferVariable* variable : textureVariables) {
		drawTexture(variable->parameterID,
			variable->semantic, variable->name);
	}

	// 定数側で編集済みのTextureを重複表示しない
	std::vector<const ShaderResourceBinding*> textures;
	for (const ShaderResourceBinding& resource : reflection->resources) {

		if (!MaterialParameterEditor::IsExposedTextureResource(resource, *reflection)) {
			continue;
		}
		if (const ShaderConstantBufferVariable* variable =
			MaterialParameterEditor::FindReflectedTextureParameter(resource, *reflection)) {
			if (MaterialParameterEditor::IsReflectedTextureParam(*variable, *reflection)) {
				continue;
			}
		}
		textures.emplace_back(&resource);
	}
	std::stable_sort(textures.begin(), textures.end(),
		[](const ShaderResourceBinding* lhs, const ShaderResourceBinding* rhs) {
			return MaterialParameterEditor::GetTextureDisplayRank(
				lhs->semantic, lhs->name) <
				MaterialParameterEditor::GetTextureDisplayRank(rhs->semantic, rhs->name);
		});

	for (const ShaderResourceBinding* resource : textures) {

		const std::string_view displayName =
			MaterialParameterEditor::GetReflectedTextureDisplayName(*resource, *reflection);
		const MaterialParameterID parameterID =
			MaterialParameterEditor::GetReflectedTextureParameterID(*resource, *reflection);
		const MaterialParameterSemantic semantic =
			MaterialParameterEditor::GetReflectedTextureSemantic(*resource, *reflection);
		drawTexture(parameterID, semantic, displayName);
	}

	if (!hasParameter) {
		Engine::MyGUI::Text("No editable shader parameters.");
	}
}
