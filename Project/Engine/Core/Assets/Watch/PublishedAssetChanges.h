#pragma once

#include <Engine/Core/Assets/AssetTypes.h>
#include <filesystem>
#include <vector>

namespace Engine {
	class AssetDatabase;
}

namespace Engine::PublishedAssetChanges {

	// エディターで生成したファイルとmetaを登録する
	AssetID Import(AssetDatabase& database, const std::string& path, AssetType type);
	// エディター内で確定した文書の保存通知を記録する
	void RecordDocumentWrite(AssetDatabase& database, AssetID asset);
	// 索引に反映済みのmetaを監視側で再処理しない
	void RecordMetadataWrite(AssetDatabase& database, AssetID asset);
	bool Matches(const AssetDatabase& database, const std::filesystem::path& path);
	bool CollectAdditions(const AssetDatabase& database, uint64_t previous, std::vector<AssetID>& additions);
}
