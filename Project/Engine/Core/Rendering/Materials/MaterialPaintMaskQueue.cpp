#include "MaterialPaintMask.h"

//============================================================================
//	include
//============================================================================
#include "MaterialPaintAtlas.h"
#include <Engine/Core/Assets/Async/AssetWorkerPool.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Watch/PublishedAssetChanges.h>
#include <Engine/Core/Assets/Database/AssetMetaStorage.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Serialization/ContentHash.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Foundation/Serialization/StoragePreparationDirectory.h>
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/World/Components/Rendering/MaterialPaintComponent.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>

#include <Windows.h>
#include <deque>
#include <future>
#include <map>
#include <unordered_set>

namespace {

	using namespace Engine;

	struct MaskSnapshot {
		AssetMeta meta;
		std::filesystem::path path;
		std::weak_ptr<const uint8_t> database;
		const AssetDatabase* owner = nullptr;
		std::shared_ptr<const MaterialPaintAtlas> atlas;
		std::vector<uint8_t> pixels;
		std::vector<uint8_t> preparedPixels;
		uint32_t resolution = 0;
		std::future<std::string> written;
		bool failed = false;
	};

	struct StrokeSession {
		std::filesystem::path directory;
		HANDLE lock = INVALID_HANDLE_VALUE;

		~StrokeSession() {
			if (lock == INVALID_HANDLE_VALUE) return;
			CloseHandle(lock);
			Clean(directory);
		}

		static void Clean(const std::filesystem::path& path) {
			// 他のエディターが使用中の履歴には触れない
			const HANDLE file = CreateFileW((path / L"session.lock").c_str(), DELETE, 0, nullptr,
				OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
			if (file == INVALID_HANDLE_VALUE) return;
			std::error_code ec;
			for (std::filesystem::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
				const auto& dir = it->path();
				const auto attrs = GetFileAttributesW(dir.c_str());
				if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) ||
					!(attrs & FILE_ATTRIBUTE_DIRECTORY) || !TryParseAssetGUID32Hex(Algorithm::PathToUTF8(dir.filename()))) continue;
				std::error_code ignored;
				std::filesystem::remove(dir / "mask.png", ignored);
				std::filesystem::remove(dir / "mask.png.meta", ignored);
				std::filesystem::remove(dir, ignored);
			}
			CloseHandle(file);
			std::filesystem::remove(path, ec);
		}

		bool Open(const std::filesystem::path& root) {
			std::error_code ec;
			std::filesystem::create_directories(root, ec);
			if (ec) return false;
			for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
				const auto& dir = it->path();
				const auto attrs = GetFileAttributesW(dir.c_str());
				if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) &&
					!(attrs & FILE_ATTRIBUTE_REPARSE_POINT) && TryParseAssetGUID32Hex(Algorithm::PathToUTF8(dir.filename()))) Clean(dir);
			}
			directory = root / ToString(AssetID::New());
			if (!std::filesystem::create_directory(directory, ec)) return false;
			lock = CreateFileW((directory / L"session.lock").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (lock != INVALID_HANDLE_VALUE) return true;
			std::filesystem::remove(directory, ec);
			return false;
		}
	};

	struct MaskQueue {
		std::map<std::filesystem::path, StrokeSession> sessions;
		std::deque<std::shared_ptr<MaskSnapshot>> pending, recent;
		AssetWorkerPool<std::packaged_task<std::string()>> worker;
		std::weak_ptr<const uint8_t> database;
		std::filesystem::path directory;
		std::string relative;
		bool writable = false, started = false;
	};

	MaskQueue& GetQueue() {
		static MaskQueue queue;
		return queue;
	}

	std::string PublishFiles(const MaskSnapshot& snapshot, const std::string& png) {
		using namespace StorageFileUtility;
		const auto final = snapshot.path.parent_path();
		const auto stage = final.parent_path() / ToString(AssetID::New());
		if (!std::filesystem::create_directory(stage)) return "マスクの保存準備先を作成できません";
		StoragePreparationDirectory preparation(stage);
		const auto write = [&](const Path& path, const std::string& bytes) {
			preparation.Track(path, ContentHash::SHA256({reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()}));
			FileIdentity identity;
			if (!WriteBytesWithoutReplacement(path, bytes, identity)) return false;
			preparation.Capture(path, identity);
			return true;
		};
		nlohmann::json meta;
		if (!AssetMetaStorage::BuildMetaDocument(snapshot.meta, nlohmann::json::object(), meta))
			return "マスクのメタデータを作成できません";
		const auto path = stage / snapshot.path.filename();
		if (!write(AssetMetaStorage::MetaPathOf(path), JsonAdapter::SerializeCanonical(meta)) ||
			!write(path, png)) return "マスクのファイルを作成できません";
		std::error_code ec;
		// PNGとmetaが揃ってから履歴へ公開する
		if (MoveWithoutReplacement(stage, final, ec)) { preparation.Publish(); return {}; }
		return ec.message();
	}

	bool Schedule(MaskSnapshot& snapshot) {
		std::packaged_task<std::string()> job([&snapshot] {
			// 次のストロークは元画素を使い、保存画像だけUVの余白を埋める
			auto pixels = snapshot.pixels;
			DilateMaterialPaintMask(*snapshot.atlas, snapshot.resolution, pixels);
			std::string png;
			if (!EncodeMaterialPaintMask(snapshot.resolution, pixels, png)) return std::string("PNGの変換に失敗しました");
			snapshot.meta.importer = AssetMetaStorage::ResolveImporterName(AssetType::Texture);
			SetMaterialPaintMaskImportSettings(snapshot.meta);
			auto error = PublishFiles(snapshot, png);
			if (!error.empty()) return error;
			snapshot.preparedPixels = std::move(pixels);
			return std::string{};
		});
		snapshot.written = job.get_future();
		snapshot.failed = false;
		auto& queue = GetQueue();
		if (!queue.started) {
			queue.worker.Start(1, [](std::packaged_task<std::string()>&& task, uint32_t) { task(); });
			queue.started = true;
		}
		return queue.worker.Enqueue(std::move(job));
	}
}

Engine::AssetID Engine::QueueMaterialPaintMask(AssetDatabase& database, uint32_t resolution,
	std::vector<uint8_t>&& rgba, std::shared_ptr<const MaterialPaintAtlas> atlas) {

	if (!atlas || (resolution != 512 && resolution != 1024 && resolution != 2048) ||
		rgba.size() != size_t(resolution) * resolution * 4) return {};
	auto item = std::make_shared<MaskSnapshot>();
	item->meta.guid = AssetID::New();
	item->meta.type = AssetType::Texture;
	auto& queue = GetQueue();
	const auto life = database.GetCacheLifetime().lock();
	if (queue.database.lock() != life) {
		queue.database = life;
		const auto root = RuntimePaths::GetLibraryPath("PaintData/Sessions");
		auto& session = queue.sessions[root];
		queue.writable = RuntimePaths::CanWritePath(root) && (session.lock != INVALID_HANDLE_VALUE || session.Open(root));
		queue.directory = session.directory;
		queue.relative = "Library/PaintData/Sessions/" + session.directory.filename().string() + "/";
	}
	if (!queue.writable) return {};
	const auto folder = ToString(item->meta.guid);
	item->meta.assetPath = queue.relative + folder + "/mask.png";
	item->path = queue.directory / folder / "mask.png";
	item->resolution = resolution;
	item->database = database.GetCacheLifetime();
	item->owner = &database;
	item->pixels = std::move(rgba);
	item->atlas = std::move(atlas);
	queue.pending.push_back(item);
	if (!Schedule(*item)) { queue.pending.pop_back(); return {}; }
	return item->meta.guid;
}

bool Engine::FindMaterialPaintMaskPixels(const AssetDatabase& database, AssetID mask, uint32_t resolution,
	std::vector<uint8_t>& rgba, bool forStroke) {

	const auto life = database.GetCacheLifetime().lock();
	const auto& queue = GetQueue();
	for (const auto* list : {&queue.pending, &queue.recent}) {
		for (const auto& item : *list) {
			if (item->meta.guid != mask || item->resolution != resolution || item->owner != &database) continue;
			if (item->database.lock() != life && item->path != database.ResolveAssetPath(item->meta.assetPath)) continue;
			if (forStroke && list == &queue.recent && !item->preparedPixels.empty()) rgba = std::move(item->preparedPixels);
			else rgba = item->pixels;
			return true;
		}
	}
	return false;
}

namespace {

bool PublishMasks(AssetDatabase& database, bool wait, const std::unordered_set<AssetID>* required) {

	auto& queue = GetQueue();
	if (queue.pending.empty()) return true;
	const auto life = database.GetCacheLifetime().lock();
	bool ok = true;
	for (auto it = queue.pending.begin(); it != queue.pending.end();) {
		auto& item = **it;
		if (item.database.lock() != life && item.path != database.ResolveAssetPath(item.meta.assetPath)) {
			// 破棄したプロジェクトの書き込みもワーカー完了まで保持する
			if (item.database.expired() && (!item.written.valid() ||
				item.written.wait_for(std::chrono::seconds(0)) == std::future_status::ready)) it = queue.pending.erase(it);
			else ++it;
			continue;
		}
		item.database = life;
		item.owner = &database;
		if (required && !required->contains(item.meta.guid)) { ++it; continue; }
		if (item.failed && (!wait || !Schedule(item))) { ++it; ok = false; continue; }
		if (!wait && item.written.valid() && item.written.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
			++it;
			continue;
		}
		std::string error;
		try { if (item.written.valid()) error = item.written.get(); }
		catch (const std::exception& e) { error = e.what(); }
		if (!error.empty()) {
			Logger::Output(LogType::Engine, spdlog::level::err, "[MaterialPaint] {} {}", item.meta.assetPath, error);
			item.failed = true;
			ok = false;
			++it;
			continue;
		}
		if (PublishedAssetChanges::Import(database, item.meta.assetPath, AssetType::Texture) != item.meta.guid) {
			ok = false;
			++it;
			continue;
		}
		item.atlas.reset();
		// 保存用の画素を正本とし、UV余白のない作業領域は次の塗布に引き継ぐ
		item.pixels.swap(item.preparedPixels);
		queue.recent.emplace_back(std::move(*it));
		it = queue.pending.erase(it);
		while (queue.recent.size() > 4) queue.recent.pop_front();
	}
	return ok;
}
}

bool Engine::PublishMaterialPaintMasks(AssetDatabase& database, bool wait) {
	return PublishMasks(database, wait, nullptr);
}

bool Engine::PublishMaterialPaintMasks(AssetDatabase& database, const ECSWorld& world, std::span<const Entity> objects) {
	if (GetQueue().pending.empty()) return true;
	std::unordered_set<AssetID> masks;
	for (const auto object : objects) {
		if (const auto* paint = world.TryGetComponent<MaterialPaintComponent>(object)) masks.emplace(paint->mask);
	}
	return PublishMasks(database, true, &masks);
}

bool Engine::MaterialPaintSaveQueueFull() {
	constexpr size_t maxQueuedBytes = 128 * 1024 * 1024;
	size_t bytes = 0;
	for (const auto& item : GetQueue().pending) {
		if (!item->failed) bytes += item->pixels.size();
	}
	return maxQueuedBytes <= bytes;
}

void Engine::CloseMaterialPaintSessions() {

	auto& queue = GetQueue();
	queue.worker.Stop();
	queue.pending.clear();
	queue.recent.clear();
	queue.database.reset();
	queue.sessions.clear();
	queue.writable = queue.started = false;
}
