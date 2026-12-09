#include "PublishedAssetChanges.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Database/AssetMetaStorage.h>
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Windows.h>
#include <deque>
#include <optional>

namespace {

	using namespace Engine;

	std::optional<PublishedAssetChanges::FileVersion> GetVersion(const std::filesystem::path& path) {
		const HANDLE handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
			nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
		if (handle == INVALID_HANDLE_VALUE) {
			const DWORD error = GetLastError();
			if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return PublishedAssetChanges::FileVersion{};
			return std::nullopt;
		}
		BY_HANDLE_FILE_INFORMATION id{};
		FILE_BASIC_INFO times{};
		const bool ok = GetFileInformationByHandle(handle, &id) &&
			GetFileInformationByHandleEx(handle, FileBasicInfo, &times, sizeof(times));
		CloseHandle(handle);
		if (!ok) return {};
		return PublishedAssetChanges::FileVersion{id.dwVolumeSerialNumber, id.nFileIndexHigh, id.nFileIndexLow,
			times.ChangeTime.QuadPart, times.LastWriteTime.QuadPart, true};
	}

	struct Publication {
		AssetID asset;
		uint64_t revision;
		std::weak_ptr<const uint8_t> database;
		PublishedAssetChanges::FileVersions files;
	};
	std::deque<Publication> publications;

	// 保存で更新されたファイルと親フォルダーを記録する
	void RecordFiles(Publication& publication, const std::filesystem::path& full, const std::filesystem::path& root) {

		const auto record = [&](const std::filesystem::path& file) {
			if (auto version = GetVersion(file); version && version->exists) publication.files.emplace(file, *version);
		};
		record(full);
		record(AssetMetaStorage::MetaPathOf(full));
		for (auto dir = full.parent_path(); !dir.empty() && dir != root && dir != dir.root_path(); dir = dir.parent_path()) {
			record(dir);
		}
	}
}

void Engine::PublishedAssetChanges::CaptureFileVersion(FileVersions& files, const std::filesystem::path& path) {

	if (auto version = GetVersion(path)) files.insert_or_assign(path.lexically_normal(), *version);
}

void Engine::PublishedAssetChanges::RecordFileChanges(const AssetDatabase& database, FileVersions files) {

	publications.push_back({{}, 0, database.GetCacheLifetime(), std::move(files)});
	if (publications.size() > 128) publications.pop_front();
}

Engine::AssetID Engine::PublishedAssetChanges::Import(AssetDatabase& database, const std::string& path, AssetType type) {

	const auto before = database.GetStructureRevision();
	const AssetID asset = database.ImportOrGet(path, type);
	if (!asset || before == database.GetStructureRevision()) return asset;

	Publication publication{asset, database.GetStructureRevision(), database.GetCacheLifetime(), {}};
	const auto full = database.ResolveFullPath(asset).lexically_normal();
	const auto root = (path.starts_with("Library/PaintData/") ? RuntimePaths::GetLibraryRoot() : RuntimePaths::GetGameAssetsRoot()).lexically_normal();
	RecordFiles(publication, full, root);
	publications.emplace_back(std::move(publication));
	if (publications.size() > 128) publications.pop_front();
	return asset;
}

void Engine::PublishedAssetChanges::RecordDocumentWrite(AssetDatabase& database, AssetID asset) {

	const auto path = database.ResolveFullPath(asset).lexically_normal();
	if (path.empty()) return;
	Publication publication{{}, 0, database.GetCacheLifetime(), {}};
	RecordFiles(publication, path, RuntimePaths::GetGameAssetsRoot().lexically_normal());
	publications.emplace_back(std::move(publication));
	if (publications.size() > 128) publications.pop_front();
}

void Engine::PublishedAssetChanges::RecordMetadataWrite(AssetDatabase& database, AssetID asset) {

	const auto path = AssetMetaStorage::MetaPathOf(database.ResolveFullPath(asset).lexically_normal());
	if (auto version = GetVersion(path); version && version->exists) {
		publications.push_back({{}, 0, database.GetCacheLifetime(), {{path, *version}}});
		if (publications.size() > 128) publications.pop_front();
	}
}

bool Engine::PublishedAssetChanges::Matches(const AssetDatabase& database, const std::filesystem::path& path) {

	auto normalized = path.lexically_normal();
	// 原子的保存に使用した一時ファイルの通知は公開先の版と照合する
	if (normalized.extension() == ".tmp") {
		std::error_code ec;
		if (std::filesystem::exists(normalized, ec) || ec) return false;
		normalized.replace_extension();
		const auto suffix = Algorithm::PathToUTF8(normalized.extension());
		if (suffix.size() != 33 || !TryParseAssetGUID32Hex(suffix.substr(1))) return false;
		normalized.replace_extension();
	}
	const auto owner = database.GetCacheLifetime().lock();
	for (auto it = publications.rbegin(); it != publications.rend(); ++it) {
		if (it->database.lock() != owner) continue;
		const auto found = it->files.find(normalized);
		if (found != it->files.end()) return GetVersion(normalized) == found->second;
	}
	return false;
}

bool Engine::PublishedAssetChanges::CollectAdditions(const AssetDatabase& database, uint64_t previous, std::vector<AssetID>& additions) {

	const auto owner = database.GetCacheLifetime().lock();
	for (const auto& entry : publications) {
		if (entry.revision <= previous || entry.database.lock() != owner) continue;
		if (entry.revision != previous + 1) return false;
		additions.emplace_back(entry.asset);
		previous = entry.revision;
	}
	return previous == database.GetStructureRevision();
}
