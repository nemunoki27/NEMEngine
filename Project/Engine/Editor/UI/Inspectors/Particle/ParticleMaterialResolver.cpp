#include "ParticleMaterialResolver.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Utility/EditorDiagnosticText.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Rendering/Particle/Structures/ParticleMaterialCompatibility.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>

// c++
#include <algorithm>
#include <filesystem>

namespace Engine::ParticleMaterialResolver {

	bool IsPaddingName(const std::string& name) {

		return name.find("pad") != std::string::npos || name.find("Pad") != std::string::npos;
	}

	bool IsParticleMaterialAnimatable(const ShaderConstantBufferVariable& var) {

		if (!var.used || var.valueType != D3D_SVT_FLOAT || IsPaddingName(var.name)) {
			return false;
		}
		if (var.name == MaterialParameterNames::BaseColor) {
			return false;
		}
		return true;
	}

	AssetID ResolvePhaseMaterialID(const ParticleSystemSettings& group, const ParticlePhaseSettings& phase) {

		if (phase.material) {
			return phase.material;
		}
		if (group.material) {
			return group.material;
		}
		return group.space == PrimitiveRenderSpace::Screen2D ?
			BuiltinAssets::Materials::DefaultParticle2D : BuiltinAssets::Materials::DefaultParticle;
	}

	AssetID ResolveTrailMaterialID(const ParticleSystemSettings& group) {

		if (group.trail.material) {
			return group.trail.material;
		}
		if (group.material) {
			return group.material;
		}
		return group.space == PrimitiveRenderSpace::Screen2D ?
			BuiltinAssets::Materials::DefaultParticle2D : BuiltinAssets::Materials::DefaultParticle;
	}

	std::optional<MaterialAsset> LoadMaterialAsset(const EditorPanelContext& context, AssetID materialID) {

		AssetDatabase* assetDatabase = context.editorContext->assetDatabase;
		if (!assetDatabase || !materialID) {
			return std::nullopt;
		}
		if (context.renderPipeline) {
			const auto* material = context.renderPipeline->GetRenderAssetLibrary().LoadMaterial(materialID);
			return material ? std::optional<MaterialAsset>(*material) : std::nullopt;
		}
		const std::filesystem::path materialPath = assetDatabase->ResolveFullPath(materialID);
		if (materialPath.empty()) {
			return std::nullopt;
		}
		MaterialAsset material{};
		const nlohmann::json data = JsonAdapter::Load(materialPath, false);
		if (!FromJson(data, material)) {
			return std::nullopt;
		}
		return material;
	}

	const ShaderReflectionInfo* FindParticleMaterialReflection(
		const EditorPanelContext& context, const MaterialAsset& material) {

		if (!context.renderPipeline) {
			return nullptr;
		}
		return context.renderPipeline->FindMaterialDrawReflection(material);
	}

	bool ValidateParticleMaterialSelection(const EditorPanelContext& context,
		AssetID materialID, std::string& outMessage) {

		outMessage.clear();
		if (!materialID) {
			return true;
		}
		const std::optional<MaterialAsset> material = LoadMaterialAsset(context, materialID);
		if (!material) {
			outMessage = "Could not load the material.";
			return false;
		}
		const ParticleMaterialCompatibilityResult compatibility = CheckParticleMaterialCompatibility(
			*material, FindParticleMaterialReflection(context, *material));
		if (compatibility.IsCompatible()) {
			return true;
		}
		if (compatibility.status == ParticleMaterialCompatibilityStatus::PendingReflection &&
			material->usage == MaterialUsage::Particle) {
			return true;
		}
		outMessage = FormatEditorDiagnostic(compatibility.message);
		return false;
	}

	std::vector<ShaderConstantBufferVariable> CollectMaterialParameters(const ShaderReflectionInfo& reflection, bool perInstanceOnly) {

		std::vector<ShaderConstantBufferVariable> variables{};
		if (const ShaderStructuredBufferInfo* buffer =
			FindStructuredBuffer(reflection, "gParticleCustomParameters")) {

			for (const ShaderConstantBufferVariable& var : buffer->variables) {
				if (IsParticleMaterialAnimatable(var) && (!perInstanceOnly || var.perInstance)) {
					variables.emplace_back(var);
				}
			}
		}
		std::sort(variables.begin(), variables.end(),
			[](const ShaderConstantBufferVariable& lhs, const ShaderConstantBufferVariable& rhs) {
				return lhs.name < rhs.name;
			});
		return variables;
	}

	std::vector<ShaderResourceBinding> CollectMaterialTextures(const ShaderReflectionInfo& reflection, bool perInstanceOnly) {

		std::vector<ShaderResourceBinding> textures{};
		for (const ShaderResourceBinding& resource : reflection.resources) {
			if ((!perInstanceOnly || resource.perInstance) && MaterialParameterEditor::IsExposedTextureResource(resource, reflection) &&
				resource.name != MaterialParameterNames::BaseColorTexture) {
				textures.emplace_back(resource);
			}
		}
		std::sort(textures.begin(), textures.end(),
			[](const ShaderResourceBinding& lhs, const ShaderResourceBinding& rhs) {
				return lhs.name < rhs.name;
			});
		return textures;
	}
}
