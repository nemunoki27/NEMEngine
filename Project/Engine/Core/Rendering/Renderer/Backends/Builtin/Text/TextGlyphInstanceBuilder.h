#pragma once

//============================================================================
//	include
//============================================================================
#include "TextBatchResources.h"
#include <Engine/Core/World/Components/Rendering/TextRendererComponent.h>

namespace Engine::TextGlyphInstanceBuilder {

	// 配置済み文字から描画instanceを作成
	void AppendGlyphInstancesFromCache(Entity entity, const TextRendererComponent& renderer, const TextLayoutRuntimeComponent& cache,
		std::span<const TextLayoutGlyph> glyphs, std::span<const TextCharTransform> charTransforms,
		std::span<const TextCharAnimationPose> animationPoses,
		const Matrix4x4& worldMatrix, const Matrix4x4& uvMatrix, const ShineHighlightData& shine,
		std::vector<TextVSInstanceData>& outVS, std::vector<TextPSInstanceData>& outPS,
		const Color4& instanceColor = Color4::White());
}
