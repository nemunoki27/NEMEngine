#include "FoliageStrokeCommand.h"

#include <algorithm>

using namespace Engine;

FoliageStrokeCommand::FoliageStrokeCommand(UUID target, AssetID foliage, bool erase, std::vector<FoliageStrokeInstance> edits) :
	target_(target), foliage_(foliage), erase_(erase), edits_(std::move(edits)) {
	std::ranges::sort(edits_, {}, &FoliageStrokeInstance::index);
}

bool FoliageStrokeCommand::Execute(EditorCommandContext& context) {
	return Apply(context, erase_);
}

void FoliageStrokeCommand::Undo(EditorCommandContext& context) {
	Apply(context, !erase_);
}

bool FoliageStrokeCommand::Apply(EditorCommandContext& context, bool remove) {

	if (!context.CanEditScene() || edits_.empty()) return false;
	auto& world = *context.GetWorld();
	const Entity owner = world.FindByUUID(target_);
	auto* renderer = world.TryGetComponent<FoliageRendererComponent>(owner);
	if (!renderer) return false;
	auto layer = std::ranges::find(renderer->layers, foliage_, &FoliageLayer::foliage);
	if (layer == renderer->layers.end()) {
		if (remove || erase_ || edits_.front().index != 0) return false;
		layer = renderer->layers.emplace(renderer->layers.end(), FoliageLayer{foliage_, {}});
		createdLayer_ = true;
	}
	auto& instances = layer->instances;
	if (remove) {
		if (edits_.back().index >= instances.size()) return false;
		size_t index = 0, edit = 0;
		std::erase_if(instances, [&](const FoliageInstance&) {
			if (edit < edits_.size() && edits_[edit].index == index++) { ++edit; return true; }
			return false;
		});
		if (createdLayer_ && instances.empty()) renderer->layers.erase(layer);
	} else {
		const size_t count = instances.size() + edits_.size();
		if (count <= edits_.back().index) return false;
		size_t source = instances.size(), edit = edits_.size();
		instances.resize(count);
		for (size_t to = count; 0 < edit; --to) {
			if (edits_[edit - 1].index == to - 1) instances[to - 1] = edits_[--edit].instance;
			else instances[to - 1] = instances[--source];
		}
	}
	world.MarkComponentModified<FoliageRendererComponent>(owner);
	return true;
}
