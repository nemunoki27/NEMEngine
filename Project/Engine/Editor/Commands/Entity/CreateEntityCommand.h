#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Commands/Core/IEditorCommand.h>
#include <Engine/Core/Foundation/Identity/UUID.h>
#include <Engine/Core/Foundation/Utility/Enum/DimensionType.h>
#include <Engine/Core/World/Scene/Serialization/EntityTreeSnapshot.h>

// c++
#include <string>

namespace Engine {

	class ECSWorld;
	struct Entity;

	// 新規エンティティへ追加するビルトイン構成
	enum class EntityCreationPreset :
		uint8_t {

		Empty,
		Camera,
		StaticMesh,
		SkinnedMesh,
		PrimitivePlane,
		PrimitiveCrossPlane,
		PrimitiveRing,
		PrimitiveCylinder,
		PrimitiveSphere,
		PrimitiveHemisphere,
		PrimitiveCube,
		Particle,
		Canvas,
		UIImage,
		UIText,
		UIImageButton,
		UITextButton,
		UIProgress,
		DirectionalLight,
		PointLight,
		SpotLight,
		RectLight,
		Foliage,
	};

	//============================================================================
	//	CreateEntityCommand class
	//	エンティティを作成するコマンド
	//============================================================================
	class CreateEntityCommand :
		public IEditorCommand {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		explicit CreateEntityCommand(const std::string& name = "GameObject", UUID parentStableUUID = UUID{},
			EntityCreationPreset preset = EntityCreationPreset::Empty,
			Dimension dimension = Dimension::Type3D);
		~CreateEntityCommand() = default;

		// コマンドの実行
		bool Execute(EditorCommandContext& context) override;

		// Undo / Redoを実行
		void Undo(EditorCommandContext& context) override;
		bool Redo(EditorCommandContext& context) override;

		//--------- accessor -----------------------------------------------------

		const char* GetName() const override { return "Create Entity"; }
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- variables ----------------------------------------------------

		std::string name_;
		UUID parentStableUUID_{};
		UUID createdStableUUID_{};
		EntityTreeSnapshot snapshot_;
		EntityCreationPreset preset_ = EntityCreationPreset::Empty;
		Dimension dimension_ = Dimension::Type3D;

		//--------- functions ----------------------------------------------------

		// コマンドの実行処理
		bool CreateInternal(EditorCommandContext& context);
		// 作成プリセットのコンポーネントを追加する
		void ApplyPreset(ECSWorld& world, const Entity& entity);
	};
} // Engine
