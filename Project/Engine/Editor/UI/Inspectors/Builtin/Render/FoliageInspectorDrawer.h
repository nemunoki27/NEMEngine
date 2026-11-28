#pragma once

#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>
#include <Engine/Editor/UI/Inspectors/Common/SerializedComponentInspectorDrawer.h>

namespace Engine {

	template<class T>
	class FoliageInspectorDrawer final : public SerializedComponentInspectorDrawer<T> {
	public:
		FoliageInspectorDrawer();
	private:
		void DrawFields(const EditorPanelContext& context, ECSWorld& world, const Entity& entity, bool& active) override;
		void CopyEditFields(const T& source, T& draft) const override;
		void ApplyPreview(ECSWorld& world, const Entity& entity, const T& draft) override;
		void SerializeDraft(ECSWorld& world, const Entity& entity, const T& draft, nlohmann::json& out) const override;
	};

	using FoliageRendererInspectorDrawer = FoliageInspectorDrawer<FoliageRendererComponent>;
	using FoliageMotionInspectorDrawer = FoliageInspectorDrawer<FoliageMotionComponent>;
}
