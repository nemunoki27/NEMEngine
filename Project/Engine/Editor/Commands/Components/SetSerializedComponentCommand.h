#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Commands/Core/IEditorCommand.h>
#include <Engine/Core/World/ECS/Entity/Entity.h>
#include <Engine/Core/Foundation/Identity/UUID.h>

// c++
#include <string>
#include <string_view>
// json
#include <json.hpp>

namespace Engine {

	//============================================================================
	//	SetSerializedComponentCommand class
	//	コンポーネントをシリアライズされたデータで上書きするコマンド
	//============================================================================
	class SetSerializedComponentCommand :
		public IEditorCommand {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		SetSerializedComponentCommand(const Entity& targetEntity, const std::string_view& typeName,
			const nlohmann::json& beforeData, const nlohmann::json& afterData);
		SetSerializedComponentCommand(const Entity& entity, std::string_view beforeText,
			std::string_view afterText, UUID editGroup);
		~SetSerializedComponentCommand() = default;

		// コマンドの実行
		bool Execute(EditorCommandContext& context) override;

		// Undo / Redoを実行
		void Undo(EditorCommandContext& context) override;
		bool Redo(EditorCommandContext& context) override;
		bool CanCoalesce(const IEditorCommand& next) const override;
		bool ExecuteCoalesced(IEditorCommand& next, EditorCommandContext& context) override;

		//--------- accessor -----------------------------------------------------

		// このコマンドはserialized component全体の上書きで編集やscript slotのadd remove reorder reassignを含み、固定のAdd Componentラベルは実処理と一致しないためtype名を含む汎用ラベルにする
		const char* GetName() const override { return displayName_.c_str(); }
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- variables ----------------------------------------------------

		Entity initialTarget_ = Entity::Null();
		UUID targetStableUUID_{};

		std::string typeName_{};
		// Undo履歴に表示するラベル、type名を含みGetNameがconst char*を返すため保持する
		std::string displayName_{};
		nlohmann::json beforeData_{};
		nlohmann::json afterData_{};
		bool textOnly_ = false;
		UUID textEditGroup_{};

		//--------- functions ----------------------------------------------------

		// コマンドの実行処理
		bool Apply(EditorCommandContext& context, const nlohmann::json& data);
	};
} // Engine

