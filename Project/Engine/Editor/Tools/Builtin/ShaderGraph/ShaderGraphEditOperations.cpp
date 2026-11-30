#include "ShaderGraphEditOperations.h"

//============================================================================
//	include
//============================================================================
// c++
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace Engine::ShaderGraphEditOperations {

	// Graphの型に応じた既定値を作る
	MaterialParameterValue DefaultValueForGraphType(ShaderGraphValueType type) {

		Engine::MaterialParameterValue value{};
		switch (type) {
		case Engine::ShaderGraphValueType::Float:
			value.value = 0.0f;
			break;
		case Engine::ShaderGraphValueType::Float2:
			value.value = Engine::Vector2{};
			break;
		case Engine::ShaderGraphValueType::Float3:
			value.value = Engine::Vector3{};
			break;
		case Engine::ShaderGraphValueType::Float4:
			value.value = Engine::Vector4{};
			break;
		case Engine::ShaderGraphValueType::Color:
			value.value = Engine::Color4(1.0f, 1.0f, 1.0f, 1.0f);
			break;
		case Engine::ShaderGraphValueType::Texture2D:
			value.value = Engine::AssetID{};
			break;
		case Engine::ShaderGraphValueType::Boolean:
			value.value = false;
			break;
		case Engine::ShaderGraphValueType::Integer:
			value.value = int32_t{};
			break;
		default:
			value.value = 0.0f;
			break;
		}
		return value;
	}

	Vector4 GetVector4Value(const MaterialParameterValue& value, const Vector4& fallback) {

		if (const auto* vector = std::get_if<Vector4>(&value.value)) return *vector;
		if (const auto* color = std::get_if<Color4>(&value.value)) return {color->r, color->g, color->b, color->a};
		return fallback;
	}

	Color4 GetColorValue(const MaterialParameterValue& value) {

		const Vector4 color = GetVector4Value(value, {1.0f, 1.0f, 1.0f, 1.0f});
		return {color.x, color.y, color.z, color.w};
	}

	UUID InsertRedirect(ShaderGraphAsset& graph, UUID linkID, Vector2 position) {

		const auto found = std::find_if(graph.links.begin(), graph.links.end(),
			[&](const ShaderGraphLink& link) { return link.id == linkID; });
		if (found == graph.links.end()) return {};

		const auto index = static_cast<size_t>(found - graph.links.begin());
		const auto original = *found;
		const auto node = UUID::New();
		const auto upstream = UUID::New();
		graph.nodes.reserve(graph.nodes.size() + 1);
		graph.links.reserve(graph.links.size() + 1);
		graph.nodes.push_back({
			.id = node, .kind = ShaderGraphNodeKind::Redirect, .position = position, .previewExpanded = false,
		});
		graph.links.push_back({upstream, original.outputNode, original.outputSlot, node, 0});
		graph.links[index].outputNode = node;
		graph.links[index].outputSlot = 0;
		return node;
	}

	bool WouldCreateCycle(const ShaderGraphAsset& graph, UUID inputNode, UUID outputNode) {

		std::unordered_multimap<UUID, UUID> inputs;
		for (const auto& link : graph.links) inputs.emplace(link.inputNode, link.outputNode);
		std::unordered_set<UUID> visited;
		std::vector<UUID> pending{ outputNode };
		while (!pending.empty()) {
			const auto current = pending.back();
			pending.pop_back();
			if (current == inputNode) return true;
			if (!visited.insert(current).second) continue;
			const auto [first, end] = inputs.equal_range(current);
			for (auto it = first; it != end; ++it) pending.push_back(it->second);
		}
		return false;
	}

	// Nodeとその接続を削除する
	void RemoveNode(ShaderGraphAsset& graph, UUID nodeID) {

		if (nodeID == graph.vertexOutputNode) {
			graph.vertexOutputNode = UUID{};
		}

		std::erase_if(graph.nodes, [&](const ShaderGraphNode& node) { return node.id == nodeID; });
		std::erase_if(
			graph.links, [&](const ShaderGraphLink& link) { return link.inputNode == nodeID || link.outputNode == nodeID; });
	}

	void RegenerateNodeIDs(ShaderGraphNode& node) {

		// 元のNodeと入出力PortのIDを引き継がない
		node.id = UUID::New();
		for (ShaderGraphPort& port : node.inputPorts) {
			port.id = UUID::New();
		}
		for (ShaderGraphPort& port : node.outputPorts) {
			port.id = UUID::New();
		}
	}
} // Engine::ShaderGraphEditOperations
