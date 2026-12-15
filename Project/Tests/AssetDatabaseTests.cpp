#include "TestContracts.h"
#include "TestFixtures.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Database/AssetMetaStorage.h>
#include <Engine/Core/Assets/Database/AssetFileUtility.h>
#include <Engine/Core/Assets/Database/AssetDependencyScanner.h>
#include <Engine/Core/Assets/Database/AssetDependencyResolver.h>
#include <Engine/Core/Assets/Watch/AssetChangeWatcher.h>
#include <Engine/Core/Assets/Package/ProductContentPack.h>
#include <Engine/Core/Assets/Package/ProductBinary.h>
#include <Engine/Core/Foundation/Serialization/ContentHash.h>
#include <Engine/Core/Scripting/Managed/ManagedSourceWatcher.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Rendering/Textures/TextureImportSettings.h>

// c++
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <chrono>
#include <thread>

namespace {

	bool CheckDependencyCache() {

		using namespace Engine;
		NEMTests::TestDirectory assets("AssetCache", RuntimePaths::GetGameAssetsRoot());
		NEMTests::TestDirectory cacheRoot("ReferenceCache");
		const auto cachePath = cacheRoot.GetPath() / "references.bin";
		const auto texture = assets.GetPath() / "source.png";
		const auto prefab = assets.GetPath() / "sample.prefab";
		std::ofstream(texture) << "fixture";
		AssetDatabase database;
		database.Init();
		const auto id = database.ImportOrGet(RuntimePaths::ToAssetPath(texture), AssetType::Texture);
		if (!id || !JsonFile::Save(prefab, nlohmann::json{{"texture", ToString(id)}})) return false;
		const auto prefabID = database.ImportOrGet(RuntimePaths::ToAssetPath(prefab), AssetType::Prefab);
		if (!prefabID) return false;
		const auto scan = [&](AssetID expected, size_t hits, bool missing) {
			AssetDependencyResolver::ScanCache cache(cachePath);
			std::vector<AssetDatabaseIssue> issues;
			const auto dependencies = AssetDependencyResolver::ExtractDependencies(database, *database.Find(prefabID), issues, &cache);
			return dependencies == std::vector<AssetID>{expected} && cache.GetHitCount() == hits &&
				(missing ? issues.size() == 1 && issues[0].type == AssetDatabaseIssueType::MissingReference : issues.empty()) &&
				cache.Save();
		};
		if (!scan(id, 0, false) || !scan(id, 1, false)) return false;
		const auto time = std::filesystem::last_write_time(prefab);
		const auto other = AssetGUID::New();
		if (!JsonFile::Save(prefab, nlohmann::json{{"texture", ToString(other)}})) return false;
		std::filesystem::last_write_time(prefab, time);
		if (!scan(other, 0, true) || !scan(other, 1, true)) return false;
		std::ofstream(cachePath, std::ios::trunc) << "broken";
		if (!scan(other, 0, true)) return false;

		// 非公開の索引と編集側がそれぞれ変更されても旧世代の結果は公開しない
		AssetDatabase prepared = database;
		const auto structure = database.GetStructureRevision();
		const auto content = database.GetContentRevision();
		if (&prepared.GetAssets() != &database.GetAssets() ||
			!prepared.PrepareFileChanges({RuntimePaths::ToAssetPath(texture)}, {}) || prepared.Find(id) || !database.Find(id)) return false;
		if (!database.RefreshDependencies(prefabID) || database.PublishFileChanges(prepared, structure, content) ||
			database.FindDependencies(prefabID) != std::vector<AssetID>{other}) return false;

		AssetDatabase snapshot = database;
		const auto* before = snapshot.Find(id);
		const auto updated = database.GetContentRevision();
		if (!before || !database.UpdateImporterSettings(id, before->importerSettings, before->importerVersion + 1) ||
			database.Find(id)->importerVersion != before->importerVersion + 1 || snapshot.Find(id) != before) return false;
		database.NotifyContentChanged(id);
		return !snapshot.GetContentRevision(id) && !database.PublishFileChanges(snapshot, structure, updated) && database.Find(id);
	}

	bool CheckEXRRegistration() {

		using namespace Engine;
		NEMTests::TestDirectory directory("EXRRegistration", RuntimePaths::GetGameAssetsRoot());
		const auto& root = directory.GetPath();
		const auto rough = root / "leaves_rough_2k.EXR";
		const auto normal = root / "leaves_nor_gl_2k.exr";
		std::ofstream(rough) << "fixture";
		std::ofstream(normal) << "fixture";
		AssetMeta old{};
		old.type = AssetType::DefaultAsset;
		old.guid = AssetGUID::New();
		if (!AssetDatabase::WriteMetaFile(AssetMetaStorage::MetaPathOf(rough), old)) return false;

		AssetDatabase database;
		database.Init();
		if (!database.RebuildMeta({ root })) return false;
		const auto* migrated = database.Find(old.guid);
		const auto* imported = database.FindByPath(RuntimePaths::ToAssetPath(normal));
		if (!migrated || migrated->type != AssetType::Texture || migrated->importer != "TextureImporter" ||
			ParseTextureImportSettings(migrated->importerSettings).preset != TextureImportPreset::Data ||
			!imported || imported->type != AssetType::Texture) return false;
		const auto settings = ParseTextureImportSettings(imported->importerSettings);
		if (settings.preset != TextureImportPreset::NormalMap || settings.normalConvention != TextureNormalConvention::OpenGL ||
			MakeEXRImportSettings("LEAVES-NOR-DX").normalConvention != TextureNormalConvention::DirectX ||
			MakeEXRImportSettings("throughGlass").preset != TextureImportPreset::HDR) return false;

		// 再走査時は保存した用途を優先する
		const auto custom = ToJson(MakeTextureImportSettings(TextureImportPreset::HDR));
		if (!database.UpdateImporterSettings(old.guid, custom, kTextureImporterVersion) || !database.RebuildMeta({ root })) return false;
		migrated = database.Find(old.guid);
		return migrated && migrated->importerSettings == custom;
	}

	template<class Watcher, class Consume>
	bool CheckWatcherLifetime(Watcher& watcher, Consume&& consume) {

		NEMTests::TestDirectory directory("AssetWatcher");
		// 通知待ちと書込直後のどちらでも停止・再開始できる
		for (uint32_t index = 0; index < 32; ++index) {
			if (!watcher.Start(directory.GetPath())) {
				return false;
			}
			std::ofstream(directory.GetPath() / "changed.txt") << index;
			watcher.Stop();
			watcher.Stop();
			if (consume()) {
				return false;
			}
		}
		if (!watcher.Start(directory.GetPath())) {
			return false;
		}
		// 再開始後も新しい変更を受け取れる
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
		bool changed = false;
		while (!changed && std::chrono::steady_clock::now() < deadline) {
			std::ofstream(directory.GetPath() / "changed.txt") << "restarted";
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			changed = consume();
		}
		watcher.Stop();
		return changed && !consume();
	}

	bool CheckAssetWatcherStaging() {

		NEMTests::TestDirectory directory("AssetWatcherStaging");
		const auto staging = directory.GetPath() / ".nem-copy-0123456789abcdef0123456789abcdef";
		const auto external = directory.GetPath() / "changed.material.json";
		Engine::AssetChangeWatcher watcher;
		if (!watcher.Start(directory.GetPath())) return false;
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
		while (std::chrono::steady_clock::now() < deadline) {
			std::filesystem::create_directory(staging);
			std::ofstream(staging / "retired") << "staged";
			std::ofstream(external) << "{}";
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			std::vector<std::filesystem::path> changes;
			watcher.DrainChanges(changes);
			for (const auto& path : changes) {
				if (path != external) return false;
			}
			if (!changes.empty()) return true;
		}
		return false;
	}
}

namespace NEMTests {

	bool TestProductPackRead() {

		using namespace Engine;
		TestDirectory directory("ProductPack");
		const auto pack = directory.GetPath() / "test.pak";
		ProductContentPack::Header header{};
		header.magic = ProductContentPack::kCompressedMagic;
		std::vector<uint8_t> data(sizeof(header));
		nlohmann::json files = nlohmann::json::array();
		const auto append = [&](const char* name, const std::vector<uint8_t>& bytes, bool text) {
			auto packed = ProductBinary::CompressSmaller(bytes);
			nlohmann::json entry{{"path", name}, {"offset", data.size()}, {"size", bytes.size()},
				{"hash", ContentHash::SHA256(bytes)}, {"text", text}};
			if (!packed.empty()) entry["lzmsSize"] = packed.size();
			files.push_back(entry);
			const auto& stored = packed.empty() ? bytes : packed;
			data.insert(data.end(), stored.begin(), stored.end());
		};
		const std::vector<uint8_t> payload(32768, 37);
		append("packages/packages-lock.json", {'{', '}'}, true);
		append("projectsettings/runtime/game.json", nlohmann::json::to_cbor(nlohmann::json{{"value", 17}}), false);
		append("projectsettings/runtime/startupscene.json", {'[', ']'}, true);
		append("gameassets/data.bin", payload, false);
		if (!files.back().contains("lzmsSize")) return false;
		const std::string guid = ToString(AssetGUID::New());
		const auto index = nlohmann::json::to_cbor(nlohmann::json{{"projectGuid", guid}, {"files", files}});
		header.indexOffset = data.size();
		const auto hash = ContentHash::SHA256(index);
		if (hash.size() != header.indexHash.size()) return false;
		std::copy(hash.begin(), hash.end(), header.indexHash.begin());
		std::memcpy(data.data(), &header, sizeof(header));
		data.insert(data.end(), index.begin(), index.end());
		const auto write = [&]() {
			std::ofstream file(pack, std::ios::binary | std::ios::trunc);
			file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
			file.close();
			return !file.fail();
		};
		std::string error;
		if (!write() || !ProductContentPack::Verify(pack, error, guid)) return false;
		// 壊れた1件だけを拒否し、同じ読み込み位置を次のAssetへ引き継がない
		data[sizeof(header)] ^= 1u;
		if (!write() || ProductContentPack::Verify(pack, error, guid) || !ProductContentPack::Mount(pack, error)) return false;
		std::array<bool, 4> passed{};
		std::vector<std::jthread> workers;
		for (size_t worker = 0; worker < passed.size(); ++worker) {
			workers.emplace_back([&, worker]() {
				std::vector<uint8_t> bytes{7u};
				if (ProductContentPack::Read("packages/packages-lock.json", bytes) || bytes != std::vector<uint8_t>{7u}) return;
				for (int iteration = 0; iteration < 8; ++iteration) {
					nlohmann::json json;
					if (!ProductContentPack::ReadJson("projectsettings/runtime/game.json", json) || json["value"] != 17 ||
						!ProductContentPack::Read("gameassets/data.bin", bytes) || bytes != payload ||
						!ProductContentPack::ReadJson("projectsettings/runtime/startupscene.json", json) || !json.is_array()) return;
				}
				passed[worker] = true;
			});
		}
		workers.clear();
		return std::all_of(passed.begin(), passed.end(), [](bool result) { return result; });
	}

	bool TestAssetWatcherLifetime() {

		Engine::AssetChangeWatcher assetWatcher;
		const auto consumeAsset = [&]() {
			std::vector<std::filesystem::path> changes;
			assetWatcher.DrainChanges(changes);
			return !changes.empty();
		};
		if (!CheckWatcherLifetime(assetWatcher, consumeAsset) || assetWatcher.IsRunning()) {
			return false;
		}
		// C#監視も同じ停止と再開始の契約を使う
		Engine::ManagedSourceWatcher sourceWatcher;
		return CheckWatcherLifetime(sourceWatcher, [&]() { return sourceWatcher.ConsumeChanged(); }) && CheckAssetWatcherStaging();
	}

	bool TestAssetDatabaseTransactions() {

		if (!CheckEXRRegistration() || !CheckDependencyCache()) return false;

		using namespace Engine;
		TestDirectory directory("AssetDatabase", RuntimePaths::GetGameAssetsRoot());
		const auto root = directory.GetPath();
		const auto atlasPath = root / "test.png";
		const auto fontPath = root / "test.font.json";
		const auto orphanPath = root / "orphan.png.meta";
		const auto staging = root / ".nem-copy-0123456789abcdef0123456789abcdef";
		std::filesystem::create_directory(staging);
		std::ofstream(staging / "unpublished.png") << "staged";
		std::ofstream(staging / "orphan.png.meta") << "{}";
		if (!AssetFileUtility::IsAssetCopyStagingDirectory(staging) ||
			AssetFileUtility::IsAssetCopyStagingDirectory(root / ".nem-copy-user") ||
			AssetFileUtility::IsAssetCopyStagingDirectory(root / ".nem-copy-0123456789abcdef0123456789abcdeg")) {
			return false;
		}
		std::ofstream(atlasPath) << "fixture";
		if (!JsonFile::Save(fontPath, nlohmann::json{ { "atlasTexture", "" }, { "custom", 17 } }) ||
			!JsonFile::Save(orphanPath, nlohmann::json{ { "unknown", 23 } })) {
			return false;
		}
		AssetDatabase database;
		database.Init();
		if (!database.RebuildMeta({ root })) {
			return false;
		}
		const auto* font = database.FindByPath(RuntimePaths::ToAssetPath(fontPath));
		const auto* atlas = database.FindByPath(RuntimePaths::ToAssetPath(atlasPath));
		if (!font || !atlas) {
			return false;
		}
		const AssetID fontID = font->guid;
		const AssetID atlasID = atlas->guid;
		// 作業先を索引へ登録せず、metaも生成しない
		if (database.FindByPath(RuntimePaths::ToAssetPath(staging / "unpublished.png")) ||
			std::filesystem::exists(staging / "unpublished.png.meta")) {
			return false;
		}
		const auto revision = database.GetStructureRevision();
		nlohmann::json data;
		// 走査は孤立metaと欠損Fontを診断するだけに留める
		bool passed = std::filesystem::exists(orphanPath) && JsonFile::TryLoad(fontPath, data) && data["atlasTexture"] == "";
		passed &= std::count_if(database.GetIssues().begin(), database.GetIssues().end(), [](const auto& issue) {
			return issue.type == AssetDatabaseIssueType::OrphanMeta || issue.type == AssetDatabaseIssueType::FontAtlasRepair;
		}) == 2;
		passed &= !database.RebuildMeta({ root, root / "missing" }) && database.Find(fontID) == font &&
			database.GetStructureRevision() == revision && !database.GetLastRebuildError().empty();

		// 検出後の元Asset復活を再確認する
		std::ofstream(root / "orphan.png") << "restored";
		passed &= !database.DeleteOrphanMeta(orphanPath) && std::filesystem::exists(orphanPath);
		std::filesystem::remove(root / "orphan.png");
		passed &= database.DeleteOrphanMeta(orphanPath) && !std::filesystem::exists(orphanPath);
		passed &= database.RepairFontAtlas(fontID, atlasID) && JsonFile::TryLoad(fontPath, data) &&
			data["atlasTexture"] == ToString(atlasID) && data["custom"] == 17;
		passed &= !database.RepairFontAtlas(fontID, atlasID);
		passed &= database.FindDependencies(fontID) == std::vector<AssetID>{ atlasID };

		// 独自拡張子と任意名Textureを同じ依存解析へ通す
		const auto effectPath = root / "test.prefab";
		passed &= JsonFile::Save(effectPath, nlohmann::json{
			{ "model", ToString(atlasID) },
			{ "textureOverrides", { { "arbitraryName", ToString(atlasID) } } }
		});
		const auto effectID = database.ImportOrGet(RuntimePaths::ToAssetPath(effectPath), AssetType::Prefab);
		passed &= effectID && database.FindDependencies(effectID) == std::vector<AssetID>{ atlasID };
		passed &= std::any_of(database.GetIssues().begin(), database.GetIssues().end(), [&](const auto& issue) {
			return issue.type == AssetDatabaseIssueType::ReferenceTypeMismatch && issue.assetID == effectID &&
				issue.referencedAssetID == atlasID && issue.expectedType == AssetType::Mesh;
		});
		std::ofstream(effectPath, std::ios::trunc) << "{";
		const bool rejected = !database.RefreshDependencies(effectID);
		passed &= rejected && database.FindDependencies(effectID) == std::vector<AssetID>{ atlasID };
		passed &= !database.RebuildMeta({ root }) && database.Find(fontID) == font;
		passed &= JsonFile::Save(effectPath, nlohmann::json::object());

		// meta保存失敗では索引へ新規公開しない
		const auto blockedPath = root / "blocked.png";
		std::ofstream(blockedPath) << "fixture";
		std::filesystem::create_directory(root / "blocked.png.meta");
		const auto beforeImport = database.GetStructureRevision();
		passed &= !database.ImportOrGet(RuntimePaths::ToAssetPath(blockedPath), AssetType::Texture) &&
			!database.FindByPath(RuntimePaths::ToAssetPath(blockedPath)) && database.GetStructureRevision() == beforeImport;
		std::filesystem::remove(root / "blocked.png.meta");
		passed &= static_cast<bool>(database.ImportOrGet(RuntimePaths::ToAssetPath(blockedPath), AssetType::Texture));
		passed &= database.GetStructureRevision() == beforeImport + 1;

		// 重複GUIDは旧索引を部分的に置き換えない
		const auto duplicatePath = root / "duplicate.png";
		std::ofstream(duplicatePath) << "fixture";
		AssetMeta duplicate = *database.Find(atlasID);
		passed &= AssetDatabase::WriteMetaFile(root / "duplicate.png.meta", duplicate);
		passed &= !database.RebuildMeta({ root }) && database.Find(fontID) == font;

		// 型の壊れたmetaは読込先と元ファイルを保持する
		const nlohmann::json metaSource = {{"custom", {{"enabled", true}}}, {"version", 99}};
		nlohmann::json metaDocument = {{"retained", true}};
		const auto retainedDocument = metaDocument;
		AssetMeta invalidMeta = duplicate;
		invalidMeta.importerVersion = 0;
		passed &= !AssetMetaStorage::BuildMetaDocument(invalidMeta, metaSource, metaDocument) &&
			metaDocument == retainedDocument;
		passed &= !AssetMetaStorage::BuildMetaDocument(duplicate, nlohmann::json::array(), metaDocument) &&
			metaDocument == retainedDocument;
		passed &= AssetMetaStorage::BuildMetaDocument(duplicate, metaSource, metaDocument) &&
			metaDocument["custom"] == metaSource["custom"] && metaDocument["guid"] == ToString(duplicate.guid) &&
			!metaDocument.contains("version") && metaSource.contains("version");

		// 旧Mesh設定を移行してもGUIDと他の設定を失わない
		AssetMeta legacyMesh = duplicate;
		legacyMesh.type = AssetType::Mesh;
		legacyMesh.importer = "MeshImporter";
		legacyMesh.importerSettings = {
			{ "generateAutomaticLODs", true }, { "lodTargetErrors", { 0.1f, 0.2f, 0.3f } },
			{ "manualLODMeshes", { ToString(atlasID) } }, { "lodTransition", "Dither" }, { "custom", true },
		};
		passed &= AssetMetaStorage::BuildMetaDocument(legacyMesh, metaSource, metaDocument) &&
			metaDocument["settings"] == nlohmann::json{ { "custom", true } } &&
			metaDocument["guid"] == ToString(legacyMesh.guid) && metaDocument["importerVersion"] == 4u &&
			metaDocument["custom"] == metaSource["custom"] && legacyMesh.importerSettings.size() == 5u;
		const auto legacyMeshPath = root / "legacy.obj.meta";
		metaDocument["settings"] = legacyMesh.importerSettings;
		metaDocument["importerVersion"] = 3u;
		AssetMeta migratedMesh;
		passed &= JsonFile::Save(legacyMeshPath, metaDocument) &&
			AssetDatabase::ReadMetaFile(legacyMeshPath, migratedMesh) && migratedMesh.guid == legacyMesh.guid &&
			migratedMesh.importerSettings == nlohmann::json{ { "custom", true } } &&
			JsonFile::TryLoad(legacyMeshPath, data) && data["settings"] == migratedMesh.importerSettings &&
			data["importerVersion"] == 4u;

		const auto invalidPath = root / "invalid.png.meta";
		passed &= JsonFile::Save(invalidPath, nlohmann::json{ { "schemaVersion", "bad" } });
		AssetMeta unchanged = duplicate;
		passed &= !AssetDatabase::ReadMetaFile(invalidPath, unchanged) && unchanged.guid == duplicate.guid;
		std::ofstream(invalidPath, std::ios::trunc) << "{";
		passed &= !AssetDatabase::WriteMetaFile(invalidPath, duplicate);
		// 小数・負値・桁あふれを番号として受け付けない
		std::filesystem::remove(invalidPath);
		passed &= AssetDatabase::WriteMetaFile(invalidPath, duplicate) && JsonFile::TryLoad(invalidPath, data);
		for (const nlohmann::json invalidVersion : { nlohmann::json(-1), nlohmann::json(1.5), nlohmann::json(4294967296ULL) }) {
			auto invalid = data;
			invalid["importerVersion"] = invalidVersion;
			passed &= JsonFile::Save(invalidPath, invalid) && !AssetDatabase::ReadMetaFile(invalidPath, unchanged);
		}
		auto invalidType = data;
		invalidType["type"] = "TextureTypo";
		passed &= JsonFile::Save(invalidPath, invalidType) && !AssetDatabase::ReadMetaFile(invalidPath, unchanged);
		passed &= !database.ImportOrGet(RuntimePaths::ToAssetPath(atlasPath), AssetType::Mesh);
		const auto beforeSettings = database.GetStructureRevision();
		passed &= database.UpdateImporterSettings(atlasID, nlohmann::json{ { "maxSize", 512 } }, 1) &&
			database.GetStructureRevision() == beforeSettings + 1;
		{
			TestFileReadLock lock(root / "test.png.meta");
			passed &= !database.UpdateImporterSettings(atlasID, nlohmann::json{ { "maxSize", 1024 } }, 1) &&
				database.Find(atlasID)->importerSettings["maxSize"] == 512;
		}
		return passed;
	}

	bool TestAssetDependencyCandidates() {

		using namespace Engine;
		const AssetID prefabID{ 1, 2 }, meshID{ 3, 4 }, audioID{ 5, 6 }, animationID{ 7, 8 }, textureID{ 9, 10 };
		const nlohmann::json data = {
			{ "PrefabAsset", ToString(prefabID) },
			{ "model", { { "guid", ToString(meshID) } } },
			{ "audio", { { "clip", ToString(audioID) }, { "playOnAwake", true }, { "volume", 1.0f } } },
			{ "state", { { "clip", ToString(animationID) }, { "wrapMode", "Loop" }, { "relativeTransform", false } } },
			{ "skinned", { { "clip", "Default" } } },
			{ "textures", { { "custom", ToString(textureID) } } },
			{ "opacityTexture", ToString(textureID) },
			{ "type", 4 }
		};
		AssetDependencyScanner::IDReferences candidates;
		AssetDependencyScanner::PathReferences paths;
		AssetDependencyScanner::ScanReferences(data, candidates, paths);
		const auto contains = [&](AssetID id, AssetType type) {
			const auto [begin, end] = candidates.equal_range(id);
			return std::any_of(begin, end, [type](const auto& candidate) { return candidate.second == type; });
		};
		bool passed = candidates.size() == 5 && paths.empty() && contains(prefabID, AssetType::Prefab) &&
			contains(meshID, AssetType::Mesh) && contains(audioID, AssetType::Audio) &&
			contains(animationID, AssetType::AnimationClip) && contains(textureID, AssetType::Texture);
		AssetDependencyScanner::ScanReferences({ { "mesh", ToString(textureID) }, { "texture", ToString(textureID) } }, candidates, paths);
		passed &= candidates.count(textureID) == 2 && contains(textureID, AssetType::Mesh) && contains(textureID, AssetType::Texture);
		return passed;
	}
}
