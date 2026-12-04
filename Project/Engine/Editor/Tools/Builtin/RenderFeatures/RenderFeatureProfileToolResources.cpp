#include "RenderFeatureProfileTool.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/PostProcess/PostProcessBindingNames.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureInputSources.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileService.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Pipelines/Stage/ShaderReflection.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>

// c++
#include <algorithm>

#include <imgui.h>

namespace {

	// 出力定義は保持するが、用途が固まるまで追加削除UIを隠す
	constexpr bool kShowOutputCollectionEditing = false;
}

//============================================================================
//	RenderFeatureProfileTool classMethods
//============================================================================
std::string Engine::RenderFeatureProfileTool::MakeReferenceLabel(
	const RenderFeatureProfileAsset& profile,
	const RenderFeatureOutputReference& reference,
	const char* emptyLabel) {

	if (!reference.pass) {
		return emptyLabel;
	}
	const auto found = std::find_if(profile.passes.begin(),
		profile.passes.end(), [&](const RenderFeaturePassSettings& pass) {

			return pass.id == reference.pass;
		});
	const std::string_view passName = found == profile.passes.end() ?
		"(None)" : std::string_view(found->name);
	return std::string(passName) + " / " +
		(reference.output.empty() ? "Color" : reference.output);
}

bool Engine::RenderFeatureProfileTool::DrawOutputReferenceCombo(
	const char* label, const RenderFeatureProfileAsset& profile,
	const RenderFeaturePassSettings& owner,
	RenderFeatureOutputReference& reference, const char* emptyLabel) {

	std::vector<std::string> items{};
	std::vector<RenderFeatureOutputReference> references{};
	for (const RenderFeaturePassSettings& candidate : profile.passes) {

		if (!candidate.enabled || candidate.id == owner.id ||
			GetRenderFeatureAnchorOrder(candidate.anchor) >
				GetRenderFeatureAnchorOrder(owner.anchor)) {

			continue;
		}
		const std::vector<RenderFeatureOutputSettings> outputs =
			candidate.outputs.empty() ?
				std::vector<RenderFeatureOutputSettings>{
					RenderFeatureOutputSettings{} } : candidate.outputs;
		for (const RenderFeatureOutputSettings& output : outputs) {

			items.emplace_back(candidate.name + " / " + output.name);
			references.emplace_back(RenderFeatureOutputReference{
				.pass = candidate.id,
				.output = output.name,
			});
		}
	}

	std::string selected = reference.pass ?
		MakeReferenceLabel(profile, reference, emptyLabel) : std::string{};
	if (!MyGUI::StringCombo(label, selected, items,
		emptyLabel, true).valueChanged) {

		return false;
	}
	if (selected.empty()) {
		reference = {};
		return true;
	}
	const auto found = std::find(items.begin(), items.end(), selected);
	if (found == items.end()) {
		return false;
	}
	reference = references[static_cast<size_t>(found - items.begin())];
	return true;
}

bool Engine::RenderFeatureProfileTool::DrawSamplerSettings(PipelineStaticSamplerSettings& settings) {

	bool changed = false;
	changed |= MyGUI::EnumCombo("Filter", settings.filter).valueChanged;
	changed |= MyGUI::EnumCombo("Address U", settings.addressU).valueChanged;
	changed |= MyGUI::EnumCombo("Address V", settings.addressV).valueChanged;
	changed |= MyGUI::EnumCombo("Address W", settings.addressW).valueChanged;
	changed |= MyGUI::EnumCombo("Comparison Function",
		settings.comparisonFunc).valueChanged;
	changed |= MyGUI::EnumCombo("Border Color", settings.borderColor).valueChanged;
	int32_t anisotropy = static_cast<int32_t>(settings.maxAnisotropy);
	if (MyGUI::DragInt("Anisotropy", anisotropy,
		{ .minValue = 1, .maxValue = 16 }).valueChanged) {

		settings.maxAnisotropy = static_cast<uint32_t>(anisotropy);
		changed = true;
	}
	changed |= MyGUI::DragFloat("Mip LOD Bias",
		settings.mipLODBias).valueChanged;
	changed |= MyGUI::DragFloat("Min LOD", settings.minLOD).valueChanged;
	changed |= MyGUI::DragFloat("Max LOD", settings.maxLOD).valueChanged;
	return changed;
}

void Engine::RenderFeatureProfileTool::DrawOutputs(RenderFeaturePassSettings& pass) {

	if (!MyGUI::CollapsingHeader("Output", false)) {
		return;
	}
	bool changed = false;
	ImGui::Indent();
	for (size_t index = 0; index < pass.outputs.size();) {
		RenderFeatureOutputSettings& output = pass.outputs[index];
		ImGui::PushID(static_cast<int32_t>(index));
		if (MyGUI::CollapsingHeader(output.name.c_str(), false)) {
			MyGUI::ScopedPropertyLabelWidth width("RenderFeatureOutput");
			changed |= MyGUI::InputText("Name", output.name).valueChanged;
			changed |= MyGUI::InputText("Output Resource Name", output.shaderResource).valueChanged;
			changed |= MyGUI::EnumCombo("Format", output.format).valueChanged;
			changed |= MyGUI::DragFloat("Width Scale", output.widthScale,
				{ .minValue = 0.0625f, .maxValue = 4.0f }).valueChanged;
			changed |= MyGUI::DragFloat("Height Scale", output.heightScale,
				{ .minValue = 0.0625f, .maxValue = 4.0f }).valueChanged;
			changed |= MyGUI::Checkbox("Keep History", output.history);
			if (output.history) {
				changed |= MyGUI::InputText("History Input Name",
					output.historyShaderResource).valueChanged;
			}
			bool clear = output.clearColor.has_value();
			if (MyGUI::Checkbox("Clear Before Execution", clear)) {
				output.clearColor = clear ?
					std::optional<Color4>{ Color4::Black() } : std::nullopt;
				changed = true;
			}
			if (output.clearColor.has_value()) {
				Color4 color = *output.clearColor;
				if (MyGUI::ColorEdit("Clear Color", color).valueChanged) {
					output.clearColor = color;
					changed = true;
				}
			}
			if (kShowOutputCollectionEditing &&
				ImGui::Button("Remove Output")) {

				pass.outputs.erase(pass.outputs.begin() + index);
				changed = true;
				ImGui::PopID();
				continue;
			}
		}
		ImGui::PopID();
		++index;
	}
	if (kShowOutputCollectionEditing && ImGui::Button("Add Output")) {
		RenderFeatureOutputSettings output{};
		output.name += std::to_string(pass.outputs.size());
		output.shaderResource += std::to_string(pass.outputs.size());
		pass.outputs.emplace_back(std::move(output));
		changed = true;
	}
	ImGui::Unindent();
	if (changed) {
		editSession_.SetDirty();
	}
}

void Engine::RenderFeatureProfileTool::DrawResources(const EditorToolContext& context, RenderFeaturePassSettings& pass) {

	if (!MyGUI::CollapsingHeader("Resources and Parameters", false)) {
		return;
	}
	RenderFeatureProfileService& service =
		RenderFeatureProfileService::GetInstance();
	RenderPipelineRunner* renderPipeline = context.panelContext ?
		context.panelContext->renderPipeline : nullptr;
	GraphicsCore* graphicsCore = context.panelContext ?
		context.panelContext->graphicsCore : nullptr;
	if (pass.material && renderPipeline && graphicsCore &&
		!service.FindReflectionResources(pass.material, pass.materialPass)) {

		std::vector<ShaderConstantBufferVariable> variables{};
		std::vector<ShaderResourceBinding> resources{};
		std::vector<ShaderResourceBinding> samplers{};
		bool reflected = false;
		if (pass.type == RenderFeaturePassType::Compute) {
			reflected = renderPipeline->TryGetMaterialComputeReflection(
				*graphicsCore, pass.material, pass.materialPass,
				variables, resources, samplers);
		} else if (const ShaderReflectionInfo* reflection =
			renderPipeline->FindMaterialRayTracingReflection(
				*graphicsCore, pass.material)) {

			reflected = true;
			for (const ShaderConstantBufferInfo& buffer :
				reflection->constantBuffers) {

				if (buffer.name == "RayTracingParameters") {
					variables = buffer.variables;
					break;
				}
			}
			for (const ShaderResourceBinding& binding : reflection->resources) {
				(binding.kind == ShaderBindingKind::Sampler ?
					samplers : resources).emplace_back(binding);
			}
		}
		if (reflected) {
			service.CacheReflection(pass.material, pass.materialPass,
				variables, resources, samplers);
		}
	}
	if (ImGui::Button("Reload Shader",
		ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)) &&
		pass.material && renderPipeline) {

		AssetDatabase* assetDatabase = context.panelContext &&
			context.panelContext->editorContext ?
			context.panelContext->editorContext->assetDatabase : nullptr;
		if (assetDatabase) {
			renderPipeline->ReloadMaterialDependencies(
				*assetDatabase, pass.material);
		}
	}

	bool changed = false;
	if (const auto* variables =
		service.FindReflectionVariables(pass.material, pass.materialPass)) {

		const MaterialAsset* material = renderPipeline ?
			renderPipeline->GetRenderAssetLibrary().LoadMaterial(pass.material) :
			nullptr;
		for (const ShaderConstantBufferVariable& variable : *variables) {
			if (!MaterialParameterEditor::IsExposedParameter(variable)) {
				continue;
			}
			MaterialParameterValue value =
				MaterialParameterEditor::DefaultValueForVariable(variable);
			if (const MaterialParameterValue* materialValue = material ?
				material->parameters.Find(variable.parameterID) : nullptr) {

				value = *materialValue;
			}
			if (const MaterialParameterValue* overrideValue =
				pass.parameterOverrides.Find(variable.parameterID)) {

				value = *overrideValue;
			}
			if (MaterialParameterEditor::DrawValueEdit(
				variable, value).valueChanged) {

				pass.parameterOverrides.Set(variable.parameterID,
					variable.name, variable.semantic, value);
				changed = true;
			}
		}
	}

	if (const auto* resources = service.FindReflectionResources(
		pass.material, pass.materialPass)) {
		const RenderFeatureProfileAsset& profile = service.GetProfile();
		for (const ShaderResourceBinding& binding : *resources) {
			if (!binding.exposed || binding.kind != ShaderBindingKind::SRV || binding.name.empty()) {
				continue;
			}
			ImGui::PushID(binding.name.c_str());
			if (binding.name == PostProcessBindingNames::kSourceColor) {
				if (MyGUI::BeginPropertyRow("Input Source")) {
					ImGui::TextUnformatted("Main Input");
					MyGUI::EndPropertyRow();
				}
				ImGui::PopID();
				continue;
			}

			const auto sceneInput = pass.sceneInputs.find(binding.name);
			const bool hasSceneInput = sceneInput != pass.sceneInputs.end();
			const std::string sceneInputValue = hasSceneInput ?
				sceneInput->second : std::string{};
			const auto passInput = pass.passInputs.find(binding.name);
			const bool hasPassInput = passInput != pass.passInputs.end();
			const RenderFeatureOutputReference passInputValue = hasPassInput ?
				passInput->second : RenderFeatureOutputReference{};
			std::string inputPreview = "Texture";
			if (hasSceneInput) {
				inputPreview = sceneInputValue;
			} else if (hasPassInput) {
				inputPreview = MakeReferenceLabel(profile,
					passInputValue, "None");
			}
			if (ImGui::BeginCombo("Input Source", inputPreview.c_str())) {
				if (ImGui::Selectable("Texture",
					!hasSceneInput && !hasPassInput)) {

					pass.sceneInputs.erase(binding.name);
					pass.passInputs.erase(binding.name);
					changed = true;
				}
				for (const char* source : kRenderFeatureInputSources) {
					if (ImGui::Selectable(source,
						hasSceneInput && sceneInputValue == source)) {

						pass.sceneInputs[binding.name] = source;
						pass.passInputs.erase(binding.name);
						changed = true;
					}
				}
				for (const RenderFeaturePassSettings& candidate : profile.passes) {

					if (!candidate.enabled || candidate.id == pass.id ||
						GetRenderFeatureAnchorOrder(candidate.anchor) >
							GetRenderFeatureAnchorOrder(pass.anchor)) {

						continue;
					}
					const std::vector<RenderFeatureOutputSettings> outputs =
						candidate.outputs.empty() ?
							std::vector<RenderFeatureOutputSettings>{
								RenderFeatureOutputSettings{} } : candidate.outputs;
					for (const RenderFeatureOutputSettings& output : outputs) {

						const std::string item = candidate.name + " / " +
							output.name;
						const bool selected = hasPassInput &&
							passInputValue.pass == candidate.id &&
							passInputValue.output == output.name;
						if (ImGui::Selectable(item.c_str(), selected)) {
							pass.passInputs[binding.name] = {
								.pass = candidate.id,
								.output = output.name,
							};
							pass.sceneInputs.erase(binding.name);
							changed = true;
						}
					}
				}
				ImGui::EndCombo();
			}
			const auto textureOverride =
				pass.textureOverrides.find(binding.name);
			AssetID texture = textureOverride == pass.textureOverrides.end() ?
				AssetID{} : textureOverride->second;
			AssetEditSetting setting{};
			if (MyGUI::AssetReferenceField(binding.name.c_str(), texture,
				context.toolContext.assetDatabase,
				{ AssetType::Texture }, setting).valueChanged) {

				if (texture) {
					pass.textureOverrides[binding.name] = texture;
					pass.sceneInputs.erase(binding.name);
					pass.passInputs.erase(binding.name);
				} else {
					pass.textureOverrides.erase(binding.name);
				}
				changed = true;
			}
			ImGui::PopID();
		}
	}
	if (const auto* samplers = service.FindReflectionSamplers(
		pass.material, pass.materialPass)) {
		for (const ShaderResourceBinding& binding : *samplers) {

			if (binding.name.empty()) {
				continue;
			}
			ImGui::PushID(binding.name.c_str());
			if (MyGUI::CollapsingHeader(binding.name.c_str(), false)) {
				const auto found = pass.samplerOverrides.find(binding.name);
				bool overrideSampler = found != pass.samplerOverrides.end();
				if (MyGUI::Checkbox("Override", overrideSampler)) {
					if (overrideSampler) {
						pass.samplerOverrides.emplace(binding.name,
							PipelineStaticSamplerSettings{});
					} else {
						pass.samplerOverrides.erase(binding.name);
					}
					changed = true;
				}
				if (overrideSampler) {
					PipelineStaticSamplerSettings settings =
						pass.samplerOverrides.at(binding.name);
					if (DrawSamplerSettings(settings)) {
						pass.samplerOverrides[binding.name] = settings;
						changed = true;
					}
				}
			}
			ImGui::PopID();
		}
	}
	if (changed) {
		editSession_.SetDirty();
	}
}
