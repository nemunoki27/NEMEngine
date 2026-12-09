#include "EditorTextureHelper.h"

//============================================================================
//	EditorTextureHelper classMethods
//============================================================================

namespace Engine::EditorTextureHelper {

	namespace {

		const std::string kSearchIconKey = "searchFile.png";
	}

	std::string MakeEditorTexturePath(const std::string& category, const std::string& filename) {

		std::string path = kEditorTextureRoot;
		path += category;
		if (!path.empty() && path.back() != '/') {
			path += '/';
		}
		path += filename;
		return path;
	}

	ImTextureID GetImTextureID(const TextureUploadService& service, const std::string& key) {

		if (const auto* texture = service.GetTexture(key); texture && texture->valid) {
			return static_cast<ImTextureID>(texture->gpuHandle.ptr);
		}
		return ImTextureID{};
	}

	void RequestSearchIcon(TextureUploadService& service) {

		service.RequestTextureFile(kSearchIconKey, MakeEditorTexturePath("Project", kSearchIconKey));
	}

	ImTextureID GetSearchIcon(const TextureUploadService& service) {

		return GetImTextureID(service, kSearchIconKey);
	}
}
