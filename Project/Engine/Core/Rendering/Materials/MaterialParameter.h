#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Assets/AssetTypes.h>
#include <Engine/Core/Foundation/Identity/UUID.h>
#include <Engine/Core/Foundation/Math/Math.h>

// c++
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace Engine {

	struct MaterialAsset;
	struct RendererMaterialOverrides;
	enum class RendererColorMode : uint8_t { Inherit, Multiply, Override };

	//============================================================================
	//	MaterialParameter structures
	//============================================================================
	// 実行時の文字列検索を避ける安定パラメータID
	struct MaterialParameterID {

		uint64_t value = 0; // 名前かUUID由来の安定ID

		bool operator==(const MaterialParameterID&) const noexcept = default;
		explicit operator bool() const noexcept { return value != 0; }

		// 既存HLSL変数名から決定的なIDを生成する
		static constexpr MaterialParameterID FromName(std::string_view name) noexcept {

			uint64_t hash = 14695981039346656037ull;
			for (const char character : name) {
				hash ^= static_cast<uint8_t>(character);
				hash *= 1099511628211ull;
			}
			return MaterialParameterID{ hash != 0 ? hash : 1 };
		}

		// ShaderGraphの公開パラメータUUIDをそのままIDとして使う
		static constexpr MaterialParameterID FromUUID(UUID uuid) noexcept { return MaterialParameterID{ uuid.value }; }
	};

	// 標準マテリアルが持つ意味
	enum class MaterialParameterSemantic : uint16_t {

		None = 0,
		BaseColor,
		BaseColorTexture,
		NormalTexture,
		Metallic,
		MetallicTexture,
		Roughness,
		RoughnessTexture,
		DisplacementTexture,
		DisplacementScale,
		DisplacementMidpoint,
		AmbientOcclusion,
		AmbientOcclusionTexture,
		EmissiveColor,
		EmissiveTexture,
		Opacity,
		AlphaClip,
		UVTransform,
		MetallicRoughnessTexture,
		EmissiveIntensity,
		OpacityTexture,
	};

	// 標準PBRパラメータ名
	namespace MaterialParameterNames {

		inline constexpr std::string_view BaseColor = "color";
		inline constexpr std::string_view BaseColorTexture = "baseColorTexture";
		inline constexpr std::string_view NormalTexture = "normalTexture";
		inline constexpr std::string_view Metallic = "metallic";
		inline constexpr std::string_view MetallicRoughnessTexture = "metallicRoughnessTexture";
		inline constexpr std::string_view MetallicTexture = "metallicTexture";
		inline constexpr std::string_view Roughness = "roughness";
		inline constexpr std::string_view RoughnessTexture = "roughnessTexture";
		inline constexpr std::string_view DisplacementTexture = "displacementTexture";
		inline constexpr std::string_view DisplacementScale = "displacementScale";
		inline constexpr std::string_view DisplacementMidpoint = "displacementMidpoint";
		inline constexpr std::string_view AmbientOcclusion = "ambientOcclusion";
		inline constexpr std::string_view AmbientOcclusionTexture = "occlusionTexture";
		inline constexpr std::string_view EmissiveColor = "emissiveColor";
		inline constexpr std::string_view EmissiveTexture = "emissiveTexture";
		inline constexpr std::string_view SpecularTexture = "specularTexture";
		inline constexpr std::string_view EmissiveIntensity = "emissiveIntensity";
		inline constexpr std::string_view Opacity = "opacity";
		inline constexpr std::string_view OpacityTexture = "opacityTexture";
		inline constexpr std::string_view AlphaClip = "alphaClip";
		inline constexpr std::string_view SelectionMode = "selectionMode";
		inline constexpr std::string_view CompositeMode = "compositeMode";
		inline constexpr std::string_view RenderingLayerMask = "renderingLayerMask";
	}

	// 標準PBRパラメータID
	namespace MaterialParameterIDs {

		inline constexpr MaterialParameterID SelectionMode = MaterialParameterID::FromName(MaterialParameterNames::SelectionMode);
		inline constexpr MaterialParameterID CompositeMode = MaterialParameterID::FromName(MaterialParameterNames::CompositeMode);
		inline constexpr MaterialParameterID RenderingLayerMask =
			MaterialParameterID::FromName(MaterialParameterNames::RenderingLayerMask);

		inline constexpr MaterialParameterID BaseColor = MaterialParameterID::FromName(MaterialParameterNames::BaseColor);
		inline constexpr MaterialParameterID BaseColorTexture = MaterialParameterID::FromName(MaterialParameterNames::BaseColorTexture);
		inline constexpr MaterialParameterID NormalTexture = MaterialParameterID::FromName(MaterialParameterNames::NormalTexture);
		inline constexpr MaterialParameterID Metallic = MaterialParameterID::FromName(MaterialParameterNames::Metallic);
		inline constexpr MaterialParameterID MetallicRoughnessTexture =
			MaterialParameterID::FromName(MaterialParameterNames::MetallicRoughnessTexture);
		inline constexpr MaterialParameterID MetallicTexture = MaterialParameterID::FromName(MaterialParameterNames::MetallicTexture);
		inline constexpr MaterialParameterID Roughness = MaterialParameterID::FromName(MaterialParameterNames::Roughness);
		inline constexpr MaterialParameterID RoughnessTexture = MaterialParameterID::FromName(MaterialParameterNames::RoughnessTexture);
		inline constexpr MaterialParameterID DisplacementTexture =
			MaterialParameterID::FromName(MaterialParameterNames::DisplacementTexture);
		inline constexpr MaterialParameterID DisplacementScale =
			MaterialParameterID::FromName(MaterialParameterNames::DisplacementScale);
		inline constexpr MaterialParameterID DisplacementMidpoint =
			MaterialParameterID::FromName(MaterialParameterNames::DisplacementMidpoint);
		inline constexpr MaterialParameterID AmbientOcclusion = MaterialParameterID::FromName(MaterialParameterNames::AmbientOcclusion);
		inline constexpr MaterialParameterID AmbientOcclusionTexture =
			MaterialParameterID::FromName(MaterialParameterNames::AmbientOcclusionTexture);
		inline constexpr MaterialParameterID EmissiveColor = MaterialParameterID::FromName(MaterialParameterNames::EmissiveColor);
		inline constexpr MaterialParameterID EmissiveTexture = MaterialParameterID::FromName(MaterialParameterNames::EmissiveTexture);
		inline constexpr MaterialParameterID SpecularTexture = MaterialParameterID::FromName(MaterialParameterNames::SpecularTexture);
		inline constexpr MaterialParameterID EmissiveIntensity =
			MaterialParameterID::FromName(MaterialParameterNames::EmissiveIntensity);
		inline constexpr MaterialParameterID Opacity = MaterialParameterID::FromName(MaterialParameterNames::Opacity);
		inline constexpr MaterialParameterID OpacityTexture = MaterialParameterID::FromName(MaterialParameterNames::OpacityTexture);
		inline constexpr MaterialParameterID AlphaClip = MaterialParameterID::FromName(MaterialParameterNames::AlphaClip);
	}

	// マテリアルのパラメータ値
	struct MaterialParameterValue {

		std::variant<float, Vector2, Vector3, Vector4, Color4, AssetID, int32_t, uint32_t, bool> value;
	};
	// 型を増減したらpackとJSON変換を更新すること
	static_assert(std::variant_size_v<decltype(MaterialParameterValue::value)> == 9);

	// ID順で保持する1パラメータ
	struct MaterialParameterRecord {

		MaterialParameterID id{}; // 安定した検索ID
		MaterialParameterSemantic semantic = MaterialParameterSemantic::None; // 標準用途
		bool rendererOverride = false;
		bool multiply = false;
		std::pair<std::string, MaterialParameterValue> namedValue{}; // 表示名と設定値
	};

	//============================================================================
	//	MaterialParameterSet class
	//	ID順の連続領域へ疎なマテリアルパラメータを保持する
	//============================================================================
	class MaterialParameterSet {
	public:
		//========================================================================
		//	public Methods
		//========================================================================

		using value_type = std::pair<std::string, MaterialParameterValue>;

		// 設定値を読み取り専用で列挙する
		class const_iterator {
		public:
			const_iterator() = default;

			const value_type& operator*() const { return record_->namedValue; }
			const value_type* operator->() const { return &record_->namedValue; }
			const_iterator& operator++() { ++record_; return *this; }
			const_iterator operator++(int) { const const_iterator current = *this; ++record_; return current; }
			bool operator==(const const_iterator&) const noexcept = default;
		private:
			friend class MaterialParameterSet;
			//--------- variables ----------------------------------------------------

			const MaterialParameterRecord* record_ = nullptr; // 列挙中の値への借用

			//--------- functions ----------------------------------------------------

			// 指定した値から列挙を開始する
			explicit const_iterator(const MaterialParameterRecord* record) : record_(record) {}
		};

		MaterialParameterSet() = default;
		~MaterialParameterSet() = default;
		MaterialParameterSet(const MaterialParameterSet& other);
		MaterialParameterSet(MaterialParameterSet&& other) noexcept = default;
		MaterialParameterSet& operator=(const MaterialParameterSet& other);
		MaterialParameterSet& operator=(MaterialParameterSet&& other) noexcept = default;

		std::pair<const_iterator, bool> try_emplace(const std::string& name, MaterialParameterValue value);
		std::pair<const_iterator, bool> emplace(const std::string& name, MaterialParameterValue value);
		void clear();
		size_t erase(const std::string& name);
		size_t erase(MaterialParameterID id);
		const_iterator erase(const_iterator position);

		// 名前から既存値を更新し未登録なら追加する
		void Set(std::string_view name, const MaterialParameterValue& value);

		// IDとSemanticを明示してShaderGraph公開パラメータを設定する
		void Set(MaterialParameterID id, std::string_view name,
			MaterialParameterSemantic semantic, const MaterialParameterValue& value);
		// 同名の既存安定IDを維持したまま別のパラメータ集合で上書きする
		void MergeFrom(const MaterialParameterSet& overrides);
		void Apply(const RendererMaterialOverrides& overrides);
		bool NeedsResolution() const { return data_ && data_->needsResolution; }
		// 標準Semanticから設定済みパラメータを検索する
		const MaterialParameterValue* Find(MaterialParameterSemantic semantic) const;
		// 安定IDから設定済みパラメータを検索する
		const MaterialParameterValue* Find(MaterialParameterID id) const;
		// Shader Graphの表示名からUUID付きパラメータを解決する低頻度フォールバック
		const MaterialParameterValue* FindByName(std::string_view name) const;

		//--------- accessor -----------------------------------------------------

		bool empty() const { return !data_ || data_->records.empty(); }
		size_t size() const { return data_ ? data_->records.size() : 0; }
		size_t count(const std::string& name) const;
		bool contains(const std::string& name) const;
		const_iterator begin() const;
		const_iterator end() const;
		const_iterator find(const std::string& name) const;
		std::span<const MaterialParameterRecord> GetRecords() const;
		uint64_t GetRevision() const { return data_ ? data_->revision : 0; }
		uint64_t GetContentHash() const;
		uint64_t GetBatchHashWithoutBaseColor() const;
		const MaterialParameterSet& Get() const { return *this; }
	private:
		//========================================================================
		//	private Methods
		//========================================================================

		//--------- structure ----------------------------------------------------

		// 設定値の領域と更新世代
		struct Data {

			std::vector<MaterialParameterRecord> records{}; // ID順の設定値
			bool needsResolution = false;
			uint64_t revision = 1; // 値を更新した世代
			mutable uint64_t batchHash = 0;
			mutable uint64_t contentHash = 0; // 計算済みの内容Hash
			mutable bool contentHashDirty = true; // 内容Hashの再計算が必要か
		};

		//--------- variables ----------------------------------------------------

		std::unique_ptr<Data> data_{}; // 値がある場合だけ確保する領域

		//--------- functions ----------------------------------------------------

		// 書き込み用の領域を確保する
		Data& EnsureData();
		// 変更世代とHashの失効を記録する
		void Touch();
		// IDに一致する書き込み先を取得する
		MaterialParameterRecord* FindRecord(MaterialParameterID id);
		// IDに一致する値を取得する
		const MaterialParameterRecord* FindRecord(MaterialParameterID id) const;
		// IDまたは名前に一致する書き込み先を取得する
		MaterialParameterRecord* FindRecord(MaterialParameterID id, std::string_view name);
		// IDまたは名前に一致する値を取得する
		const MaterialParameterRecord* FindRecord(MaterialParameterID id, std::string_view name) const;

	};

	// Rendererにはマテリアルから変更した項目だけを保存する
	struct RendererMaterialOverrides {

		RendererColorMode colorMode = RendererColorMode::Inherit;
		Color4 color = Color4::White();
		MaterialParameterID colorID{};
		MaterialParameterSet parameters{};

		bool empty() const { return colorMode == RendererColorMode::Inherit && parameters.empty(); }
		uint64_t GetContentHash() const;
	};

	Color4 ResolveRendererBaseColor(const MaterialParameterSet& defaults, const MaterialParameterSet& values);
	const MaterialParameterSet& ResolveRendererParameters(const MaterialAsset& material,
		const MaterialParameterSet& values, MaterialParameterSet& scratch);

	// 描画時だけ保存済みの設定に一時値を重ねる
	struct RendererPropertyBlock {

		MaterialParameterSet values{};

		const MaterialParameterSet& Resolve(const MaterialParameterSet& instance,
			const RendererMaterialOverrides& overrides = {}) const;
	private:
		mutable MaterialParameterSet resolved_{};
		mutable uint64_t instanceHash_ = 0;
		mutable uint64_t blockHash_ = 0;
	};

	// 既存HLSL名を標準Semanticへ解決する
	MaterialParameterSemantic ResolveMaterialParameterSemantic(std::string_view name);
	// テクスチャをsRGBとして読むSemanticか判定する
	bool IsSRGBMaterialTexture(MaterialParameterSemantic semantic);
} // Engine

//============================================================================
//	std::hash
//============================================================================
namespace std {

	template<>
	struct hash<Engine::MaterialParameterID> {

		size_t operator()(const Engine::MaterialParameterID& id) const noexcept { return std::hash<uint64_t>{}(id.value); }
	};
}
