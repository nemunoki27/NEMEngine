#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/Queues/RenderQueue.h>
#include <Engine/Core/Rendering/Renderer/Views/RenderViewTypes.h>

// c++
#include <array>
#include <vector>

namespace Engine {

	//============================================================================
	//	RenderPassItemCollector structures
	//============================================================================
	// 描画アイテムリスト
	struct RenderPassItemList {

		std::vector<const RenderItem*> items;

		// アイテム削除
		void Clear() { items.clear(); }
		// アイテムが空か
		bool IsEmpty() const { return items.empty(); }
	};
	// 1回のシーン実行中だけ使う、描画フェーズごとの一時バケット
	struct RenderPassPhaseBuckets {

		struct SortKey {
			int32_t layer, order;
			bool orderedUI;
			uint32_t hierarchy;
			int32_t queue;
			float distance;

			bool operator==(const SortKey&) const = default;
		};

		// ポインタは保持せず、入力順に対する並べ替えだけを再利用する
		std::vector<SortKey> transparentKeys;
		std::vector<size_t> transparentOrder;
		std::vector<const RenderItem*> transparentScratch;

		// 固定RenderPathのフェーズ数ぶんだけ配列で保持する
		std::array<RenderPassItemList, kRenderPhaseCount> buckets{};

		// データクリア
		void Clear();
		// 指定フェーズのバケットを取得する
		RenderPassItemList& Get(RenderPhase phase);
		// 指定フェーズのバケットを取得する
		const RenderPassItemList& Get(RenderPhase phase) const;
	};

	//============================================================================
	//	RenderPassItemCollector class
	//	描画パス実行前のビュー別収集、振り分けを行うクラス
	//============================================================================
	class RenderPassItemCollector {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		RenderPassItemCollector() = default;
		~RenderPassItemCollector() = default;

		static bool IsBrushSurface(const RenderItem& item, const ECSWorld& world, std::span<const Entity> surfaces, bool foliagePlacement);

		// ビューの中から描画フェーズに対して有効なアイテムを収集し、描画アイテムリストに振り分ける
		static void CollectForView(const RenderSceneBatch& batch, RenderPhase renderPhase,
			const ResolvedRenderView& view, RenderPassItemList& outList);
		// 1回のシーン実行で使い回す、フェーズごとのバケットを構築する
		static void BuildBucketsForViewAndScene(const RenderSceneBatch& batch, const ResolvedRenderView& view,
			UUID sceneInstanceID, RenderPassPhaseBuckets& outBuckets);
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- functions ----------------------------------------------------

		// 描画アイテムが描画ビューに対して可視か
		static bool IsVisibleToView(const RenderItem& item, RenderPhase renderPhase, const ResolvedRenderView& view);
		// 描画フェーズ比較を含まない、ビュー可視判定本体
		static bool IsVisibleToView(const RenderItem& item, const ResolvedRenderView& view);
	};
} // Engine

