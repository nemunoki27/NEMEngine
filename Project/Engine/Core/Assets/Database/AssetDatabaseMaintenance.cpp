#include "AssetDatabase.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetMaintenance.h>
#include <Engine/Core/Assets/Utility/AssetTypeResolver.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Foundation/Utility/ScopedValue.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>

// c++
#include <algorithm>
#include <unordered_set>

bool Engine::AssetDatabase::DeleteOrphanMeta(const std::filesystem::path& metaPath) {

	// 検出済みの対象だけを操作し、復活したAssetのmetaを保護する
	const auto found = std::find_if(issues_.begin(), issues_.end(), [&](const auto& issue) {
		return issue.type == AssetDatabaseIssueType::OrphanMeta &&
			Algorithm::PathFromUTF8(issue.relatedPath).lexically_normal() == metaPath.lexically_normal();
	});
	if (found == issues_.end() || metaPath.extension() != L".meta") {
		return false;
	}
	std::error_code error;
	auto assetPath = metaPath;
	assetPath.replace_extension();
	if (std::filesystem::exists(assetPath, error) || error) {
		return false;
	}
	if (!std::filesystem::remove(metaPath, error) || error) {
		return false;
	}
	Logger::Output(LogType::Engine, "[AssetDatabase] 孤立metaを削除しました path={}", Algorithm::PathToUTF8(metaPath));
	issues_.erase(found);
	return true;
}

bool Engine::AssetDatabase::RepairFontAtlas(AssetID fontID, AssetID atlasID, std::string* diagnostic) {

	if (diagnostic) {
		diagnostic->clear();
	}
	if (!AssetMaintenance::RepairFontAtlas(*this, fontID, atlasID)) {
		return false;
	}
	// 書込成功後に参照と診断を更新する
	const bool indexed = RefreshDependencies(fontID);
	std::erase_if(issues_, [fontID](const auto& issue) {
		return issue.assetID == fontID && issue.type == AssetDatabaseIssueType::FontAtlasRepair;
	});
	++structureRevision_;
	if (!indexed && diagnostic) {
		*diagnostic = "Atlas参照は保存しましたが索引の更新に失敗しました 再検査してください";
	}
	return true;
}

bool Engine::AssetDatabase::PrepareFileChanges(const std::vector<std::string>& removedPaths,
	const std::vector<std::filesystem::path>& addedFiles) {

	DetachIndex();
	std::unordered_set<AssetID> changed;
	std::unordered_set<AssetID> refresh;
	std::unordered_set<std::string> changedKeys;
	for (const auto& path : removedPaths) {
		const auto key = NormalizeLookupKey(path);
		changedKeys.insert(key);
		const auto found = index_->pathToGuid.find(key);
		if (found == index_->pathToGuid.end()) continue;
		const AssetID id = found->second;
		changed.insert(id);
		const auto& metadata = index_->guidToMeta.at(id);
		for (AssetID dependency : metadata.dependencies) {
			auto referencers = index_->referencersByGuid.find(dependency);
			if (referencers == index_->referencersByGuid.end()) continue;
			std::erase(referencers->second, id);
			if (referencers->second.empty()) index_->referencersByGuid.erase(referencers);
		}
		index_->guidToMeta.erase(id);
		index_->pathToGuid.erase(found);
	}

	{
		const ScopedValue building(buildingIndex_, true);
		for (const auto& file : addedFiles) {
			const std::string path = RuntimePaths::ToAssetPath(file);
			if (path.empty()) return false;
			changedKeys.insert(NormalizeLookupKey(path));
			const AssetID id = ImportOrGet(path, AssetTypeResolver::GuessByPath(file));
			if (!id) return false;
			changed.insert(id);
		}
	}

	for (const AssetID id : changed) {
		if (index_->guidToMeta.contains(id)) refresh.insert(id);
		const auto& referencers = FindReferencers(id);
		refresh.insert(referencers.begin(), referencers.end());
	}
	for (const auto& issue : issues_) {
		if (issue.type == AssetDatabaseIssueType::MissingReference && !issue.relatedPath.empty() &&
			changedKeys.contains(NormalizeLookupKey(issue.relatedPath))) refresh.insert(issue.assetID);
	}
	std::erase_if(issues_, [&](const AssetDatabaseIssue& issue) {
		return (changed.contains(issue.assetID) && !index_->guidToMeta.contains(issue.assetID)) ||
			(refresh.contains(issue.assetID) && (issue.type == AssetDatabaseIssueType::MissingReference ||
				issue.type == AssetDatabaseIssueType::ReferenceTypeMismatch));
	});
	for (const AssetID id : refresh) {
		auto found = index_->guidToMeta.find(id);
		if (found == index_->guidToMeta.end()) continue;
		auto& metadata = found->second;
		for (const AssetID dependency : metadata.dependencies) {
			auto referencers = index_->referencersByGuid.find(dependency);
			if (referencers == index_->referencersByGuid.end()) continue;
			std::erase(referencers->second, id);
			if (referencers->second.empty()) index_->referencersByGuid.erase(referencers);
		}
		metadata.dependencies = ExtractDependencies(metadata);
		for (const AssetID dependency : metadata.dependencies) index_->referencersByGuid[dependency].push_back(id);
	}
	return true;
}

bool Engine::AssetDatabase::PublishFileChanges(AssetDatabase& prepared, uint64_t structureRevision, uint64_t contentRevision) {

	if (structureRevision_ != structureRevision || contentRevision_ != contentRevision) return false;
	index_.swap(prepared.index_);
	issues_.swap(prepared.issues_);
	scanRoots_.swap(prepared.scanRoots_);
	lastRebuildError_.clear();
	++structureRevision_;
	return true;
}
