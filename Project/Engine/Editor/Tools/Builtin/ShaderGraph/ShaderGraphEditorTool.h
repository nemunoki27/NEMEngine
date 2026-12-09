#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Tools/Core/IEditorTool.h>
#include "ShaderGraphAppearanceEditor.h"
#include "ShaderGraphPreviewController.h"
#include "ShaderGraphSettingsEditor.h"
#include "ShaderGraphNodePreviews.h"
#include "ShaderGraphNodeDrawer.h"
#include "ShaderGraphCanvasContext.h"
#include "ShaderGraphNodeTransfer.h"
#include "ShaderGraphGroupEditor.h"
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphAsset.h>
#include "ShaderGraphEditSession.h"
#include "ShaderGraphAssetAuthoring.h"
#include "ShaderGraphToolbar.h"
#include "ShaderGraphParameterEditor.h"
#include "ShaderGraphKeywordEditor.h"
#include "ShaderGraphNodeInspector.h"
#include "ShaderGraphCanvasMenu.h"
#include "ShaderGraphCanvasView.h"

// c++
#include <memory>
#include <string>
#include <vector>

namespace Engine {

	//============================================================================
	//	ShaderGraphEditorTool class
	//	グラフの編集画面と保存とプレビューを接続する
	//============================================================================
	class ShaderGraphEditorTool : public IEditorTool, private IShaderGraphToolbarActions {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		ShaderGraphEditorTool();
		~ShaderGraphEditorTool() override;

		void OpenEditorTool() override;
		void DrawEditorTool(const EditorToolContext& context) override;
		bool HasPendingEdits() const override;
		void RequestResolvePendingEdits() override;
		EditorToolCloseResult ConsumePendingEditCloseResult() override;
		// ProjectPanelから指定グラフを開く
		void OpenAsset(AssetID assetID);
		AssetID GetOpenAsset() const { return editSession_.GetAssetID(); }
		bool SaveForWorkspace(const EditorToolContext& context) { return SaveGraph(context); }

		//--------- accessor -----------------------------------------------------

		const ToolDescriptor& GetDescriptor() const override { return descriptor_; }
	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- variables ----------------------------------------------------

		// ツール一覧へ公開する情報
		ToolDescriptor descriptor_{
			.id = "engine.shader_graph",
			.name = "Shader Graph",
			.category = "Rendering",
			.owner = ToolOwner::Engine,
			.flags = ToolFlags::EditOnly,
			.order = 2,
		};

		// アセットの切替予約
		AssetID pendingAsset_{};
		AssetID requestedAsset_{};
		bool requestAssetSwitch_ = false;
		bool requestGraphCreate_ = false;
		bool requestWindowClose_ = false;
		bool resolvingClose_ = false;
		bool requestUnsavedPrompt_ = false;
		EditorToolCloseResult pendingEditCloseResult_ = EditorToolCloseResult::None;
		// 保存用の編集状態
		ShaderGraphEditSession editSession_;
		// 操作キーの受付状態
		bool commandPanelFocused_ = false;
		enum class SettingsTab { None, Appearance, Graph, Parameters, Keywords, Selection, Diagnostics };
		SettingsTab settingsTab_ = SettingsTab::None;
		float settingsWidth_ = 360.0f;
		// 項目ごとの表示と入力状態
		ShaderGraphParameterEditor parameterEditor_;
		ShaderGraphKeywordEditor keywordEditor_;
		ShaderGraphNodeInspector nodeInspector_;
		ShaderGraphToolbar toolbar_;
		ShaderGraphCanvasContext canvas_;
		ShaderGraphAppearanceEditor appearanceEditor_;
		ShaderGraphNodePreviews nodePreviews_;
		ShaderGraphNodeTransfer nodeTransfer_;
		ShaderGraphNodeDrawer nodeDrawer_;
		ShaderGraphGroupEditor groupEditor_;
		ShaderGraphCanvasMenu canvasMenu_;
		ShaderGraphCanvasView canvasView_;
		// 編集中のグラフの最終出力
		ShaderGraphPreviewController previewController_;
		ShaderGraphSettingsEditor settingsEditor_;

		//--------- functions ----------------------------------------------------

		// ツールの編集画面を表示する
		void DrawWindow(const EditorToolContext& context);
		// 未保存なら終了を保留し保存済みならプレビューを戻す
		void HandleWindowClose();
		// 未保存の編集を切替前に解決する
		void DrawUnsavedPrompt(const EditorToolContext& context);
		// キャンバスと右端の設定タブを表示する
		void DrawWorkspace(const EditorToolContext& context);
		// Node Editorの外観を編集する
		void DrawAppearancePanel();
		// GraphのNodeと接続を表示する
		void DrawGraph(const EditorToolContext& context);
		// Graphの描画設定を編集する
		void DrawGraphSettings();
		// 選択Nodeの詳細を編集する
		void DrawSelectedNodeEditor(const EditorToolContext& context);

		// Graphを読み編集画面を切り替える
		bool LoadGraph(const EditorToolContext& context, AssetID assetID);
		// 未保存状態を確認してグラフ切替を予約する
		void RequestGraphSwitch(const EditorToolContext& context, AssetID assetID) override;
		// 確認済みの切替または終了を適用する
		void ApplyPendingTransition(const EditorToolContext& context);
		// 別アセットの設定を検証して一括置換する
		void ImportGraphSettings(const EditorToolContext& context, AssetID source) override;
		// 未保存状態を確認してGraph作成を要求する
		bool RequestGraphCreation(const EditorToolContext& context) override;
		// 表示位置を確定してGraphを保存する
		bool SaveGraph(const EditorToolContext& context) override;
		// 初期Graphを作成して開く
		bool CreateGraph(const EditorToolContext& context);
		// 位置を確定してGraphの保存とコンパイルを要求する
		bool SaveAndCompile(const EditorToolContext& context) override;
		// Node Editorの位置をGraphへ取り込む
		void CaptureNodePositions();
		// Node Editorの表示状態を再作成する
		void ResetNodeEditor();
		// 選択Nodeをクリップボードへコピーする
		void CopySelection();
		// クリップボードのNodeを配置する
		void PasteSelection();
		// Graphの編集を元に戻す
		void UndoGraph();
		// Graphの編集をやり直す
		void RedoGraph();
		// 編集内容をGraphの履歴へ確定する
		void CommitGraphHistory();
		// 選択しているNodeを取得する
		std::vector<UUID> GetSelectedGraphNodes() const;
	};
} // Engine
