#include "MaterialAsset.h"
#include <Engine/Core/Rendering/Decals/DecalGraphProgram.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>

// c++
#include <utility>

//============================================================================
//	MaterialAsset classMethods
//============================================================================
bool Engine::FromJson(const nlohmann::json& data, MaterialAsset& outAsset) {

	if (!data.is_object()) {
		return false;
	}

	MaterialAsset loaded;
	try {
		// Materialの用途と元Graphを読み込む
		loaded.name = data.value("name", "UnnamedMaterial");
		loaded.renderState.renderQueue = data.value("renderQueue", -1);
		loaded.domain = EnumAdapter<MaterialDomain>::FromString(data.value("domain", "Surface"))
			.value_or(MaterialDomain::Surface);
		loaded.usage = EnumAdapter<MaterialUsage>::FromString(data.value("usage", "Generic"))
			.value_or(MaterialUsage::Generic);
		loaded.graphPreservesMeshPosition = data.value("graphPreservesMeshPosition", false);
		loaded.parent = ParseAssetID(data, "parent");
		loaded.shader = ParseAssetReference(data, "shader", nullptr, AssetType::Unknown);
		if (const auto source = data.find("shader"); source != data.end() && source->is_object() &&
			source->value("type", "") == "ShaderGraph") {
			loaded.shaderGraph = std::exchange(loaded.shader, {});
		} else {
			loaded.shaderGraph = ParseAssetID(data, "shaderGraph");
		}
		if (const auto it = data.find("decalGraph"); it != data.end()) {
			auto program = std::make_shared<DecalGraphProgram>();
			if (!ReadDecalGraph(*it, *program)) return false;
			loaded.decalGraph = std::move(program);
		}
		if (const auto it = data.find("paintGraph"); it != data.end()) {
			auto program = std::make_shared<DecalGraphProgram>();
			if (!ReadDecalGraph(*it, *program)) return false;
			loaded.paintGraph = std::move(program);
		}
		// Rendererを上書きする描画設定を読み込む
		if (data.contains("renderState") && data["renderState"].is_object()) {
			const nlohmann::json& renderState = data["renderState"];
			loaded.renderState.overridesRenderer =
				renderState.value("overridesRenderer", false);
			loaded.renderState.phase = RenderPhaseFromString(renderState.value("phase", "Opaque"), RenderPhase::Opaque);
			loaded.renderState.surfaceMode =
				EnumAdapter<MaterialSurfaceMode>::FromString(
					renderState.value("surfaceMode",
						loaded.renderState.phase == RenderPhase::Transparent ?
						"Transparent" : "Opaque")).
				value_or(MaterialSurfaceMode::Opaque);
			loaded.renderState.blendMode = EnumAdapter<BlendMode>::FromString(renderState.value("blendMode", "Normal"))
				.value_or(BlendMode::Normal);
			loaded.renderState.castShadows =
				renderState.value("castShadows", true);
			loaded.renderState.receiveShadows =
				renderState.value("receiveShadows", true);
			loaded.renderState.alphaClipping = renderState.value("alphaClipping", loaded.renderState.surfaceMode == MaterialSurfaceMode::Masked);
			loaded.renderState.depthWriteMode =
				EnumAdapter<MaterialDepthWriteMode>::FromString(renderState.value("depthWriteMode", "Auto"))
					.value_or(MaterialDepthWriteMode::Auto);
			loaded.renderState.allowSurfaceOverride = renderState.value("allowSurfaceOverride", false);
			loaded.renderState.surfaceOverride = renderState.value("surfaceOverride", false);
			if (const auto raster = renderState.find("raster"); raster != renderState.end()) {
				from_json(*raster, loaded.renderState.raster);
			}
		}
		// 使用可能なPassの対応を読み込む
		if (data.contains("passes") && data["passes"].is_array()) {
			for (const auto& passJson : data["passes"]) {

				if (!passJson.is_object()) {
					continue;
				}

				MaterialPassBinding binding{};
				const auto passKind = EnumAdapter<MaterialPassKind>::FromString(passJson.value("passKind", ""));
				if (!passKind || *passKind == MaterialPassKind::Invalid) {
					continue;
				}
				binding.passKind = *passKind;
				binding.target = EnumAdapter<MaterialPassTarget>::FromString(passJson.value("target", "Any"))
					.value_or(MaterialPassTarget::Any);
				binding.pipeline = ParseAssetID(passJson, "pipeline");
				binding.shaderOverride = ParseAssetID(passJson, "shaderOverride");
				binding.preferredVariant = EnumAdapter<PipelineVariantKind>::FromString(passJson.value("preferredVariant",
					"GraphicsVertex")).value_or(PipelineVariantKind::GraphicsVertex);

				if (!binding.pipeline) {
					continue;
				}
				loaded.passes.emplace_back(std::move(binding));
			}
		}

		// 公開パラメータを保存済みのIDで復元する
		if (data.contains("parameters")) {
			ReadMaterialInstance(data["parameters"], loaded.parameters);
		}
		loaded.usesGraphParameters = loaded.shaderGraph || data.contains("perInstanceParameters");
		if (data.contains("perInstanceParameters")) {
			if (!data.at("perInstanceParameters").is_array()) return false;
			for (const auto& entry : data.at("perInstanceParameters")) {
				const auto id = TryParseUUID16Hex(entry.get<std::string>());
				if (!id || !*id) return false;
				loaded.perInstanceParameters.push_back(MaterialParameterID::FromUUID(*id));
			}
		}
		if (loaded.shaderGraph && data.contains("graphOverrides")) {
			for (const auto& entry : data["graphOverrides"]) {
				if (!entry.is_string()) continue;
				const auto id = MaterialParameterID::FromUUID(FromString16Hex(entry.get<std::string>()));
				if (id && loaded.parameters.Find(id)) loaded.graphOverrides.push_back(id);
			}
		}
	} catch (const nlohmann::json::exception&) {
		return false;
	}
	// 全項目の解析後にMaterialを差し替える
	outAsset = std::move(loaded);
	return true;
}

nlohmann::json Engine::ToJson(const MaterialAsset& asset) {

	nlohmann::json data = nlohmann::json::object();

	data["name"] = asset.name;
	if (asset.renderState.renderQueue != -1) data["renderQueue"] = asset.renderState.renderQueue;
	if (asset.graphPreservesMeshPosition && !asset.shaderGraph && !asset.shader) data["graphPreservesMeshPosition"] = true;
	if (asset.parent) {
		data["parent"] = ToAssetReferenceJson(asset.parent);
		data["parameters"] = WriteMaterialInstance(asset.parameters);
		return data;
	}
	if (asset.usesGraphParameters && !asset.shaderGraph && !asset.shader) {
		auto& ids = data["perInstanceParameters"] = nlohmann::json::array();
		for (const auto id : asset.perInstanceParameters) ids.push_back(ToString(UUID{ id.value }));
	}
	if (!asset.shader && !asset.shaderGraph && asset.paintGraph) data["paintGraph"] = WriteDecalGraph(*asset.paintGraph);
	if (!asset.shader && !asset.shaderGraph && asset.decalGraph) data["decalGraph"] = WriteDecalGraph(*asset.decalGraph);
	if (asset.shader || asset.shaderGraph) {
		data["shader"] = asset.shaderGraph ? nlohmann::json{{"guid", ToString(asset.shaderGraph)}, {"type", "ShaderGraph"}} :
			ToAssetReferenceJson(asset.shader);
	} else {
		data["domain"] = EnumAdapter<MaterialDomain>::ToString(asset.domain);
		data["usage"] = EnumAdapter<MaterialUsage>::ToString(asset.usage);
	}
	if (asset.shaderGraph) {
		data["graphOverrides"] = nlohmann::json::array();
		for (const auto id : asset.graphOverrides) {
			data["graphOverrides"].push_back(ToString(UUID{ id.value }));
		}
	}
	if (asset.renderState.overridesRenderer && ((!asset.shader && !asset.shaderGraph) || asset.renderState.surfaceOverride)) {
		data["renderState"] = {
			{ "overridesRenderer", true },
			{ "surfaceMode", EnumAdapter<MaterialSurfaceMode>::ToString(
				asset.renderState.surfaceMode) },
			{ "phase", std::string(ToString(asset.renderState.phase)) },
			{ "blendMode", EnumAdapter<BlendMode>::ToString(
				asset.renderState.blendMode) },
			{ "castShadows", asset.renderState.castShadows },
			{ "receiveShadows", asset.renderState.receiveShadows },
			{ "alphaClipping", asset.renderState.alphaClipping },
			{ "depthWriteMode", EnumAdapter<MaterialDepthWriteMode>::ToString(asset.renderState.depthWriteMode) },
			{ "allowSurfaceOverride", asset.renderState.allowSurfaceOverride },
			{ "surfaceOverride", asset.renderState.surfaceOverride },
		};
		if (asset.renderState.surfaceOverride) to_json(data["renderState"]["raster"], asset.renderState.raster);
	}
	if (!asset.shader && !asset.shaderGraph) {
		data["passes"] = nlohmann::json::array();
		for (const auto& pass : asset.passes) {
			nlohmann::json item = nlohmann::json::object();
			item["passKind"] = EnumAdapter<MaterialPassKind>::ToString(pass.passKind);
			item["pipeline"] = ToAssetReferenceJson(pass.pipeline);
			if (pass.shaderOverride) {
				item["shaderOverride"] = ToAssetReferenceJson(pass.shaderOverride);
			}
			item["preferredVariant"] = EnumAdapter<PipelineVariantKind>::ToString(pass.preferredVariant);
			if (pass.target != MaterialPassTarget::Any) item["target"] = EnumAdapter<MaterialPassTarget>::ToString(pass.target);
			data["passes"].push_back(item);
		}
	}
	data["parameters"] = WriteMaterialInstance(asset.parameters);
	return data;
}

int32_t Engine::ResolveMaterialRenderQueue(const MaterialRenderState& state) {

	const bool transparent = state.surfaceMode == MaterialSurfaceMode::Transparent || state.phase == RenderPhase::Transparent;
	const bool masked = state.surfaceMode == MaterialSurfaceMode::Masked;
	if (0 <= state.renderQueue && state.renderQueue <= 5000 && (2500 < state.renderQueue) == transparent) return state.renderQueue;
	return transparent ? 3000 : (masked ? 2450 : 2000);
}

Engine::MaterialAsset Engine::ComposeMaterialVariant(const MaterialAsset& parent, const MaterialAsset& variant) {

	MaterialAsset resolved = parent;
	resolved.guid = variant.guid;
	resolved.name = variant.name;
	resolved.parent = variant.parent;
	if (variant.renderState.renderQueue != -1) resolved.renderState.renderQueue = variant.renderState.renderQueue;
	for (const auto& entry : variant.parameters.GetRecords()) {
		const auto* previous = resolved.parameters.Find(entry.id);
		if (!previous || previous->value.index() != entry.namedValue.second.value.index()) continue;
		resolved.parameters.Set(entry.id, entry.namedValue.first, entry.semantic, entry.namedValue.second);
	}
	return resolved;
}

Engine::MaterialAsset Engine::CreateDefaultMeshMaterialAsset(std::string_view name) {

	MaterialAsset material{};
	material.name = name.empty() ? "NewMaterial" : std::string(name);
	material.domain = MaterialDomain::Surface;
	material.usage = MaterialUsage::Mesh;
	material.passes = {
		MaterialPassBinding{
			.passKind = MaterialPassKind::ZPrepass,
			.pipeline = BuiltinAssets::Pipelines::DefaultMeshZPrepass,
			.preferredVariant = PipelineVariantKind::GraphicsMesh,
		},
		MaterialPassBinding{
			.passKind = MaterialPassKind::EditorPicking,
			.pipeline = BuiltinAssets::Pipelines::DefaultMeshEditorPicking,
			.preferredVariant = PipelineVariantKind::GraphicsVertex,
		},
		MaterialPassBinding{
			.passKind = MaterialPassKind::Draw,
			.pipeline = BuiltinAssets::Pipelines::DefaultMesh,
			.preferredVariant = PipelineVariantKind::GraphicsMesh,
		},
		MaterialPassBinding{
			.passKind = MaterialPassKind::Masked,
			.pipeline = BuiltinAssets::Pipelines::DefaultMeshMasked,
			.preferredVariant = PipelineVariantKind::GraphicsMesh,
		},
		MaterialPassBinding{
			.passKind = MaterialPassKind::Transparent,
			.pipeline = BuiltinAssets::Pipelines::DefaultMeshTransparent,
			.preferredVariant = PipelineVariantKind::GraphicsMesh,
		},
	};

	material.parameters.Set(MaterialParameterIDs::BaseColor,
		MaterialParameterNames::BaseColor,
		MaterialParameterSemantic::BaseColor,
		MaterialParameterValue{ .value = Color4::White() });
	material.parameters.Set(MaterialParameterIDs::EmissiveColor,
		MaterialParameterNames::EmissiveColor,
		MaterialParameterSemantic::EmissiveColor,
		MaterialParameterValue{ .value = Color4{} });
	material.parameters.Set(MaterialParameterIDs::Metallic,
		MaterialParameterNames::Metallic,
		MaterialParameterSemantic::Metallic,
		MaterialParameterValue{ .value = 0.0f });
	material.parameters.Set(MaterialParameterIDs::Roughness,
		MaterialParameterNames::Roughness,
		MaterialParameterSemantic::Roughness,
		MaterialParameterValue{ .value = 0.5f });
	material.parameters.Set(MaterialParameterIDs::EmissiveIntensity,
		MaterialParameterNames::EmissiveIntensity,
		MaterialParameterSemantic::EmissiveIntensity,
		MaterialParameterValue{ .value = 0.0f });
	material.parameters.Set(MaterialParameterIDs::DisplacementMidpoint,
		MaterialParameterNames::DisplacementMidpoint,
		MaterialParameterSemantic::DisplacementMidpoint,
		MaterialParameterValue{ .value = 0.5f });
	material.parameters.Set(MaterialParameterIDs::DisplacementScale,
		MaterialParameterNames::DisplacementScale,
		MaterialParameterSemantic::DisplacementScale,
		MaterialParameterValue{ .value = 0.0f });

	return material;
}

Engine::MaterialPassBinding* Engine::FindPass(MaterialAsset& asset, MaterialPassKind passKind) {

	for (auto& pass : asset.passes) {
		if (pass.passKind == passKind) {
			return &pass;
		}
	}
	return nullptr;
}

const Engine::MaterialPassBinding* Engine::FindPass(const MaterialAsset& asset, MaterialPassKind passKind) {

	for (const auto& pass : asset.passes) {
		if (pass.passKind == passKind) {
			return &pass;
		}
	}
	return nullptr;
}

const Engine::MaterialPassBinding* Engine::FindPass(const MaterialAsset& asset, MaterialPassKind passKind,
	MaterialPassTarget target) {

	if (target == MaterialPassTarget::Any) return FindPass(asset, passKind);
	const MaterialPassBinding* fallback = nullptr;
	for (const auto& pass : asset.passes) {
		if (pass.passKind != passKind) continue;
		if (pass.target == target) return &pass;
		if (pass.target == MaterialPassTarget::Any && !fallback) fallback = &pass;
	}
	return fallback;
}
