#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphAsset.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <array>
#include <cfloat>
#include <utility>

namespace Engine::ShaderGraphWidgets {

	// DirectXの列挙名から型の接頭辞を除いて表示する
	template <typename T>
	Engine::ValueEditResult D3D12EnumCombo(const char* label, T& currentValue) {

		return Engine::MyGUI::EnumCombo(label, currentValue);
	}
	inline ValueEditResult DrawSurfaceBlendMode(const char* label, BlendMode& mode) {

		constexpr std::array modes{BlendMode::Normal, BlendMode::Premultiplied, BlendMode::Add, BlendMode::Multiply};
		constexpr const char* names[]{"Alpha", "Premultiply", "Additive", "Multiply"};
		int index = 0;
		for (int current = 0; current < IM_ARRAYSIZE(names); ++current) {
			if (modes[current] == mode) { index = current; break; }
		}
		if (!MyGUI::BeginPropertyRow(label)) return {};
		ImGui::SetNextItemWidth(-FLT_MIN);
		const bool changed = ImGui::Combo("##SurfaceBlendMode", &index, names, IM_ARRAYSIZE(names));
		if (changed) mode = modes[index];
		MyGUI::EndPropertyRow();
		return { .valueChanged = changed, .editFinished = changed };
	}

	// 共通マテリアルの描画対象を選ぶ
	inline bool SurfaceTargetCombo(const char* label, ShaderGraphTarget& target) {

		using Target = ShaderGraphTarget;
		static constexpr std::array options{
			std::pair{ Target::Mesh, "3D" },
			std::pair{ Target::Sprite, "2D" },
			std::pair{ Target::Text, "Text" },
			std::pair{ Target::Particle, "Particle" },
			std::pair{ Target::Trail, "Trail / Beam" },
			std::pair{ Target::Decal, "Decal" },
		};
		const auto selection = target == Target::Primitive3D ? Target::Mesh :
			(target == Target::Primitive2D ? Target::Sprite : target);
		const char* preview = "";
		for (const auto& [value, name] : options) {
			if (value == selection) { preview = name; break; }
		}
		if (!MyGUI::BeginPropertyRow(label)) { return false; }

		bool changed = false;
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::BeginCombo("##Value", preview)) {
			for (const auto& [value, name] : options) {
				if (ImGui::Selectable(name, value == selection) && target != value) {
					target = value;
					changed = true;
				}
				if (value == selection) { ImGui::SetItemDefaultFocus(); }
			}
			ImGui::EndCombo();
		}
		MyGUI::EndPropertyRow();
		return changed;
	}
} // Engine::ShaderGraphWidgets
