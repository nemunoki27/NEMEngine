#include "ShaderGraphEditSession.h"

//============================================================================
//	include
//============================================================================
#include "ShaderGraphPublication.h"
#include "ShaderGraphEditOperations.h"
#include <Engine/Editor/Tools/Core/IEditorTool.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphAssetReferences.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphReachability.h>

// c++
#include <algorithm>
#include <filesystem>
#include <utility>

using namespace Engine::ShaderGraphPublication;

namespace {

	void SetSurfaceOutputKind(Engine::ShaderGraphAsset& graph, Engine::ShaderGraphNodeKind kind) {

		using Kind = Engine::ShaderGraphNodeKind;
		const auto output = std::ranges::find(graph.nodes, graph.outputNode, &Engine::ShaderGraphNode::id);
		if (output == graph.nodes.end() || output->kind == kind) return;
		const Kind previous = output->kind;
		output->kind = kind;
		std::erase_if(graph.links, [&](Engine::ShaderGraphLink& link) {
			if (link.inputNode != graph.outputNode || link.inputSlot == 0) return false;
			const bool previousPlanar = previous == Kind::UnlitOutput || previous == Kind::SpriteLitOutput;
			const bool nextPlanar = kind == Kind::UnlitOutput || kind == Kind::SpriteLitOutput;
			if (previousPlanar && nextPlanar && link.inputSlot <= 2) return false;
			if (previous == Kind::SurfaceOutput && nextPlanar && (link.inputSlot == 6 || link.inputSlot == 7)) {
				link.inputSlot -= 5;
				return false;
			}
			if (previousPlanar && kind == Kind::SurfaceOutput && (link.inputSlot == 1 || link.inputSlot == 2)) {
				link.inputSlot += 5;
				return false;
			}
			return true;
		});
	}


	std::string MakeShaderGraphCompileState(const Engine::ShaderGraphAsset& graph) {

		nlohmann::json data;
		if (std::any_of(graph.nodes.begin(), graph.nodes.end(), [](const auto& node) { return node.kind == Engine::ShaderGraphNodeKind::Redirect; })) {
			auto resolved = graph;
			std::vector<Engine::ShaderGraphDiagnostic> diagnostics;
			if (Engine::ShaderGraphReachability::ResolveRedirects(resolved, diagnostics)) data = Engine::ToJson(resolved);
		}
		if (data.is_null()) data = Engine::ToJson(graph);
		data.erase("groups");
		if (data.contains("nodes") && data["nodes"].is_array()) {
			for (nlohmann::json& node : data["nodes"]) {
				node.erase("groupID");
				node.erase("position");
				node.erase("previewExpanded");
				node.erase("previewMode");
				node.erase("previewOutputSlot");
			}
		}
		return data.dump();
	}

}

void Engine::ShaderGraphEditSession::RemoveNode(UUID nodeID) {

	// Nodeの削除とdirty通知を同じ操作にする
	ShaderGraphEditOperations::RemoveNode(graph_, nodeID);
	MarkDirty();
}

bool Engine::ShaderGraphEditSession::ChangeTarget(ShaderGraphTarget target) {

	if (graph_.target == target) {
		return false;
	}
	const ShaderGraphTarget previousTarget = graph_.target;
	graph_.target = target;
	const auto output = std::ranges::find(graph_.nodes, graph_.outputNode, &ShaderGraphNode::id);
	const bool was3D = output != graph_.nodes.end() &&
		(output->kind == ShaderGraphNodeKind::SurfaceOutput || IsShaderGraph3DTarget(previousTarget));
	const bool wasUnlit = was3D && output->kind == ShaderGraphNodeKind::UnlitOutput;
	if (target == ShaderGraphTarget::Decal) {
		SetSurfaceOutputKind(graph_, ShaderGraphNodeKind::DecalOutput);
	} else if (IsShaderGraph3DTarget(target) && !wasUnlit) {
		SetSurfaceOutputKind(graph_, ShaderGraphNodeKind::SurfaceOutput);
	} else if (!IsShaderGraphSpriteTarget(target) || !IsShaderGraphSpriteTarget(previousTarget)) {
		SetSurfaceOutputKind(graph_, ShaderGraphNodeKind::UnlitOutput);
	}
	// 非対応の頂点出力と接続を取り除く
	if (!SupportsShaderGraphVertexOutput(target) && graph_.vertexOutputNode) {
		ShaderGraphEditOperations::RemoveNode(graph_, graph_.vertexOutputNode);
	}
	MarkDirty();
	return true;
}

bool Engine::ShaderGraphEditSession::ChangeLightingModel(ShaderGraphLightingModel lighting) {

	const bool sprite = IsShaderGraphSpriteTarget(graph_.target);
	if (graph_.domain != ShaderGraphDomain::Surface || (!sprite && !IsShaderGraph3DTarget(graph_.target))) return false;
	const auto output = std::ranges::find(graph_.nodes, graph_.outputNode, &ShaderGraphNode::id);
	const auto litKind = sprite ? ShaderGraphNodeKind::SpriteLitOutput : ShaderGraphNodeKind::SurfaceOutput;
	const auto kind = lighting == ShaderGraphLightingModel::Lit ? litKind : ShaderGraphNodeKind::UnlitOutput;
	if (output == graph_.nodes.end() || output->kind == kind) return false;
	SetSurfaceOutputKind(graph_, kind);
	MarkDirty();
	return true;
}

bool Engine::ShaderGraphEditSession::Load(const EditorToolContext& context, AssetID assetID) {

	AssetDatabase* database = context.toolContext.assetDatabase;
	if (!database || !assetID) {
		selectedAsset_ = {};
		previewMaterial_ = {};
		graphLoaded_ = false;
		graphDirty_ = false;
		previewCompileDirty_ = false;
		compiledGraphState_.clear();
		return false;
	}

	const std::filesystem::path path = database->ResolveFullPath(assetID);
	ShaderGraphAsset loaded{};
	if (path.empty() || !FromJson(JsonAdapter::Load(path, false), loaded)) {

		statusMessage_ = "Could not load the graph.";
		return false;
	}

	selectedAsset_ = assetID;
	ShaderGraphAssetReferences::RefreshSubGraphs(loaded, database);
	graph_ = std::move(loaded);
	history_.Reset(graph_);
	referenceDatabase_ = database;
	referenceStructureRevision_ = database->GetStructureRevision();
	referenceContentRevision_ = database->GetContentRevision();
	previewMaterial_ = {};
	compiledGraphState_.clear();
	previewCompileDirty_ = true;
	++previewRevision_;
	graphLoaded_ = true;
	graphDirty_ = false;
	latestDiagnostics_.clear();
	statusMessage_.clear();
	return true;
}

std::filesystem::path Engine::ShaderGraphEditSession::ResolveCompilePath(const EditorToolContext& context) {

	AssetDatabase* database = context.toolContext.assetDatabase;
	if (!database || !selectedAsset_) {
		return {};
	}
	const std::filesystem::path graphPath = database->ResolveFullPath(selectedAsset_);
	if (graphPath.empty()) {
		statusMessage_ = "Could not resolve the graph path.";
		return {};
	}

	return graphPath;
}

bool Engine::ShaderGraphEditSession::SaveAndCompile(const EditorToolContext& context, const std::filesystem::path& graphPath) {

	AssetDatabase* database = context.toolContext.assetDatabase;
	AssetID savedMaterial{};
	if (!ShaderGraphPublication::CompileAndPublish(
			context, *database, graph_, selectedAsset_, graphPath, savedMaterial, latestDiagnostics_, statusMessage_)) {
		return false;
	}
	graphDirty_ = false;
	statusMessage_ = "Compiled";
	return true;
}

bool Engine::ShaderGraphEditSession::CompilePreview(const EditorToolContext& context) {

	AssetDatabase* database = context.toolContext.assetDatabase;
	compiledGraphState_ = MakeShaderGraphCompileState(graph_);
	previewCompileDirty_ = false;
	if (!database || !selectedAsset_ ||
		!ShaderGraphPublication::CompileAndPublishPreview(
			context, *database, graph_, selectedAsset_, previewMaterial_, latestDiagnostics_, statusMessage_)) {

		return false;
	}
	return true;
}

bool Engine::ShaderGraphEditSession::Save(const EditorToolContext& context) {

	AssetDatabase* database = context.toolContext.assetDatabase;
	if (!database || !selectedAsset_) {
		return false;
	}
	// 保存と索引更新が揃った場合だけ未保存状態を解除する
	const auto path = database->ResolveFullPath(selectedAsset_);
	if (!SaveGraph(*database, graph_, path, selectedAsset_, statusMessage_)) {
		return false;
	}
	graphDirty_ = false;
	statusMessage_ = "Saved";
	return true;
}

void Engine::ShaderGraphEditSession::Import(ShaderGraphAsset imported) {

	graph_ = std::move(imported);
	history_.Commit(graph_);
	graphDirty_ = true;
	++previewRevision_;
	previewCompileDirty_ = true;
	compiledGraphState_.clear();
	latestDiagnostics_.clear();
	referenceContentRevision_ = UINT64_MAX;
}

void Engine::ShaderGraphEditSession::RefreshReferences(const EditorToolContext& context) {

	const AssetDatabase* database = context.toolContext.assetDatabase;
	if (!graphLoaded_ || !database) return;
	if (referenceDatabase_ == database && referenceStructureRevision_ == database->GetStructureRevision() &&
		referenceContentRevision_ == database->GetContentRevision()) return;
	referenceDatabase_ = database;
	referenceStructureRevision_ = database->GetStructureRevision();
	referenceContentRevision_ = database->GetContentRevision();
	if (ShaderGraphAssetReferences::RefreshSubGraphs(graph_, database)) {
		UpdateCompileState();
	}
}

void Engine::ShaderGraphEditSession::CaptureHistory() {

	history_.Commit(graph_);
}

void Engine::ShaderGraphEditSession::Commit() {

	if (history_.Commit(graph_)) {
		UpdateCompileState();
	}
}

bool Engine::ShaderGraphEditSession::Undo() {

	if (!history_.Undo(graph_)) {
		return false;
	}
	referenceContentRevision_ = UINT64_MAX;
	UpdateCompileState();
	return true;
}

bool Engine::ShaderGraphEditSession::Redo() {

	if (!history_.Redo(graph_)) {
		return false;
	}
	referenceContentRevision_ = UINT64_MAX;
	UpdateCompileState();
	return true;
}

void Engine::ShaderGraphEditSession::UpdateCompileState() {

	graphDirty_ = true;
	previewCompileDirty_ = MakeShaderGraphCompileState(graph_) != compiledGraphState_;
	if (previewCompileDirty_) ++previewRevision_;
}
