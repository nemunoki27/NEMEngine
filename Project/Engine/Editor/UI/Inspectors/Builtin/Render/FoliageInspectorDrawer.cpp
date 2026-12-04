#include "FoliageInspectorDrawer.h"

#include <Engine/Editor/UI/Inspectors/Common/InspectorPresentation.h>

using namespace Engine;

template<class T>
FoliageInspectorDrawer<T>::FoliageInspectorDrawer() :
	SerializedComponentInspectorDrawer<T>(std::is_same_v<T, FoliageMotionComponent> ? "Foliage Motion" : "Foliage Renderer",
		std::is_same_v<T, FoliageMotionComponent> ? "FoliageMotion" : "FoliageRenderer") {
}

template<class T>
void FoliageInspectorDrawer<T>::CopyEditFields(const T& source, T& draft) const {

	draft.enabled = source.enabled;
	draft.windMultiplier = source.windMultiplier;
	draft.contactEnabled = source.contactEnabled;
	draft.collisionMask = source.collisionMask;
	draft.windCollisionMask = source.windCollisionMask;
	if constexpr (std::is_same_v<T, FoliageMotionComponent>) {
		draft.foliage = source.foliage;
		draft.deformRaytracing = source.deformRaytracing;
	}
}

template<class T>
void FoliageInspectorDrawer<T>::ApplyPreview(ECSWorld& world, const Entity& entity, const T& draft) {

	CopyEditFields(draft, world.GetComponent<T>(entity));
	world.MarkComponentModified<T>(entity);
}

template<class T>
void FoliageInspectorDrawer<T>::SerializeDraft(ECSWorld& world, const Entity& entity, const T& draft, nlohmann::json& out) const {

	out = draft;
	if constexpr (std::is_same_v<T, FoliageRendererComponent>) {
		nlohmann::json current = world.GetComponent<T>(entity);
		out["layers"] = std::move(current["layers"]);
	}
}

template<class T>
void FoliageInspectorDrawer<T>::DrawFields(const EditorPanelContext& context, ECSWorld& world, const Entity& entity, bool& active) {

	auto& draft = this->GetDraft();
	const auto field = [&](ValueEditResult edit) { this->PushEditResult(edit, active); };
	field(MyGUI::CheckboxField("Enabled", draft.enabled));
	if constexpr (std::is_same_v<T, FoliageMotionComponent>)
		field(MyGUI::AssetReferenceField("Foliage Asset", draft.foliage, context.editorContext->assetDatabase, {AssetType::Foliage}));
	field(MyGUI::DragFloat("Wind Multiplier", draft.windMultiplier, {.dragSpeed = 0.01f, .minValue = 0, .maxValue = 100}));
	field(DrawInspectorMask(context, "Wind Collision Layers", draft.windCollisionMask, InspectorMaskDomain::Collision));
	field(MyGUI::CheckboxField("React to Contact", draft.contactEnabled));
	if (draft.contactEnabled)
		field(DrawInspectorMask(context, "Contact Collision Layers", draft.collisionMask, InspectorMaskDomain::Collision));
	if constexpr (std::is_same_v<T, FoliageMotionComponent>) {
		field(MyGUI::CheckboxField("Apply Deformation to Ray Tracing", draft.deformRaytracing));
	} else {
		size_t count = 0;
		for (const auto& layer : world.GetComponent<T>(entity).layers) count += layer.instances.size();
		MyGUI::TextUInt64("Instance Count", count);
	}
}

template class Engine::FoliageInspectorDrawer<FoliageMotionComponent>;
template class Engine::FoliageInspectorDrawer<FoliageRendererComponent>;
