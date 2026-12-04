#pragma once

//============================================================================
//	include
//============================================================================
// c++
#include <string>
#include <string_view>

namespace Engine {

	// 共通処理の診断をエディタ表示用の文言へ置き換える
	std::string FormatEditorDiagnostic(std::string_view message);
}
