#include "MaterialAssetFields.h"
#include <Engine/Editor/UI/Common/DecalMaterialFields.h>
#include <Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphEnumWidget.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLayout.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLookup.h>
#include <Engine/Core/Rendering/Materials/PaintMaterialAsset.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <algorithm>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace Engine::MaterialAssetFields {

	ValueEditResult DrawSurfaceOptions(MaterialRenderState& state, const MaterialRenderState& defaults, bool readOnly) {

		ValueEditResult result{};
		if (!defaults.allowSurfaceOverride || !state.surfaceOverride) {
			const int32_t queue = state.renderQueue;
			state = defaults;
			state.renderQueue = queue;
		}
		if (!defaults.allowSurfaceOverride || !MyGUI::CollapsingHeader("Surface Settings", true)) return result;
		ImGui::BeginDisabled(readOnly);
		bool overwrite = state.surfaceOverride;
		auto enable = MyGUI::CheckboxField("Override Surface Settings", overwrite);
		if (enable.valueChanged) {
			const int32_t queue = state.renderQueue;
			state = defaults;
			state.renderQueue = queue;
			state.surfaceOverride = overwrite;
			state.raster.inheritMaterial = !overwrite;
		}
		result.Merge(enable);
		ImGui::BeginDisabled(!state.surfaceOverride);
		int transparent = state.surfaceMode == MaterialSurfaceMode::Transparent ? 1 : 0;
		constexpr const char* surfaceTypes[]{"Opaque", "Transparent"};
		if (MyGUI::BeginPropertyRow("Surface Type")) {
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
			const bool changed = ImGui::Combo("##SurfaceType", &transparent, surfaceTypes, 2);
			result.Merge({changed, false, changed});
			MyGUI::EndPropertyRow();
		}
		if (transparent != 0) result.Merge(ShaderGraphWidgets::DrawSurfaceBlendMode("Blending Mode", state.blendMode));
		result.Merge(MyGUI::CheckboxField("Alpha Clipping", state.alphaClipping));
		constexpr std::array cullModes{RendererCullMode::BACK, RendererCullMode::FRONT, RendererCullMode::NONE};
		constexpr const char* faces[]{"Front", "Back", "Both"};
		const auto cullMode = std::ranges::find(cullModes, state.raster.cullMode);
		int face = cullMode == cullModes.end() ? 0 : static_cast<int>(cullMode - cullModes.begin());
		if (MyGUI::BeginPropertyRow("Render Face")) {
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
			const bool changed = ImGui::Combo("##RenderFace", &face, faces, IM_ARRAYSIZE(faces));
			if (changed) state.raster.cullMode = cullModes[face];
			result.Merge({changed, false, changed});
			MyGUI::EndPropertyRow();
		}
		result.Merge(MyGUI::EnumCombo("Depth Write", state.depthWriteMode));
		result.Merge(MyGUI::CheckboxField("Depth Test", state.raster.depthTest));
		if (state.raster.depthTest) result.Merge(MyGUI::EnumCombo("Depth Comparison", state.raster.depthComparison));
		result.Merge(MyGUI::CheckboxField("Cast Shadows", state.castShadows));
		result.Merge(MyGUI::CheckboxField("Receive Shadows", state.receiveShadows));
		if (state.surfaceOverride) {
			state.surfaceMode = transparent ? MaterialSurfaceMode::Transparent :
				(state.alphaClipping ? MaterialSurfaceMode::Masked : MaterialSurfaceMode::Opaque);
			state.phase = transparent ? RenderPhase::Transparent : RenderPhase::Opaque;
			state.raster.depthWrite = ResolveMaterialDepthWrite(state.depthWriteMode, transparent != 0);
		}
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		return result;
	}
}

//============================================================================
//	MaterialAssetFields functions
//============================================================================

namespace Engine::MaterialAssetFields {
namespace {

	void DrawShaderFields(const EditorPanelContext& context, MaterialAsset& draft, ValueEditResult& result,
		std::unordered_set<std::string>& reflectedNames) {

		ImGui::Spacing();
		if (!MyGUI::CollapsingHeader("Shader Parameters", true)) return;

		std::vector<ShaderConstantBufferVariable> fields;
		std::unordered_set<uint64_t> collected;
		std::unordered_set<uint64_t> storedIDs;
		const auto add = [&](ShaderConstantBufferVariable field, bool texture) {
			if (field.parameterID && collected.insert(field.parameterID.value).second) {
				field.isTexture = texture;
				fields.emplace_back(std::move(field));
			}
		};

		ShaderReflectionInfo parameterVisibility;
		if (context.renderPipeline) {

			auto& library = context.renderPipeline->GetRenderAssetLibrary();
			const auto applyVisibility = [&](AssetID shaderID) {
				if (const auto* shader = shaderID ? library.LoadShader(shaderID) : nullptr) {
					ShaderReflectionInfo shaderVisibility;
					ApplyShaderParameterMetadata(shaderVisibility, *shader);
					MergeShaderReflection(parameterVisibility, shaderVisibility);
				}
			};
			std::unordered_set<const ShaderReflectionInfo*> seenReflections;
			for (const MaterialPassBinding& pass : draft.passes) {

				if (const auto* pipeline = pass.pipeline ? library.LoadPipeline(pass.pipeline) : nullptr) {
					for (const auto& variant : pipeline->variants) applyVisibility(variant.shader);
				}
				applyVisibility(pass.shaderOverride);
				if (!pass.pipeline) {
					continue;
				}
				MaterialAsset passMaterial{};
				passMaterial.passes.emplace_back(pass);
				const ShaderReflectionInfo* reflection = context.renderPipeline->FindMaterialDrawReflection(passMaterial);
				if (!reflection && !pass.shaderOverride) {
					reflection = context.renderPipeline->FindPipelineGraphicsReflection(pass.pipeline);
				}
				if (!reflection || seenReflections.count(reflection) != 0) {
					continue;
				}
				seenReflections.insert(reflection);
				const char* bufferName = MaterialParameterCBuffer::kSurface;
				if (draft.usage == MaterialUsage::Particle) bufferName = MaterialParameterCBuffer::kParticle;
				else if (FindStructuredBuffer(*reflection, MaterialParameterCBuffer::kMesh)) bufferName = MaterialParameterCBuffer::kMesh;

				MaterialParameterLayout layout;
				layout.Build(*reflection, bufferName);
				for (const auto& variable : layout.GetVariables()) {
					reflectedNames.insert(variable.name);
					if (variable.used && MaterialParameterEditor::IsExposedParameter(variable)) {
						add(variable, MaterialParameterEditor::IsReflectedTextureParam(variable, *reflection));
					}
				}
				for (const auto& resource : reflection->resources) {
					if (!MaterialParameterEditor::IsMaterialTextureResource(resource)) continue;
					ShaderConstantBufferVariable variable;
					variable.name = MaterialParameterEditor::GetReflectedTextureDisplayName(resource, *reflection);
					reflectedNames.insert(variable.name);
					if (!MaterialParameterEditor::IsExposedTextureResource(resource, *reflection)) continue;
					variable.parameterID = MaterialParameterEditor::GetReflectedTextureParameterID(resource, *reflection);
					variable.semantic = MaterialParameterEditor::GetReflectedTextureSemantic(resource, *reflection);
					add(std::move(variable), true);
				}
			}
		}

		// 未描画の材質も保存値から編集する
		for (const auto& record : draft.parameters.GetRecords()) {
			const auto& [name, value] = record.namedValue;
			if (IsPaintSettingParameter(name) || reflectedNames.contains(name) || collected.contains(record.id.value) ||
				!MaterialParameterEditor::IsExposedParameter(record.id, parameterVisibility)) continue;
			ShaderConstantBufferVariable variable;
			variable.name = name;
			variable.parameterID = record.id;
			variable.semantic = record.semantic == MaterialParameterSemantic::None ? ResolveMaterialParameterSemantic(name) : record.semantic;
			add(std::move(variable), std::holds_alternative<AssetID>(value.value));
			storedIDs.insert(record.id.value);
		}

		// 同順位の項目はMeshのパラメータレイアウトと同じID順にする
		std::ranges::sort(fields, {}, [](const auto& field) { return field.parameterID.value; });
		std::vector<const ShaderConstantBufferVariable*> scalars, textures;
		for (const auto& field : fields) {
			if (!MaterialParameterEditor::IsExposedParameter(field.parameterID, parameterVisibility)) continue;
			(field.isTexture ? textures : scalars).push_back(&field);
		}
		MaterialParameterEditor::SortScalarParametersForDisplay(scalars);
		MaterialParameterEditor::SortTextureParametersForDisplay(textures);

		const auto* database = context.editorContext->assetDatabase;
		for (const auto* field : scalars) {
			if (storedIDs.contains(field->parameterID.value)) {
				result.Merge(MaterialParameterEditor::DrawGraphOverrides(draft.parameters, draft.parameters,
					std::span(&field->parameterID, 1), database));
				continue;
			}
			const auto* stored = MaterialParameterLookup::Find(draft.parameters, field->parameterID, field->semantic, field->name);
			auto value = stored ? *stored : MaterialParameterEditor::DefaultValueForVariable(*field);
			const auto edit = MaterialParameterEditor::DrawValueEdit(*field, value);
			if (edit.valueChanged) draft.parameters.Set(field->parameterID, field->name, field->semantic, value);
			result.Merge(edit);
		}
		AssetEditSetting setting{};
		setting.graphicsCore = context.graphicsCore;
		for (const auto* field : textures) {
			AssetID id{};
			const auto* stored = MaterialParameterLookup::Find(draft.parameters, field->parameterID, field->semantic, field->name);
			if (stored && std::holds_alternative<AssetID>(stored->value)) id = std::get<AssetID>(stored->value);
			const auto menu = MaterialParameterEditor::MakeLabelContextMenu(field->parameterID, field->name);
			const auto edit = MyGUI::AssetReferenceField(field->name.c_str(), id, database,
				{ AssetType::Texture, AssetType::RenderTexture }, setting);
			if (edit.valueChanged) draft.parameters.Set(field->parameterID, field->name, field->semantic, { .value = id });
			result.Merge(edit);
		}
	}

}
}

Engine::ValueEditResult Engine::MaterialAssetFields::DrawPaintSettings(const EditorPanelContext& context, MaterialAsset& draft) {

	ValueEditResult result{};
	if (draft.domain != MaterialDomain::Surface || draft.renderState.surfaceMode != MaterialSurfaceMode::Opaque ||
		(draft.usage != MaterialUsage::Mesh && draft.usage != MaterialUsage::Generic) ||
		!MyGUI::CollapsingHeader("Paint Settings", false)) return result;

	PaintMaterialAsset paint = MakePaintMaterialSample(draft);
	const auto store = [&](ValueEditResult edit, const char* name, const auto& value) {
		result.Merge(edit);
		if (edit.valueChanged) draft.parameters.Set(name, {.value = value});
	};
	const auto channel = [&](const char* label, uint32_t mask) {
		bool enabled = (paint.channels & mask) != 0;
		const auto edit = MyGUI::CheckboxField(label, enabled);
		if (edit.valueChanged) paint.channels = enabled ? paint.channels | mask : paint.channels & ~mask;
		store(edit, "paintChannels", paint.channels);
	};
	channel("Use Base Color", 1);
	channel("Use Normal", 2);
	channel("Use Roughness", 4);
	channel("Use Metallic", 8);
	channel("Use Ambient Occlusion", 16);
	channel("Use Emission", 32);
	const auto number = [&](const char* label, const char* name, float& value, float min, float max) {
		auto edit = MyGUI::DragFloat(label, value, {.dragSpeed = 0.01f, .minValue = min, .maxValue = max});
		store(edit, name, value);
	};
	number("Tiling", "paintTiling", paint.tiling, 0.001f, 10000.0f);
	number("Normal Strength", "paintNormalStrength", paint.normalStrength, 0.0f, 8.0f);
	number("Height", "paintHeight", paint.height, 0.0f, 1.0f);
	auto edit = MyGUI::AssetReferenceField("Height Texture", paint.heightTexture, context.editorContext->assetDatabase, {AssetType::Texture});
	store(edit, "paintHeightTexture", paint.heightTexture);
	return result;
}

Engine::ValueEditResult Engine::MaterialAssetFields::Draw(const EditorPanelContext& context, MaterialAsset& draft) {

	ValueEditResult result{};
	std::unordered_set<std::string> reflectedNames;
	if (draft.domain == MaterialDomain::Decal) {
		result.Merge(DecalMaterialFields::Draw(draft.parameters, draft, context.editorContext->assetDatabase));
	} else {
		DrawShaderFields(context, draft, result, reflectedNames);
	}
	return result;
}

Engine::ValueEditResult Engine::MaterialAssetFields::DrawRenderQueue(MaterialRenderState& state) {

	const auto edit = MyGUI::DragInt("Render Queue", state.renderQueue, {.minValue = -1, .maxValue = 5000});
	if (state.renderQueue != -1 && ResolveMaterialRenderQueue(state) != state.renderQueue) {
		ImGui::TextWrapped("Choose a queue valid for this surface type. Using the shader default.");
	}
	return edit;
}
