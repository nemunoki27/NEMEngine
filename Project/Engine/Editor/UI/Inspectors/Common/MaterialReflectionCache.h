#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Assets/MaterialAsset.h>

// c++
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Engine {

	struct EditorPanelContext;
	struct ShaderReflectionInfo;

	//============================================================================
	//	MaterialReflectionCache class
	//	編集中Materialのreflectionと実効パラメータを解決するクラス
	//============================================================================
	class MaterialReflectionCache {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		// Materialの既定値と描画用reflectionを解決する
		const ShaderReflectionInfo* EnsureReflection(const EditorPanelContext& context,
			AssetID materialID, AssetID defaultMaterialID);

		//--------- accessor -----------------------------------------------------

		struct OverrideFields {

			MaterialParameterSet defaults;
			std::vector<MaterialParameterID> parameters;
			MaterialParameterID colorID{};
			const ShaderReflectionInfo* reflection = nullptr;
			bool initialized = false;
		};

		OverrideFields* GetOverrideFields() { return current_ ? &current_->overrides : nullptr; }
		const MaterialAsset& GetMaterial() const;
		const std::vector<MaterialParameterID>* GetGraphParameters() const;
	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- variables ----------------------------------------------------

		// 同じIDでも索引の切替と内容更新を区別する
		std::weak_ptr<const uint8_t> cachedDatabaseLifetime_;
		uint64_t cachedDatabaseRevision_ = 0;
		struct Entry {

			MaterialAsset material{};
			OverrideFields overrides;
			std::vector<MaterialParameterID> graphParameters;
			uint64_t materialRevision = 0;
			uint64_t graphRevision = 0;
			std::weak_ptr<const uint64_t> materialLibraryRevision;
			bool variant = false;
			bool hasGraphParameters = false;
			bool valid = false;
		};
		std::unordered_map<AssetID, Entry> entries_;
		Entry* current_ = nullptr;
	};
}
