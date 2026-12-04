#include "RenderFeatureProfileRuntime.h"
#include "RenderFeatureAntialiasingMigration.h"

//============================================================================
//	include
//============================================================================
#include "RenderFeatureProfileValidation.h"
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderFeatureRuntimeOverrides.h>
#include <Engine/Core/Rendering/Renderer/Queues/RenderQueue.h>
#include <Engine/Core/Rendering/Renderer/Views/RenderViewTypes.h>

// c++
#include <algorithm>
#include <functional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace {

	using namespace Engine::RenderFeatureProfileValidation;

	void CollectSelectionGroups(const std::vector<Engine::RenderFeatureHierarchyItem>& items,
		const Engine::RenderFeatureHierarchyItem* parentSelection,
		std::unordered_map<uint64_t, const Engine::RenderFeatureHierarchyItem*>& outGroups,
		std::vector<const Engine::RenderFeatureHierarchyItem*>& outIsolated,
		std::unordered_map<const Engine::RenderFeatureHierarchyItem*, std::vector<const Engine::RenderFeatureHierarchyItem*>>&
			outLineages,
		std::unordered_map<uint64_t, std::vector<const Engine::RenderFeatureHierarchyItem*>>& outPassLineages,
		std::vector<const Engine::RenderFeatureHierarchyItem*> lineage = {}) {

		for (const Engine::RenderFeatureHierarchyItem& item : items) {
			if (item.type == Engine::RenderFeatureHierarchyItemType::Pass) {

				const Engine::RenderFeatureHierarchyItem* selection =
					item.selection.mode == Engine::RenderFeatureSelectionMode::Organization ? parentSelection : &item;
				if (selection) {
					outGroups[item.id.value] = selection;
				}
				if (item.selection.mode == Engine::RenderFeatureSelectionMode::IsolatedLayer) {

					outIsolated.emplace_back(&item);
				}
				outPassLineages[item.id.value] = lineage;
				continue;
			}
			const Engine::RenderFeatureHierarchyItem* selection =
				item.selection.mode == Engine::RenderFeatureSelectionMode::Organization ? parentSelection : &item;
			lineage.emplace_back(&item);
			outLineages[&item] = lineage;
			if (item.selection.mode == Engine::RenderFeatureSelectionMode::IsolatedLayer) {

				outIsolated.emplace_back(&item);
			}
			CollectSelectionGroups(item.children, selection, outGroups, outIsolated, outLineages, outPassLineages, lineage);
			lineage.pop_back();
		}
	}

	uint32_t GetRendererMaskBit(uint32_t backendID) {

		switch (backendID) {
		case Engine::RenderBackendID::Mesh:
			return Engine::RenderFeatureRendererMask::Mesh;
		case Engine::RenderBackendID::Primitive:
			return Engine::RenderFeatureRendererMask::Primitive;
		case Engine::RenderBackendID::Sprite:
			return Engine::RenderFeatureRendererMask::Sprite;
		case Engine::RenderBackendID::Text:
			return Engine::RenderFeatureRendererMask::Text;
		case Engine::RenderBackendID::Line:
			return Engine::RenderFeatureRendererMask::Line;
		case Engine::RenderBackendID::Particle:
			return Engine::RenderFeatureRendererMask::Particle;
		default:
			return 0u;
		}
	}

	bool IsEnabledForView(const Engine::RenderFeatureProfileAsset& pass, Engine::RenderViewKind viewKind) {

		const bool sceneView = viewKind == Engine::RenderViewKind::Scene;
		return Engine::RenderFeatureRuntimeOverrides::GetInstance().IsViewEnabled(
			pass.guid, sceneView, sceneView ? pass.sceneView : pass.gameView);
	}
}

//============================================================================
//	RenderFeatureProfileRuntime classMethods
//============================================================================
void Engine::RenderFeatureProfileRuntime::Rebuild(const RenderFeatureProfileAsset& profile) {

	auto snapshot = std::make_shared<RenderFeatureProfileAsset>(profile);
	MigrateRenderFeatureAntialiasing(*snapshot);
	ApplyRenderFeatureHierarchy(*snapshot);
	// 参照表と診断を同じsnapshotから作成する
	decltype(selectionGroupsByPass_) groups;
	decltype(isolatedGroups_) isolated;
	decltype(groupLineages_) groupLineages;
	decltype(passLineages_) passLineages;
	std::string diagnostic;
	CollectSelectionGroups(snapshot->hierarchy, nullptr, groups, isolated, groupLineages, passLineages);
	RenderFeatureProfileValidation::Validate(*snapshot, diagnostic);
	// 作成途中の失敗では公開中の計画を保持する
	profile_ = std::move(snapshot);
	selectionGroupsByPass_.swap(groups);
	isolatedGroups_.swap(isolated);
	groupLineages_.swap(groupLineages);
	passLineages_.swap(passLineages);
	diagnostic_.swap(diagnostic);
	plans_.clear();
}

std::shared_ptr<const Engine::RenderFeatureExecutionPlan> Engine::RenderFeatureProfileRuntime::GetPlan(
	RenderFeatureAnchor anchor, RenderViewKind viewKind) const {

	const uint64_t revision = RenderFeatureRuntimeOverrides::GetInstance().GetPlanRevision();
	if (planRevision_ != revision) {

		// 有効状態の変更後に旧計画を次の描画へ使わない
		plans_.clear();
		planRevision_ = revision;
	}
	const std::pair key{anchor, viewKind};
	const auto found = plans_.find(key);
	if (found != plans_.end()) return found->second;
	auto plan = std::make_shared<const RenderFeatureExecutionPlan>(BuildPlan(anchor, viewKind));
	plans_.emplace(key, plan);
	return plan;
}

Engine::RenderFeatureExecutionPlan Engine::RenderFeatureProfileRuntime::BuildPlan(
	RenderFeatureAnchor anchor, RenderViewKind viewKind) const {

	RenderFeatureExecutionPlan plan{};
	plan.profileSnapshot = profile_;
	if (!diagnostic_.empty()) {
		plan.diagnostic = diagnostic_;
		return plan;
	}
	std::unordered_map<uint64_t, const RenderFeaturePassSettings*> activePasses{};
	std::unordered_map<uint64_t, const RenderFeaturePassSettings*> definedPasses{};
	for (const auto& pass : profile_->passes) {
		definedPasses.emplace(pass.id.value, &pass);
	}
	std::unordered_map<uint64_t, RenderFeatureOutputReference> sources{};
	RenderFeatureOutputReference previous{};
	const auto isActive = [&](const RenderFeaturePassSettings& pass) {
		return pass.anchor == anchor && IsPassConfiguredActive(pass, viewKind);
	};

	// 同じAnchor内の省略入力は直前Passの主出力へ接続する
	for (const RenderFeaturePassSettings& pass : profile_->passes) {

		if (!isActive(pass)) {
			continue;
		}
		// 実行時に有効化したPassも同じ参照検証を通す
		if (!ValidatePassInputs(pass, definedPasses, plan.diagnostic)) {
			return plan;
		}
		if (!pass.id || !activePasses.emplace(pass.id.value, &pass).second) {

			plan.diagnostic = "RenderFeatureのPass IDが重複しています";
			return plan;
		}
		switch (pass.sourceKind) {
		case RenderFeatureSourceKind::PreviousPass:
			sources[pass.id.value] = previous;
			break;
		case RenderFeatureSourceKind::SceneColor:
			sources[pass.id.value] = {};
			break;
		case RenderFeatureSourceKind::PassOutput:
			sources[pass.id.value] = pass.source;
			break;
		}
		previous = RenderFeatureOutputReference{
			.pass = pass.id,
			.output = pass.outputs.empty() ? "Color" : pass.outputs.front().name,
		};
		// 最後の有効パスの主出力をSceneColorへ戻す
		if (RenderFeatureRuntimeOverrides::GetInstance().IsEnabled(pass.id, pass.enabled)) {
			plan.sceneColorOutput = previous;
		}
	}

	std::unordered_map<uint64_t, uint8_t> states{};
	std::function<bool(const RenderFeaturePassSettings&)> visit = [&](const RenderFeaturePassSettings& pass) {
		uint8_t& state = states[pass.id.value];
		if (state == 2u) {
			return true;
		}
		if (state == 1u) {
			plan.diagnostic = "RenderFeatureグラフに循環参照があります";
			return false;
		}
		state = 1u;

		std::unordered_set<uint64_t> dependencies{};
		const RenderFeatureOutputReference source = sources[pass.id.value];
		if (source.pass) {
			dependencies.insert(source.pass.value);
		}
		for (const auto& [name, input] : pass.passInputs) {

			if (input.pass) {
				dependencies.insert(input.pass.value);
			}
		}

		for (uint64_t dependencyID : dependencies) {

			const auto current = activePasses.find(dependencyID);
			if (current != activePasses.end()) {
				if (!visit(*current->second)) {
					return false;
				}
				continue;
			}

			const auto external = std::find_if(profile_->passes.begin(), profile_->passes.end(),
				[dependencyID](const RenderFeaturePassSettings& candidate) { return candidate.id.value == dependencyID; });
			if (external == profile_->passes.end() || !IsPassConfiguredActive(*external, viewKind) ||
				GetRenderFeatureAnchorOrder(anchor) <= GetRenderFeatureAnchorOrder(external->anchor)) {

				plan.diagnostic = "無効または後段のRenderFeatureを参照しています";
				return false;
			}
		}

		state = 2u;
		const auto selection = selectionGroupsByPass_.find(pass.id.value);
		plan.nodes.emplace_back(RenderFeaturePlanNode{
			.pass = &pass,
			.selectionGroup = selection == selectionGroupsByPass_.end() ? nullptr : selection->second,
			.source = source,
		});
		return true;
	};

	// 出力未接続のPassも副作用を持てるためすべて実行計画へ含める
	for (const RenderFeaturePassSettings& pass : profile_->passes) {

		if (!isActive(pass)) {
			continue;
		}
		if (!visit(pass)) {
			plan.nodes.clear();
			return plan;
		}
	}
	std::unordered_map<uint64_t, size_t> nodeIndices;
	nodeIndices.reserve(plan.nodes.size());
	for (size_t index = 0; index < plan.nodes.size(); ++index) {

		RenderFeaturePlanNode& node = plan.nodes[index];
		node.profileName = std::string(EnumAdapter<RenderViewKind>::ToStringView(viewKind)) + "/RenderFeature/" + node.pass->name;
		node.raytracingChain = node.pass->type == RenderFeaturePassType::RayTracing;
		const auto source = nodeIndices.find(node.source.pass.value);
		if (source != nodeIndices.end()) {
			node.sourceNodeIndex = source->second;
			node.raytracingChain |= plan.nodes[source->second].raytracingChain;
		}
		for (const auto& [name, input] : node.pass->passInputs) {
			const auto dependency = nodeIndices.find(input.pass.value);
			if (dependency != nodeIndices.end()) {
				node.raytracingChain |= plan.nodes[dependency->second].raytracingChain;
			}
		}
		nodeIndices.emplace(node.pass->id.value, index);
		if (!node.selectionGroup) {
			continue;
		}
		node.selectionBegin = index == 0 || plan.nodes[index - 1].selectionGroup != node.selectionGroup;
		node.selectionEnd = index + 1 == plan.nodes.size() || plan.nodes[index + 1].selectionGroup != node.selectionGroup;
	}
	// 末尾が実行時無効でも、分離レイヤーを合成した出力を使う
	if (const auto output = nodeIndices.find(plan.sceneColorOutput.pass.value); output != nodeIndices.end()) {
		const auto* selection = plan.nodes[output->second].selectionGroup;
		if (selection && selection->selection.mode == RenderFeatureSelectionMode::IsolatedLayer) {
			for (size_t index = output->second; index < plan.nodes.size() && plan.nodes[index].selectionGroup == selection; ++index) {
				const auto& node = plan.nodes[index];
				if (!node.selectionEnd) continue;
				plan.sceneColorOutput = {node.pass->id, node.pass->outputs.empty() ? "Color" : node.pass->outputs.front().name};
				break;
			}
		}
	}
	return plan;
}

bool Engine::RenderFeatureProfileRuntime::IsItemIsolated(const RenderItem& item) const {

	return IsItemIsolated(item, RenderViewKind::Game);
}

bool Engine::RenderFeatureProfileRuntime::IsItemIsolated(const RenderItem& item, RenderViewKind viewKind) const {

	if (!diagnostic_.empty()) {
		return false;
	}
	for (const RenderFeatureHierarchyItem* selection : isolatedGroups_) {
		if (MatchesRenderFeatureSelection(item, selection->selection) && IsSelectionEnabled(*selection, viewKind)) {

			return true;
		}
	}
	return false;
}

bool Engine::RenderFeatureProfileRuntime::IsSelectionEnabled(
	const RenderFeatureHierarchyItem& item, RenderViewKind viewKind) const {

	const auto shouldApply = [&](const RenderFeaturePassSettings& pass) {
		return IsPassConfiguredActive(pass, viewKind) && RenderFeatureRuntimeOverrides::GetInstance().IsEnabled(pass.id, pass.enabled);
	};
	if (item.type == RenderFeatureHierarchyItemType::Group) {
		if (!IsGroupEnabled(item)) {
			return false;
		}
		// 実行するPassがないViewでは通常描画を残す
		return std::ranges::any_of(profile_->passes, [&](const auto& pass) {
			const auto group = selectionGroupsByPass_.find(pass.id.value);
			return group != selectionGroupsByPass_.end() && group->second == &item && shouldApply(pass);
		});
	}
	const auto pass = std::find_if(profile_->passes.begin(), profile_->passes.end(),
		[&item](const RenderFeaturePassSettings& value) { return value.id == item.id; });
	return pass != profile_->passes.end() && shouldApply(*pass);
}

bool Engine::RenderFeatureProfileRuntime::IsPassConfiguredActive(
	const RenderFeaturePassSettings& pass, RenderViewKind viewKind) const {

	const RenderFeaturePassRuntimeOverride* runtimeOverride = RenderFeatureRuntimeOverrides::GetInstance().Find(pass.id);
	// 無効化したPassも主入力を引き継ぐため計画へ残す
	const bool enabled = pass.enabled || (runtimeOverride && runtimeOverride->enabled == true);
	// Bloomは内部の標準Materialを使う
	return enabled && (pass.type == RenderFeaturePassType::Bloom || pass.material) &&
		IsEnabledForView(*profile_, viewKind) && IsPassHierarchyEnabled(pass.id);
}

bool Engine::RenderFeatureProfileRuntime::IsGroupEnabled(const RenderFeatureHierarchyItem& group) const {

	const auto lineage = groupLineages_.find(&group);
	if (lineage == groupLineages_.end()) {
		return false;
	}
	for (const RenderFeatureHierarchyItem* entry : lineage->second) {
		if (!entry->enabled || !RenderFeatureRuntimeOverrides::GetInstance().IsGroupEnabled(entry->name, true)) {

			return false;
		}
	}
	return true;
}

bool Engine::RenderFeatureProfileRuntime::IsPassHierarchyEnabled(UUID passID) const {

	const auto lineage = passLineages_.find(passID.value);
	if (lineage == passLineages_.end()) {
		return true;
	}
	for (const RenderFeatureHierarchyItem* group : lineage->second) {
		if (!IsGroupEnabled(*group)) {
			return false;
		}
	}
	return true;
}

bool Engine::MatchesRenderFeatureSelection(const RenderItem& item, const RenderFeatureSelectionSettings& selection) {

	return (item.renderingLayerMask & selection.renderingLayerMask) != 0u &&
		   (selection.phaseMask & MakeRenderFeaturePhaseMask(item.renderPhase)) != 0u &&
		   (selection.rendererMask & GetRendererMaskBit(item.backendID)) != 0u;
}
