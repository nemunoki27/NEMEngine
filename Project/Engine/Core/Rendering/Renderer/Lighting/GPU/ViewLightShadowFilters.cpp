#include "ViewLightBufferSet.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Raytracing/RaytracingSceneBuilder.h>
#include <Engine/Core/Foundation/Utility/Algorithm/HashUtility.h>

void Engine::ViewLightBufferSet::UpdateShadowFilters(const PerViewLightSet& lightSet,
	const RaytracingSceneBuilder* scene) {

	if (!data_.hasExclusions_ && shadowFilterData_.empty()) return;
	shadowFilterScratch_.assign(static_cast<size_t>(lightSet.GetTotalCount()) * 2u, 0u);
	uint32_t index = 0;
	const auto append = [&](const auto& lights) {

		for (const auto* light : lights) {

			const uint32_t offset = static_cast<uint32_t>(shadowFilterScratch_.size());
			const auto& influence = light->common.influence;
			if (scene && light->common.world &&
				(influence.shadowExcludedLayerMask != 0u || !influence.shadowExclusions.empty())) {
				scene->AppendShadowExclusions(influence, *light->common.world,
					light->common.entity, shadowFilterScratch_);
			}
			shadowFilterScratch_[index * 2u] = offset;
			shadowFilterScratch_[index * 2u + 1u] = static_cast<uint32_t>(shadowFilterScratch_.size()) - offset;
			++index;
		}
	};
	if (data_.hasExclusions_) {
		append(lightSet.directionalLights);
		append(lightSet.pointLights);
		append(lightSet.spotLights);
		append(lightSet.rectLights);
	} else {
		shadowFilterScratch_.clear();
	}
	if (shadowFilterScratch_ != shadowFilterData_) {
		shadowFilterData_.swap(shadowFilterScratch_);
		++data_.dataSerial_;
		shadowFilterRevision_ = Algorithm::MixHashString(0, { reinterpret_cast<const char*>(shadowFilterData_.data()),
			shadowFilterData_.size() * sizeof(uint32_t) });
	}
}
