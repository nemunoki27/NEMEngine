#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/SerializedComponentInspectorDrawer.h>
#include <Engine/Core/World/Components/Lighting/Light2DComponent.h>

namespace Engine {

	class Light2DInspectorDrawer : public SerializedComponentInspectorDrawer<Light2DComponent> {
	public:

		Light2DInspectorDrawer() : SerializedComponentInspectorDrawer("Light2D", "Light2D") {}

	private:

		void DrawFields(const EditorPanelContext& context, ECSWorld& world, const Entity& entity, bool& anyItemActive) override;
	};
} // Engine
