#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/SerializedComponentInspectorDrawer.h>
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>

namespace Engine {

	class MeshFilterInspectorDrawer : public SerializedComponentInspectorDrawer<MeshFilterComponent> {
	public:
		MeshFilterInspectorDrawer() : SerializedComponentInspectorDrawer("Mesh Filter", "MeshFilter") {}

	private:
		void DrawFields(const EditorPanelContext& context, ECSWorld& world, const Entity& entity, bool& anyItemActive) override;
	};
} // Engine
