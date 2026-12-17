#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include "MaterialReflectionCache.h"
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <string>
#include <string_view>

namespace Engine {

	//============================================================================
	//	ReflectedMaterialParameterDrawer class
	//	Materialの描画パラメータを編集する
	//============================================================================
	class ReflectedMaterialParameterDrawer {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		ReflectedMaterialParameterDrawer() = default;
		~ReflectedMaterialParameterDrawer() = default;

		ValueEditResult DrawOverrides(const EditorPanelContext& context, AssetID materialID, AssetID defaultMaterialID,
			RendererMaterialOverrides& overrides, const MaterialParameterSet& inherited = {},
			const RendererMaterialOverrides* parent = nullptr);

		AssetID ResolveTextureParameter(const EditorPanelContext& context,
			AssetID materialID, AssetID defaultMaterialID,
			const MaterialParameterSet& parameters, const MaterialParameterSet& overrides,
			const std::string& name);
	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- variables ----------------------------------------------------

		// 既定値の読込と描画情報の解決
		MaterialReflectionCache materialReflection_{};

		//--------- functions ----------------------------------------------------

		// マテリアルのDrawパスreflectionを解決する
		const ShaderReflectionInfo* EnsureMaterialReflection(const EditorPanelContext& context,
			AssetID materialID, AssetID defaultMaterialID);
		const MaterialReflectionCache::OverrideFields& GetOverrideFields(const ShaderReflectionInfo* reflection);
		AssetID ResolveTextureValue(
			const MaterialParameterSet& parameters,
			MaterialParameterID parameterID,
			MaterialParameterSemantic semantic,
			std::string_view name) const;
	};
}
