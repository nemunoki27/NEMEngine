#include "ScriptAssetDragDrop.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/World/Behavior/Registry/BehaviorTypeRegistry.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanel.h>

//============================================================================
//	ScriptAssetDragDrop classMethods
//============================================================================
bool Engine::ScriptAssetDragDrop::ResolveScriptType(const EditorPanelContext& context,
	AssetID assetID, ResolvedScriptType& outType) {

	if (!assetID || !context.editorContext || !context.editorContext->assetDatabase) {
		return false;
	}

	const AssetMeta* meta = context.editorContext->assetDatabase->Find(assetID);
	if (!meta || meta->type != AssetType::Script) {
		return false;
	}

	// Scriptのファイル名で登録済み型を照合
	const std::vector<const BehaviorTypeInfo*> candidates =
		BehaviorTypeRegistry::GetInstance().FindManagedBySourceFile(meta->assetPath);
	if (candidates.empty()) {
		return false;
	}
	if (candidates.size() > 1) {
		return false;
	}

	// 一意な型の識別子と名前をコピー
	outType.scriptTypeID = candidates.front()->scriptTypeID;
	outType.typeName = candidates.front()->name;
	return true;
}

bool Engine::ScriptAssetDragDrop::AcceptScriptAssetDrop(const EditorPanelContext& context,
	AssetID& outAssetID, ResolvedScriptType& outType) {

	const auto* asset = IEditorPanel::GetProjectAssetDragPayload();
	if (!asset || asset->isDirectory || asset->assetType != AssetType::Script ||
		!ResolveScriptType(context, asset->assetID, outType)) return false;
	const auto* payload = ImGui::AcceptDragDropPayload(IEditorPanel::kProjectAssetDragDropPayloadType);
	if (!payload || !payload->IsDelivery()) return false;
	outAssetID = asset->assetID;
	return true;
}
