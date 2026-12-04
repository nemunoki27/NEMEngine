#include "LogicPlacementSource.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/World/ECS/World/ECSWorld.h>
#include <Engine/Core/World/Prefab/Serialization/PrefabBaseCache.h>

#include <exception>

using namespace Engine;

bool Engine::ResolveLogicPlacementSource(ECSWorld& world, AssetDatabase* database, const LogicPlacementSource& source,
	bool is2D, TransformComponent& transform, std::string& diagnostic, PrefabBaseCache* cache) try {

	diagnostic.clear();
	if (source.object && source.prefab) {
		diagnostic = "Choose an object or a prefab as the placement source.";
		return false;
	}
	if (source.object) {
		const auto object = world.FindByUUID(source.object);
		const auto* value = world.IsAlive(object) ? world.TryGetComponent<TransformComponent>(object) : nullptr;
		if (!value) {
			diagnostic = "The placement source object or its Transform could not be found.";
			return false;
		}
		transform = *value;
	} else if (source.prefab && database) {
		const auto* meta = database->Find(source.prefab);
		if (!meta || meta->type != AssetType::Prefab) {
			diagnostic = "Placement source prefab not found.";
			return false;
		}
		PrefabBaseCache local;
		const auto base = (cache ? *cache : local).Load(*database, source.prefab);
		const PrefabBaseEntity* root = nullptr;
		if (base) for (const auto& [id, object] : *base) if (object.isRoot) { root = &object; break; }
		if (!root || !root->components.contains("Transform")) {
			diagnostic = "Could not read the prefab root or its Transform.";
			return false;
		}
		transform = root->components.at("Transform").get<TransformComponent>();
	} else {
		diagnostic = "Assign an object to place.";
		return false;
	}
	if ((transform.dimension == Dimension::Type2D) != is2D) {
		diagnostic = "Assign a placement source that matches the selected dimension.";
		return false;
	}
	return true;
} catch (const std::exception&) {

	diagnostic = "Could not load the placement source settings.";
	return false;
}
