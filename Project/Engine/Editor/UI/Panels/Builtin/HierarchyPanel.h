#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Panels/Core/IEditorPanel.h>
#include "HierarchyEntityTree.h"

// c++
#include <memory>
#include <unordered_map>
#include <vector>

namespace Engine {

	// front
	class ECSWorldLifetime;
	class TextureUploadService;

	//============================================================================
	//	HierarchyPanel class
	//	ヒエラルキーパネル
	//============================================================================
	class HierarchyPanel : public IEditorPanel {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		explicit HierarchyPanel(TextureUploadService& textureUploadService);
		~HierarchyPanel() = default;

		// SceneごとのEntity一覧を表示する
		void Draw(const EditorPanelContext& context) override;

	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- structure ----------------------------------------------------

		struct RootEntry {

			Entity entity;
			int32_t order;
			bool joint;
		};

		//--------- variables ----------------------------------------------------

		// Entity階層の検索と表示状態
		HierarchyEntityTree entityTree_;
		// Sceneごとのルートと兄弟順
		std::unordered_map<UUID, std::vector<RootEntry>> roots_;
		std::shared_ptr<const ECSWorldLifetime> lifetime_;
		uint64_t revision_ = 0;
		bool grouped_ = false;

		//--------- functions ----------------------------------------------------

		// WorldまたはSceneの表示方法が変わったときに一覧を更新する
		void RefreshRoots(ECSWorld& world, bool grouped);
		// 背景の作成と貼り付けメニューを表示する
		void DrawBackgroundContextMenu(const EditorPanelContext& context);
	};
} // Engine
