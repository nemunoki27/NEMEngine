#include "ShaderGraphPublication.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Utility/EditorDiagnosticText.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Database/AssetDocumentPublication.h>
#include <Engine/Core/Assets/Database/AssetDocumentRecovery.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFileJournal.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Foundation/Serialization/StorageFileUtility.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/DxObject/Core/DxShaderCompiler.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphArtifactCache.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphParameterDefaults.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphMaterialBuilder.h>
#include <Engine/Core/Rendering/ShaderGraph/ShaderGraphAssetReferences.h>

// c++
#include <utility>
#include <vector>

namespace {

	bool ValidatePreviewShader(Engine::DxShaderCompiler& compiler, const Engine::ShaderGraphAsset& graph,
		const Engine::ShaderGraphArtifact& artifact, std::vector<Engine::ShaderGraphDiagnostic>& diagnostics, std::string& status) {

		using namespace Engine;
		const bool transparent = graph.target == ShaderGraphTarget::Particle || graph.target == ShaderGraphTarget::Trail ||
			(IsShaderGraph3DTarget(graph.target) && graph.surfaceMode == ShaderGraphSurfaceMode::Transparent);
		const ShaderAsset* shader = transparent ? &artifact.transparentShader : &artifact.opaqueShader;
		if (graph.domain == ShaderGraphDomain::PostProcess) shader = &artifact.computeShader;

		for (const ShaderStageEntry& stage : shader->stages) {
			const auto profile = Algorithm::ConvertString(stage.profile);
			const auto entry = Algorithm::ConvertString(stage.entry);
			const auto compiled = compiler.CompileShader(Algorithm::PathFromUTF8(stage.file).wstring(),
				profile.c_str(), entry.c_str(), stage.stage);
			if (compiled.IsValid()) continue;

			ShaderGraphStage graphStage = ShaderGraphStage::Fragment;
			if (stage.stage == ShaderStage::VS || stage.stage == ShaderStage::MS) graphStage = ShaderGraphStage::Vertex;
			if (stage.stage == ShaderStage::CS) graphStage = ShaderGraphStage::Compute;
			status = "Could not compile the preview shader: " + stage.profile;
			diagnostics.push_back({.stage = graphStage, .node = graphStage == ShaderGraphStage::Vertex ? graph.vertexOutputNode : graph.outputNode,
				.message = compiled.diagnostics.empty() ? status : compiled.diagnostics});
			return false;
		}
		return true;
	}

	// 保存先と選択中のGraphを照合する
	bool PrepareGraphDocument(Engine::AssetDatabase& database, const std::filesystem::path& path, Engine::AssetID expectedID,
		Engine::AssetDocumentChange& change, std::string& status) {

		if (!Engine::AssetDocumentPublication::Prepare(
				database, Engine::RuntimePaths::ToAssetPath(path), Engine::AssetType::ShaderGraph, change, status)) {
			return false;
		}
		if (expectedID && change.metadata.guid != expectedID) {
			status = "The destination graph GUID does not match the selection.";
			return false;
		}
		if (!expectedID && change.fileRevision != "missing") {
			status = "A graph with this name already exists.";
			return false;
		}
		return true;
	}

	// 完成したShaderとPipelineを描画側へ渡す
	void PublishShaderGraphArtifact(
		const Engine::EditorToolContext& context, const Engine::ShaderGraphAsset& graph,
		Engine::ShaderGraphArtifact artifact, Engine::MaterialAsset material) {

		if (!context.panelContext || !context.panelContext->renderPipeline) {
			return;
		}

		Engine::RenderPipelineRunner& renderPipeline = *context.panelContext->renderPipeline;
		Engine::RenderAssetLibrary& library = renderPipeline.GetRenderAssetLibrary();
		library.Init(context.toolContext.assetDatabase);
		renderPipeline.ReloadMaterial(material.guid);
		artifact.ForEachTarget([&](auto& target) {
			if (target.opaqueShaderID) {
				renderPipeline.ReloadShader(target.opaqueShaderID);
			}
			if (target.transparentShaderID) {
				renderPipeline.ReloadShader(target.transparentShaderID);
			}
			if (target.depthShaderID) {
				renderPipeline.ReloadShader(target.depthShaderID);
			}
			if (target.pickingShaderID) {
				renderPipeline.ReloadShader(target.pickingShaderID);
			}
			if (target.outlineShaderID) {
				renderPipeline.ReloadShader(target.outlineShaderID);
			}
			if (target.computeShaderID) {
				renderPipeline.ReloadShader(target.computeShaderID);
			}
			if (target.rayTracingShaderID) {
				renderPipeline.ReloadShader(target.rayTracingShaderID);
			}
			if (target.particleGPUShaderID) context.panelContext->renderPipeline->ReloadShader(target.particleGPUShaderID);
		});
		library.RegisterCompiledShaderGraph(material.shaderGraph, graph, std::move(artifact));
		library.RegisterDerivedMaterial(std::move(material));
	}
}

std::string Engine::ShaderGraphPublication::GraphFileStem(const std::filesystem::path& graphPath) {

	return Engine::Algorithm::PathToUTF8(graphPath.stem().stem());
}

Engine::AssetID Engine::ShaderGraphPublication::SaveGraph(AssetDatabase& database, const ShaderGraphAsset& graph,
	const std::filesystem::path& path, AssetID expectedID, std::string& status) {

	// 文書とmetaを揃えてから索引を公開する
	std::vector<AssetDocumentChange> changes(1);
	if (!PrepareGraphDocument(database, path, expectedID, changes.front(), status)) {
		return {};
	}
	changes.front().document = ToJson(graph);
	if (expectedID) {
		const auto materialPath = path.parent_path() / Algorithm::PathFromUTF8(GraphFileStem(path) + ".material.json");
		nlohmann::json document;
		MaterialAsset previous;
		ShaderGraphAsset source;
		if (std::filesystem::exists(materialPath) && JsonFile::TryLoad(materialPath, document) &&
			!document.contains("graphOverrides") && FromJson(document, previous) && previous.shaderGraph == expectedID &&
			ShaderGraphAssetReferences::LoadSource(expectedID, &database, source) &&
			(WriteMaterialInstance(ShaderGraphParameterDefaults::Build(source)) != WriteMaterialInstance(ShaderGraphParameterDefaults::Build(graph)))) {
			// 元の既定値が変わる前に旧Materialの上書きだけを記録する
			auto& migration = changes.emplace_back();
			if (!AssetDocumentPublication::Prepare(database, RuntimePaths::ToAssetPath(materialPath), AssetType::Material, migration, status))
				return {};
			// Prepare後の内容を読み取り外部で保存された共有値も取り込む
			if (!JsonFile::TryLoad(materialPath, document) || !FromJson(document, previous) || previous.shaderGraph != expectedID) {
				status = "Could not migrate the previous material's exposed values.";
				return {};
			}
			migration.document = std::move(document);
			if (!migration.document.contains("graphOverrides")) {
				ShaderGraphParameterDefaults::ImportLegacyOverrides(source, previous);
				migration.document["graphOverrides"] = ToJson(previous)["graphOverrides"];
			}
		}
	}
	if (!AssetDocumentPublication::Commit(
			database, changes, AssetDocumentRecovery::MakeScope(AssetDocumentSaveKind::ShaderGraph), status)) {
		return {};
	}
	return changes.front().metadata.guid;
}

bool Engine::ShaderGraphPublication::CompileAndPublish(const EditorToolContext& context, AssetDatabase& database,
	const ShaderGraphAsset& graph, AssetID assetID, const std::filesystem::path& graphPath, AssetID& materialID,
	std::vector<ShaderGraphDiagnostic>& diagnostics, std::string& status) {

	ShaderGraphArtifact artifact{};
	if (!ShaderGraphArtifactCache::Compile(graph, assetID, artifact, &database, &diagnostics)) {
		status = diagnostics.empty() ? "Could not generate the derived shader." : FormatEditorDiagnostic(diagnostics.front().message);
		return false;
	}

	const std::string stem = GraphFileStem(graphPath);
	const std::filesystem::path materialPath = graphPath.parent_path() / Algorithm::PathFromUTF8(stem + ".material.json");
	MaterialAsset material = ShaderGraphArtifactCache::CreateMaterial(graph, assetID);
	ShaderGraphArtifactCache::ApplyToMaterial(artifact, material);
	// Graphと生成MaterialのGUIDを保存前に揃える
	std::vector<AssetDocumentChange> changes(2);
	if (!AssetDocumentPublication::Prepare(
			database, RuntimePaths::ToAssetPath(materialPath), AssetType::Material, changes[0], status) ||
		!PrepareGraphDocument(database, graphPath, assetID, changes[1], status)) {
		return false;
	}
	if (changes[0].fileRevision != "missing") {
		nlohmann::json document;
		MaterialAsset previous;
		if (!JsonFile::TryLoad(materialPath, document) || !FromJson(document, previous)) {
			status = "Could not load the existing material.";
			return false;
		}
		if (previous.shaderGraph == assetID) {
			ShaderGraphAsset source;
			if (ShaderGraphAssetReferences::LoadSource(assetID, &database, source)) {
				if (previous.name != source.name) material.name = previous.name;
				// 旧形式では保存済みの公開値と元グラフの差分を引き継ぐ
				if (!document.contains("graphOverrides")) {
					ShaderGraphParameterDefaults::ImportLegacyOverrides(source, previous);
				}
			}
			ShaderGraphParameterDefaults::RestoreOverrides(graph, previous, material);
			if (material.renderState.allowSurfaceOverride && previous.renderState.surfaceOverride) {
				material.renderState = previous.renderState;
				material.renderState.allowSurfaceOverride = true;
			}
		}
	}
	ShaderGraphMaterialBuilder::ApplyRenderDefaults(graph, material);
	changes[0].document = ToJson(material);
	changes[1].document = ToJson(graph);

	// 文書とmetaを確定してから描画用の成果物を公開する
	if (!AssetDocumentPublication::Commit(
			database, changes, AssetDocumentRecovery::MakeScope(AssetDocumentSaveKind::ShaderGraph), status)) {
		return false;
	}
	materialID = changes[0].metadata.guid;

	if (context.panelContext && context.panelContext->renderPipeline) {

		material.guid = materialID;
		ShaderGraphArtifactCache::ApplyToMaterial(artifact, material);
		PublishShaderGraphArtifact(context, graph, std::move(artifact), std::move(material));
	}
	return true;
}

bool Engine::ShaderGraphPublication::CompileAndPublishPreview(const EditorToolContext& context, AssetDatabase& database,
	const ShaderGraphAsset& graph, AssetID assetID, AssetID& materialID, std::vector<ShaderGraphDiagnostic>& diagnostics,
	std::string& status) {

	// 編集中のHLSLが失敗しても、表示中のパスが参照する生成ソースは残す
	const AssetID first = ShaderGraphArtifactCache::MakeDerivedID(assetID, 0x5052455649455747ull);
	AssetID previewGraphID = first;
	if (materialID && context.panelContext && context.panelContext->renderPipeline) {
		auto& library = context.panelContext->renderPipeline->GetRenderAssetLibrary();
		const MaterialAsset* current = library.LoadMaterial(materialID);
		if (current && current->shaderGraph == first) {
			previewGraphID = ShaderGraphArtifactCache::MakeDerivedID(assetID, 0x5052455649455748ull);
		}
	}
	ShaderGraphArtifact artifact{};
	if (!ShaderGraphArtifactCache::Compile(graph, previewGraphID, artifact, &database, &diagnostics)) {

		status = diagnostics.empty() ? "Could not generate the preview." : FormatEditorDiagnostic(diagnostics.front().message);
		return false;
	}

	if (context.panelContext && context.panelContext->graphicsCore) {
		auto* compiler = context.panelContext->graphicsCore->GetDXObject().GetDxShaderCompiler();
		if (compiler && !ValidatePreviewShader(*compiler, graph, artifact, diagnostics, status)) return false;
	}

	MaterialAsset material = ShaderGraphArtifactCache::CreateMaterial(graph, previewGraphID);
	ShaderGraphArtifactCache::ApplyToMaterial(artifact, material);
	materialID = ShaderGraphArtifactCache::MakeDerivedID(assetID, 0x505245564945574dull);
	material.guid = materialID;
	PublishShaderGraphArtifact(context, graph, std::move(artifact), std::move(material));
	status = "Updated the preview.";
	return true;
}
