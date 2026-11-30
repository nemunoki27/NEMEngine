#include "MeshImportService.h"
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshUploadPreparation.h>

#include <Engine/Core/Assets/Package/ProductContentPack.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Meshes/Import/MeshFileImporter.h>
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshletBuilder.h>
#include <Engine/Core/Rendering/Primitive/PrimitiveMeshGenerator.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
// c++
#include <algorithm>
#include <cmath>
#include <utility>

namespace {

	Engine::ImportedMeshAsset BuildProceduralMesh(Engine::AssetID id, const Engine::PrimitiveMeshShape& shape) {

		using namespace Engine;
		PrimitiveMeshData primitive;
		PrimitiveMeshGenerator::Generate(shape, primitive);

		ImportedMeshAsset mesh{};
		mesh.assetID = id;
		mesh.vertices.reserve(primitive.vertices.size());
		for (const auto& vertex : primitive.vertices) {
			const auto& position = vertex.position;
			mesh.vertices.push_back({vertex.normal, vertex.tangent, vertex.tangentSign, vertex.texcoord,
				{position.x, position.y, position.z, 1.0f}});
		}
		mesh.indices = std::move(primitive.indices);
		if (mesh.vertices.empty() || mesh.indices.empty()) return mesh;

		// Meshの背面カリングに合わせて形状の法線と三角形の向きを揃える
		for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
			const auto& a = primitive.vertices[mesh.indices[i]];
			const auto& b = primitive.vertices[mesh.indices[i + 1]];
			const auto& c = primitive.vertices[mesh.indices[i + 2]];
			const auto normal = Vector3::Cross(b.position - a.position, c.position - a.position);
			if (Vector3::Dot(normal, a.normal + b.normal + c.normal) < 0.0f) {
				std::swap(mesh.indices[i + 1], mesh.indices[i + 2]);
			}
		}

		auto& subMesh = mesh.subMeshes.emplace_back();
		subMesh.name = "Surface";
		subMesh.indexCount = static_cast<uint32_t>(mesh.indices.size());
		subMesh.vertexCount = static_cast<uint32_t>(mesh.vertices.size());
		mesh.vertexSubMeshIndices.resize(mesh.vertices.size(), 0);

		if (shape.type == PrimitiveType::Cylinder) {
			const auto& cylinder = shape.cylinder;
			const auto mix = [](const Color4& a, const Color4& b, float t) {
				return Vector4(std::lerp(a.r, b.r, t), std::lerp(a.g, b.g, t),
					std::lerp(a.b, b.b, t), std::lerp(a.a, b.a, t));
			};
			const float height = std::isfinite(cylinder.height) ? std::abs(cylinder.height) : 2.0f;
			mesh.vertexColors.reserve(mesh.vertices.size());
			for (const auto& vertex : mesh.vertices) {
				const float heightT = std::clamp(vertex.position.y / (std::max)(height, 0.00001f) + 0.5f, 0.0f, 1.0f);
				const bool upper = 0.5f < heightT;
				const float weight = upper ? cylinder.topRadiusWeight : cylinder.bottomRadiusWeight;
				const float exponent = 1.0f + 3.0f * (std::isfinite(weight) ? std::clamp(weight, 0.0f, 1.0f) : 0.0f);
				const float t = heightT * 2.0f - (upper ? 1.0f : 0.0f);
				const float eased = t * t * (3.0f - 2.0f * t);
				mesh.vertexColors.push_back(upper ? mix(cylinder.centerColor, cylinder.topColor,
					1.0f - std::pow(1.0f - eased, exponent)) :
					mix(cylinder.bottomColor, cylinder.centerColor, std::pow(eased, exponent)));
			}
		}

		MeshletBuilder{}.Build(mesh);
		return mesh;
	}
}

//============================================================================
//	MeshImportService classMethods
//============================================================================

Engine::MeshImportService::~MeshImportService() {

	// 結果の保存先を破棄する前にワーカーを終了する
	Finalize();
}

void Engine::MeshImportService::Init(uint32_t threadCount) {

	// ワーカープールの開始
	workerPool_.Start((std::max)(1u, threadCount),
		[this](MeshLoadJob&& job, [[maybe_unused]] uint32_t workerIndex) { LoadJob(std::move(job)); });
}

void Engine::MeshImportService::Finalize() {

	// 結果の保存先を解放する前にworkerを停止する
	workerPool_.Stop();

	// 完了・待機・実行・失敗の状態を破棄する
	std::scoped_lock lock(mutex_);
	imported_.clear();
	queued_.clear();
	loading_.clear();
	failed_.clear();
}

bool Engine::MeshImportService::RequestLoadAsync(AssetDatabase& assetDatabase, AssetID meshAssetID) {

	// 無効なIDは無視
	if (!meshAssetID) {
		return false;
	}
	{
		std::scoped_lock lock(mutex_);
		if (imported_.contains(meshAssetID) || queued_.contains(meshAssetID) || loading_.contains(meshAssetID)) {
			return false;
		}
	}

	// アセットデータベースからフルパスを解決して存在を確認
	std::filesystem::path fullPath = assetDatabase.ResolveFullPath(meshAssetID);
	if (fullPath.empty() || !(ProductContentPack::Contains(fullPath) || std::filesystem::exists(fullPath))) {
		return false;
	}

	return Enqueue({.assetID = meshAssetID, .fullPath = std::move(fullPath)});
}

bool Engine::MeshImportService::RequestProceduralMesh(AssetID meshAssetID, const PrimitiveMeshShape& shape) {

	return Enqueue({.assetID = meshAssetID, .shape = shape});
}

bool Engine::MeshImportService::Enqueue(MeshLoadJob&& job) {

	const AssetID id = job.assetID;
	{
		std::scoped_lock lock(mutex_);
		if (imported_.contains(id) || queued_.contains(id) || loading_.contains(id)) return false;
		queued_.insert(id);
		failed_.erase(id);
	}
	if (workerPool_.Enqueue(std::move(job))) return true;

	std::scoped_lock lock(mutex_);
	queued_.erase(id);
	return false;
}

bool Engine::MeshImportService::TakeImported(AssetID meshAssetID, ImportedMeshAsset& outImported) {

	std::scoped_lock lock(mutex_);
	auto it = imported_.find(meshAssetID);
	if (it == imported_.end()) {
		return false;
	}
	outImported = std::move(it->second);
	imported_.erase(it);
	return true;
}

bool Engine::MeshImportService::ConsumeFailed(AssetID meshAssetID) {

	std::scoped_lock lock(mutex_);
	return failed_.erase(meshAssetID) != 0;
}

bool Engine::MeshImportService::IsPending(AssetID meshAssetID) const {

	std::scoped_lock lock(mutex_);
	return queued_.contains(meshAssetID) || loading_.contains(meshAssetID);
}

bool Engine::MeshImportService::IsLoaded(AssetID meshAssetID) const {

	std::scoped_lock lock(mutex_);
	return imported_.contains(meshAssetID);
}

void Engine::MeshImportService::WaitAll() {

	workerPool_.WaitIdle();
}

void Engine::MeshImportService::LoadJob(MeshLoadJob&& job) {

	// 要求を待機中から実行中へ移す
	{
		std::scoped_lock lock(mutex_);
		queued_.erase(job.assetID);
		loading_.insert(job.assetID);
	}

	// ファイルのインポート
	ImportedMeshAsset imported{};
	bool succeeded = false;
	try {
		imported = job.shape ? BuildProceduralMesh(job.assetID, *job.shape) :
			MeshFileImporter::ImportFile(job.assetID, job.fullPath);
		succeeded = !imported.vertices.empty() && !imported.indices.empty();
		if (succeeded) {
			// 圧縮頂点やIndex変換もworkerで完了する
			imported.uploadData = std::make_shared<MeshUploadData>(MeshUploadPreparation::Build(imported));
		}
	} catch (const std::exception& exception) {
		Logger::Output(LogType::Engine, spdlog::level::err, "Meshの非同期読み込み中に例外が発生しました path={} 内容={}",
			Algorithm::PathToUTF8(job.fullPath), exception.what());
		succeeded = false;
	} catch (...) {
		Logger::Output(LogType::Engine, spdlog::level::err, "Meshの非同期読み込み中に不明な例外が発生しました path={}",
			Algorithm::PathToUTF8(job.fullPath));
		succeeded = false;
	}
	// 結果の保存
	{
		std::scoped_lock lock(mutex_);
		loading_.erase(job.assetID);
		if (succeeded) {
			imported_[job.assetID] = std::move(imported);
		} else {
			failed_.insert(job.assetID);
		}
	}
}
