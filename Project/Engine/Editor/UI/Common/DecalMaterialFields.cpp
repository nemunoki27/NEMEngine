#include "DecalMaterialFields.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Rendering/Decals/DecalGraphProgram.h>

namespace {

	// 変更した値だけを上書き集合へ戻す
	template<typename T, typename Drawer>
	void DrawValue(Engine::MaterialParameterSet& parameters, const Engine::MaterialParameterSet& defaults,
		const char* name, T fallback, Drawer&& drawer, Engine::ValueEditResult& total) {

		const auto id = Engine::MaterialParameterID::FromName(name);
		const auto* parameter = parameters.Find(id);
		if (!parameter) parameter = defaults.Find(id);
		const auto* stored = parameter ? std::get_if<T>(&parameter->value) : nullptr;
		T value = stored ? *stored : fallback;
		const auto menu = Engine::MaterialParameterEditor::MakeLabelContextMenu(id, name);
		const auto result = drawer(value);
		if (result.valueChanged) parameters.Set(name, Engine::MaterialParameterValue{.value = value});
		total.valueChanged |= result.valueChanged;
		total.editFinished |= result.editFinished;
		total.anyItemActive |= result.anyItemActive;
	}
}

Engine::ValueEditResult Engine::DecalMaterialFields::Draw(MaterialParameterSet& parameters,
	const MaterialAsset& material, const AssetDatabase* database) {

	const auto& defaults = material.parameters;
	if (material.decalGraph) {
		return MaterialParameterEditor::DrawGraphOverrides(parameters, defaults, material.decalGraph->exposed, database);
	}

	ValueEditResult result;
	const auto checkbox = [&](const char* name, const char* label, bool fallback) {
		DrawValue(parameters, defaults, name, fallback,
			[&](bool& value) { return InspectorDrawerCommon::DrawCheckboxField(label, value); }, result);
	};
	const auto number = [&](const char* name, const char* label, float fallback, float maximum) {
		DrawValue(parameters, defaults, name, fallback,
			[&](float& value) { return MyGUI::DragFloat(label, value, {.minValue = 0.0f, .maxValue = maximum}); }, result);
	};
	const auto color = [&](const char* name, const char* label) {
		DrawValue(parameters, defaults, name, Color4::White(),
			[&](Color4& value) { return MyGUI::ColorEdit(label, value); }, result);
	};
	const auto texture = [&](const char* name, const char* label) {
		DrawValue(parameters, defaults, name, AssetID{},
			[&](AssetID& value) { return MyGUI::AssetReferenceField(label, value, database, {AssetType::Texture, AssetType::RenderTexture}); }, result);
	};
	// 色TextureのAlphaで全チャンネルの形状を決める
	checkbox("affectColor", "Apply Color", true);
	color("color", "Base Color");
	texture("baseColorTexture", "Base Color Texture");
	number("opacity", "Opacity", 1.0f, 1.0f);
	ImGui::Separator();
	checkbox("affectNormal", "Apply Normals", false);
	texture("normalTexture", "Normal Texture");
	number("normalStrength", "Normal Strength", 1.0f, 8.0f);
	ImGui::Separator();
	checkbox("affectSurface", "Apply Surface Properties", false);
	number("metallic", "Metallic", 0.0f, 1.0f);
	number("roughness", "Roughness", 0.5f, 1.0f);
	texture("metallicRoughnessTexture", "Surface Texture");
	ImGui::Separator();
	checkbox("affectEmission", "Apply Emission", false);
	color("emissiveColor", "Emission Color");
	number("emissiveIntensity", "Emission Intensity", 0.0f, 10000.0f);
	texture("emissiveTexture", "Emission Texture");
	return result;
}
