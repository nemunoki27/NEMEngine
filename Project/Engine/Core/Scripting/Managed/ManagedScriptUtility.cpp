#include "ManagedScriptUtility.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Foundation/Math/Matrix4x4.h>
#include <Engine/Core/Foundation/Diagnostics/Assert.h>
#include <Engine/Core/Physics/Collision/CollisionRaycast.h>
#include <Engine/Core/Rendering/Meshes/MeshSubMeshAuthoring.h>
#include <Engine/Core/Scripting/Managed/ManagedScriptRuntime.h>
#include <Engine/Core/Scripting/Managed/ManagedWorldRegistry.h>
#include <Engine/Core/World/Components/Rendering/MeshFilterComponent.h>
#include <Engine/Core/World/ECS/Systems/Context/SystemContext.h>
#include <Engine/Core/World/ECS/World/PendingStorageCleanup.h>
#include <Engine/Core/Scripting/Managed/Diagnostics/ManagedScriptExceptionStore.h>
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Core/World/Scene/Utility/SceneObjectUtility.h>
#include <Engine/Core/World/Systems/Transform/TransformWorldUtility.h>

// c++
#include <cstring>
#include <vector>

namespace Engine {

	ManagedNativeEntity MakeNativeEntity(ECSWorld& world, Entity entity) {

		// 生ポインタではなくレジストリのハンドルへ変換する
		const ManagedWorldHandle handle = ManagedWorldRegistry::GetInstance().TryGetHandle(world);
		if (handle.index == 0xFFFFFFFF) {

			// 未登録worldを暗黙登録して隠さない、登録漏れはdebugで検出しnullハンドルを返す
#if defined(_DEBUG)
			Assert::Call(false, "MakeNativeEntityで参照するECSWorldがManagedWorldRegistryに登録されていません");
#endif
			return ManagedNativeEntity{};
		}

		ManagedNativeEntity native{};
		native.world = handle;
		native.index = entity.index;
		native.generation = entity.generation;
		return native;
	}

	ManagedNativeEntity MakeNullNativeEntity() {
		return ManagedNativeEntity{};
	}

	ECSWorld* ResolveWorld(ManagedNativeEntity native) {
		return ManagedWorldRegistry::GetInstance().TryResolve(native.world);
	}

	Entity ResolveEntity(ManagedNativeEntity native) {
		return Entity{native.index, native.generation};
	}

	std::span<SubMeshMaterial> GetMeshSubMeshesForBinding(ECSWorld& world, Entity entity, const MeshRendererComponent& renderer) {

		auto buffer = world.TryGetBufferForBinding<SubMeshMaterial>(entity);
		if (buffer.IsValid() && buffer.GetSize()) return buffer.GetSpan();

		const auto* filter = world.TryGetComponentForBinding<MeshFilterComponent>(entity);
		std::vector<SubMeshMaterial> surfaces;
		if (filter && filter->procedural) {
			auto& surface = surfaces.emplace_back();
			surface.name = "Surface";
			surface.stableID = UUID::New();
		} else {
			const auto mesh = filter ? filter->sharedMesh : renderer.mesh;
			const auto* context = ManagedScriptRuntime::GetCurrentContext();
			if (!mesh || !context || !context->assetDatabase ||
				!MeshSubMeshAuthoring::SyncComponent(context->assetDatabase, mesh, surfaces, false)) return {};
		}
		if (!buffer.IsValid()) {
			const auto type = ComponentTypeRegistry::GetInstance().GetID<SubMeshMaterial>();
			if (world.HasComponent<MeshRendererComponent>(entity)) {
				if (!world.GetCommandBuffer().StageAddComponent(world, entity, type)) return {};
			} else if (!StagePendingAttachment<MeshRendererComponent, SubMeshMaterial>(world, entity)) return {};
			buffer = world.TryGetBufferForBinding<SubMeshMaterial>(entity);
			if (!buffer.IsValid()) return {};
		}
		buffer.Assign(surfaces);
		world.MarkComponentModified<SubMeshMaterial>(entity);
		return buffer.GetSpan();
	}

	ManagedStatus CompleteManagedInvocation(ManagedStatus status, uint64_t reportSequence) {

		// 同じcallbackの構造化診断を二重に数えない
		auto& store = ManagedScriptExceptionStore::GetInstance();
		if (status == ManagedStatus::ScriptException && store.ReportSequence() == reportSequence) {
			store.ReportFailure();
		}
		return status;
	}

	int32_t CopyStringToBuffer(const std::string& str, char* buffer, int32_t capacity) {
		if (!buffer || capacity <= 0) {
			return static_cast<int32_t>(str.size());
		}
		const size_t length = std::min(str.size(), static_cast<size_t>(capacity - 1));
		std::memcpy(buffer, str.c_str(), length);
		buffer[length] = '\0';
		return static_cast<int32_t>(length);
	}

	std::string MakeSimpleTypeName(const std::string_view& fullTypeName) {
		size_t pos = fullTypeName.find_last_of('.');
		if (pos == std::string_view::npos) {
			return std::string(fullTypeName);
		}
		return std::string(fullTypeName.substr(pos + 1));
	}

	ManagedVector2 ToManagedVector2(const Vector2& value) {
		return ManagedVector2{value.x, value.y};
	}

	ManagedVector3 ToManagedVector3(const Vector3& value) {
		return ManagedVector3{value.x, value.y, value.z};
	}

	Vector3 ToVector3(const ManagedVector3& value) {
		return Vector3{value.x, value.y, value.z};
	}

	ManagedQuaternion ToManagedQuaternion(const Quaternion& value) {
		return ManagedQuaternion{value.x, value.y, value.z, value.w};
	}

	Quaternion ToQuaternion(const ManagedQuaternion& value) {
		return Quaternion{value.x, value.y, value.z, value.w};
	}

	ManagedAssetGUID ToManagedAssetGUID(AssetID assetID) {
		return ManagedAssetGUID{assetID.high, assetID.low};
	}

	AssetID ToAssetID(const ManagedAssetGUID& assetGUID) {
		return AssetID{assetGUID.high, assetGUID.low};
	}

	Vector3 MakeLocalPositionFromWorld(ECSWorld& world, const Entity& entity, const Vector3& position) {

		// 継承設定を反映した親追従行列の逆行列でワールド座標をローカルへ落とす
		ResolvedWorldTransform parentFollow{};
		if (!TransformWorldUtility::ResolveParentFollowTransform(world, entity, parentFollow, true)) {
			return position;
		}
		return Vector3::Transform(position, Matrix4x4::Inverse(parentFollow.matrix));
	}

	void MarkDirty(ECSWorld& world, const Entity& entity) {

		if (!world.TryGetComponent<TransformComponent>(entity)) {
			return;
		}
		// 自身と子孫のワールド行列を再計算対象にする
		MarkTransformSubtreeDirty(world, entity);
	}


	ManagedRaycastHit ToManagedRaycastHit(ECSWorld& world, const RaycastHit3D& hit) {

		ManagedRaycastHit managed{};
		managed.entity = MakeNativeEntity(world, hit.entity);
		managed.point = ToManagedVector3(hit.point);
		managed.normal = ToManagedVector3(hit.normal);
		managed.distance = hit.distance;
		managed.shapeIndex = hit.shapeIndex;
		managed.trigger = hit.trigger ? 1 : 0;
		return managed;
	}

} // Engine
