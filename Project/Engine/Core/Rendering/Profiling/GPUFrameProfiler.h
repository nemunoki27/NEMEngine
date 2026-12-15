#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Rendering/DxObject/Common/ComPtr.h>
#include <Engine/Core/Rendering/Core/GraphicsFrameContext.h>
#include <Engine/Core/Rendering/Profiling/GPUOcclusionDiagnostics.h>

// c++
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
// directX
#include <d3d12.h>

namespace Engine {

	enum class RenderViewKind;

	// 本描画に提出したジオメトリの頂点数を集計する
	class ViewVertexCounter {
	public:

		void Add(uint64_t vertices, uint32_t instances = 1) { vertices_ += vertices * instances; }
		// COPY_SOURCEで読み取れる描画引数からインスタンス数を記録する
		void AddIndirect(ID3D12GraphicsCommandList* commands, ID3D12Resource* arguments,
			uint64_t instanceCountOffset, uint32_t vertices);

	private:

		friend class GPUFrameProfiler;
		static constexpr size_t kCountsPerPage = 1024;
		uint64_t vertices_ = 0;
		bool rendered_ = false;
		bool incomplete_ = false;
		std::vector<uint32_t> weights_{};
		std::vector<ComPtr<ID3D12Resource>> pages_{};

		std::optional<uint64_t> Collect() const;
		void Reset();
	};

	//============================================================================
	//	GPUFrameProfiler class
	// D3D12タイムスタンプクエリで描画パスごとのGPU処理時間を計測するシングルトン
	// 各フレームContextの再利用時に、そのContextの解決結果だけを安全に読み戻す
	//============================================================================
	class GPUFrameProfiler {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		static GPUFrameProfiler& GetInstance();

		// フレーム開始で初回は遅延初期化し前フレームの計測結果をFrameProfilerへ反映してから記録をリセットする
		void BeginFrame(ID3D12Device* device, ID3D12CommandQueue* commandQueue, GraphicsResourceRetirement& retirement);

		// ベンチマーク用の内訳はパス合計に含めない
		struct Detail {
			std::string name;
			std::string viewID;
			float milliseconds = 0.0f;
		};
		struct Counter {
			std::string name;
			std::string viewID;
			uint32_t value = 0;
			bool indirect = false;
		};
		void EnableDetails(bool enabled) { detailsEnabled_ = enabled; }
		bool AreDetailsEnabled() const { return detailsEnabled_; }
		const std::vector<Detail>& GetDetails() const { return details_; }
		const std::vector<Counter>& GetCounters() const { return counters_; }
		void RecordCount(const char* name, uint32_t value);
		void ReadDispatchCount(ID3D12GraphicsCommandList* commandList, const char* name, ID3D12Resource* arguments);

		// パス計測(BeginFrame～Resolveの間のみ有効)
		void BeginPass(ID3D12GraphicsCommandList* commandList, const std::string& name, uint64_t passID = 0, bool detail = false);
		void EndPass(ID3D12GraphicsCommandList* commandList);
		// 次に記録するパスの描画先を設定する
		void SetViewID(std::string viewID);
		// 記録を締め切り、ResolveQueryDataをコマンドリストへ積む
		void Resolve(ID3D12GraphicsCommandList* commandList);

		// 計測画面を表示している間だけ間接描画の個数を読み戻す
		void RequestVertexCounts();
		ViewVertexCounter* GetVertexCounter(RenderViewKind kind);
		std::optional<uint64_t> GetVertexCount(RenderViewKind kind) const;
		GPUOcclusionDiagnostics& GetOcclusionDiagnostics() { return occlusionDiagnostics_; }

		// 終了処理
		void Finalize();
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		GPUFrameProfiler() = default;

		//--------- structure ----------------------------------------------------

		// パスごとの計測範囲(タイムスタンプのインデックス)
		struct PassRecord {

			std::string name;
			uint32_t beginIndex = 0;
			uint32_t endIndex = 0;
			std::string viewID{};
			uint64_t passID = 0;
			bool detail = false;
		};
		struct FrameQueryState {

			ComPtr<ID3D12QueryHeap> queryHeap{};
			ComPtr<ID3D12Resource> readbackBuffer{};

			uint64_t frameSerial = UINT64_MAX;
			uint64_t cpuFrameID = 0;
			bool incomplete = false;
			bool active = false;
			uint32_t nextTimestamp = 0;
			std::vector<PassRecord> passes{};

			std::array<ViewVertexCounter, 2> vertices{};

			std::vector<PassRecord> pending{};
			std::vector<Counter> counters{};
			uint32_t ignoredPassDepth = 0;

			bool hasResolved = false;
			uint32_t resolvedCount = 0;
			std::vector<PassRecord> resolvedPasses{};
		};

		//--------- variables ----------------------------------------------------

		// タイムスタンプ最大数(2つで1パス)
		static constexpr uint32_t kMaxTimestamps = 512;
		static constexpr uint32_t kMaxCounters = 64;
		static constexpr uint64_t kCounterOffset = kMaxTimestamps * sizeof(uint64_t);

		std::array<FrameQueryState, kGraphicsFrameContextCount> frameStates_{};
		GraphicsResourceRetirement* retirement_ = nullptr;
		GraphicsFrameResourceRegistration frameRegistration_{};
		uint64_t frequency_ = 0;
		bool initialized_ = false;
		bool detailsEnabled_ = false;
		std::vector<Detail> details_{};
		std::vector<Counter> counters_{};
		std::string viewID_{};
		uint64_t vertexRequestFrame_ = UINT64_MAX;
		std::array<std::optional<uint64_t>, 2> vertexCounts_{};
		GPUOcclusionDiagnostics occlusionDiagnostics_;

		//--------- functions ----------------------------------------------------

		// 遅延初期化(クエリヒープ/リードバックバッファ/周波数)
		bool EnsureInitialized(ID3D12Device* device, ID3D12CommandQueue* commandQueue);
		// 解決済みデータを読み出してFrameProfilerへ反映する
		void CollectResolved(FrameQueryState& state);
	};

	// GPU計測の終了を早期returnや例外でも揃える
	class ScopedGPUProfile {
	public:
		ScopedGPUProfile(ID3D12GraphicsCommandList* commandList, const std::string& name, uint64_t passID = 0, bool detail = false);
		~ScopedGPUProfile();
		static std::optional<ScopedGPUProfile> Detail(ID3D12GraphicsCommandList* commandList, const char* name);
		ScopedGPUProfile(const ScopedGPUProfile&) = delete;
		ScopedGPUProfile& operator=(const ScopedGPUProfile&) = delete;
	private:
		ID3D12GraphicsCommandList* commandList_ = nullptr;
	};
} // Engine
