#pragma once

//============================================================================
//	include
//============================================================================
// c++
#include <cstdint>
#include <string>
#include <vector>

#include <json.hpp>

namespace Engine {

	//============================================================================
	//	EditorLayout structures
	//============================================================================
	// パネルの表示状態
	struct EditorPanelVisibility {

		bool showHierarchy = true;
		bool showInspector = true;
		bool showProject = true;
		bool showConsole = true;
		bool showGit = true;
		bool gitPinned = false;
		float gitWidth = 360.0f;
		bool showSceneView = true;
		bool showGameView = true;
		bool showToolbar = true;
	};

	// パネルインスタンスの保存状態
	struct EditorPanelLayoutSnapshot {

		std::string typeID;
		std::string instanceID;
		bool primary = false;
		bool open = true;
		nlohmann::json state = nlohmann::json::object();
	};

	// ツールの表示状態
	struct EditorToolLayoutSnapshot {

		std::string toolID;
		bool open = false;
	};

	// 1つのエディターレイアウト
	struct EditorLayoutSnapshot {

		std::string layoutID;
		std::string displayName;
		int32_t order = 0;
		bool builtinDefault = false;
		EditorPanelVisibility visibility{};
		std::vector<EditorPanelLayoutSnapshot> panels;
		std::vector<EditorToolLayoutSnapshot> tools;
		std::string imguiIniData;
	};

	// レイアウト一覧の表示情報
	struct EditorLayoutMenuEntry {

		std::string layoutID;
		std::string displayName;
		bool defaultLayout = false;
		bool imported = false;
	};
} // Engine
