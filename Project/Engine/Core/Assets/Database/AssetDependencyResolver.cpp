#include "AssetDependencyResolver.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetFileUtility.h>
#include <Engine/Core/Assets/Database/AssetDependencyScanner.h>
#include <Engine/Core/Assets/Utility/AssetTypeResolver.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/World/Scene/Serialization/SceneAssetStorage.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphArtifactCache.h>
#include <Engine/Core/Rendering/Shaders/ShaderCook.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Core/Foundation/Serialization/ContentHash.h>
#include <Engine/Core/Foundation/Serialization/StorageFileUtility.h>

// c++
#include <algorithm>
#include <span>
#include <stdexcept>

using namespace Engine;
using AssetFileUtility::LoadJsonFileNoThrow;

namespace {

	constexpr uint32_t kCacheVersion = 1;
	constexpr size_t kMaxCacheSize = 64u * 1024u * 1024u;

	nlohmann::json MakeReferenceFields(const nlohmann::json& data) {

		nlohmann::json fields = nlohmann::json::object();
		for (const char* key : {"shader", "shaderGraph", "ExternalActors"}) {
			if (data.contains(key)) fields[key] = data[key];
		}
		// ペイントの画像本体は不要
		const auto sources = data.find("paintSources");
		if (sources != data.end() && sources->is_object()) {
			for (const auto& [id, source] : sources->items()) {
				if (source.contains("type")) fields["paintSources"][id]["type"] = source["type"];
			}
		}
		return fields;
	}
}

AssetDependencyResolver::ScanCache::ScanCache(const std::filesystem::path& path) : path_(path) {

	std::vector<uint8_t> bytes;
	if (!AssetFileUtility::ReadBytes(path, bytes, kMaxCacheSize) || bytes.size() <= 64u) return;
	const auto payload = std::span<const uint8_t>(bytes).subspan(64);
	const std::string hash(reinterpret_cast<const char*>(bytes.data()), 64);
	if (ContentHash::SHA256(payload) != hash) return;
	auto cache = nlohmann::json::from_cbor(payload.begin(), payload.end(), true, false);
	if (cache.is_object() && cache.contains("version") && cache["version"] == kCacheVersion &&
		cache.contains("files") && cache["files"].is_object()) {
		previous_.swap(cache["files"]);
	}
}

bool AssetDependencyResolver::ScanCache::Scan(const AssetMeta& meta, const std::filesystem::path& fullPath, nlohmann::json& data,
	AssetDependencyScanner::IDReferences& ids, AssetDependencyScanner::PathReferences& paths) {

	std::vector<uint8_t> bytes;
	if (!AssetFileUtility::ReadBytes(fullPath, bytes, kMaxCacheSize)) return false;
	// 同じサイズ・日時で置き換えられた場合も再解析する
	const std::string hash = ContentHash::SHA256(bytes);
	if (hash.empty()) return false;
	std::error_code error;
	const auto modified = std::filesystem::last_write_time(fullPath, error);
	if (error) return false;
	const nlohmann::json version = {ToString(meta.guid), meta.type, meta.importerVersion, bytes.size(), modified.time_since_epoch().count(), hash};
	const auto found = previous_.find(meta.assetPath);
	if (found != previous_.end() && found->is_object() && found->contains("version") && (*found)["version"] == version) {
		try {
			for (const auto& ref : found->at("ids")) {
				const auto id = TryParseAssetGUID32Hex(ref.at(0).get_ref<const std::string&>());
				if (!id) throw std::runtime_error("invalid cached asset id");
				ids.emplace(*id, ref.at(1).get<AssetType>());
			}
			for (const auto& ref : found->at("paths")) {
				paths.emplace(ref.at(0).get<std::string>(), ref.at(1).get<AssetType>());
			}
			data = found->at("fields");
			current_[meta.assetPath] = std::move(*found);
			++hits_;
			return true;
		} catch (const std::exception&) {
			ids.clear();
			paths.clear();
		}
	}

	data = nlohmann::json::parse(bytes, nullptr, false);
	if (!data.is_object() && !data.is_array()) return false;
	AssetDependencyScanner::ScanReferences(data, ids, paths);
	auto& entry = current_[meta.assetPath];
	entry["version"] = version;
	entry["fields"] = MakeReferenceFields(data);
	auto& references = entry["ids"] = nlohmann::json::array();
	auto& pathReferences = entry["paths"] = nlohmann::json::array();
	for (const auto& [id, type] : ids) references.push_back({ToString(id), type});
	for (const auto& [path, type] : paths) pathReferences.push_back({path, type});
	return true;
}

bool AssetDependencyResolver::ScanCache::Save() const {

	if (hits_ == current_.size() && hits_ == previous_.size()) return true;
	const auto bytes = nlohmann::json::to_cbor(nlohmann::json{{"version", kCacheVersion}, {"files", current_}});
	std::string output = ContentHash::SHA256(bytes);
	if (output.empty() || kMaxCacheSize < output.size() + bytes.size()) return false;
	output.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
	return StorageFileUtility::WriteBytes(path_, output);
}

std::vector<Engine::AssetID> AssetDependencyResolver::ExtractDependencies(const AssetDatabase& database, const AssetMeta& meta,
	std::vector<AssetDatabaseIssue>& issues, ScanCache* cache) {

	std::vector<AssetID> dependencies;

	const std::filesystem::path fullPath = database.ResolveAssetPath(meta.assetPath);
	if (fullPath.empty()) {
		return dependencies;
	}
	// 独自拡張子のJSONも解析し、Font本体やShaderソースは除く
	if (!AssetTypeResolver::IsJsonAssetFile(meta.type, fullPath)) {
		return dependencies;
	}

	nlohmann::json data;
	std::string diagnostic;
	AssetDependencyScanner::IDReferences candidates;
	AssetDependencyScanner::PathReferences pathCandidates;
	const bool product = !cache && RuntimePaths::IsProductBuild();
	const bool scanned = cache && cache->Scan(meta, fullPath, data, candidates, pathCandidates);
	if (!scanned && (!JsonFile::TryLoad(fullPath, data, &diagnostic) || (!data.is_object() && !data.is_array()))) {
		throw std::runtime_error("Asset dependency read failed: " + meta.assetPath + " " + diagnostic);
	}
	if (product && data.is_object()) {
		// 製品のシェーダーソース参照はCook済みデータが所有する
		if (meta.type == AssetType::Shader) {
			data.erase("stages");
			data.erase("sourceShader");
		}
		// 製品では編集用ピッキングの依存先を使用しない
		if (meta.type == AssetType::Material &&
			data.contains("passes") && data["passes"].is_array()) {
			auto& passes = data["passes"];
			passes.erase(std::remove_if(passes.begin(), passes.end(),
				[](const nlohmann::json& pass) {
					return pass.is_object() && pass.value("passKind", "") == "EditorPicking";
				}), passes.end());
		}
	}

	// 既知の参照キー配下からGUIDとシェーダー等の論理パスを収集する
	if (!scanned) AssetDependencyScanner::ScanReferences(data, candidates, pathCandidates);
	// シーンから分離したActor内のスクリプト参照も依存先へ含める
	if (meta.type == AssetType::Scene && data.contains("ExternalActors") && data["ExternalActors"].is_array()) {
		const auto actorRoot = SceneAssetStorage::ResolveActorRoot(fullPath, meta.guid);
		for (const auto& actorID : data["ExternalActors"]) {
			if (!actorID.is_string() || !TryParseUUID16Hex(actorID.get<std::string>())) {
				throw std::runtime_error("Invalid ExternalActor ID: " + meta.assetPath);
			}
			const auto actorPath = actorRoot / (actorID.get<std::string>() + ".actor.json");
			nlohmann::json actor;
			if (!JsonFile::TryLoad(actorPath, actor, &diagnostic) || !actor.is_object()) {
				throw std::runtime_error("ExternalActor read failed: " + Algorithm::PathToUTF8(actorPath) + " " + diagnostic);
			}
			AssetDependencyScanner::ScanReferences(actor, candidates, pathCandidates);
		}
	}
	// 編集時の派生参照は元グラフから再生成され、通常アセットには登録されない
	if (!product && meta.type == AssetType::Material) {
		AssetID graphID = ParseAssetReference(data, "shader", nullptr, AssetType::Unknown);
		if (!graphID) graphID = ParseAssetReference(data, "shaderGraph", nullptr, AssetType::ShaderGraph);
		const AssetMeta* graphMeta = database.Find(graphID);
		if (graphMeta && graphMeta->type == AssetType::ShaderGraph) {
			const auto graphData = LoadJsonFileNoThrow(database.ResolveFullPath(graphID));
			if (graphData.is_object() && graphData.contains("domain") && graphData["domain"].is_string() &&
				graphData.contains("target") && graphData["target"].is_string()) {
				// 参照IDに必要な種別だけを読み、ノードの解析はインポーターへ任せる
				ShaderGraphAsset graph;
				graph.domain = EnumAdapter<ShaderGraphDomain>::FromString(
					graphData["domain"].get<std::string>()).value_or(ShaderGraphDomain::Surface);
				graph.target = EnumAdapter<ShaderGraphTarget>::FromString(
					graphData["target"].get<std::string>()).value_or(ShaderGraphTarget::Mesh);
				const auto artifact = ShaderGraphArtifactCache::DescribeReferences(graph, graphID);
				const auto removeGenerated = [&](AssetID id, AssetType type) {
					auto [found, end] = candidates.equal_range(id);
					while (found != end) {
						if (found->second == type) {
							found = candidates.erase(found);
						} else {
							++found;
						}
					}
				};
				artifact.ForEachTarget([&](auto& target) {
					for (const AssetID id : { target.opaqueShaderID, target.transparentShaderID, target.particleGPUShaderID,
						target.depthShaderID, target.pickingShaderID, target.outlineShaderID, target.computeShaderID,
						target.rayTracingShaderID }) {
						removeGenerated(id, AssetType::Shader);
					}
					for (const AssetID id : { target.opaquePipelineID, target.transparentPipelineID,
						target.depthPipelineID, target.pickingPipelineID, target.outlinePipelineID, target.computePipelineID,
						target.rayTracingPipelineID }) {
						removeGenerated(id, AssetType::RenderPipeline);
					}
				});
			}
		}
	}
	for (const auto& [assetPath, expectedType] : pathCandidates) {

		const AssetMeta* referenced = database.FindByPath(assetPath);
		if (!referenced) {
			issues.push_back({ AssetDatabaseIssueType::MissingReference, meta.guid, {},
				expectedType, AssetType::Unknown, meta.assetPath, assetPath,
				"missing path reference" });
			continue;
		}
		const auto [begin, end] = candidates.equal_range(referenced->guid);
		if (!std::any_of(begin, end, [expectedType](const auto& candidate) { return candidate.second == expectedType; })) {
			candidates.emplace(referenced->guid, expectedType);
		}
	}

	dependencies.reserve(candidates.size());
	for (const auto& [referencedID, expectedType] : candidates) {

		const AssetMeta* referenced = database.Find(referencedID);
		AssetType actualType = referenced ? referenced->type : AssetType::Unknown;
		// 製品の派生Shaderは元ファイルを必要としない
		const auto sources = data.find("paintSources");
		bool embedded = false;
		if (!referenced && (meta.type == AssetType::Scene || meta.type == AssetType::Prefab) &&
			sources != data.end() && sources->is_object()) {
			const auto source = sources->find(ToString(referencedID));
			if (source != sources->end() && source->is_object() && source->contains("type")) {
				if ((*source)["type"] == "Texture") actualType = AssetType::Texture;
				if ((*source)["type"] == "PaintAtlas") actualType = AssetType::PaintAtlas;
				embedded = actualType != AssetType::Unknown;
			}
		}
		const bool resolved = referenced || embedded ||
			(product && ShaderCook::TryGetAssetType(referencedID, actualType));
		if (!resolved) {

			issues.push_back({ AssetDatabaseIssueType::MissingReference, meta.guid, referencedID,
				expectedType, AssetType::Unknown, meta.assetPath, {}, "missing reference" });
		} else if (!IsAssetTypeCompatible(expectedType, actualType)) {

			issues.push_back({ AssetDatabaseIssueType::ReferenceTypeMismatch, meta.guid, referencedID,
					expectedType, actualType, meta.assetPath, referenced ? referenced->assetPath : std::string{}, "type mismatch" });
		}
		dependencies.emplace_back(referencedID);
	}
	// キャッシュから復元した参照も同じ順序で比較する
	std::sort(dependencies.begin(), dependencies.end());
	dependencies.erase(std::unique(dependencies.begin(), dependencies.end()), dependencies.end());
	return dependencies;
}
