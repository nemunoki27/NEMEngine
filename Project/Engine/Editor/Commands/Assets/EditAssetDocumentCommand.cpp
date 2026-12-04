#include "EditAssetDocumentCommand.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Database/AssetDocumentPublication.h>
#include <Engine/Core/Assets/Database/AssetDocumentRecovery.h>
#include <Engine/Core/Assets/Watch/PublishedAssetChanges.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>
#include <Engine/Core/Rendering/Assets/RenderAssetLibrary.h>
#include <Engine/Core/World/ECS/Systems/Context/SystemContext.h>

// c++
#include <stdexcept>
#include <utility>

//============================================================================
//	EditAssetDocumentCommand classMethods
//============================================================================
Engine::EditAssetDocumentCommand::EditAssetDocumentCommand(AssetType type, AssetID asset, std::filesystem::path project,
	nlohmann::json before, nlohmann::json after)
	: type_(type), asset_(asset), project_(std::move(project)), before_(std::move(before)), after_(std::move(after)) {}

const char* Engine::EditAssetDocumentCommand::GetName() const {

	return type_ == AssetType::Foliage ? "Edit Foliage Asset" : "Edit Material";
}

bool Engine::EditAssetDocumentCommand::Execute(EditorCommandContext& context) {

	return Apply(context, before_, after_);
}

void Engine::EditAssetDocumentCommand::Undo(EditorCommandContext& context) {

	Apply(context, after_, before_);
}

bool Engine::EditAssetDocumentCommand::Apply(EditorCommandContext& context, const nlohmann::json& expected,
	const nlohmann::json& next) const {

	auto* database = context.editorContext ? context.editorContext->assetDatabase : nullptr;
	const auto* meta = database ? database->Find(asset_) : nullptr;
	if ((type_ != AssetType::Material && type_ != AssetType::Foliage) ||
		!meta || database->GetProjectRoot() != project_ || meta->type != type_) {
		throw std::runtime_error("Could not resolve the asset being edited.");
	}

	AssetDocumentChange change;
	std::string error;
	if (!AssetDocumentPublication::Prepare(*database, meta->assetPath, meta->type, change, error)) {
		throw std::runtime_error(error);
	}
	// 外部で更新された文書に古い履歴を適用しない
	nlohmann::json current;
	if (!JsonAdapter::TryLoad(change.filePath, current) || current != expected) {
		throw std::runtime_error("The asset changed. Reload it to continue.");
	}
	change.document = next;
	change.canonicalize = type_ == AssetType::Foliage;
	const auto kind = type_ == AssetType::Foliage ? AssetDocumentSaveKind::Foliage : AssetDocumentSaveKind::Material;
	if (!AssetDocumentPublication::Commit(*database, {&change, 1},
		AssetDocumentRecovery::MakeScope(kind), error)) {
		throw std::runtime_error(error);
	}

	PublishedAssetChanges::RecordDocumentWrite(*database, asset_);
	const auto* systems = context.editorContext->systemContext;
	if (type_ == AssetType::Foliage) {
		if (auto* world = context.GetWorld()) world->MarkRenderDataModified();
	} else if (systems && systems->renderAssetLibrary) {
		systems->renderAssetLibrary->InvalidateMaterial(asset_);
	}
	return true;
}
