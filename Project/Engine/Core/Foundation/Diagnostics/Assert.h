#pragma once

//============================================================================
//	include
//============================================================================
// c++
#include <iostream>
#include <string>
#include <string_view>
#include <cassert>
#include <sstream>
#include <source_location>

#include <windows.h>
#include <crtdbg.h>

namespace Engine {

	//============================================================================
	//	Assert class
	//	自作アサートクラス
	//============================================================================
	class Assert {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		Assert() = default;
		~Assert() = default;

		// ビルド設定に応じて呼び出し
		static void Call(bool condition, std::string_view message,
			const std::source_location& location = std::source_location::current()) {

			if (!condition) [[unlikely]] {
				Fail(message, location);
			}
		}
		// Assertで停止/終了する直前に呼ぶ処理を設定する
		static void SetPreAssertHandler(void (*handler)());
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- functions ----------------------------------------------------

		static void Fail(std::string_view message, const std::source_location& location);
		// デバッグ時:条件NGならメッセージを出力しデバッガ停止(_Assert::Call_EXPR)
		static void DebugAssert(std::string_view message, const std::source_location& location);
		// リリース時:条件NGならクリティカルログを出力しプロセス終了
		static void ReleaseAssert(std::string_view message, const std::source_location& location);
		// 停止前の処理を一度だけ呼び出す
		static void InvokePreAssertHandler();
	};
}

