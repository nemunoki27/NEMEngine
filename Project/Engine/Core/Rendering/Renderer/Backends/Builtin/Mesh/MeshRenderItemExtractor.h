#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Backends/Core/IRenderItemExtractor.h>

namespace Engine {
	class RenderAssetLibrary;

	//============================================================================
	//	MeshRenderItemExtractor class
	//	メッシュ描画アイテム抽出器
	//============================================================================
	class MeshRenderItemExtractor :
		public IRenderItemExtractor {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		explicit MeshRenderItemExtractor(RenderAssetLibrary* assets = nullptr) : assets_(assets) {}
		~MeshRenderItemExtractor() = default;

		void Extract(ECSWorld& world, RenderSceneBatch& batch) override;
	private:
		RenderAssetLibrary* assets_ = nullptr;
	};
} // Engine