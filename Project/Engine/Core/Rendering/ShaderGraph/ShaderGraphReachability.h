#pragma once

//============================================================================
//	include
//============================================================================
#include "ShaderGraphAsset.h"

// c++
#include <span>

namespace Engine { struct ShaderGraphDiagnostic; }

namespace Engine::ShaderGraphReachability {

	// 指定ノードの入力へつながる部分だけを残す
	void Retain(ShaderGraphAsset& graph, UUID root, std::span<const uint32_t> inputSlots = {},
		bool retainParameters = false);

	// 描画用Graphから中継点を除き、接続元を保持する
	bool ResolveRedirects(ShaderGraphAsset& graph, std::vector<ShaderGraphDiagnostic>& diagnostics);
} // Engine::ShaderGraphReachability
