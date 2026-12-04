#pragma once

namespace Engine {

	// front
	class ComponentEditorRegistry;

	//============================================================================
	//	BuiltinComponentEditorRegistration
	//	ビルトインコンポーネントの編集情報をまとめてComponentEditorRegistryへ登録する
	//============================================================================

	void RegisterBuiltinComponentEditors(ComponentEditorRegistry& registry);

} // Engine
