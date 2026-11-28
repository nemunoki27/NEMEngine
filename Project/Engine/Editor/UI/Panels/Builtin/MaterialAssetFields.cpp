#include "MaterialAssetFields.h"
#include <Engine/Editor/UI/Common/DecalMaterialFields.h>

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

namespace {

	Engine::ValueEditResult DrawPassReference(const Engine::EditorPanelContext& context, const char* label,
		Engine::AssetID& id, Engine::AssetType type) {

		const auto* database = context.editorContext->assetDatabase;
		Engine::AssetEditSetting setting{};
		const auto* meta = id ? database->Find(id) : nullptr;
		if (meta && meta->assetPath.starts_with("Engine/Assets/")) {
			setting.resolvedLabel = "エンジン: " + meta->assetPath.substr(meta->assetPath.find_last_of('/') + 1);
		} else if (id && !meta && context.renderPipeline) {
			auto& library = context.renderPipeline->GetRenderAssetLibrary();
			if (type == Engine::AssetType::RenderPipeline) {
				if (const auto* pipeline = library.LoadPipeline(id)) setting.resolvedLabel = "生成済み: " + pipeline->name;
			} else if (const auto* shader = library.LoadShader(id)) {
				setting.resolvedLabel = "生成済み: " + shader->name;
			}
		}
		if (!id && type == Engine::AssetType::Shader) setting.resolvedLabel = "パイプラインの既定";
		return Engine::MyGUI::AssetReferenceField(label, id, database, {type}, setting);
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
		if (!MyGUI::CollapsingHeader("シェーダーパラメータ", true)) return;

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

	[[maybe_unused]] void DrawAdvancedFields(const EditorPanelContext& context, MaterialAsset& draft, ValueEditResult& result,
		const std::unordered_set<std::string>& reflectedNames) {

		ImGui::Spacing();
		if (MyGUI::CollapsingHeader("詳細設定", false)) {
			result.Merge(InspectorDrawerCommon::DrawEnumComboField("ドメイン", draft.domain));

			if (ImGui::Button("標準Mesh設定に戻す", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {

				const AssetID guid = draft.guid;
				draft = CreateDefaultMeshMaterialAsset(draft.name);
				draft.guid = guid;
				result.valueChanged = result.editFinished = true;
			}

			int32_t removeIndex = -1;
			for (int32_t index = 0; index < static_cast<int32_t>(draft.passes.size()); ++index) {

				MaterialPassBinding& pass = draft.passes[index];
				ImGui::PushID(index);
				const std::string_view passLabel = EnumAdapter<MaterialPassKind>::ToStringView(pass.passKind);
				if (ImGui::TreeNodeEx(
						"Pass", ImGuiTreeNodeFlags_DefaultOpen, "%.*s", static_cast<int>(passLabel.size()), passLabel.data())) {

					ValueEditResult passKindResult = InspectorDrawerCommon::DrawEnumComboField("パスの種類", pass.passKind);
					result.Merge(passKindResult);

					result.Merge(DrawPassReference(context, "Pipeline", pass.pipeline, AssetType::RenderPipeline));
					result.Merge(DrawPassReference(context, "Shader Override", pass.shaderOverride, AssetType::Shader));

					ValueEditResult variantResult = InspectorDrawerCommon::DrawEnumComboField("Variant", pass.preferredVariant);
					result.Merge(variantResult);

					if (ImGui::Button("パスを削除", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {

						removeIndex = index;
					}
					ImGui::TreePop();
				}
				ImGui::PopID();
			}
			if (0 <= removeIndex && removeIndex < static_cast<int32_t>(draft.passes.size())) {

				draft.passes.erase(draft.passes.begin() + removeIndex);
				result.valueChanged = result.editFinished = true;
			}
			if (ImGui::Button("パスを追加", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {

				draft.passes.push_back({
					.passKind = MaterialPassKind::Draw,
					.pipeline = {},
					.preferredVariant = PipelineVariantKind::GraphicsMesh,
				});
				result.valueChanged = result.editFinished = true;
			}

			std::string removeKey;
			if (ImGui::BeginMenu("追加パラメータを削除")) {
				for (const auto& record : draft.parameters.GetRecords()) {
					const auto& name = record.namedValue.first;
					if (!reflectedNames.contains(name) && ImGui::MenuItem(name.c_str())) removeKey = name;
				}
				ImGui::EndMenu();
			}
			if (!removeKey.empty()) {

				draft.parameters.erase(removeKey);
				result.valueChanged = result.editFinished = true;
			}

			if (ImGui::Button("ベースカラーを追加", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {

				draft.parameters.Set(MaterialParameterIDs::BaseColor, MaterialParameterNames::BaseColor,
					MaterialParameterSemantic::BaseColor, MaterialParameterValue{.value = Color4::White()});
				result.valueChanged = result.editFinished = true;
			}
			if (ImGui::Button("ベースカラーテクスチャを追加", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {

				draft.parameters.Set(MaterialParameterIDs::BaseColorTexture, MaterialParameterNames::BaseColorTexture,
					MaterialParameterSemantic::BaseColorTexture, MaterialParameterValue{.value = AssetID{}});
				result.valueChanged = result.editFinished = true;
			}
			if (ImGui::Button("Floatを追加", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {

				std::string name = "Float";
				uint32_t suffix = 1;
				while (draft.parameters.contains(name)) {
					name = "Float" + std::to_string(suffix++);
				}
				draft.parameters.Set(name, MaterialParameterValue{.value = 0.0f});
				result.valueChanged = result.editFinished = true;
			}
		}
	}
}
}

Engine::ValueEditResult Engine::MaterialAssetFields::DrawPaintSettings(const EditorPanelContext& context, MaterialAsset& draft) {

	ValueEditResult result{};
	if (draft.domain != MaterialDomain::Surface || draft.renderState.surfaceMode != MaterialSurfaceMode::Opaque ||
		(draft.usage != MaterialUsage::Mesh && draft.usage != MaterialUsage::Generic) ||
		!MyGUI::CollapsingHeader("ペイント設定", false)) return result;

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
	channel("Base Colorを使用", 1);
	channel("Normalを使用", 2);
	channel("Roughnessを使用", 4);
	channel("Metallicを使用", 8);
	channel("AOを使用", 16);
	channel("Emissiveを使用", 32);
	const auto number = [&](const char* label, const char* name, float& value, float min, float max) {
		auto edit = MyGUI::DragFloat(label, value, {.dragSpeed = 0.01f, .minValue = min, .maxValue = max});
		store(edit, name, value);
	};
	number("タイリング", "paintTiling", paint.tiling, 0.001f, 10000.0f);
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
	// DrawAdvancedFields(context, draft, result, reflectedNames);
	return result;
}
