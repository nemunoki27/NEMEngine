#include "SetSerializedComponentCommand.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Core/EditorState.h>
#include <Engine/Core/Assets/RenderComponentTypes.h>
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/ParticleSystemComponent.h>
#include <Engine/Core/World/Components/Rendering/TextRendererComponent.h>
#include <Engine/Core/World/Components/UI/UIProgressComponent.h>
#include <Engine/Core/World/Components/UI/UISelectableComponent.h>

namespace {

	bool SameFieldsExcept(const nlohmann::json& before, const nlohmann::json& after, const char* name) {

		if (!before.is_object() || !after.is_object() ||
			before.size() - before.count(name) != after.size() - after.count(name)) return false;
		for (auto field = before.begin(); field != before.end(); ++field) {
			if (field.key() == name) continue;
			const auto other = after.find(field.key());
			if (other == after.end() || *other != *field) return false;
		}
		return true;
	}

	bool IsTextOnlyEdit(const nlohmann::json& before, const nlohmann::json& after) {

		if (!before.is_object() || !after.is_object() || before.size() != after.size()) return false;
		const auto beforeText = before.find("text");
		const auto afterText = after.find("text");
		if (beforeText == before.end() || afterText == after.end() || !beforeText->is_string() || !afterText->is_string() ||
			*beforeText == *afterText) return false;
		return SameFieldsExcept(before, after, "text");
	}
}

//============================================================================
//	SetSerializedComponentCommand classMethods
//============================================================================
Engine::SetSerializedComponentCommand::SetSerializedComponentCommand(const Entity& targetEntity,
	const std::string_view& typeName, const nlohmann::json& beforeData, const nlohmann::json& afterData) :
	initialTarget_(targetEntity), typeName_(typeName), beforeData_(beforeData), afterData_(afterData),
	textOnly_(typeName == "TextRenderer" && IsTextOnlyEdit(beforeData, afterData)) {

	// Undo履歴ラベル、serialized component全体の編集を表しscript slotのadd remove reorder reassignを含む
	displayName_ = "Edit " + typeName_;
}

Engine::SetSerializedComponentCommand::SetSerializedComponentCommand(const Entity& entity,
	std::string_view beforeText, std::string_view afterText, UUID editGroup) :
	SetSerializedComponentCommand(entity, "TextRenderer", {{"text", beforeText}}, {{"text", afterText}}) {

	textEditGroup_ = editGroup;
}

bool Engine::SetSerializedComponentCommand::CanCoalesce(const IEditorCommand& next) const {

	const auto* command = dynamic_cast<const SetSerializedComponentCommand*>(&next);
	return textEditGroup_ && command && command->textOnly_ && textEditGroup_ == command->textEditGroup_ &&
		initialTarget_ == command->initialTarget_ && afterData_ == command->beforeData_;
}

bool Engine::SetSerializedComponentCommand::ExecuteCoalesced(IEditorCommand& next, EditorCommandContext& context) {

	auto& command = static_cast<SetSerializedComponentCommand&>(next);
	const auto* world = context.GetWorld();
	if (!world || !world->IsAlive(initialTarget_) || world->GetUUID(initialTarget_) != targetStableUUID_ ||
		!command.Execute(context)) return false;
	afterData_.swap(command.afterData_);
	return true;
}

bool Engine::SetSerializedComponentCommand::Apply(EditorCommandContext& context, const nlohmann::json& data) {

	// 編集可能か
	if (!context.CanEditScene()) {
		return false;
	}

	ECSWorld* world = context.GetWorld();
	if (!world || !targetStableUUID_) {
		return false;
	}

	// UUIDからエンティティを検索
	Entity target = world->FindByUUID(targetStableUUID_);
	if (!world->IsAlive(target)) {
		return false;
	}

	if (textOnly_) {
		if (!SetTextRendererText(*world, target, data.at("text").get_ref<const std::string&>())) return false;
	} else if (typeName_ == "ParticleSystem" && world->HasComponent<ParticleSystemComponent>(target) &&
		beforeData_.contains("settings") && afterData_.contains("settings") &&
		SameFieldsExcept(beforeData_, afterData_, "settings") &&
		SameFieldsExcept(beforeData_.at("settings"), afterData_.at("settings"), "materialOverrides")) {

		RendererMaterialOverrides overrides;
		ReadRendererOverrides(data.at("settings"), overrides);
		if (!SetParticleSystemMaterialOverrides(*world, target, overrides)) return false;
	} else if (typeName_ == "MeshRenderer" && world->HasComponent<MeshRendererComponent>(target)) {

		auto edited = world->GetComponent<MeshRendererComponent>(target);
		MeshRendererComponent::DeserializeECS(*world, target, data, edited);
		auto& renderer = world->GetComponent<MeshRendererComponent>(target);
		if (renderer != edited) {
			renderer = edited;
			world->MarkComponentModified<MeshRendererComponent>(target);
		}
	} else if (typeName_ == "UISelectable" && world->HasComponent<UISelectableComponent>(target)) {

		const UISelectableComponent authoring = data.get<UISelectableComponent>();
		ApplyUISelectableAuthoring(authoring, world->GetComponent<UISelectableComponent>(target));
	} else if (typeName_ == "UIProgress" && world->HasComponent<UIProgressComponent>(target)) {

		const UIProgressComponent authoring = data.get<UIProgressComponent>();
		ApplyUIProgressAuthoring(authoring, world->GetComponent<UIProgressComponent>(target));
	} else {
		world->AddComponentFromJson(target, typeName_, data);
	}
	if (context.editorState) {
		if (context.editorState->selectedEntity == target) {

			context.editorState->ValidateSelection(world);
		} else {

			context.editorState->SelectEntity(target);
		}
	}
	return true;
}

bool Engine::SetSerializedComponentCommand::Execute(EditorCommandContext& context) {

	// 編集可能か
	if (!context.CanEditScene()) {
		return false;
	}

	ECSWorld* world = context.GetWorld();
	if (!world) {
		return false;
	}

	// 初回実行時はエンティティのUUIDを取得して保存する
	if (!targetStableUUID_) {

		if (!world->IsAlive(initialTarget_)) {
			return false;
		}
		targetStableUUID_ = world->GetUUID(initialTarget_);
		if (beforeData_ == afterData_) {
			return false;
		}
	}
	return Apply(context, afterData_);
}

void Engine::SetSerializedComponentCommand::Undo(EditorCommandContext& context) {

	Apply(context, beforeData_);
}

bool Engine::SetSerializedComponentCommand::Redo(EditorCommandContext& context) {

	return Apply(context, afterData_);
}
