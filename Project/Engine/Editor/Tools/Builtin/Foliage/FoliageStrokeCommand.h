#pragma once

#include <Engine/Editor/Commands/Core/IEditorCommand.h>
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>

namespace Engine {

	struct FoliageStrokeInstance {
		size_t index;
		FoliageInstance instance;
	};

	class FoliageStrokeCommand final : public IEditorCommand {
	public:
		FoliageStrokeCommand(UUID target, AssetID foliage, bool erase, std::vector<FoliageStrokeInstance> edits);
		bool Execute(EditorCommandContext& context) override;
		void Undo(EditorCommandContext& context) override;
		const char* GetName() const override { return erase_ ? "Erase Foliage" : "Place Foliage"; }
	private:
		bool Apply(EditorCommandContext& context, bool remove);
		UUID target_;
		AssetID foliage_;
		bool erase_, createdLayer_ = false;
		std::vector<FoliageStrokeInstance> edits_;
	};
}
