#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Diagnostics/Assert.h>
#include <Engine/Core/Rendering/DxObject/Common/DxUtils.h>
#include <Engine/Core/Rendering/DxObject/Debug/DxDREDDiagnostics.h>

// c++
#include <vector>
#include <cstring>
#include <stdexcept>

namespace Engine {

	//============================================================================
	//	DxStructuredBuffer class
	// SRV/UAV用の構造化バッファを生成し、データ転送とハンドル提供を行う
	//============================================================================
	template<typename T>
	class DxStructuredBuffer {
	public:
		//============================================================================
		//	public Methods
		//============================================================================

		DxStructuredBuffer() = default;
		virtual ~DxStructuredBuffer() = default;

		// SRV用の構造化バッファを作成する
		void CreateSRVBuffer(ID3D12Device* device, UINT instanceCount);
		// UAV用の構造化バッファを作成する
		void CreateUAVBuffer(ID3D12Device* device, UINT instanceCount);

		// 全要素をGPUへ転送する
		void TransferData(const std::vector<T>& data);
		// 先頭からcount分のみをGPUへ転送する
		void TransferData(const std::vector<T>& data, size_t count);
		// 生ポインタから全要素をGPUへ転送する
		void TransferData(const T* data, size_t count, size_t offset = 0);

		//--------- accessor -----------------------------------------------------

		// SRVのGPUハンドルを設定する
		void SetSRVGPUHandle(const D3D12_GPU_DESCRIPTOR_HANDLE& handle) { srvGPUHandle_ = handle; }
		// UAVのGPUハンドルを設定する
		void SetUAVGPUHandle(const D3D12_GPU_DESCRIPTOR_HANDLE& handle) { uavGPUHandle_ = handle; }

		// 内部リソースを取得する
		ID3D12Resource* GetResource() const { return resource_.Get(); }

		// SRV/UAVのGPUハンドルを取得する
		const D3D12_GPU_DESCRIPTOR_HANDLE& GetSRVGPUHandle() const { return srvGPUHandle_; }
		const D3D12_GPU_DESCRIPTOR_HANDLE& GetUAVGPUHandle() const { return uavGPUHandle_; }

		// SRV/UAVのビュー記述子を生成する
		D3D12_SHADER_RESOURCE_VIEW_DESC GetSRVDesc(UINT instanceCount) const;
		D3D12_UNORDERED_ACCESS_VIEW_DESC GetUAVDesc(UINT instanceCount) const;

		// リソースの作成状態を取得する
		bool IsCreatedResource() const { return isCreated_; }
	private:
		//============================================================================
		//	private Methods
		//============================================================================

		//--------- variables ----------------------------------------------------

		ComPtr<ID3D12Resource> resource_;
		T* mappedData_ = nullptr;

		D3D12_GPU_DESCRIPTOR_HANDLE srvGPUHandle_{};
		D3D12_GPU_DESCRIPTOR_HANDLE uavGPUHandle_{};

		bool isCreated_ = false;
		// 確保した要素数、転送時の容量超過チェックに使う
		UINT capacity_ = 0;
	};

	//============================================================================
	//	DxStructuredBuffer templateMethods
	//============================================================================
	template<typename T>
	inline void DxStructuredBuffer<T>::CreateSRVBuffer(ID3D12Device* device, UINT instanceCount) {

		if (instanceCount > SIZE_MAX / sizeof(T)) throw std::length_error("StructuredBufferの容量が大きすぎます");
		ComPtr<ID3D12Resource> candidate;
		DxUtils::CreateUploadBufferResource(device, candidate, sizeof(T) * instanceCount);
		void* mapped = nullptr;
		if (!DxDREDDiagnostics::CheckHRESULT(device, candidate->Map(0, nullptr, &mapped), "DxStructuredBuffer::Map")) {
			throw std::runtime_error("StructuredBufferのMapに失敗しました");
		}
		// 新しいMap先を作成後に切り替える
		if (resource_ && mappedData_) resource_->Unmap(0, nullptr);
		resource_ = std::move(candidate);
		mappedData_ = static_cast<T*>(mapped);
		capacity_ = instanceCount;
		isCreated_ = true;
	}

	template<typename T>
	inline void DxStructuredBuffer<T>::CreateUAVBuffer(ID3D12Device* device, UINT instanceCount) {

		if (instanceCount > SIZE_MAX / sizeof(T)) throw std::length_error("StructuredBufferの容量が大きすぎます");
		ComPtr<ID3D12Resource> candidate;
		DxUtils::CreateUavBufferResource(device, candidate, sizeof(T) * instanceCount);
		// UAVへ変更した後は旧SRVのMap先へ書き込まない
		if (resource_ && mappedData_) resource_->Unmap(0, nullptr);
		resource_ = std::move(candidate);
		mappedData_ = nullptr;
		capacity_ = instanceCount;
		isCreated_ = true;
	}

	template<typename T>
	inline void DxStructuredBuffer<T>::TransferData(const std::vector<T>& data) {

		if (mappedData_) {

			if (data.size() > capacity_) throw std::out_of_range("StructuredBufferの容量を超えています");
			std::memcpy(mappedData_, data.data(), sizeof(T) * data.size());
		}
	}

	template<typename T>
	inline void DxStructuredBuffer<T>::TransferData(const std::vector<T>& data, size_t count) {

		if (mappedData_) {

			if (count > capacity_) throw std::out_of_range("StructuredBufferの容量を超えています");
			if (count > data.size()) throw std::out_of_range("StructuredBufferの入力要素数が不足しています");
			std::memcpy(mappedData_, data.data(), sizeof(T) * count);
		}
	}

	template<typename T>
	inline void DxStructuredBuffer<T>::TransferData(const T* data, size_t count, size_t offset) {
	
		if (!mappedData_ || !data || count == 0) {
			return;
		}

		if (offset > capacity_ || count > capacity_ - offset) throw std::out_of_range("StructuredBufferの容量を超えています");
		std::memcpy(mappedData_ + offset, data, sizeof(T) * count);
	}

	template<typename T>
	inline D3D12_SHADER_RESOURCE_VIEW_DESC DxStructuredBuffer<T>::GetSRVDesc(UINT instanceCount) const {

		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};

		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = DXGI_FORMAT_UNKNOWN;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
		srvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
		srvDesc.Buffer.NumElements = instanceCount;
		srvDesc.Buffer.StructureByteStride = sizeof(T);
		srvDesc.Buffer.FirstElement = 0;

		return srvDesc;
	}

	template<typename T>
	inline D3D12_UNORDERED_ACCESS_VIEW_DESC DxStructuredBuffer<T>::GetUAVDesc(UINT instanceCount) const {

		D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc{};

		uavDesc.Format = DXGI_FORMAT_UNKNOWN;
		uavDesc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
		uavDesc.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_NONE;
		uavDesc.Buffer.NumElements = instanceCount;
		uavDesc.Buffer.StructureByteStride = sizeof(T);
		uavDesc.Buffer.CounterOffsetInBytes = 0;
		uavDesc.Buffer.FirstElement = 0;

		return uavDesc;
	}
}; // Engine
