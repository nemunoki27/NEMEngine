#pragma once

#include <Engine/Core/Assets/AssetTypes.h>

namespace Engine {

	bool CaptureMaterialPaintSources(AssetDatabase& database, nlohmann::json& document);
	bool RestoreMaterialPaintSources(AssetDatabase& database, const nlohmann::json& document);
}
