#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Tools/Core/IEditorTool.h>

namespace Engine {

	//============================================================================
	//	InputDeviceTool class
	//	入力タイプ、デッドゾーン、マウス範囲制御を確認、編集するツール
	//============================================================================
	class InputDeviceTool :
		public IEditorTool {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		InputDeviceTool() = default;
		~InputDeviceTool() override = default;

		void Tick(ToolContext& context) override;
		void OpenEditorTool() override;
		void DrawEditorTool(const EditorToolContext& context) override;

		//--------- accessor -----------------------------------------------------

		const ToolDescriptor& GetDescriptor() const override { return descriptor_; }
	private:
		//============================================================================
		//	private variables
		//============================================================================

		// ToolPanelへ登録する情報
		ToolDescriptor descriptor_{
			.id = "engine.input_device",
			.name = "Input Devices",
			.category = "Input",
			.owner = ToolOwner::Engine,
			.flags = ToolFlags::AllowPlayMode,
			.order = 0,
		};

		//--------- functions ----------------------------------------------------

		void DrawWindow();
	};
} // Engine
