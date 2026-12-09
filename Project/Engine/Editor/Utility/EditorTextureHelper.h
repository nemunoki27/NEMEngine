#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Textures/TextureUploadService.h>

// c++
#include <string>

#include <imgui.h>

namespace Engine::EditorTextureHelper {

	constexpr const char* kEditorTextureRoot = "Engine/Assets/Textures/Editor/";

	// Editor専用アイコンは論理パスで扱い、RuntimePaths側で実ファイルへ解決する
	std::string MakeEditorTexturePath(const std::string& category, const std::string& filename);

	// アイコンのテクスチャが描画可能な場合にIDを返す
	ImTextureID GetImTextureID(const TextureUploadService& service, const std::string& key);

	// 検索欄共通のアイコンを読み込む
	void RequestSearchIcon(TextureUploadService& service);
	ImTextureID GetSearchIcon(const TextureUploadService& service);
}
