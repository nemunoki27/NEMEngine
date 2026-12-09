#pragma once

//============================================================================
//	include
//============================================================================
// c++
#include <string>
#include <string_view>
// imgui
#include <imgui.h>

namespace Engine::EditorWindowPresentation {

	// 表示名とアイコンを内部IDから分離する
	std::string MakeWindowName(std::string_view displayName, std::string_view identity, std::string_view iconKey);
	// パネルとツールに割り当てたアイコンを取得する
	const char* GetIcon(std::string_view key);
	// OSのタイトルへ渡す名前からアイコンを取り除く
	const char* GetPlainTitle(const char* title);
	// フォントへ組み込まれたアイコンを使用できるか確認する
	bool HasIconFont();
	// 右端に縦書きのタブを描く
	bool DrawVerticalTab(const char* label, float width, bool selected, bool rightEdge = false);
	// 標準フォントへエディターのアイコンを合成する
	void ConfigureFont(ImGuiIO& io);
	// 共通のタイトル表示でウィンドウを開始する
	bool Begin(const char* name, bool* open = nullptr, ImGuiWindowFlags flags = 0);
	// ドックタブまたは独立ウィンドウのタイトルからメニューを開く
	bool BeginTitlePopup(const char* id);
	// 保存済みレイアウトでもタブを表示する
	void PrepareDockNodes();

	//============================================================================
	//	FrameStyle class
	//	自動生成されるドッキングWindowにも共通の外観を適用する
	//============================================================================
	class FrameStyle {
	public:
		// 共通の外観で内部Windowを生成して本文のフォントへ戻す
		void NewFrame();
		// 本文のフォントを解除して描画データを確定する
		void Render();
	private:
		float bodyFontSize_ = 0.0f;
	};

	//============================================================================
	//	HeaderScope class
	//	タイトルとドッキング領域だけに共通の外観を適用する
	//============================================================================
	class HeaderScope {
	public:
		HeaderScope();
		~HeaderScope();
		HeaderScope(const HeaderScope&) = delete;
		HeaderScope& operator=(const HeaderScope&) = delete;
	};
}
