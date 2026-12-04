#include "ImGuiEnum.h"

//============================================================================
//	include
//============================================================================
// c++
#include <string_view>
#include <unordered_map>

//============================================================================
//	ImGuiUtility namespaceMethods
//============================================================================
const char* Engine::ImGuiUtility::GetDisplayName(const char* name) {

	static const std::unordered_map<std::string_view, const char*> names{
		{ "Mode2D", "2D" },
		{ "Mode3D", "3D" },
		{ "World3D", "3D World" },
		{ "Screen2D", "2D Screen" },
		{ "BlendOpaque", "Opaque" },
		{ "AlphaBlend", "Alpha Blend" },
		{ "PremultipliedAlpha", "Premultiplied Alpha" },
		{ "ZPrepass", "Z Prepass" },
		{ "EditorPicking", "Editor Picking" },
		{ "ReverseSubtract", "Reverse Subtract" },
	};
	if (std::string_view(name).starts_with("D3D12_")) return GetEnumDisplayName("D3D12_", name);
	const auto found = names.find(name);
	return found != names.end() ? found->second : name;
}
