#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureProfileRuntime.h>

namespace Engine {

	class GraphicsCore;
	class MultiRenderTarget;
	struct SceneExecutionContext;
	struct RenderPipelineDeps;
	struct RenderPassPhaseBuckets;

	//============================================================================
	//	RenderFeatureSelectionSession class
	//	選択対象の描画と効果の合成を管理する
	//============================================================================
	class RenderFeatureSelectionSession {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		// 対象を集めて選択描画先へ描画する
		bool Begin(GraphicsCore& graphicsCore, SceneExecutionContext& context, const RenderPipelineDeps& deps,
			const RenderFeatureProfileRuntime& runtime, const RenderPassPhaseBuckets& passBuckets,
			const RenderFeatureHierarchyItem* selectionGroup);
		// 効果をSceneへ合成する
		bool Composite(GraphicsCore& graphicsCore, SceneExecutionContext& context, const RenderPipelineDeps& deps,
			const RenderFeatureHierarchyItem* selectionGroup, const std::string& sceneColorAlias,
			const std::string& executionPrimaryAlias, const RenderFeatureOutputReference& primaryReference,
			const std::string& passName, bool fallback = false);
	private:
		//========================================================================
		//	private Methods
		//========================================================================

		friend class RenderFeaturePass;

		// 不透明面から選択色を抽出する
		bool CaptureOpaque(GraphicsCore& graphicsCore, SceneExecutionContext& context, const RenderPipelineDeps& deps,
			const RenderFeatureSelectionSettings& selection) const;
		// 透明とUIの描画順を再現して色と被覆率を更新する
		void CapturePhase(GraphicsCore& graphicsCore, SceneExecutionContext& context, const RenderPipelineDeps& deps,
			const RenderFeatureProfileRuntime& runtime, const RenderPassPhaseBuckets& passBuckets,
			const RenderFeatureSelectionSettings& selection, RenderPhase phase);

		const RenderFeatureHierarchyItem* skippedSelection = nullptr;
		MultiRenderTarget* selectionTarget = nullptr;
		std::string selectionAlias{};
		std::vector<const RenderItem*> phaseItems{};
	};
}
