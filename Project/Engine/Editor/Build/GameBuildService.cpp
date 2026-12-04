#include "GameBuildService.h"
#include "GameBuildAssetCollector.h"
#include "GameBuildUtility.h"
#include "GameBuildManifest.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Utility/AssetTypeResolver.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>

// c++
#include <algorithm>
#include <charconv>
#include <string_view>
#include <exception>

using namespace Engine::GameBuildUtility;

namespace {

	// PowerShellへ渡す引数を二重引用符で囲む
	std::wstring QuoteArgument(const std::filesystem::path& path) {

		return L"\"" + path.wstring() + L"\"";
	}

}

//============================================================================
//	GameBuildService classMethods
//============================================================================
Engine::GameBuildService::~GameBuildService() {

	processRunner_.Terminate();
	RemoveManifest();
}

bool Engine::GameBuildService::WriteManifest(const GameBuildSettings& settings, AssetDatabase& database,
	std::filesystem::path& scriptPath, std::string& error, SceneAssetStorage* sceneStorage) {

	return GameBuildManifest::Write(settings, database, manifestPath_, outputDirectory_, scriptPath, error, sceneStorage, warnings_);
}

void Engine::GameBuildService::RefreshScenes(const AssetDatabase& database) {

	scenes_.clear();
	const std::filesystem::path gameAssetsRoot = RuntimePaths::GetGameRoot() / "GameAssets";

	std::error_code ec;
	for (std::filesystem::recursive_directory_iterator it(gameAssetsRoot, ec), end;
		it != end && !ec; it.increment(ec)) {

		if (!it->is_regular_file(ec) || AssetTypeResolver::GuessByPath(it->path()) != AssetType::Scene) {
			continue;
		}
		const std::string assetPath = RuntimePaths::ToAssetPath(it->path());
		const AssetMeta* meta = database.FindByPath(assetPath);
		if (!meta || meta->type != AssetType::Scene || !StartsWith(meta->assetPath, "GameAssets/")) {
			continue;
		}

		std::filesystem::path displayPath = std::filesystem::relative(it->path(), gameAssetsRoot, ec);
		if (ec) {
			ec.clear();
			displayPath = it->path().filename();
		}
		scenes_.push_back({
			meta->guid,
			meta->assetPath,
			Algorithm::ConvertString(displayPath.generic_wstring())
			});
	}

	std::sort(scenes_.begin(), scenes_.end(), [](const GameBuildSceneEntry& lhs, const GameBuildSceneEntry& rhs) {
		return lhs.displayName < rhs.displayName;
		});
}

bool Engine::GameBuildService::Start(const GameBuildSettings& settings,
	AssetDatabase& database, std::string& outError, SceneAssetStorage* sceneStorage) {

	if (IsBuilding()) {
		outError = "A build is already running.";
		return false;
	}

	RemoveManifest();
	std::filesystem::path scriptPath;
	warnings_.clear();
	sizeReport_.clear();
	progressPercent_ = 0;
	bool manifestWritten = false;
	try {
		manifestWritten = WriteManifest(settings, database, scriptPath, outError, sceneStorage);
	} catch (const std::exception& exception) {
		// ファイル操作の失敗でEditorを終了させず、ビルド画面へ理由を返す
		outError = std::string("Could not prepare the game build: ") + exception.what();
		Logger::Output(LogType::Engine, spdlog::level::err, "[ゲームビルド] {}", outError);
	}
	if (!manifestWritten) {
		RemoveManifest();
		state_ = outError == "Some references are missing. Review the diagnostics and choose whether to continue." ?
			GameBuildState::AwaitingConfirmation : GameBuildState::Failed;
		statusMessage_ = state_ == GameBuildState::AwaitingConfirmation ? "Waiting for missing asset confirmation..." : "Failed";
		failureDetail_ = outError;
		return false;
	}

	std::wstring commandLine = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File ";
	commandLine += QuoteArgument(scriptPath);
	commandLine += L" -ManifestPath ";
	commandLine += QuoteArgument(manifestPath_);

	const std::filesystem::path buildRoot = ResolveGameBuildRoot(RuntimePaths::GetGameRoot());
	if (!processRunner_.Start(commandLine, buildRoot)) {
		RemoveManifest();
		outError = "Could not start the game build process.";
		state_ = GameBuildState::Failed;
		statusMessage_ = "Failed";
		failureDetail_ = outError;
		return false;
	}

	state_ = GameBuildState::Building;
	statusMessage_ = "Loading build settings...";
	failureDetail_.clear();
	Logger::Output(LogType::Engine, "[ゲームビルド] ビルドを開始しました 出力={}",
		Algorithm::PathToUTF8(outputDirectory_));
	return true;
}

void Engine::GameBuildService::Update() {

	if (!IsBuilding()) {
		return;
	}

	const bool finished = processRunner_.Poll([this](const std::string& line) {

		if (line.empty()) {
			return;
		}
		constexpr std::string_view sizePrefix = "[NEM_GAME_BUILD_SIZE] ";
		if (line.starts_with(sizePrefix)) {
			sizeReport_.append(line.substr(sizePrefix.size())).push_back('\n');
		}
		constexpr std::string_view prefix = "[NEM_GAME_BUILD_PROGRESS] ";
		if (line.starts_with(prefix)) {
			const char* end = line.data() + line.size();
			int percent = 0;
			const auto result = std::from_chars(line.data() + prefix.size(), end, percent);
			if (result.ec == std::errc{} && result.ptr < end && *result.ptr == ' ' &&
				result.ptr + 1 < end && progressPercent_ <= percent && percent < 100) {
				progressPercent_ = percent;
				statusMessage_.assign(result.ptr + 1, end);
			}
			return;
		}
		Logger::Output(LogType::Engine, "[ゲームビルド] {}", line);
		if (line.rfind("[NEM_GAME_BUILD_ERROR]", 0) == 0) {
			failureDetail_ = line.substr(std::string("[NEM_GAME_BUILD_ERROR]").size());
			while (!failureDetail_.empty() && failureDetail_.front() == ' ') {
				failureDetail_.erase(failureDetail_.begin());
			}
		}
		});
	if (!finished) {
		return;
	}

	const int32_t exitCode = processRunner_.ExitCode();
	RemoveManifest();
	if (exitCode == 0) {

		progressPercent_ = 100;
		state_ = GameBuildState::Completed;
		statusMessage_ = "Completed";
		Logger::Output(LogType::Engine, "[ゲームビルド] ビルドが完了しました 出力={}",
			Algorithm::PathToUTF8(outputDirectory_));
	} else {

		state_ = GameBuildState::Failed;
		statusMessage_ = "Failed";
		if (failureDetail_.empty()) {
			failureDetail_ = "Game build failed. See engine.log for details.";
		}
		Logger::Output(LogType::Engine, spdlog::level::err,
			"[ゲームビルド] ビルドに失敗しました 終了コード={} 詳細={}", exitCode, failureDetail_);
	}
}

void Engine::GameBuildService::ResetStatus() {

	if (IsBuilding()) {
		return;
	}
	state_ = GameBuildState::Idle;
	statusMessage_.clear();
	failureDetail_.clear();
	warnings_.clear();
}

bool Engine::GameBuildService::CollectFiles(AssetID startupScene, AssetDatabase& database,
	std::vector<GameBuildFileEntry>& outFiles, std::string& outError, SceneAssetStorage* sceneStorage) {

	std::vector<GameBuildWarning> warnings;
	if (!GameBuildAssetCollector::CollectFiles(startupScene, database, outFiles, outError, sceneStorage, &warnings)) { return false; }
	// 無人の検証では確認できない欠損を許可しない
	if (!warnings.empty()) {
		outFiles.clear();
		outError = "Missing references: " + warnings.front().assetPath + " / " + warnings.front().detail;
		return false;
	}
	return true;
}

void Engine::GameBuildService::RemoveManifest() {

	if (manifestPath_.empty()) {
		return;
	}
	std::error_code ec;
	std::filesystem::remove(manifestPath_, ec);
	manifestPath_.clear();
}
