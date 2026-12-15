#include "TestContracts.h"
#include "TestFixtures.h"

#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Assets/Database/AssetMetaStorage.h>
#include <Engine/Core/Assets/Database/AssetDependencyScanner.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Core/Rendering/Foliage/FoliageAsset.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/World/Components/Physics/CollisionComponent.h>
#include <Engine/Core/World/Components/Physics/ParticleFieldComponents.h>
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>
#include <Engine/Core/World/Components/Rendering/MaterialPaintComponent.h>
#include <Engine/Core/World/Scene/Authoring/SceneAuthoring.h>
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/World/Systems/Physics/FoliageSystem.h>

#include <algorithm>
#include <fstream>

namespace {

	using namespace Engine;

	bool CheckFoliageRegistration() {

		NEMTests::TestDirectory directory("FoliageRegistration", RuntimePaths::GetGameAssetsRoot());
		const auto path = directory.GetPath() / "tree.foliage";
		const auto modelPath = directory.GetPath() / "tree.obj";
		std::ofstream(modelPath) << "v 0 0 0\nv 0 1 0\nv 1 0 0\nf 1 2 3\n";
		AssetMeta model;
		model.guid = AssetID::New();
		model.type = AssetType::Mesh;
		if (!AssetDatabase::WriteMetaFile(AssetMetaStorage::MetaPathOf(modelPath), model)) return false;
		FoliageAsset profile;
		profile.model = model.guid;
		profile.kind = FoliageKind::Tree;
		profile.subMeshes = {{3, FoliageRole::Trunk}};
		auto legacy = ToJson(profile);
		legacy.erase("material");
		legacy["subMeshes"].front().erase("material");
		if (!JsonFile::Save(path, legacy)) return false;

		AssetDatabase database;
		database.Init();
		if (!database.RebuildMeta({directory.GetPath()})) return false;
		const auto* meta = database.FindByPath(RuntimePaths::ToAssetPath(path));
		if (!meta || meta->type != AssetType::Foliage || meta->importer != "FoliageImporter") return false;
		const auto id = meta->guid;
		const auto& dependencies = database.FindDependencies(id);
		if (dependencies.size() != 1 || dependencies.front() != model.guid) return false;
		FoliageAssetCache cache;
		const auto* loaded = cache.Find(database, id);
		if (!loaded || *loaded != profile || ResolveFoliageRole(*loaded, 3) != FoliageRole::Trunk ||
			ResolveFoliageRole(*loaded, 0) != FoliageRole::Branch) return false;
		const AssetID bark = AssetID::New(), leaf = AssetID::New();
		profile.material = bark;
		profile.subMeshes.front().material = leaf;
		AssetDependencyScanner::IDReferences materials;
		AssetDependencyScanner::PathReferences materialPaths;
		AssetDependencyScanner::ScanReferences(ToJson(profile), materials, materialPaths);
		const auto hasMaterial = [&](AssetID material) {
			const auto [first, last] = materials.equal_range(material);
			return std::any_of(first, last, [](const auto& entry) { return entry.second == AssetType::Material; });
		};
		if (!hasMaterial(bark) || !hasMaterial(leaf) || ResolveFoliageMaterial(profile, 1) != bark ||
			ResolveFoliageMaterial(profile, 3) != leaf) return false;
		FoliageAsset inherited = profile;
		inherited.subMeshes.front().material = {};
		if (ResolveFoliageMaterial(inherited, 3) != bark) return false;
		inherited.material = {};
		if (ResolveFoliageMaterial(inherited, 3)) return false;
		profile.windStrength = 2.0f;
		if (!JsonFile::Save(path, ToJson(profile))) return false;
		database.NotifyContentChanged(id);
		loaded = cache.Find(database, id);
		if (!loaded || *loaded != profile) return false;

		FoliageRendererComponent component;
		auto& layer = component.layers.emplace_back();
		layer.foliage = id;
		layer.instances.emplace_back().scale = 1.5f;
		component.bends.resize(1);
		component.impulses.resize(1);
		const nlohmann::json saved = component;
		AssetDependencyScanner::IDReferences ids;
		AssetDependencyScanner::PathReferences paths;
		AssetDependencyScanner::ScanReferences(saved, ids, paths);
		const auto found = ids.find(id);
		if (found == ids.end() || found->second != AssetType::Foliage) return false;
		from_json(saved, component);
		return component.bends.empty() && component.impulses.empty() && component.layers.size() == 1 &&
			component.layers.front().instances.size() == 1 && component.layers.front().instances.front().scale == 1.5f;
	}

	bool CheckFoliageContact() {

		NEMTests::TestDirectory directory("FoliageContact", RuntimePaths::GetGameAssetsRoot());
		const auto path = directory.GetPath() / "grass.foliage";
		if (!JsonFile::Save(path, ToJson(FoliageAsset{}))) return false;
		AssetDatabase database;
		database.Init();
		if (!database.RebuildMeta({directory.GetPath()})) return false;
		const auto* meta = database.FindByPath(RuntimePaths::ToAssetPath(path));
		if (!meta) return false;

		ECSWorld world;
		const auto plant = world.CreateEntity(), collider = world.CreateEntity(), grass = world.CreateEntity();
		for (auto owner : {plant, collider, grass}) world.AddComponent<TransformComponent>(owner);
		world.AddComponent<CollisionComponent>(collider);
		world.AddComponent<FoliageMotionComponent>(plant);
		world.AddComponent<FoliageRendererComponent>(grass);
		const auto wind = world.CreateEntity();
		world.AddComponent<TransformComponent>(wind);
		world.AddComponent<ForceFieldComponent>(wind);
		auto& force = world.GetComponent<ForceFieldComponent>(wind);
		force.type = ParticleForceFieldType::Wind;
		force.axis = {1, 0, 0};
		force.layerMask = 8;
		world.AddComponent<VectorFieldComponent>(wind);
		world.GetComponent<VectorFieldComponent>(wind).layerMask = 16;
		auto& motion = world.GetComponent<FoliageMotionComponent>(plant);
		motion.foliage = meta->guid;
		motion.collisionMask = 4;
		motion.windCollisionMask = 8;
		auto& renderer = world.GetComponent<FoliageRendererComponent>(grass);
		auto& layer = renderer.layers.emplace_back();
		layer.foliage = meta->guid;
		layer.instances.emplace_back();
		layer.instances.emplace_back().position.x = 12;
		renderer.collisionMask = 2;
		renderer.windCollisionMask = 16;
		auto& collision = world.GetComponent<CollisionComponent>(collider);
		collision.typeMask = 4;
		collision.shape.type = ColliderShapeType::Sphere3D;
		collision.shape.radius = 0.4f;
		auto& transform = world.GetComponent<TransformComponent>(collider);
		transform.localPos = {-5, 0.2f, 0};

		SystemContext context;
		context.assetDatabase = &database;
		context.mode = WorldMode::Play;
		context.deltaTime = 1.0f / 60.0f;
		FoliageSystem system;
		system.Update(world, context);
		if (motion.bend.contact.Length() != 0 || motion.bend.wind != Vector3(1, 0, 0) || renderer.bends.size() != 2 ||
			renderer.bends.front().wind != Vector3(0, 0, 1) || renderer.bends.back().wind.Length() != 0) return false;
		transform.localPos.x = 5;
		system.Update(world, context);
		if (motion.bend.contact.x <= 0 || renderer.bends.size() != 2 || renderer.bends.front().contact.Length() != 0) return false;

		renderer.impulses.push_back({{12, 0, 0}, {0, 0, 1}, 1.0f, 3.0f});
		system.Update(world, context);
		if (!renderer.impulses.empty() || renderer.bends.front().contact.Length() != 0 || renderer.bends.back().contact.z <= 0) return false;
		for (int i = 0; i < 180; ++i) system.Update(world, context);
		return motion.bend.contact.Length() < 0.0001f && renderer.bends.back().contact.Length() < 0.0001f;
	}
}

bool NEMTests::TestFoliage() {

	return CheckFoliageRegistration() && CheckFoliageContact();
}

bool NEMTests::TestFoliageManaged() {

	return RunManagedComponentProbe("Foliage", "NEMTests.Scripts.FoliageAPIProbe",
		"45379ff1-231c-4136-8ebf-e2abaccf66c7", "cde780f5-f478-4936-a446-b574c3495214", [](Engine::ECSWorld& world) {
			const auto surface = SceneAuthoring::CreateGameObject(world, "Surface");
			world.AddComponent<MaterialPaintComponent>(surface).layers.push_back({{}, 2});
		}, [](Engine::AssetDatabase& database) {
			const auto path = RuntimePaths::GetGameAssetsRoot() / "Tree.foliage";
			AssetMeta meta;
			meta.type = AssetType::Foliage;
			meta.guid = AssetGUID{1, 2};
			return JsonFile::Save(path, ToJson(FoliageAsset{})) &&
				AssetDatabase::WriteMetaFile(AssetMetaStorage::MetaPathOf(path), meta) &&
				database.RebuildMeta({RuntimePaths::GetGameAssetsRoot()}) && database.Find(meta.guid) != nullptr;
		});
}
