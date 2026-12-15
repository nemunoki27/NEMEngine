#include "GameBuildManifest.h"
#include "GameBuildUtility.h"
#include "GameBuildAssetCollector.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Foundation/Serialization/ContentHash.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>

// c++
#include <algorithm>
#include <iomanip>
#include <sstream>

namespace {
	std::string ToHex64(uint64_t value) {

		std::ostringstream stream;
		stream << std::hex << std::setfill('0') << std::setw(16) << value;
		return stream.str();
	}
}
using namespace Engine::GameBuildUtility;
using BuildFileEntry = Engine::GameBuildFileEntry;

bool Engine::GameBuildManifest::Write(const GameBuildSettings& settings, AssetDatabase& database,
	std::filesystem::path& manifestPath, std::filesystem::path& outputDirectory,
	std::filesystem::path& outScriptPath, std::string& outError, SceneAssetStorage* sceneStorage,
	std::vector<GameBuildWarning>& warnings) {

	const AssetMeta* sceneMeta = database.Find(settings.startupScene);
	if (!sceneMeta || sceneMeta->type != AssetType::Scene ||
		!StartsWith(sceneMeta->assetPath, "GameAssets/")) {
		outError = "Select a startup scene in GameAssets.";
		return false;
	}

	std::string productName;
	if (!ResolveProductName(settings.executableName, productName, outError)) {
		return false;
	}

	std::error_code ec;
	if (settings.outputRoot.empty()) {
		outError = "Select an output directory.";
		return false;
	}
	std::filesystem::create_directories(settings.outputRoot, ec);
	if (ec || !std::filesystem::is_directory(settings.outputRoot, ec)) {
		outError = "Could not create the output directory.";
		return false;
	}

	const std::filesystem::path gameRoot = RuntimePaths::GetGameRoot();
	const std::filesystem::path buildRoot = ResolveGameBuildRoot(gameRoot);
	const std::filesystem::path projectNamePath = gameRoot.filename();
	const std::string projectName = Algorithm::PathToUTF8(projectNamePath);
	std::filesystem::path projectFileName = projectNamePath;
	projectFileName += L".vcxproj";
	const bool installed = RuntimePaths::IsInstalledEngine();
	const std::filesystem::path projectPath = installed ? RuntimePaths::GetProjectDescriptorPath() : gameRoot / projectFileName;
	const std::filesystem::path sourceRuntime =
		installed ? RuntimePaths::GetEngineProjectRoot() / "Runtime/Release" : buildRoot / "Generated/Output/Release" / projectNamePath;
	outScriptPath = ResolveGameBuildScript(buildRoot);

	if (!std::filesystem::is_regular_file(projectPath, ec)) {
		outError = "Game project not found: " + Algorithm::PathToUTF8(projectPath);
		return false;
	}
	if (!std::filesystem::is_regular_file(outScriptPath, ec)) {
		outError = "Game build script not found: " + Algorithm::PathToUTF8(outScriptPath);
		return false;
	}

	std::vector<BuildFileEntry> files;
	if (!GameBuildAssetCollector::CollectFiles(settings.startupScene, database, files, outError, sceneStorage, &warnings)) {
		return false;
	}
	// 未確認の欠損が増えた場合は再確認を要求する
	if (!warnings.empty() && warnings != settings.confirmedWarnings) {
		outError = "Some references are missing. Review the diagnostics and choose whether to continue.";
		return false;
	}

	nlohmann::json manifest = nlohmann::json::object();
	manifest["schemaVersion"] = 2;
	manifest["confirmedWarnings"] = nlohmann::json::array();
	for (const GameBuildWarning& warning : warnings) {
		manifest["confirmedWarnings"].push_back({ { "assetID", ToString(warning.assetID) },
			{ "referenceID", ToString(warning.referenceID) }, { "path", warning.assetPath }, { "detail", warning.detail } });
	}
	manifest["projectPath"] = Algorithm::ConvertString(projectPath.generic_wstring());
	manifest["gameScriptsProject"] = Algorithm::ConvertString(RuntimePaths::GetScriptProjectPath().generic_wstring());
	manifest["managedBuildOutput"] = Algorithm::ConvertString((RuntimePaths::GetManagedRoot() / "Release").generic_wstring());
	manifest["gameRoot"] = Algorithm::PathToUTF8(gameRoot);
	const std::filesystem::path engineProjectRoot = RuntimePaths::GetEngineProjectRoot();
	manifest["prebuiltRuntime"] = installed;
	manifest["toolchainRoot"] = Algorithm::PathToUTF8(RuntimePaths::GetToolchainRoot());
	if (installed) {
		// 配布版は同梱済みツールを使う
		manifest["buildToolProject"] = "";
		manifest["buildToolExecutable"] = Algorithm::PathToUTF8(
			engineProjectRoot / "Tools/NEMBuildTool/NEMBuildTool.exe");
	} else {
		manifest["buildToolProject"] = Algorithm::PathToUTF8(
			engineProjectRoot / "Tools/NEM.BuildTool/NEMBuildTool.vcxproj");
		manifest["buildToolExecutable"] = Algorithm::PathToUTF8(
			engineProjectRoot.parent_path() /
			"Generated/Output/Release/NEMBuildTool/NEMBuildTool.exe");
	}
	manifest["sourceRuntime"] = Algorithm::ConvertString(sourceRuntime.generic_wstring());
	manifest["runtimeExecutable"] = installed ? "NEMPlayer.exe" : projectName + ".exe";
	manifest["outputRoot"] = Algorithm::ConvertString(settings.outputRoot.generic_wstring());
	manifest["productName"] = productName;
	manifest["executableName"] = productName + ".exe";
	manifest["projectGuid"] = RuntimePaths::GetProjectGUID();
	manifest["startupScene"] = ToString(settings.startupScene);
	manifest["startupFullscreen"] = settings.startupFullscreen;
	manifest["gameWidth"] = settings.gameWidth;
	manifest["gameHeight"] = settings.gameHeight;
	manifest["packages"] = nlohmann::json::array();
	std::vector<ResolvedPackage> packages = RuntimePaths::GetPackages();
	std::sort(packages.begin(), packages.end(),
		[](const ResolvedPackage& lhs, const ResolvedPackage& rhs) {
			return lhs.name < rhs.name;
		});
	for (const ResolvedPackage& package : packages) {
		manifest["packages"].push_back({
			{ "name", package.name },
			{ "version", package.version },
			{ "contentHash", ToHex64(package.contentHash) },
			});
	}

	std::string cookHashSource;
	manifest["files"] = nlohmann::json::array();
	for (const BuildFileEntry& file : files) {
		manifest["files"].push_back({
			{ "source", Algorithm::ConvertString(file.source.generic_wstring()) },
			{ "destination", file.destination },
			{ "size", file.size },
			{ "sha256", file.sha256 },
			{ "reason", file.reason },
			});
		cookHashSource += file.destination;
		cookHashSource.push_back('\0');
		cookHashSource += file.sha256;
		cookHashSource.push_back('\0');
		cookHashSource += std::to_string(file.size);
		cookHashSource.push_back('\n');
	}
	const auto* cookHashBytes =
		reinterpret_cast<const uint8_t*>(cookHashSource.data());
	manifest["cookHash"] = ContentHash::SHA256(
		std::span<const uint8_t>(cookHashBytes, cookHashSource.size()));
	if (manifest["cookHash"].get_ref<const std::string&>().empty()) {
		outError = "Could not hash the cook manifest.";
		return false;
	}

	const std::filesystem::path manifestDirectory = installed ? RuntimePaths::GetLibraryRoot() / "GameBuild" : buildRoot / "Generated/GameBuild";
	std::filesystem::create_directories(manifestDirectory, ec);
	if (ec) {
		outError = "Could not create the build staging directory.";
		return false;
	}
	std::filesystem::path manifestFileName = projectNamePath;
	manifestFileName += Algorithm::PathFromUTF8("." + ToString(UUID::New()) + ".gameBuildManifest.json");
	manifestPath = manifestDirectory / manifestFileName;
	if (!JsonAdapter::SaveCanonical(manifestPath, manifest)) {
		outError = "Could not create the build manifest.";
		return false;
	}

	outputDirectory = settings.outputRoot / Algorithm::PathFromUTF8(productName);
	return true;
}
