#include "ShaderGraphReachability.h"
#include "ShaderGraphIR.h"

//============================================================================
//	include
//============================================================================
// c++
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>

using namespace Engine;

void Engine::ShaderGraphReachability::Retain(ShaderGraphAsset& graph, Engine::UUID root,
	std::span<const uint32_t> inputSlots, bool retainParameters) {

	if (!inputSlots.empty()) {
		std::erase_if(graph.links, [&](const ShaderGraphLink& link) {
			return link.inputNode == root && std::find(inputSlots.begin(), inputSlots.end(), link.inputSlot) == inputSlots.end();
		});
	}
	std::unordered_set<uint64_t> reachable;
	std::vector<Engine::UUID> pending{root};
	while (!pending.empty()) {
		const Engine::UUID current = pending.back();
		pending.pop_back();
		if (!reachable.insert(current.value).second) continue;
		for (const ShaderGraphLink& link : graph.links) {
			if (link.inputNode == current) pending.emplace_back(link.outputNode);
		}
	}
	std::erase_if(graph.nodes, [&](const ShaderGraphNode& node) { return !reachable.contains(node.id.value); });
	std::erase_if(graph.links, [&](const ShaderGraphLink& link) { return !reachable.contains(link.inputNode.value); });
	if (!retainParameters) {
		std::erase_if(graph.parameters, [&](const ShaderGraphParameter& parameter) {
			return std::none_of(graph.nodes.begin(), graph.nodes.end(), [&](const ShaderGraphNode& node) {
				return node.kind == ShaderGraphNodeKind::Parameter && node.parameterID == parameter.id;
			});
		});
	}
	std::erase_if(graph.keywords, [&](const ShaderGraphKeyword& keyword) {
		return std::none_of(graph.nodes.begin(), graph.nodes.end(), [&](const ShaderGraphNode& node) {
			return node.kind == ShaderGraphNodeKind::Keyword && node.keywordID == keyword.id;
		});
	});
}

bool Engine::ShaderGraphReachability::ResolveRedirects(
	ShaderGraphAsset& graph, std::vector<ShaderGraphDiagnostic>& diagnostics) {

	std::unordered_map<UUID, const ShaderGraphLink*> redirects;
	for (const auto& node : graph.nodes) {
		if (node.kind == ShaderGraphNodeKind::Redirect) redirects.try_emplace(node.id, nullptr);
	}
	if (redirects.empty()) return true;

	const auto report = [&](UUID node, const char* message) {
		diagnostics.push_back({.node = node, .message = message});
		return false;
	};
	std::unordered_set<UUID> redirectIDs;
	for (const auto& node : graph.nodes) {
		if (redirects.contains(node.id) && (!node.id || !redirectIDs.insert(node.id).second)) {
			return report(node.id, "Redirect NodeのIDが未設定か重複しています");
		}
	}
	std::unordered_set<UUID> linkIDs;
	for (const auto& link : graph.links) {
		if (!link.id || !linkIDs.insert(link.id).second) return report(link.inputNode, "リンクIDが未設定か重複しています");
		if (auto incoming = redirects.find(link.inputNode); incoming != redirects.end()) {
			if (link.inputSlot != 0 || incoming->second) {
				return report(link.inputNode, "Redirect Nodeの入力接続が不正です");
			}
			incoming->second = &link;
		}
		if (link.outputSlot != 0 && redirects.contains(link.outputNode)) {
			return report(link.outputNode, "Redirect Nodeの出力接続が不正です");
		}
	}

	// 経路を一度だけ追い、分岐先から同じ接続元を参照する
	std::unordered_map<UUID, const ShaderGraphLink*> sources;
	for (const auto& redirect : redirects) {
		const auto node = redirect.first;
		if (sources.contains(node)) continue;
		std::vector<UUID> path;
		std::unordered_set<UUID> visiting;
		auto current = node;
		const ShaderGraphLink* source = nullptr;
		for (;;) {
			if (const auto resolved = sources.find(current); resolved != sources.end()) {
				source = resolved->second;
				break;
			}
			if (!visiting.insert(current).second) return report(current, "Redirect Nodeの接続が循環しています");
			path.push_back(current);
			source = redirects.at(current);
			if (!source || !redirects.contains(source->outputNode)) break;
			current = source->outputNode;
		}
		for (UUID step : path) sources.emplace(step, source);
	}

	std::vector<ShaderGraphLink> links;
	links.reserve(graph.links.size());
	for (auto link : graph.links) {
		if (redirects.contains(link.inputNode)) continue;
		if (const auto source = sources.find(link.outputNode); source != sources.end()) {
			if (!source->second) continue;
			link.outputNode = source->second->outputNode;
			link.outputSlot = source->second->outputSlot;
		}
		links.push_back(link);
	}
	graph.links = std::move(links);
	std::erase_if(graph.nodes, [](const ShaderGraphNode& node) { return node.kind == ShaderGraphNodeKind::Redirect; });
	return true;
}
