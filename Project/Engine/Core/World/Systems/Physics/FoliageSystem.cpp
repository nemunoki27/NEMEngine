#include "FoliageSystem.h"

//============================================================================
//	include
//============================================================================
#include "ClothCollision.h"
#include "ClothWind.h"
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Foliage/FoliageAsset.h>
#include <Engine/Core/Rendering/Particle/ParticleFieldAssetCache.h>
#include <Engine/Core/World/Components/Rendering/FoliageComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Core/World/Systems/Transform/TransformWorldUtility.h>

// c++
#include <algorithm>
#include <cmath>
#include <unordered_map>

using namespace Engine;

namespace {

	constexpr float kCellSize = 4.0f;

	uint64_t EntityKey(Entity entity) {
		return (uint64_t(entity.generation) << 32) | entity.index;
	}

	int Cell(float position) {
		return static_cast<int>(std::clamp(std::floor(double(position) / kCellSize), -1.0e8, 1.0e8));
	}

	uint64_t CellKey(int x, int z) {
		return (uint64_t(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(z);
	}

	struct ContactSource {
		ClothCollisionQuery::Collider collider;
		Vector3 travel{};
	};

	struct Contacts {
		std::vector<ContactSource> sources;
		std::unordered_map<uint64_t, std::vector<size_t>> cells;
		std::vector<size_t> large;

		void Add(ClothCollisionQuery::Collider collider, Vector3 previous) {
			const auto& shape = collider.shape;
			const float extent = (std::max)({shape.halfExtents.Length(), shape.radius,
				(shape.segmentEnd - shape.segmentStart).Length() * 0.5f + shape.radius}) + 1.0f;
			const int x0 = Cell((std::min)(shape.center.x, previous.x) - extent);
			const int x1 = Cell((std::max)(shape.center.x, previous.x) + extent);
			const int z0 = Cell((std::min)(shape.center.z, previous.z) - extent);
			const int z1 = Cell((std::max)(shape.center.z, previous.z) + extent);
			const size_t index = sources.size();
			sources.push_back({collider, shape.center - previous});
			if (int64_t(x1 - x0 + 1) * (z1 - z0 + 1) > 256) {
				large.push_back(index);
				return;
			}
			for (int z = z0; z <= z1; ++z) {
				for (int x = x0; x <= x1; ++x) cells[CellKey(x, z)].push_back(index);
			}
		}

		Vector3 Offset(Entity owner, Vector3 position, float scale, uint32_t mask) const {
			Vector3 offset{};
			CollisionShapeInstance sample;
			sample.radius = std::clamp(scale * 0.22f, 0.05f, 1.0f);
			sample.center = position + Vector3(0.0f, sample.radius, 0.0f);
			const auto visit = [&](size_t index) {
				const auto& source = sources[index];
				auto shape = source.collider.shape;
				if (shape.entity == owner || !(source.collider.typeMask & mask)) return;
				const auto travel = source.travel;
				const float lengthSq = Vector3::Dot(travel, travel);
				if (lengthSq > 0.000001f) {
					const float t = std::clamp(Vector3::Dot(shape.center - sample.center, travel) / lengthSq, 0.0f, 1.0f);
					const auto shift = travel * t;
					shape.center -= shift;
					shape.segmentStart -= shift;
					shape.segmentEnd -= shift;
				}
				CollisionContact hit{};
				if (!TestCollision(shape, sample, hit)) return;
				Vector3 outward = hit.normal;
				outward.y = 0.0f;
				if (outward.Length() < 0.001f) outward = {sample.center.x - shape.center.x, 0, sample.center.z - shape.center.z};
				const Vector3 motion(travel.x, 0, travel.z);
				outward = Vector3::NormalizeOr(outward + motion, Vector3(1, 0, 0));
				offset += outward * (std::min)(scale, hit.penetration + sample.radius);
			};
			const auto it = cells.find(CellKey(Cell(position.x), Cell(position.z)));
			if (it != cells.end()) for (auto index : it->second) visit(index);
			for (auto index : large) visit(index);
			return offset;
		}
	};

	struct Spring {
		Vector3 offset{}, velocity{}, local{};
	};
}

struct FoliageSystem::State {
	FoliageAssetCache profiles;
	std::unique_ptr<ParticleFieldAssetCache> fieldAssets;
	std::weak_ptr<const ECSWorldLifetime> world;
	std::unordered_map<AssetID, uint64_t> revisions;
	std::unordered_map<uint64_t, Vector3> previous;
	std::unordered_map<uint64_t, std::unordered_map<size_t, Spring>> springs;
};

FoliageSystem::FoliageSystem() : state_(std::make_unique<State>()) {}
FoliageSystem::~FoliageSystem() = default;

void FoliageSystem::Update(ECSWorld& world, SystemContext& context) {

	if (state_->world.lock() != world.GetLifetime()) {
		state_->world = world.GetLifetime();
		state_->revisions.clear();
		state_->previous.clear();
		state_->springs.clear();
	}

	const bool editing = context.mode == WorldMode::Edit;
	const float dt = std::clamp(editing ? context.unscaledDeltaTime : context.deltaTime, 0.0f, 0.1f);
	std::vector<ClothWind::WindField> wind;
	Contacts contacts;
	bool collected = false;
	bool profilesChanged = false;
	const auto resolve = [&](AssetID id) {
		const auto revision = context.assetDatabase->GetContentRevision(id);
		auto [it, inserted] = state_->revisions.try_emplace(id, revision);
		if (!inserted && it->second != revision) {
			it->second = revision;
			profilesChanged = true;
		}
		return state_->profiles.Find(*context.assetDatabase, id);
	};
	const auto collect = [&] {
		if (collected) return;
		collected = true;
		wind = ClothWind::CollectWind(world, context.assetDatabase, state_->fieldAssets);
		std::unordered_map<uint64_t, Vector3> next;
		for (const auto& collider : ClothCollisionQuery::Collect(world)) {
			const auto key = EntityKey(collider.shape.entity);
			const auto it = state_->previous.find(key);
			contacts.Add(collider, it == state_->previous.end() ? collider.shape.center : it->second);
			next.emplace(key, collider.shape.center);
		}
		state_->previous.swap(next);
	};
	std::unordered_map<uint64_t, std::unordered_map<size_t, Spring>> nextSprings;
	const auto update = [&](auto& settings, Entity owner, const Matrix4x4& matrix, size_t index,
		Vector3 local, float scale, const FoliageAsset* profile, FoliageBendState& bend) {
		bend = {};
		if (!profile) return;
		collect();
		const auto pos = Vector3::Transform(local, matrix);
		for (const auto& field : wind) {
			if (settings.windCollisionMask & field.mask) bend.wind += ClothWind::SampleVelocity(field, pos);
		}
		bend.wind *= settings.windMultiplier;
		if (Vector3::Dot(bend.wind, bend.wind) > 0.0f) bend.time = editing ? context.unscaledTime : context.time;
		if (!settings.contactEnabled) return;
		const Vector3 target = contacts.Offset(owner, pos, scale, settings.collisionMask);
		const uint64_t key = EntityKey(owner);
		Spring spring{};
		if (const auto it = state_->springs.find(key); it != state_->springs.end()) {
			const auto found = it->second.find(index);
			if (found != it->second.end() && found->second.local == local) spring = found->second;
		}
		spring.local = local;
		for (const auto& impulse : settings.impulses) {
			if (impulse.radius <= 0.0f) continue;
			const float weight = 1.0f - (pos - impulse.position).Length() / impulse.radius;
			if (weight > 0.0f) spring.velocity += Vector3::NormalizeOr(impulse.direction, {}) * (impulse.strength * weight);
		}
		if (target.Length() + spring.velocity.Length() + spring.offset.Length() < 0.0001f) return;
		const float frequency = std::clamp(profile->recoverySpeed, 0.1f, 40.0f);
		const float drag = 2.0f * frequency * std::clamp(profile->damping, 0.05f, 4.0f);
		const int steps = (std::max)(1, static_cast<int>(std::ceil(dt * 120.0f)));
		const float step = dt / steps;
		for (int i = 0; i < steps; ++i) {
			spring.velocity = (spring.velocity + (target - spring.offset) * (frequency * frequency * step)) *
				(1.0f / (1.0f + drag * step));
			spring.offset += spring.velocity * step;
		}
		bend.contact = spring.offset;
		nextSprings[key].emplace(index, spring);
	};
	world.ForEach<FoliageMotionComponent>([&](Entity owner, FoliageMotionComponent& settings) {
		ResolvedWorldTransform transform;
		if (settings.enabled && IsEntityActiveInHierarchy(world, owner) && context.assetDatabase &&
			TransformWorldUtility::ResolveWorldTransform(world, owner, transform)) {
			update(settings, owner, transform.matrix, SIZE_MAX, {}, std::abs(transform.scale.y),
				resolve(settings.foliage), settings.bend);
		} else settings.bend = {};
		settings.impulses.clear();
	});
	world.ForEach<FoliageRendererComponent>([&](Entity owner, FoliageRendererComponent& settings) {
		ResolvedWorldTransform transform;
		settings.bends.clear();
		if (settings.enabled && IsEntityActiveInHierarchy(world, owner) && context.assetDatabase &&
			TransformWorldUtility::ResolveWorldTransform(world, owner, transform)) {
			for (auto& layer : settings.layers) {
				layer.maxContactOffset = 0.0f;
				const auto* profile = resolve(layer.foliage);
				const AssetID model = profile ? profile->model : AssetID{};
				if (layer.resolvedModel != model) {
					layer.resolvedModel = model;
					world.MarkRenderDataModified(owner);
				}
				for (const auto& instance : layer.instances) {
					const auto index = settings.bends.size();
					update(settings, owner, transform.matrix, index, instance.position,
						std::abs(transform.scale.y * instance.scale), profile, settings.bends.emplace_back());
					const auto& offset = settings.bends.back().contact;
					layer.maxContactOffset = (std::max)(layer.maxContactOffset, Vector3::Dot(offset, offset));
				}
				layer.maxContactOffset = std::sqrt(layer.maxContactOffset);
			}
		}
		settings.impulses.clear();
	});
	if (profilesChanged) world.MarkRenderDataModified();
	if (!collected) state_->previous.clear();
	state_->springs.swap(nextSprings);
}
