#include "ReflectedMaterialParameterDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLayout.h>
#include <Engine/Core/Rendering/Materials/PaintMaterialAsset.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLookup.h>

// c++
#include <algorithm>
#include <variant>

//============================================================================
//	ReflectedMaterialParameterDrawer classMethods
//============================================================================
const Engine::ShaderReflectionInfo* Engine::ReflectedMaterialParameterDrawer::EnsureMaterialReflection(
	const EditorPanelContext& context, AssetID materialID, AssetID defaultMaterialID) {

	// 既定値の読込を共通の解決処理へ渡す
	return materialReflection_.EnsureReflection(context, materialID, defaultMaterialID);
}

const Engine::MaterialReflectionCache::OverrideFields& Engine::ReflectedMaterialParameterDrawer::GetOverrideFields(
	const ShaderReflectionInfo* reflection) {

	static const MaterialReflectionCache::OverrideFields empty{};
	auto* cached = materialReflection_.GetOverrideFields();
	if (!cached) return empty;
	auto& fields = *cached;
	if (fields.initialized && fields.reflection == reflection) return fields;

	const auto& material = materialReflection_.GetMaterial();
	fields = {};
	fields.initialized = true;
	fields.reflection = reflection;
	fields.defaults = material.parameters;
	if (!reflection && !material.usesGraphParameters && !fields.defaults.Find(MaterialParameterIDs::BaseColorTexture) &&
		(material.usage == MaterialUsage::Particle || material.usage == MaterialUsage::Sprite ||
			material.usage == MaterialUsage::Text || material.guid == BuiltinAssets::Materials::DefaultPrimitive2D)) {
		fields.defaults.Set(MaterialParameterNames::BaseColorTexture, {.value = AssetID{}});
	}
	if (!material.usesGraphParameters && reflection) {
		// 描画用の定数とTextureのうち、Materialに初期値のない項目を補う
		const char* bufferName = MaterialParameterCBuffer::kSurface;
		if (material.usage == MaterialUsage::Particle) bufferName = MaterialParameterCBuffer::kParticle;
		else if (FindStructuredBuffer(*reflection, MaterialParameterCBuffer::kMesh)) bufferName = MaterialParameterCBuffer::kMesh;
		MaterialParameterLayout layout;
		layout.Build(*reflection, bufferName);
		for (const auto& variable : layout.GetVariables()) {
			if (!variable.used || !variable.parameterID || !MaterialParameterEditor::IsExposedParameter(variable) ||
				fields.defaults.Find(variable.parameterID)) continue;
			const bool texture = MaterialParameterEditor::IsReflectedTextureParam(variable, *reflection);
			fields.defaults.Set(variable.parameterID, variable.name, variable.semantic,
				texture ? MaterialParameterValue{.value = AssetID{}} : MaterialParameterEditor::DefaultValueForVariable(variable));
		}
		for (const auto& resource : reflection->resources) {
			if (!MaterialParameterEditor::IsExposedTextureResource(resource, *reflection)) continue;
			const auto id = MaterialParameterEditor::GetReflectedTextureParameterID(resource, *reflection);
			if (!id || fields.defaults.Find(id)) continue;
			fields.defaults.Set(id, MaterialParameterEditor::GetReflectedTextureDisplayName(resource, *reflection),
				MaterialParameterEditor::GetReflectedTextureSemantic(resource, *reflection), {.value = AssetID{}});
		}
	}

	std::vector<ShaderConstantBufferVariable> variables;
	variables.reserve(fields.defaults.size());
	std::vector<const ShaderConstantBufferVariable*> scalars, textures;
	for (const auto& record : fields.defaults.GetRecords()) {
		if (material.usesGraphParameters) {
			if (std::ranges::find(material.perInstanceParameters, record.id) == material.perInstanceParameters.end()) continue;
		} else if (reflection && !MaterialParameterEditor::IsExposedParameter(record.id, *reflection)) continue;
		const auto& [name, value] = record.namedValue;
		if (IsPaintSettingParameter(name)) continue;
		const auto semantic = !material.usesGraphParameters && record.semantic == MaterialParameterSemantic::None ?
			ResolveMaterialParameterSemantic(name) : record.semantic;
		if (!fields.colorID && semantic == MaterialParameterSemantic::BaseColor &&
			(std::holds_alternative<Color4>(value.value) || std::holds_alternative<Vector4>(value.value))) {
			fields.colorID = record.id;
			continue;
		}
		auto& variable = variables.emplace_back();
		variable.name = name;
		variable.parameterID = record.id;
		variable.semantic = semantic;
		(std::holds_alternative<AssetID>(value.value) ? textures : scalars).push_back(&variable);
	}
	MaterialParameterEditor::SortScalarParametersForDisplay(scalars);
	MaterialParameterEditor::SortTextureParametersForDisplay(textures);
	for (const auto* field : scalars) fields.parameters.push_back(field->parameterID);
	for (const auto* field : textures) fields.parameters.push_back(field->parameterID);
	return fields;
}

Engine::ValueEditResult Engine::ReflectedMaterialParameterDrawer::DrawOverrides(
	const EditorPanelContext& context, AssetID materialID, AssetID defaultMaterialID,
	RendererMaterialOverrides& overrides, const MaterialParameterSet& inherited,
	const RendererMaterialOverrides* parent) {

	const auto* reflection = EnsureMaterialReflection(context, materialID, defaultMaterialID);
	const auto& fields = GetOverrideFields(reflection);
	const bool graph = materialReflection_.GetMaterial().usesGraphParameters;
	const auto colorID = graph ? fields.colorID : MaterialParameterID{};
	ValueEditResult result{};
	ImGui::PushID("RendererOverrides");
	if (graph ? static_cast<bool>(colorID) : defaultMaterialID != BuiltinAssets::Materials::DefaultBeam) {
		Color4 color = Color4::White();
		const auto id = fields.colorID ? fields.colorID : MaterialParameterIDs::BaseColor;
		const auto* value = MaterialParameterLookup::Find(inherited, id,
			MaterialParameterSemantic::BaseColor, MaterialParameterNames::BaseColor);
		if (!value) value = fields.defaults.Find(id);
		if (value) {
			if (const auto* rgba = std::get_if<Color4>(&value->value)) color = *rgba;
			else if (const auto* vector = std::get_if<Vector4>(&value->value)) color = Color4(vector->x, vector->y, vector->z, vector->w);
		}
		if (parent && parent->colorID == colorID) {
			if (parent->colorMode == RendererColorMode::Multiply) color *= parent->color;
			if (parent->colorMode == RendererColorMode::Override) color = parent->color;
		}

		auto mode = overrides.colorID == colorID ? overrides.colorMode : RendererColorMode::Inherit;
		const auto edit = MyGUI::EnumCombo("Color Mode", mode);
		if (edit.valueChanged) {
			overrides.colorMode = mode;
			overrides.colorID = mode == RendererColorMode::Inherit ? MaterialParameterID{} : colorID;
			overrides.color = mode == RendererColorMode::Override ? color : Color4::White();
		}
		result.Merge(edit);
		const bool inherit = mode == RendererColorMode::Inherit;
		ImGui::BeginDisabled(inherit);
		result.Merge(MyGUI::ColorEdit("Color", inherit ? color : overrides.color));
		ImGui::EndDisabled();
	}

	ImGui::Indent();
	if (MyGUI::CollapsingHeader("Material Overrides", false)) {
		if (graph && fields.parameters.empty() && !colorID) {
			ImGui::TextDisabled("No exposed Per Instance parameters.");
		}
		if (context.editorContext) {
			result.Merge(MaterialParameterEditor::DrawGraphOverrides(overrides.parameters, fields.defaults,
				fields.parameters, context.editorContext->assetDatabase, &inherited, parent ? &parent->parameters : nullptr));
		}
		ImGui::BeginDisabled(overrides.empty());
		if (ImGui::Button("Reset All Overrides", ImVec2(-1.0f, 0.0f))) {
			overrides = {};
			result.valueChanged = true;
			result.editFinished = true;
		}
		ImGui::EndDisabled();
	}
	ImGui::Unindent();
	ImGui::PopID();
	return result;
}

Engine::AssetID Engine::ReflectedMaterialParameterDrawer::ResolveTextureParameter(
	const EditorPanelContext& context, AssetID materialID, AssetID defaultMaterialID,
	const MaterialParameterSet& parameters, const MaterialParameterSet& overrides,
	const std::string& name) {

	const ShaderReflectionInfo* reflection =
		EnsureMaterialReflection(context, materialID, defaultMaterialID);
	const auto& fields = GetOverrideFields(reflection);
	const auto requestedSemantic = ResolveMaterialParameterSemantic(name);
	if (!overrides.empty()) {
		for (const auto& field : fields.defaults.GetRecords()) {
			if ((requestedSemantic == MaterialParameterSemantic::None || field.semantic != requestedSemantic) &&
				field.namedValue.first != name) continue;
			if (std::ranges::find(fields.parameters, field.id) == fields.parameters.end()) continue;
			if (const auto* value = overrides.Find(field.id)) {
				if (const auto* texture = std::get_if<AssetID>(&value->value)) return *texture;
			}
		}
	}
	if (!reflection) {
		return ResolveTextureValue(parameters, MaterialParameterID::FromName(name), requestedSemantic, name);
	}

	// IDと用途から対応するTexture入力を探す
	const MaterialParameterID requestedID =
		MaterialParameterID::FromName(name);
	for (const ShaderResourceBinding& resource : reflection->resources) {
		if (!MaterialParameterEditor::IsMaterialTextureResource(resource)) {
			continue;
		}
		const std::string_view displayName =
			MaterialParameterEditor::GetReflectedTextureDisplayName(resource, *reflection);
		const MaterialParameterID parameterID =
			MaterialParameterEditor::GetReflectedTextureParameterID(resource, *reflection);
		const MaterialParameterSemantic semantic =
			MaterialParameterEditor::GetReflectedTextureSemantic(resource, *reflection);
		if (resource.name == name || displayName == name ||
			parameterID == requestedID ||
			(requestedSemantic != MaterialParameterSemantic::None &&
				semantic == requestedSemantic)) {
			return ResolveTextureValue(parameters, parameterID, semantic, displayName);
		}
	}
	return ResolveTextureValue(parameters, requestedID, requestedSemantic, name);
}

Engine::AssetID Engine::ReflectedMaterialParameterDrawer::ResolveTextureValue(
	const MaterialParameterSet& parameters,
	MaterialParameterID parameterID,
	MaterialParameterSemantic semantic,
	std::string_view name) const {

	// 値の有無と空Textureの上書きを区別する
	const MaterialParameterSet& defaults = materialReflection_.GetMaterial().parameters;
	const auto* value = MaterialParameterLookup::Find(parameters, parameterID, semantic, name, &defaults);
	if (!value) value = MaterialParameterLookup::Find(defaults, parameterID, semantic, name);
	const auto* texture = value ? std::get_if<AssetID>(&value->value) : nullptr;
	return texture ? *texture : AssetID{};
}
