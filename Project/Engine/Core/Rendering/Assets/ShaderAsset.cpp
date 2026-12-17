#include "ShaderAsset.h"

//============================================================================
//	include
//============================================================================
#include "MaterialAsset.h"
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>

// c++
#include <algorithm>

//============================================================================
//	ShaderAsset classMethods
//============================================================================
bool Engine::FromJson(const nlohmann::json& data, ShaderAsset& outAsset) {

	if (!data.is_object()) {
		return false;
	}

	outAsset = ShaderAsset{};
	outAsset.name = data.value("name", "UnnamedShader");
	if (const auto definition = data.find("materialDefinition"); definition != data.end()) {
		auto material = std::make_shared<MaterialAsset>();
		if (!FromJson(*definition, *material) || material->shader || material->shaderGraph || material->parent) return false;
		outAsset.materialDefinition = std::move(material);
	}

	if (data.contains("stages") && data["stages"].is_array()) {
		for (const auto& stageJson : data["stages"]) {

			if (!stageJson.is_object()) {
				continue;
			}

			ShaderStageEntry entry{};
			entry.stage = EnumAdapter<ShaderStage>::FromString(stageJson.value("stage", "None")).value_or(ShaderStage::None);
			entry.file = stageJson.value("file", "");
			entry.entry = stageJson.value("entry", "main");
			entry.profile = stageJson.value("profile", "");

			if (entry.stage == ShaderStage::None || entry.file.empty()) {
				continue;
			}
			outAsset.stages.emplace_back(std::move(entry));
		}
	}
	// 色として扱うパラメータ名を読む
	if (data.contains("colorParameters") && data["colorParameters"].is_array()) {
		for (const auto& nameJson : data["colorParameters"]) {
			if (nameJson.is_string()) {
				outAsset.colorParameters.emplace_back(nameJson.get<std::string>());
			}
		}
	}
	if (data.contains("parameters") &&
		data["parameters"].is_array()) {

		for (const nlohmann::json& item :
			data["parameters"]) {

			if (!item.is_object()) {
				continue;
			}
			ShaderParameterMetadata parameter{};
			parameter.shaderName =
				item.value("shaderName", "");
			parameter.displayName =
				item.value(
					"displayName",
					parameter.shaderName);
			const UUID id =
				FromString16Hex(
					item.value("id", ""));
			parameter.id =
				MaterialParameterID::FromUUID(id);
			parameter.semantic =
				EnumAdapter<MaterialParameterSemantic>::
				FromString(
					item.value("semantic", "None")).
				value_or(
					MaterialParameterSemantic::None);
			parameter.isColor =
				item.value("isColor", false);
			parameter.isTexture =
				item.value("isTexture", false);
			parameter.exposed = item.value("exposed", true);
			parameter.perInstance = item.value("perInstance", false);
			parameter.valueType = item.value("valueType", D3D_SVT_VOID);
			parameter.componentCount = item.value("componentCount", 0u);
			if (!parameter.shaderName.empty() &&
				parameter.id) {

				outAsset.parameters.emplace_back(
					std::move(parameter));
			}
		}
	}
	return true;
}

nlohmann::json Engine::ToJson(const ShaderAsset& asset) {

	nlohmann::json data = nlohmann::json::object();

	data["name"] = asset.name;
	if (asset.materialDefinition) data["materialDefinition"] = ToJson(*asset.materialDefinition);
	data["stages"] = nlohmann::json::array();
	for (const auto& stage : asset.stages) {

		nlohmann::json item = nlohmann::json::object();
		item["stage"] = EnumAdapter<ShaderStage>::ToString(stage.stage);
		item["file"] = stage.file;
		item["entry"] = stage.entry;
		item["profile"] = stage.profile;
		data["stages"].push_back(item);
	}
	data["colorParameters"] = asset.colorParameters;
	data["parameters"] = nlohmann::json::array();
	for (const ShaderParameterMetadata& parameter :
		asset.parameters) {

		data["parameters"].push_back({
			{ "shaderName", parameter.shaderName },
			{ "displayName", parameter.displayName },
			{ "id", ToString(UUID{ parameter.id.value }) },
			{ "semantic", EnumAdapter<MaterialParameterSemantic>::ToString(parameter.semantic) },
			{ "isColor", parameter.isColor },
			{ "isTexture", parameter.isTexture },
			{ "exposed", parameter.exposed },
			{ "perInstance", parameter.perInstance },
			{ "valueType", parameter.valueType },
			{ "componentCount", parameter.componentCount },
			});
	}
	return data;
}

const Engine::ShaderStageEntry* Engine::FindShaderStage(const ShaderAsset& asset, ShaderStage stage) {

	for (const auto& entry : asset.stages) {
		if (entry.stage == stage) {
			return &entry;
		}
	}
	return nullptr;
}

const Engine::ShaderStageEntry* Engine::FindShaderExport(
	const ShaderAsset& asset, ShaderStage stage,
	std::string_view entry) {

	for (const ShaderStageEntry& candidate : asset.stages) {
		if (candidate.stage == stage && (candidate.exportAlias.empty() ? candidate.entry : candidate.exportAlias) == entry) {
			return &candidate;
		}
	}
	return nullptr;
}

void Engine::OverlayShaderExports(
	ShaderAsset& target, const ShaderAsset& source) {

	for (const ShaderStageEntry& sourceStage : source.stages) {
		auto found = std::find_if(target.stages.begin(), target.stages.end(),
			[&](const ShaderStageEntry& targetStage) {
				if (targetStage.stage != sourceStage.stage) {
					return false;
				}
				return sourceStage.stage != ShaderStage::Lib ||
					targetStage.entry == sourceStage.entry;
			});
		if (found != target.stages.end()) {
			*found = sourceStage;
		} else {
			target.stages.emplace_back(sourceStage);
		}
	}

	for (const std::string& name : source.colorParameters) {
		if (std::find(target.colorParameters.begin(),
			target.colorParameters.end(), name) ==
			target.colorParameters.end()) {

			target.colorParameters.emplace_back(name);
		}
	}
	for (const ShaderParameterMetadata& parameter : source.parameters) {
		auto found = std::find_if(target.parameters.begin(), target.parameters.end(),
			[&](const ShaderParameterMetadata& targetParameter) {
				return targetParameter.shaderName == parameter.shaderName;
			});
		if (found != target.parameters.end()) {
			*found = parameter;
		} else {
			target.parameters.emplace_back(parameter);
		}
	}
}

void Engine::ApplyShaderParameterMetadata(
	ShaderReflectionInfo& reflection,
	const ShaderAsset& asset) {

	auto applyVariable =
		[&](ShaderConstantBufferVariable& variable) {

		variable.isColor =
			std::find(
				asset.colorParameters.begin(),
				asset.colorParameters.end(),
				variable.name) !=
			asset.colorParameters.end();
		const auto metadata = std::find_if(
			asset.parameters.begin(),
			asset.parameters.end(),
			[&](const ShaderParameterMetadata& parameter) {
				return parameter.shaderName == variable.name ||
					(parameter.id && parameter.id == variable.parameterID);
			});
		if (metadata == asset.parameters.end()) {
			return;
		}

		variable.parameterID = metadata->id;
		variable.semantic = metadata->semantic;
		variable.isColor |= metadata->isColor;
		variable.isTexture |= metadata->isTexture;
		variable.exposed = metadata->exposed;
		variable.perInstance = metadata->perInstance;
		if (!metadata->displayName.empty()) {
			variable.name = metadata->displayName;
		}
	};

	for (ShaderConstantBufferInfo& buffer :
		reflection.constantBuffers) {
		for (ShaderConstantBufferVariable& variable :
			buffer.variables) {

			applyVariable(variable);
		}
	}
	for (ShaderStructuredBufferInfo& buffer :
		reflection.structuredBuffers) {
		for (ShaderConstantBufferVariable& variable :
			buffer.variables) {

			applyVariable(variable);
		}
	}

	// リソース名はRoot Binding検索に使うため変更せずIDとSemanticだけ移す
	for (ShaderResourceBinding& resource :
		reflection.resources) {

		const auto metadata = std::find_if(
			asset.parameters.begin(),
			asset.parameters.end(),
			[&](const ShaderParameterMetadata& parameter) {
				return parameter.shaderName ==
					resource.name;
			});
		if (metadata == asset.parameters.end()) {
			continue;
		}
		resource.parameterID = metadata->id;
		resource.semantic = metadata->semantic;
		resource.exposed = metadata->exposed;
		resource.perInstance = metadata->perInstance;
	}
	for (const auto& parameter : asset.parameters) {
		std::erase(reflection.hiddenParameters, parameter.id);
		if (!parameter.exposed && parameter.id) reflection.hiddenParameters.push_back(parameter.id);
	}
}
