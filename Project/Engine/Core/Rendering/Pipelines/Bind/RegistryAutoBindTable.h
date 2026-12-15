#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/Pipelines/PipelineState.h>
#include <Engine/Core/Rendering/DxObject/Buffers/RenderBufferRegistry.h>

// c++
#include <string>
#include <vector>

namespace Engine {

	//============================================================================
	//	RegistryAutoBindTable class
	//	描画バッファの登録順とパイプラインのスロットの対応を保持する
	//============================================================================
	class RegistryAutoBindTable {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		RegistryAutoBindTable() = default;
		~RegistryAutoBindTable() = default;

		// パイプラインまたは登録構成が変わり、対応を再解決した場合にtrueを返す
		bool Sync(const PipelineState& pipeline, const RenderBufferRegistry& registry);

		// Computeバインドを発行する毎フレーム呼び出し
		void BindCompute(const RenderBufferRegistry& registry,
			ID3D12GraphicsCommandList* commandList) const;

		// Graphicsバインドを発行する毎フレーム呼び出し
		void BindGraphics(const RenderBufferRegistry& registry,
			ID3D12GraphicsCommandList* commandList) const;

	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- structure ----------------------------------------------------

		// パイプラインにスロットが存在するエントリのキャッシュ
		struct ResolvedEntry {

			// registry.GetEntries内のインデックスで毎描画はFindせず直接参照する
			size_t entryIndex = 0;
			// 各バインド種別のロケーションで存在しない場合はnullptr
			const RootBindingLocation* cbvLocation = nullptr;
			const RootBindingLocation* srvLocation = nullptr;
			const RootBindingLocation* uavLocation = nullptr;
			const RootBindingLocation* accelStructLocation = nullptr;
		};

		//--------- variables ----------------------------------------------------

		std::vector<ResolvedEntry> resolvedEntries_;
		// 前回スロットに対応しなかった登録名も比較に含める
		std::vector<std::string> aliases_;
		uint64_t lastPipelineID_ = 0;
		uint64_t lastLayoutRevision_ = 0;
	};
} // Engine

