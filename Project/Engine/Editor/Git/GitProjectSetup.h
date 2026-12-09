#pragma once

//============================================================================
//	include
//============================================================================
#include "GitCommand.h"
#include <Engine/Editor/Utility/EditorShell.h>

// c++
#include <functional>
#include <memory>
#include <mutex>

namespace Engine {

	//============================================================================
	//	GitProjectSetup class
	//	リポジトリの作成とクローン画面
	//============================================================================
	class GitProjectSetup {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		enum class Dialog { None, Initialize, Clone, Identity };

		void SetIdentity(const std::string& name, const std::string& email);
		void Draw(const std::filesystem::path& projectRoot, Dialog dialog,
			const std::function<void(std::function<GitResult()>)>& submit);

	private:
		//--------- structure ----------------------------------------------------

		struct CloneResult {
			std::mutex mutex;
			std::vector<std::filesystem::path> projects;
			bool ready = false;
		};

		//--------- variables ----------------------------------------------------

		std::shared_ptr<CloneResult> clone_ = std::make_shared<CloneResult>();
		std::vector<std::filesystem::path> projects_;
		EditorShell::DirectorySelectionDialog directoryDialog_;
		std::string url_, destination_, error_, author_, email_;
		bool addIgnore_ = true;
	};
}
