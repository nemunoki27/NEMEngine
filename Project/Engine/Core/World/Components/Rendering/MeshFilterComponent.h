#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>

namespace Engine {

	// 共有アセットまたはパラメータ形状をメッシュ描画へ供給する
	struct MeshFilterComponent {

		static constexpr ComponentChangeChannel kChangeChannels = ComponentChangeChannel::Render;

		AssetID sharedMesh{};
		bool procedural = false;
		PrimitiveMeshShape shape{};
	};

	void from_json(const nlohmann::json& in, MeshFilterComponent& component);
	void to_json(nlohmann::json& out, const MeshFilterComponent& component);

	// 生成メッシュを描画とレイトレーシングで同じIDとして扱う
	AssetID ResolveMeshAsset(const ECSWorld& world, Entity entity, const MeshRendererComponent& renderer);
	AssetID MakeProceduralMeshID(const PrimitiveMeshShape& shape);
	bool IsProceduralMeshID(AssetID mesh);
} // Engine
