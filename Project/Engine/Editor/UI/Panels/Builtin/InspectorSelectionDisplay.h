#pragma once

namespace Engine {

	struct EditorPanelContext;

	//============================================================================
	//	InspectorSelectionDisplay namespace
	//	Jointの選択情報を表示する
	//============================================================================
	namespace InspectorSelectionDisplay {

		// 選択Jointの親とワールド行列を表示する
		void DrawJointInspector(const EditorPanelContext& context);
	} // InspectorSelectionDisplay
} // Engine
