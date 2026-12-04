#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Renderer/RenderPath/IRenderPass.h>
#include <Engine/Core/Rendering/Renderer/SceneComponentOverlay/SceneComponentOverlayCollector.h>
#include <Engine/Core/Rendering/Renderer/SceneComponentOverlay/SceneComponentOverlayRegistry.h>
#include <Engine/Core/Rendering/Renderer/SceneComponentOverlay/SceneComponentOverlayRenderer.h>

#include <array>

namespace Engine {

	//============================================================================
	//	EditorOverlayPass class
	//	エディタ専用のオーバーレイをViewに重ね描きするパス
	//============================================================================
	class EditorOverlayPass :
		public IRenderPass {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		EditorOverlayPass() = default;
		~EditorOverlayPass() override = default;

		void Execute(GraphicsCore& graphicsCore, const RenderPassPhaseBuckets& passBuckets, SceneExecutionContext& context) override;

		//--------- accessor -----------------------------------------------------

		RenderPathPassKind GetKind() const override { return RenderPathPassKind::EditorOverlay; }
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- variables ----------------------------------------------------

		struct CollectionStamp {

			uint64_t world = 0;
			uint64_t transform = 0;
			uint64_t data = 0;
			uint64_t light = 0;
			std::array<uint32_t, 4> dimensions{};
			Matrix4x4 viewProjection{};
			Matrix4x4 view{};
			Vector3 cameraPos{};
			float nearClip = 0.0f;
			float farClip = 0.0f;
			Color4 cameraColor{};
			Color4 disabledTint{};
			bool operator==(const CollectionStamp&) const = default;
		};

		CollectionStamp collectionStamp_{};
		SceneComponentOverlaySettings settings_{};
		SceneComponentOverlayRegistry registry_{};
		SceneComponentOverlayCollector collector_{};
		SceneComponentOverlayRenderer renderer_{};
		SceneComponentOverlayItemList items_{};
	};
} // Engine
