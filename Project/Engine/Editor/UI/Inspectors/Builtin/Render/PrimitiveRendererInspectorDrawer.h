#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/SerializedComponentInspectorDrawer.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Editor/UI/Inspectors/Common/ReflectedMaterialParameterDrawer.h>

namespace Engine {

	//============================================================================
	//	PrimitiveRendererInspectorDrawer class
	//	PrimitiveRendererComponentのインスペクター描画
	//============================================================================
	class PrimitiveRendererInspectorDrawer :
		public SerializedComponentInspectorDrawer<PrimitiveRendererComponent> {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		PrimitiveRendererInspectorDrawer() : SerializedComponentInspectorDrawer("Primitive Renderer", "PrimitiveRenderer") {}
		~PrimitiveRendererInspectorDrawer() = default;
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- variables ----------------------------------------------------

		// マテリアル既定値とreflection解決のためのキャッシュ
		ReflectedMaterialParameterDrawer materialParameterDrawer_{};

		//--------- functions ----------------------------------------------------

		// Componentの編集項目を表示する
		void DrawFields(const EditorPanelContext& context, ECSWorld& world,
			const Entity& entity, bool& anyItemActive) override;

	};
} // Engine
