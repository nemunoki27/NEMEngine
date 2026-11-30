#pragma once

//============================================================================
//	include
//============================================================================
#include "ShaderGraphPreviewFingerprint.h"

namespace Engine::ShaderGraphNodePreviewUtility {

	// プレビューで扱えるノードか確認する
	bool IsPreviewableNode(Engine::ShaderGraphNodeKind kind);
	// 出力を持つノードか確認する
	bool IsPreviewableNode(const Engine::ShaderGraphNode& node);
} // Engine::ShaderGraphNodePreviewUtility
