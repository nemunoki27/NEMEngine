#include "MaterialParameterEditor.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Materials/MaterialParameterLookup.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterDefaults.h>
#include <Engine/Core/Foundation/Math/Math.h>

// c++
#include <algorithm>
#include <array>
#include <type_traits>
#include <unordered_map>

namespace {

	// 整数欄へ渡す値の型とfloatの範囲を確認する
	int32_t ReadIntegerEditValue(const Engine::MaterialParameterValue& value) {

		return std::visit([](const auto& item) -> int32_t {
			using T = std::decay_t<decltype(item)>;
			if constexpr (std::is_same_v<T, int32_t>) { return item; }
			else if constexpr (std::is_same_v<T, uint32_t>) { return static_cast<int32_t>(item); }
			else if constexpr (std::is_same_v<T, float>) {
				int32_t converted = 0;
				Math::TryConvertToInt32(item, converted);
				return converted;
			}
			else if constexpr (std::is_same_v<T, bool>) { return item ? 1 : 0; }
			else { return 0; }
		}, value.value);
	}
}

//============================================================================
//	MaterialParameterEditor classMethods
//============================================================================

namespace Engine::MaterialParameterEditor {

	bool DrawReloadButton(bool hasOverrides) {

		ImGui::BeginDisabled(!hasOverrides);
		const bool pressed = ImGui::Button("Reload Material Values", ImVec2(-1.0f, 0.0f));
		ImGui::EndDisabled();
		return pressed;
	}

	ValueEditResult DrawReload(MaterialParameterSet& parameters) {

		if (!DrawReloadButton(!parameters.empty())) return {};
		parameters.clear();
		return { .valueChanged = true, .editFinished = true };
	}

	void DrawParameterCopyMenu(MaterialParameterID parameterID, std::string_view name) {

		if (ImGui::MenuItem("Copy Buffer Name")) {
			ImGui::SetClipboardText(std::string(name).c_str());
		}
		if (ImGui::MenuItem("Copy Material ID", nullptr, false, static_cast<bool>(parameterID))) {
			ImGui::SetClipboardText(Engine::ToString(UUID{ parameterID.value }).c_str());
		}
	}

	MyGUI::ScopedPropertyLabelContextMenu MakeLabelContextMenu(
		MaterialParameterID parameterID, std::string_view name) {

		return MyGUI::ScopedPropertyLabelContextMenu([parameterID, name]() {
			DrawParameterCopyMenu(parameterID, name);
		});
	}

	size_t GetScalarDisplayRank(
		const ShaderConstantBufferVariable& var) {

		static constexpr std::array kOrder{
			MaterialParameterSemantic::BaseColor,
			MaterialParameterSemantic::EmissiveColor,
			MaterialParameterSemantic::EmissiveIntensity,
			MaterialParameterSemantic::Metallic,
			MaterialParameterSemantic::Roughness,
			MaterialParameterSemantic::AmbientOcclusion,
			MaterialParameterSemantic::Opacity,
			MaterialParameterSemantic::AlphaClip,
			MaterialParameterSemantic::DisplacementMidpoint,
			MaterialParameterSemantic::DisplacementScale,
		};
		for (size_t i = 0; i < kOrder.size(); ++i) {
			if (var.semantic == kOrder[i]) {
				return i;
			}
		}
		return kOrder.size();
	}

	size_t GetTextureDisplayRank(
		MaterialParameterSemantic semantic, std::string_view name) {

		static constexpr std::array kOrder{
			MaterialParameterSemantic::BaseColorTexture,
			MaterialParameterSemantic::NormalTexture,
			MaterialParameterSemantic::MetallicRoughnessTexture,
			MaterialParameterSemantic::RoughnessTexture,
			MaterialParameterSemantic::MetallicTexture,
			MaterialParameterSemantic::EmissiveTexture,
			MaterialParameterSemantic::AmbientOcclusionTexture,
			MaterialParameterSemantic::DisplacementTexture,
		};
		if (semantic == MaterialParameterSemantic::None) {
			semantic = ResolveMaterialParameterSemantic(name);
		}
		for (size_t i = 0; i < kOrder.size(); ++i) {
			if (semantic == kOrder[i]) {
				return i;
			}
		}
		return kOrder.size();
	}

	size_t GetTextureDisplayRank(std::string_view name) {

		return GetTextureDisplayRank(
			MaterialParameterSemantic::None, name);
	}

	void SortScalarParametersForDisplay(
		std::vector<const ShaderConstantBufferVariable*>& variables) {

		std::stable_sort(variables.begin(), variables.end(),
			[](const ShaderConstantBufferVariable* lhs,
				const ShaderConstantBufferVariable* rhs) {
				return GetScalarDisplayRank(*lhs) <
					GetScalarDisplayRank(*rhs);
			});
	}

	void SortTextureParametersForDisplay(
		std::vector<const ShaderConstantBufferVariable*>& variables) {

		std::stable_sort(variables.begin(), variables.end(),
			[](const ShaderConstantBufferVariable* lhs,
				const ShaderConstantBufferVariable* rhs) {
				return GetTextureDisplayRank(lhs->name) <
					GetTextureDisplayRank(rhs->name);
			});
	}

	bool IsInternalPaddingParameter(
		const ShaderConstantBufferVariable& var) {

		size_t nameIndex = 0;
		while (nameIndex < var.name.size() &&
			var.name[nameIndex] == '_') {
			++nameIndex;
		}
		if (var.name.size() - nameIndex < 3) {
			return false;
		}
		const auto toLower = [](char c) {
			return c >= 'A' && c <= 'Z' ?
				static_cast<char>(c + ('a' - 'A')) : c;
			};
		return toLower(var.name[nameIndex]) == 'p' &&
			toLower(var.name[nameIndex + 1]) == 'a' &&
			toLower(var.name[nameIndex + 2]) == 'd';
	}

	bool IsExposedParameter(const ShaderConstantBufferVariable& variable) {

		return variable.exposed && !IsInternalPaddingParameter(variable);
	}

	bool IsExposedParameter(MaterialParameterID id, const ShaderReflectionInfo& reflection) {

		return std::find(reflection.hiddenParameters.begin(), reflection.hiddenParameters.end(), id) == reflection.hiddenParameters.end();
	}

	bool IsExposedTextureResource(const ShaderResourceBinding& resource, const ShaderReflectionInfo& reflection) {

		if (!resource.exposed || !IsMaterialTextureResource(resource) || !IsExposedParameter(resource.parameterID, reflection)) return false;
		const auto* variable = FindReflectedTextureParameter(resource, reflection);
		return !variable || IsExposedParameter(*variable);
	}

	bool IsColorParameter(const ShaderConstantBufferVariable& var) {

		return MaterialParameterDefaults::IsColor(var);
	}

	bool IsMaterialTextureResource(
		const ShaderResourceBinding& resource) {

		return MaterialParameterLookup::IsTextureResource(resource);
	}

	bool IsTextureSemantic(
		MaterialParameterSemantic semantic) {

		return MaterialParameterLookup::IsTextureSemantic(semantic);
	}

	bool IsSameReflectedMaterialParameter(
		const ShaderConstantBufferVariable& variable,
		const ShaderResourceBinding& resource) {

		return MaterialParameterLookup::IsSameParameter(variable, resource);
	}

	const ShaderResourceBinding* FindReflectedTextureResource(
		const ShaderConstantBufferVariable& variable,
		const ShaderReflectionInfo& reflection) {

		for (const ShaderResourceBinding& resource : reflection.resources) {
			if (IsMaterialTextureResource(resource) &&
				IsSameReflectedMaterialParameter(variable, resource)) {
				return &resource;
			}
		}
		return nullptr;
	}

	const ShaderConstantBufferVariable* FindReflectedTextureParameter(
		const ShaderResourceBinding& resource,
		const ShaderReflectionInfo& reflection) {

		for (const ShaderConstantBufferInfo& buffer : reflection.constantBuffers) {
			for (const ShaderConstantBufferVariable& variable : buffer.variables) {
				if (IsSameReflectedMaterialParameter(variable, resource)) {
					return &variable;
				}
			}
		}
		for (const ShaderStructuredBufferInfo& buffer : reflection.structuredBuffers) {
			for (const ShaderConstantBufferVariable& variable : buffer.variables) {
				if (IsSameReflectedMaterialParameter(variable, resource)) {
					return &variable;
				}
			}
		}
		return nullptr;
	}

	bool IsReflectedTextureParam(
		const ShaderConstantBufferVariable& variable,
		const ShaderReflectionInfo& reflection) {

		return MaterialParameterLookup::IsTexture(variable, reflection);
	}

	std::string_view GetReflectedTextureDisplayName(
		const ShaderResourceBinding& resource,
		const ShaderReflectionInfo& reflection) {

		if (const ShaderConstantBufferVariable* variable =
			FindReflectedTextureParameter(resource, reflection)) {
			return variable->name;
		}
		return resource.name;
	}

	MaterialParameterID GetReflectedTextureParameterID(
		const ShaderResourceBinding& resource,
		const ShaderReflectionInfo& reflection) {

		if (resource.parameterID) {
			return resource.parameterID;
		}
		if (const ShaderConstantBufferVariable* variable =
			FindReflectedTextureParameter(resource, reflection)) {
			if (variable->parameterID) {
				return variable->parameterID;
			}
		}
		return MaterialParameterID::FromName(resource.name);
	}

	MaterialParameterSemantic GetReflectedTextureSemantic(
		const ShaderResourceBinding& resource,
		const ShaderReflectionInfo& reflection) {

		if (resource.semantic != MaterialParameterSemantic::None) {
			return resource.semantic;
		}
		if (const ShaderConstantBufferVariable* variable =
			FindReflectedTextureParameter(resource, reflection)) {
			return variable->semantic;
		}
		return ResolveMaterialParameterSemantic(resource.name);
	}

	MaterialParameterValue DefaultValueForVariable(const ShaderConstantBufferVariable& var) {

		return MaterialParameterDefaults::BuildValue(var);
	}

	float ExtractFloatComponent(const MaterialParameterValue& value, int idx) {

		return std::visit([idx](const auto& v) -> float {
			using T = std::decay_t<decltype(v)>;
			if constexpr (std::is_same_v<T, float>) {
				return (idx == 0) ? v : 0.0f;
			} else if constexpr (std::is_same_v<T, Vector2>) {
				return (idx == 0) ? v.x : (idx == 1 ? v.y : 0.0f);
			} else if constexpr (std::is_same_v<T, Vector3>) {
				return (idx == 0) ? v.x : (idx == 1 ? v.y : (idx == 2 ? v.z : 0.0f));
			} else if constexpr (std::is_same_v<T, Vector4>) {
				return (idx == 0) ? v.x : (idx == 1 ? v.y : (idx == 2 ? v.z : (idx == 3 ? v.w : 0.0f)));
			} else if constexpr (std::is_same_v<T, Color4>) {
				return (idx == 0) ? v.r : (idx == 1 ? v.g : (idx == 2 ? v.b : (idx == 3 ? v.a : 0.0f)));
			} else if constexpr (std::is_same_v<T, int32_t> || std::is_same_v<T, uint32_t>) {
				return (idx == 0) ? static_cast<float>(v) : 0.0f;
			} else if constexpr (std::is_same_v<T, bool>) {
				return (idx == 0 && v) ? 1.0f : 0.0f;
			} else {
				return 0.0f;
			}
			}, value.value);
	}

	ValueEditResult DrawValueEdit(const ShaderConstantBufferVariable& var, MaterialParameterValue& value,
		const FloatEditSetting& floatSetting) {

		if (!IsExposedParameter(var)) {
			return ValueEditResult{};
		}
		const char* label = var.name.c_str();
		const auto labelContextMenu = MakeLabelContextMenu(var.parameterID, var.name);
		const bool isColor = IsColorParameter(var);
		const uint32_t componentCount = Engine::GetVariableComponentCount(var);

		if (var.valueType == D3D_SVT_FLOAT) {

			if (componentCount <= 1) {
				float v = ExtractFloatComponent(value, 0);
				ValueEditResult result = MyGUI::DragFloat(label, v, floatSetting);
				if (result.valueChanged) { value.value = v; }
				return result;
			} else if (componentCount == 2) {
				Vector2 v{ ExtractFloatComponent(value, 0), ExtractFloatComponent(value, 1) };
				ValueEditResult result = MyGUI::DragVector2(label, v, floatSetting);
				if (result.valueChanged) { value.value = v; }
				return result;
			} else if (componentCount == 3) {
				if (isColor) {
					Color3 c{ ExtractFloatComponent(value, 0), ExtractFloatComponent(value, 1), ExtractFloatComponent(value, 2) };
					ValueEditResult result = MyGUI::ColorEdit(label, c);
					if (result.valueChanged) { value.value = Vector3{ c.r, c.g, c.b }; }
					return result;
				} else {
					Vector3 v{ ExtractFloatComponent(value, 0), ExtractFloatComponent(value, 1), ExtractFloatComponent(value, 2) };
					ValueEditResult result = MyGUI::DragVector3(label, v, floatSetting);
					if (result.valueChanged) { value.value = v; }
					return result;
				}
			} else {
				if (isColor) {
					Color4 c{ ExtractFloatComponent(value, 0), ExtractFloatComponent(value, 1), ExtractFloatComponent(value, 2), ExtractFloatComponent(value, 3) };
					ValueEditResult result = MyGUI::ColorEdit(label, c);
					if (result.valueChanged) { value.value = c; }
					return result;
				} else {
					Vector4 v{ ExtractFloatComponent(value, 0), ExtractFloatComponent(value, 1), ExtractFloatComponent(value, 2), ExtractFloatComponent(value, 3) };
					ValueEditResult result = MyGUI::DragVector4(label, v, floatSetting);
					if (result.valueChanged) { value.value = v; }
					return result;
				}
			}
		} else if (var.valueType == D3D_SVT_INT) {
			int32_t v = ReadIntegerEditValue(value);
			ValueEditResult result = MyGUI::DragInt(label, v);
			if (result.valueChanged) { value.value = v; }
			return result;
		} else if (var.valueType == D3D_SVT_UINT && !std::holds_alternative<bool>(value.value)) {
			int32_t iv = ReadIntegerEditValue(value);
			ValueEditResult result = MyGUI::DragInt(label, iv);
			if (result.valueChanged) { value.value = static_cast<uint32_t>((std::max)(0, iv)); }
			return result;
		} else if (var.valueType == D3D_SVT_BOOL || var.valueType == D3D_SVT_UINT) {
			bool v = std::visit([](const auto& val) -> bool {
				using T = std::decay_t<decltype(val)>;
				if constexpr (std::is_same_v<T, bool>) return val;
				else if constexpr (std::is_same_v<T, int32_t> || std::is_same_v<T, uint32_t>) return val != 0;
				else if constexpr (std::is_same_v<T, float>) return val != 0.0f;
				else return false;
				}, value.value);
			// Checkboxはトグルが即確定なのでvalueChangedとeditFinishedを同時に立てる
			ValueEditResult result{};
			if (MyGUI::Checkbox(label, v)) {
				value.value = v;
				result.valueChanged = true;
				result.editFinished = true;
			}
			return result;
		}
		return ValueEditResult{};
	}

	ValueEditResult DrawGraphOverrides(MaterialParameterSet& instance, const MaterialParameterSet& defaults,
		std::span<const MaterialParameterID> exposed, const AssetDatabase* database,
		const MaterialParameterSet* inherited, const MaterialParameterSet* parent) {

		ValueEditResult result{};
		const auto records = defaults.GetRecords();
		for (const auto id : exposed) {
			const auto record = std::lower_bound(records.begin(), records.end(), id.value,
				[](const MaterialParameterRecord& entry, uint64_t target) { return entry.id.value < target; });
			if (record == records.end() || record->id != id) continue;

			const auto& [name, defaultValue] = record->namedValue;
			const auto* current = instance.Find(id);
			const bool matches = current && current->value.index() == defaultValue.value.index();
			const auto* source = parent ? parent->Find(id) : nullptr;
			if (!source && inherited) source = MaterialParameterLookup::Find(*inherited, id, record->semantic, name);
			const auto& fallback = source && source->value.index() == defaultValue.value.index() ? *source : defaultValue;
			auto value = matches ? *current : fallback;
			const char* label = name.c_str();
			ImGui::PushID(Engine::ToString(UUID{ id.value }).c_str());
			bool enabled = matches;
			if (inherited) {
				if (ImGui::Checkbox("##Override", &enabled)) {
					if (enabled) instance.Set(id, name, record->semantic, fallback);
					else instance.erase(id);
					value = fallback;
					result.valueChanged = true;
					result.editFinished = true;
				}
				ImGui::SameLine();
				ImGui::BeginDisabled(!enabled);
			}
			const auto labelContextMenu = MakeLabelContextMenu(id, name);
			const ValueEditResult edit = std::visit([&](auto& item) -> ValueEditResult {
				using T = std::decay_t<decltype(item)>;
				if constexpr (std::is_same_v<T, float>) return MyGUI::DragFloat(label, item);
				else if constexpr (std::is_same_v<T, Vector2>) return MyGUI::DragVector2(label, item);
				else if constexpr (std::is_same_v<T, Vector3>) return MyGUI::DragVector3(label, item);
				else if constexpr (std::is_same_v<T, Vector4>) return MyGUI::DragVector4(label, item);
				else if constexpr (std::is_same_v<T, Color4>) return MyGUI::ColorEdit(label, item);
				else if constexpr (std::is_same_v<T, AssetID>) {
					return MyGUI::AssetReferenceField(label, item, database, { AssetType::Texture, AssetType::RenderTexture });
				} else if constexpr (std::is_same_v<T, bool>) return MyGUI::CheckboxField(label, item);
				else if constexpr (std::is_same_v<T, int32_t>) return MyGUI::DragInt(label, item);
				else if constexpr (std::is_same_v<T, uint32_t>) {
					if (!MyGUI::BeginPropertyRow(label)) return {};
					ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
					const bool changed = ImGui::InputScalar("##Value", ImGuiDataType_U32, &item);
					ValueEditResult integerEdit{ changed, ImGui::IsItemActive(), ImGui::IsItemDeactivatedAfterEdit() };
					MyGUI::EndPropertyRow();
					return integerEdit;
				}
				}, value.value);
			if (inherited) ImGui::EndDisabled();
			ImGui::PopID();
			if (!inherited || enabled) {
				if (edit.valueChanged) instance.Set(id, name, record->semantic, value);
				result.Merge(edit);
			}
		}
		return result;
	}

}
