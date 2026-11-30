#include "CreateEntityCommand.h"
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Core/World/Components/Transform/HierarchyComponent.h>
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/World/Components/Camera/CameraComponent.h>
#include <Engine/Core/World/Components/Animation/SkinnedAnimationComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>
#include <Engine/Core/World/Components/Rendering/ParticleSystemComponent.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/SpriteRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/TextRendererComponent.h>
#include <Engine/Core/World/Components/UI/CanvasComponent.h>
#include <Engine/Core/World/Components/UI/UISelectableComponent.h>
#include <Engine/Core/World/Components/UI/UIImageButtonComponent.h>
#include <Engine/Core/World/Components/UI/UITextButtonComponent.h>
#include <Engine/Core/World/Components/UI/UIProgressComponent.h>
#include <Engine/Core/World/Components/Lighting/DirectionalLightComponent.h>
#include <Engine/Core/World/Components/Lighting/PointLightComponent.h>
#include <Engine/Core/World/Components/Lighting/SpotLightComponent.h>
#include <Engine/Core/World/Components/Lighting/RectLightComponent.h>
#include <Engine/Editor/Core/EditorState.h>
#include <Engine/Editor/Commands/Entity/EditorEntitySnapshot.h>
#include <Engine/Core/World/Scene/Authoring/SceneAuthoring.h>
#include <Engine/Core/World/Scene/Serialization/SceneCreationScope.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Editor/Assets/Project/EditorSceneDefaults.h>

#include <Engine/Core/World/Scene/Utility/SceneObjectUtility.h>
#include <Engine/Core/World/Systems/Hierarchy/HierarchyUtility.h>

//============================================================================
//	CreateEntityCommand classMethods
//============================================================================
namespace {

	// 保存した親IDから生存Entityを取得する
	Engine::Entity FindParentEntity(Engine::ECSWorld& world, Engine::UUID id) {

		if (!id) {
			return Engine::Entity::Null();
		}
		return world.FindByUUID(id);
	}

	// エンティティの所属先を解決する
	void ResolveOwnerRuntimeState(const Engine::EditorCommandContext& context, Engine::ECSWorld& world,
		const Engine::Entity& parent, Engine::UUID& outSceneInstanceID, Engine::AssetID& outSourceAsset) {

		outSceneInstanceID = Engine::UUID{};
		outSourceAsset = Engine::AssetID{};

		// 親がある場合は親の所属先を最優先で使う
		if (parent.IsValid() && world.IsAlive(parent)) {

			outSceneInstanceID = Engine::SceneObjectUtility::GetSceneInstanceID(world, parent);
			if (const auto* sceneObject = world.TryGetComponent<Engine::SceneObjectComponent>(parent)) {
				outSourceAsset = sceneObject->sourceAsset;
			}
		}

		// 親から取れなければアクティブシーンを使う
		if (context.editorContext) {

			if (!outSceneInstanceID) {
				outSceneInstanceID = context.editorContext->activeSceneInstanceID;
			}
			if (!outSourceAsset) {
				outSourceAsset = context.editorContext->activeSceneAsset;
			}
		}
	}

}

Engine::CreateEntityCommand::CreateEntityCommand(
	const std::string& name, UUID parentStableUUID, EntityCreationPreset preset, Dimension dimension)
	: name_(name), parentStableUUID_(parentStableUUID), preset_(preset), dimension_(dimension) {
}

void Engine::CreateEntityCommand::ApplyPreset(ECSWorld& world, const Entity& entity) {

	if (preset_ == EntityCreationPreset::Empty) {
		return;
	}

	switch (preset_) {
	case EntityCreationPreset::Foliage:
		world.AddComponent<FoliageRendererComponent>(entity);
		break;
	case EntityCreationPreset::Camera:
		if (dimension_ == Dimension::Type2D) {
			world.AddComponent<OrthographicCameraComponent>(entity);
		} else {
			world.AddComponent<PerspectiveCameraComponent>(entity) = EditorSceneDefaults::MakeCamera();
		}
		break;
	case EntityCreationPreset::StaticMesh:
		world.AddComponent<MeshFilterComponent>(entity);
		world.AddComponent<MeshRendererComponent>(entity);
		break;
	case EntityCreationPreset::SkinnedMesh:
		world.AddComponent<MeshFilterComponent>(entity);
		world.AddComponent<MeshRendererComponent>(entity);
		world.AddComponent<SkinnedAnimationComponent>(entity);
		break;
	case EntityCreationPreset::PrimitivePlane:
	case EntityCreationPreset::PrimitiveCrossPlane:
	case EntityCreationPreset::PrimitiveRing:
	case EntityCreationPreset::PrimitiveCylinder:
	case EntityCreationPreset::PrimitiveSphere:
	case EntityCreationPreset::PrimitiveHemisphere:
	case EntityCreationPreset::PrimitiveCube: {
		PrimitiveMeshShape shape;
		switch (preset_) {
		case EntityCreationPreset::PrimitivePlane:
			shape.type = PrimitiveType::Plane;
			break;
		case EntityCreationPreset::PrimitiveCrossPlane:
			shape.type = PrimitiveType::CrossPlane;
			break;
		case EntityCreationPreset::PrimitiveRing:
			shape.type = PrimitiveType::Ring;
			break;
		case EntityCreationPreset::PrimitiveCylinder:
			shape.type = PrimitiveType::Cylinder;
			break;
		case EntityCreationPreset::PrimitiveSphere:
			shape.type = PrimitiveType::Sphere;
			break;
		case EntityCreationPreset::PrimitiveHemisphere:
			shape.type = PrimitiveType::Hemisphere;
			break;
		case EntityCreationPreset::PrimitiveCube:
			shape.type = PrimitiveType::Cube;
			break;
		default:
			break;
		}
		if (dimension_ == Dimension::Type2D) {
			auto& primitive = world.AddComponent<PrimitiveRendererComponent>(entity);
			static_cast<PrimitiveMeshShape&>(primitive) = shape;
			primitive.renderSpace = PrimitiveRenderSpace::Screen2D;
			primitive.material = BuiltinAssets::Materials::DefaultPrimitive2D;
			primitive.queue = RenderPhase::ScreenUI;
			if (shape.type == PrimitiveType::Plane) {
				primitive.plane.size = Vector2::AnyInit(128.0f);
			} else if (shape.type == PrimitiveType::Ring) {
				primitive.ring.outerRadius = 64.0f;
				primitive.ring.innerRadius = 32.0f;
			}
		} else {
			auto& filter = world.AddComponent<MeshFilterComponent>(entity);
			filter.shape = shape;
			filter.procedural = true;
			world.AddComponent<MeshRendererComponent>(entity);
			SubMeshMaterial surface;
			surface.name = "Surface";
			SetMeshSubMeshes(world, entity, std::span(&surface, 1));
		}
		break;
	}
	case EntityCreationPreset::Particle:
		world.AddComponent<ParticleSystemComponent>(entity);
		break;
	case EntityCreationPreset::Canvas:
		world.AddComponent<CanvasComponent>(entity);
		break;
	case EntityCreationPreset::UIImage: {
		auto& sprite = world.AddComponent<SpriteRendererComponent>(entity);
		sprite.size = Vector2(256.0f, 256.0f);
		break;
	}
	case EntityCreationPreset::UIText: {
		auto& text = world.AddComponent<TextRendererComponent>(entity);
		text.text = "Text";
		text.pivot = Vector2::AnyInit(0.5f);
		break;
	}
	case EntityCreationPreset::UIImageButton: {
		auto& sprite = world.AddComponent<SpriteRendererComponent>(entity);
		sprite.size = Vector2(240.0f, 64.0f);
		world.AddComponent<UISelectableComponent>(entity);
		world.AddComponent<UIImageButtonComponent>(entity);
		break;
	}
	case EntityCreationPreset::UITextButton: {
		auto& text = world.AddComponent<TextRendererComponent>(entity);
		text.text = "Button";
		text.pivot = Vector2::AnyInit(0.5f);
		world.AddComponent<UISelectableComponent>(entity);
		world.AddComponent<UITextButtonComponent>(entity);
		break;
	}
	case EntityCreationPreset::UIProgress: {
		auto& primitive = world.AddComponent<PrimitiveRendererComponent>(entity);
		primitive.type = PrimitiveType::Plane;
		primitive.renderSpace = PrimitiveRenderSpace::Screen2D;
		primitive.plane.size = Vector2(320.0f, 32.0f);
		primitive.material = BuiltinAssets::Materials::ProgressPrimitive;
		primitive.blendMode = BlendMode::Normal;
		primitive.queue = RenderPhase::ScreenUI;
		world.AddComponent<UIProgressComponent>(entity);
		break;
	}
	case EntityCreationPreset::DirectionalLight: {

		world.AddComponent<DirectionalLightComponent>(entity);
		break;
	}
	case EntityCreationPreset::PointLight: {

		world.AddComponent<PointLightComponent>(entity);
		break;
	}
	case EntityCreationPreset::SpotLight: {

		world.AddComponent<SpotLightComponent>(entity);
		break;
	}
	case EntityCreationPreset::RectLight: {

		world.AddComponent<RectLightComponent>(entity);
		break;
	}
	case EntityCreationPreset::Empty:
	default:
		break;
	}
}

bool Engine::CreateEntityCommand::CreateInternal(EditorCommandContext& context) {

	// 編集可能か
	if (!context.CanEditScene()) {
		return false;
	}

	ECSWorld* world = context.GetWorld();
	if (!world) {
		return false;
	}

	// Redoでも同じUUIDを使えるようにする
	SceneCreationScope creation(*world);
	Entity entity = world->CreateEntity(createdStableUUID_);
	if (!createdStableUUID_) {

		createdStableUUID_ = world->GetUUID(entity);
	}

	// デフォルトのコンポーネントを追加する
	SceneAuthoring::EnsureGameObjectDefaults(*world, entity, name_);
	if (TransformComponent* transform = world->TryGetComponent<TransformComponent>(entity)) {
		transform->dimension = dimension_;
	}

	// 親指定がある場合は親子付け
	Entity parent = parentStableUUID_ ? world->FindByUUID(parentStableUUID_) : Entity::Null();

	// 新規作成時点でシーン所属を決める
	UUID resolvedSceneInstanceID{};
	AssetID resolvedSourceAsset{};
	ResolveOwnerRuntimeState(context, *world, parent, resolvedSceneInstanceID, resolvedSourceAsset);

	// シーン所属の情報をコンポーネントに書き込む
	if (world->HasComponent<SceneObjectComponent>(entity)) {

		auto& sceneObject = world->GetComponent<SceneObjectComponent>(entity);

		if (resolvedSceneInstanceID) {
			sceneObject.sceneInstanceID = resolvedSceneInstanceID;
		}
		if (resolvedSourceAsset) {
			sceneObject.sourceAsset = resolvedSourceAsset;
		}
	}

	// 親指定がある場合は親子付け
	if (parent.IsValid() && world->IsAlive(parent)) {

		HierarchySystem hierarchySystem;
		hierarchySystem.SetParent(*world, entity, parent);
	} else if (world->HasComponent<HierarchyComponent>(entity)) {

		// ルート直下に作る場合は、ヒエラルキー上で末尾に並ぶよう兄弟順を最後にする
		auto& hierarchy = world->GetComponent<HierarchyComponent>(entity);
		if (!HierarchyUtility::TryGetNextRootSiblingOrder(*world, entity, hierarchy.siblingOrder)) {
			return false;
		}
	}

	ApplyPreset(*world, entity);
	// LocalFileIDと初期値もRedoで再利用する
	EditorEntitySnapshotUtility::CaptureSubtree(*world, entity, snapshot_);

	if (context.editorState) {

		context.editorState->SelectEntity(entity);
	}
	creation.Commit();
	return true;
}

bool Engine::CreateEntityCommand::Execute(EditorCommandContext& context) {

	return CreateInternal(context);
}

void Engine::CreateEntityCommand::Undo(EditorCommandContext& context) {

	ECSWorld* world = context.GetWorld();
	if (!world || !createdStableUUID_) {
		return;
	}

	// UUIDからエンティティを検索し、存在する場合は破棄する
	Entity created = world->FindByUUID(createdStableUUID_);
	if (world->IsAlive(created)) {

		EditorEntitySnapshotUtility::DestroySubtree(*world, created);
		context.RebuildHierarchyAll();
	}
	// 親エンティティが存在する場合は選択を更新する
	if (context.editorState) {

		Entity parent = world->FindByUUID(parentStableUUID_);
		context.editorState->SelectEntity((world->IsAlive(parent) ? parent : Entity::Null()));
	}
}

bool Engine::CreateEntityCommand::Redo(EditorCommandContext& context) {

	return EditorEntitySnapshotUtility::RestoreCommandSnapshot(context, snapshot_).IsValid();
}
