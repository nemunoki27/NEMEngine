#include "AssetDependencyScanner.h"

//============================================================================
//	AssetDependencyScanner functions
//============================================================================

namespace Engine::AssetDependencyScanner {

	// 同じ参照先でも異なる期待型を捨てずに検査へ渡す
	template<class Map, class Key>
	void AddReference(Map& references, const Key& key, AssetType type) {

		auto [entry, end] = references.equal_range(key);
		while (entry != end) {
			if (entry->second == type || type == AssetType::Unknown) {
				return;
			}
			if (entry->second == AssetType::Unknown) {
				entry = references.erase(entry);
			} else {
				++entry;
			}
		}
		references.emplace(key, type);
	}

	const std::unordered_map<std::string, Engine::AssetType>& ReferenceKeyMap() {

		static const std::unordered_map<std::string, Engine::AssetType> kMap = {
			{ "mesh", Engine::AssetType::Mesh },
			{ "sharedMesh", Engine::AssetType::Mesh },
			{ "model", Engine::AssetType::Mesh },
			{ "foliage", Engine::AssetType::Foliage },
			{ "material", Engine::AssetType::Material },
			{ "sharedMaterial", Engine::AssetType::Material },
			{ "materials", Engine::AssetType::Material },
			{ "materialGuid", Engine::AssetType::Material },
			{ "shaderGraph", Engine::AssetType::ShaderGraph },
			{ "subGraph", Engine::AssetType::ShaderGraph },
			{ "texture", Engine::AssetType::Texture },
			{ "maskTexture", Engine::AssetType::Texture },
			{ "paintAtlas", Engine::AssetType::PaintAtlas },
			{ "paintMaterial", Engine::AssetType::Material },
			{ "baseHeightTextures", Engine::AssetType::Texture },
			{ "heightTexture", Engine::AssetType::Texture },
			{ "rampTexture", Engine::AssetType::Texture },
			{ "particleNormalTexture", Engine::AssetType::Texture },
			{ "field", Engine::AssetType::Unknown },
			{ "heightmap", Engine::AssetType::Texture },
			{ "baseColorTexture", Engine::AssetType::Texture },
			{ "spriteTexture", Engine::AssetType::Texture },
			{ "normalTexture", Engine::AssetType::Texture },
			{ "metallicRoughnessTexture", Engine::AssetType::Texture },
			{ "metallicTexture", Engine::AssetType::Texture },
			{ "roughnessTexture", Engine::AssetType::Texture },
			{ "displacementTexture", Engine::AssetType::Texture },
			{ "emissiveTexture", Engine::AssetType::Texture },
			{ "occlusionTexture", Engine::AssetType::Texture },
			{ "specularTexture", Engine::AssetType::Texture },
			{ "opacityTexture", Engine::AssetType::Texture },
			{ "font", Engine::AssetType::Font },
			{ "atlasTexture", Engine::AssetType::Texture },
			{ "audioClip", Engine::AssetType::Audio },
			{ "sound", Engine::AssetType::Audio },
			{ "script", Engine::AssetType::Script },
			{ "scriptAsset", Engine::AssetType::Script },
			{ "prefab", Engine::AssetType::Prefab },
			{ "prefabAsset", Engine::AssetType::Prefab },
			{ "PrefabAsset", Engine::AssetType::Prefab },
			{ "shader", Engine::AssetType::Shader },
			{ "shaderOverride", Engine::AssetType::Shader },
			{ "sourceShader", Engine::AssetType::Shader },
			{ "functionFileAsset", Engine::AssetType::Shader },
			{ "file", Engine::AssetType::Shader },
			{ "pipeline", Engine::AssetType::RenderPipeline },
			{ "targetTexture", Engine::AssetType::RenderTexture },

			{ "renderPasses", Engine::AssetType::RenderPasses },
			{ "animationClip", Engine::AssetType::AnimationClip },
			{ "translationAsset", Engine::AssetType::Unknown },
			{ "rotationAsset", Engine::AssetType::Unknown },
			{ "scaleAsset", Engine::AssetType::Unknown },
			{ "colorAsset", Engine::AssetType::Unknown },
			{ "timeline", Engine::AssetType::Timeline },
			{ "scene", Engine::AssetType::Scene },
			{ "activeScene", Engine::AssetType::Scene },
			{ "assetId", Engine::AssetType::Unknown },
			{ "controller", Engine::AssetType::Unknown },
		};
		return kMap;
	}

	void TryCollectReference(const nlohmann::json& value,
		Engine::AssetType expectedType,
		IDReferences& outIDs, PathReferences& outPaths) {

		// 参照キー内のobjectは実行時の読込形式と揃える
		if (value.is_object()) {
			for (const char* key : { "guid", "assetGuid", "asset", "id", "assetId" }) {
				const auto found = value.find(key);
				if (found != value.end() && found->is_string() && !found->get_ref<const std::string&>().empty()) {
					if (expectedType == AssetType::Shader && value.contains("type") && value["type"] == "ShaderGraph") expectedType = AssetType::ShaderGraph;
					TryCollectReference(*found, expectedType, outIDs, outPaths);
					return;
				}
			}
			return;
		}
		if (!value.is_string()) {
			return;
		}
		const auto& reference = value.get_ref<const std::string&>();
		static const std::string emptyGUID = ToString(AssetID{});
		if (reference.empty() || reference == emptyGUID) return;
		const std::optional<Engine::AssetID> parsed =
			Engine::TryParseAssetGUID32Hex(reference);
		if (parsed) {
			// 型なし候補より保存形式から確定した型を優先する
			AddReference(outIDs, *parsed, expectedType);
			return;
		}
		if (expectedType != Engine::AssetType::Unknown) {

			AddReference(outPaths, reference, expectedType);
		}
	}

	void ScanReferences(const nlohmann::json& node,
		IDReferences& outIDs, PathReferences& outPaths, bool includeUnclassified) {

		if (node.is_object()) {

			// トラックの種類からクリップ固有のアセット参照を解決する
			if (node.contains("kind") && node["kind"].is_string() && node.contains("clips") && node["clips"].is_array()) {
				const auto& kind = node["kind"].get_ref<const std::string&>();
				const auto type = kind == "Prefab" ? AssetType::Prefab : kind == "Audio" ? AssetType::Audio :
					kind == "Property" ? AssetType::AnimationClip : AssetType::Unknown;
				if (type != AssetType::Unknown) for (const auto& clip : node["clips"]) {
					const auto data = clip.find("data");
					if (data != clip.end() && data->is_object() && data->contains("asset"))
						TryCollectReference((*data)["asset"], type, outIDs, outPaths);
				}
			}

			// 省略可能な再生設定に依存せず、コンポーネント名からクリップ参照を拾う
			const auto textAnimation = node.find("TextCharAnimation");
			if (textAnimation != node.end() && textAnimation->is_object() && textAnimation->contains("clip")) {
				TryCollectReference(textAnimation->at("clip"), AssetType::AnimationClip, outIDs, outPaths);
			}

			// clip名を使うSkinnedAnimationとAsset参照を区別する
			if (node.contains("clip")) {
				if (node.contains("playOnAwake") && node.contains("volume")) {
					TryCollectReference(node["clip"], AssetType::Audio, outIDs, outPaths);
				} else if (node.contains("wrapMode") && node.contains("relativeTransform")) {
					TryCollectReference(node["clip"], AssetType::AnimationClip, outIDs, outPaths);
				}
			}
			// 任意名のTexture overrideも依存先へ含める
			for (const char* key : { "textureOverrides", "textures" }) {
				const auto found = node.find(key);
				if (found != node.end() && found->is_object()) {
					for (const auto& texture : *found) {
						TryCollectReference(texture, AssetType::Texture, outIDs, outPaths);
					}
				}
			}
			// EntityRefの所有アセットもシーン削除時の参照保護に含める
			if (node.contains("kind") && node.contains("sourceAsset") && node.contains("localFileId")) {
				TryCollectReference(node["sourceAsset"], Engine::AssetType::Unknown, outIDs, outPaths);
			}

			// Material Instanceのrecord形式ではTexture GUIDがvalue配下に保存される
			if (node.contains("id") &&
				node.contains("name") &&
				node.contains("value")) {

				TryCollectReference(
					node["value"],
					Engine::AssetType::Texture,
					outIDs, outPaths);
			}
			// Shader GraphのTexture2D既定値も生成Material作成前から依存として保持する
			if (node.contains("type") && node["type"].is_string() && node["type"] == "Texture2D" &&
				node.contains("defaultValue")) {

				TryCollectReference(
					node["defaultValue"],
					Engine::AssetType::Texture,
					outIDs, outPaths);
			}

			const auto& keyMap = ReferenceKeyMap();
			for (auto it = node.begin(); it != node.end(); ++it) {

				const auto found = keyMap.find(it.key());
				if (found != keyMap.end()) {

					if (it->is_array()) {
						for (const auto& element : *it) {
							TryCollectReference(element, found->second,
								outIDs, outPaths);
						}
					} else {
						TryCollectReference(*it, found->second,
							outIDs, outPaths);
					}
				}
				// 参照キーでなくても、ネストした参照を拾うため再帰する
				ScanReferences(*it, outIDs, outPaths, includeUnclassified);
			}
		} else if (node.is_array()) {

			for (const auto& element : node) {
				ScanReferences(element, outIDs, outPaths, includeUnclassified);
			}
		} else if (includeUnclassified && node.is_string()) {

			// Buildは既存Assetと照合するため型なしGUIDも候補にする
			TryCollectReference(node, AssetType::Unknown, outIDs, outPaths);
		}
	}
}
