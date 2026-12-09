#pragma once

//============================================================================
//	include
//============================================================================
// c++
#include <filesystem>
#include <string>
#include <stop_token>
#include <vector>

namespace Engine {

	struct GitResult {
		int exitCode = -1;
		std::string output;
		std::string error;
	};

	namespace GitCommand {

		void SetStopToken(std::stop_token token);

		// 呼び出し側のワーカーで実行し、標準入出力をバイト列のまま渡す
		GitResult Run(const std::filesystem::path& directory, const std::vector<std::string>& args,
			const std::string& input = {});
	}
}
