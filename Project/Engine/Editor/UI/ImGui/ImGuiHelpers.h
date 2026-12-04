#pragma once

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/ImGuiEnum.h>
#include <Engine/Core/Foundation/Math/Math.h>
#include <Engine/Core/Assets/AssetTypes.h>
#include <Engine/Core/Animation/Curves/AnimationCurve.h>
#include <Engine/Editor/Animation/Curves/CurveEditorState.h>
#include <Engine/Editor/Core/EditorState.h>
#include <Engine/Core/Foundation/Utility/Enum/Axis.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>

// c++
#include <array>
#include <functional>
#include <initializer_list>
#include <span>
#include <string>
#include <optional>
// imgui
#include <imgui.h>
#include <imgui_stdlib.h>
#include <ImGuizmo.h> 

namespace Engine {

	// front
	class AssetDatabase;
	class ECSWorld;
	class IEditorPanelHost;
		class GraphicsCore;
	struct TransformComponent;
	struct SubMeshMaterial;

	//============================================================================
	//	MyGUI structures
	//============================================================================
	// プロパティ行設定
	struct PropertyRowSetting {

		// ラベル表示幅
		std::optional<float> labelWidth = std::nullopt;
		// 行全体の表示幅
		std::optional<float> rowWidth = std::nullopt;
		const char* id = nullptr;
	};

	// 値編集設定
	struct FloatEditSetting {

		float dragSpeed = 0.01f;    // 編集速度
		float minValue = -10000.0f; // 最小値
		float maxValue = 10000.0f;  // 最大値

		// プロパティを閉じるか
		bool closeOnProperty = true;
		// 右側に別UIを置くために残す幅
		float reserveRightWidth = 0.0f;
		// 表示を行う軸
		std::optional<Axis> floatAxis = std::nullopt;
		// ImGui::DragFloatへ渡す追加フラグ
		ImGuiSliderFlags flags = ImGuiSliderFlags_None;
		// プロパティ行設定
		PropertyRowSetting propertyRow{};
	};
	struct PropertyRowButton {

		const char* label;
		bool enabled = true;
		bool pressed = false;
	};
	struct IntEditSetting {

		float dragSpeed = 1.0f;
		int32_t minValue = (std::numeric_limits<int32_t>::min)();
		int32_t maxValue = (std::numeric_limits<int32_t>::max)();
		// プロパティ行設定
		PropertyRowSetting propertyRow{};
	};
	// 値編集の結果
	struct ValueEditResult {

		bool valueChanged = false;
		bool anyItemActive = false;
		bool editFinished = false;
		bool itemActivated = false;

		void Merge(const ValueEditResult& other) {
			valueChanged |= other.valueChanged;
			anyItemActive |= other.anyItemActive;
			editFinished |= other.editFinished;
			itemActivated |= other.itemActivated;
		}
	};
	// 文字入力ポップアップの操作結果
	struct TextInputPopupResult {

		bool submitted = false;
		bool canceled = false;
	};
	// 文字入力設定
	struct TextEditSetting {

		// 複数行入力にするか
		bool multiLine = false;
		// 複数行入力時のサイズで0以下の場合は既定サイズを使う
		ImVec2 size = ImVec2(0.0f, 0.0f);
		// ImGuiの文字入力フラグ
		ImGuiInputTextFlags flags = ImGuiInputTextFlags_None;
		// プロパティ行設定
		PropertyRowSetting propertyRow{};
	};
	// コンボボックス設定
	struct ComboEditSetting {

		// 右側に別UIを置くために残す幅
		float reserveRightWidth = 0.0f;
		// プロパティ行設定
		PropertyRowSetting propertyRow{};
	};
	// アセット設定
	struct AssetEditSetting {

		bool useAutoPropertyRow = true;
		bool showTooltip = true;

		std::optional<ImVec2> buttonSize = std::nullopt;
		// ボタン右側に余白を確保する幅
		float reserveRightWidth = 0.0f;
		// ツールチップのプレビュー画像
		ImTextureID previewTextureID = ImTextureID{};
		// テクスチャアセットならプレビューを自動解決するためのGraphicsCore
		GraphicsCore* graphicsCore = nullptr;
		// 右クリックメニューでアセット設定を削除できるようにするか
		bool allowDelete = true;
		// 値が未設定のとき既定として効くアセットを表示用に渡す(描画側で既定が解決される場合に何が効くか示す)
		AssetID defaultAssetID{};
		// 実行時に解決したアセットの表示名
		std::string resolvedLabel;
		// 型に加えてドロップ先固有の条件を判定する
		std::function<bool(AssetID)> acceptAsset;
		// プロパティ行設定
		PropertyRowSetting propertyRow{};
	};
	// エンティティ参照設定
	struct EntityEditSetting {

		bool useAutoPropertyRow = true;

		std::optional<ImVec2> buttonSize = std::nullopt;
		// プロパティ行設定
		PropertyRowSetting propertyRow{};
		bool hasStoredReference = false;
		std::string_view missingReferenceID;
		std::function<bool(ECSWorld&, Entity)> acceptEntity;
		const char* rejectReason = nullptr;
	};
	// ビューポートの位置とサイズを表す構造体
	struct GizmoViewportRect {

		float x = 0.0f;
		float y = 0.0f;
		float width = 0.0f;
		float height = 0.0f;

		// ビューの幅と高さが1以上なら有効とみなす
		bool IsValid() const { return 1.0f <= width && 1.0f <= height; }
	};
	// ギズモの描画と操作に必要な情報をまとめた構造体
	struct GizmoViewContext {

		GizmoViewportRect rect{};

		// ビュー行列と射影行列
		Matrix4x4 viewMatrix = Matrix4x4::Identity();
		Matrix4x4 projectionMatrix = Matrix4x4::Identity();

		// ローカルからワールドに上げるための親行列
		Matrix4x4 parentWorldMatrix = Matrix4x4::Identity();

		// ギズモの操作モード
		SceneViewManipulatorMode mode = SceneViewManipulatorMode::None;

		// ギズモの操作空間
		bool orthographic = false;
		bool allowAxisFlip = true;
		bool allowInteraction = true;

		// スナップを有効にするか、trueならsnapValuesをImGuizmoへ渡してグリッド単位に操作する
		bool useSnap = false;
		// SRTいずれかのスナップ単位、ImGuizmoはoperationに応じてsnapValues[0]等を解釈する
		float snapValues[3] = { 0.0f, 0.0f, 0.0f };
	};
	// ギズモの編集結果
	struct GizmoEditResult {

		bool valueChanged = false;
		bool isOver = false;
		bool isUsing = false;

		bool IsUse() const { return isOver || isUsing; }
	};
	// 複数TrackのCurveChannelを1つのCurveEditorで編集するための参照
	// 元のCurveChannelはTrackごとに別vectorへ入っているため、表示時だけ連続配列へ橋渡しする
	struct CurveChannelRef {

		CurveChannel* channel = nullptr;
		std::string displayName;
	};

	//============================================================================
	//	MyGUI class
	//	エディター表示に使用するImGui関連のユーティリティクラス
	//============================================================================
	class MyGUI {
	public:
		// 確認画面の幅を揃えて表示する
		static bool BeginPopupModal(const char* name, bool* open = nullptr,
			ImGuiWindowFlags flags = ImGuiWindowFlags_None, float width = 400.0f);
		//============================================================================
		//	ScopedPropertyLabelWidth class
		//============================================================================
		// 同じプロパティグループ内のラベル幅を揃える
		class ScopedPropertyLabelWidth {
		public:

			explicit ScopedPropertyLabelWidth(const char* id);
			~ScopedPropertyLabelWidth();

			ScopedPropertyLabelWidth(const ScopedPropertyLabelWidth&) = delete;
			ScopedPropertyLabelWidth& operator=(const ScopedPropertyLabelWidth&) = delete;
		};

		//============================================================================
		//	ScopedPropertyLabelContextMenu class
		//============================================================================

		// プロパティのラベルだけに右クリックメニューを設定する
		class ScopedPropertyLabelContextMenu {
		public:

			explicit ScopedPropertyLabelContextMenu(std::function<void()> callback);
			~ScopedPropertyLabelContextMenu();

			ScopedPropertyLabelContextMenu(const ScopedPropertyLabelContextMenu&) = delete;
			ScopedPropertyLabelContextMenu& operator=(const ScopedPropertyLabelContextMenu&) = delete;

		private:

			std::function<void()> callback_;
			const std::function<void()>* previous_ = nullptr;
		};

		// コラプシングヘッダーだけに適用する配色
		class ScopedHeaderColors {
		public:

			explicit ScopedHeaderColors(std::array<ImVec4, 3> colors);
			~ScopedHeaderColors();
			ScopedHeaderColors(const ScopedHeaderColors&) = delete;
			ScopedHeaderColors& operator=(const ScopedHeaderColors&) = delete;
		private:

			std::array<ImVec4, 3> colors_;
			const std::array<ImVec4, 3>* previous_;
		};

		// Inspector内の参照欄でProjectへの移動を受け付ける
		class ScopedAssetReveal {
		public:
			explicit ScopedAssetReveal(IEditorPanelHost* host);
			~ScopedAssetReveal();
			ScopedAssetReveal(const ScopedAssetReveal&) = delete;
			ScopedAssetReveal& operator=(const ScopedAssetReveal&) = delete;
		private:
			IEditorPanelHost* previous_;
		};

		//============================================================================
		//	public Methods
		//============================================================================

		MyGUI() = default;
		~MyGUI() = default;

		//============================================================================
		//	汎用表示
		//============================================================================
		// エンジンの表示スタイルでコラプシングヘッダーを表示する
		static bool CollapsingHeader(const char* label, bool stratOpen = true);
		// ポップアップ内で使用する文字入力とOK/Cancelを描画する
		static TextInputPopupResult InputTextPopupContent(const char* label, std::string& text, const char* errorText = nullptr);
		// 汎用プロパティ行
		static bool BeginPropertyRow(const char* label, const PropertyRowSetting& setting = PropertyRowSetting{});
		static void EndPropertyRow();
		// 項目間の余白を除いて有効幅を等分する
		static float CalcEqualItemWidth(uint32_t itemCount);

		//============================================================================
		//	数学関連
		//============================================================================
		// 表示
		// 読み取り専用の文字列を表示する
		static void Text(const char* text);
		static void Text(const char* label, const std::string& value);
		static void TextInt(const char* label, int32_t value);
		static void TextUInt(const char* label, uint32_t value);
		static void TextInt64(const char* label, int64_t value);
		static void TextUInt64(const char* label, uint64_t value);
		static void TextDouble(const char* label, double value, uint32_t precision = 3);
		static void TextBool(const char* label, bool value);
		static void TextFloat(const char* label, float value, uint32_t precision = 3);
		static void TextVector2(const char* label, const Vector2& value, uint32_t precision = 3);
		static void TextVector3(const char* label, const Vector3& value, uint32_t precision = 3);
		static void TextVector4(const char* label, const Vector4& value, uint32_t precision = 3);
		static void TextColor3(const char* label, const Color3& value, uint32_t precision = 3);
		static void TextColor4(const char* label, const Color4& value, uint32_t precision = 3);
		static void TextQuaternion(const char* label, const Quaternion& value, uint32_t precision = 3);
		static void TextMatrix4x4(const char* label, const Matrix4x4& value, uint32_t precision = 3);
		// ドラッグ編集
		static ValueEditResult DragFloat(const char* label, float& value, const FloatEditSetting& setting = FloatEditSetting{});
		static ValueEditResult DragInt(const char* label, int32_t& value, const IntEditSetting& setting = IntEditSetting{});
		static ValueEditResult DragVector2(const char* label, Vector2& value,
			const FloatEditSetting& setting = FloatEditSetting{}, PropertyRowButton* button = nullptr);
		static ValueEditResult DragVector3(const char* label, Vector3& value, const FloatEditSetting& setting = FloatEditSetting{});
		static ValueEditResult DragVector4(const char* label, Vector4& value, const FloatEditSetting& setting = FloatEditSetting{});
		static ValueEditResult DragQuaternion(const char* label, Quaternion& value, bool displayEuler = false, const FloatEditSetting& setting = FloatEditSetting{});
		// 色編集
		static ValueEditResult ColorEdit(
			const char* label, Color3& value,
			ImGuiColorEditFlags flags = ImGuiColorEditFlags_Float);
		static ValueEditResult ColorEdit(
			const char* label, Color4& value,
			ImGuiColorEditFlags flags = ImGuiColorEditFlags_Float);

		// Popup内に直接配置する色ピッカー
		static ValueEditResult ColorPicker(const char* id, Color4& value,
			ImGuiColorEditFlags flags = ImGuiColorEditFlags_Float);

		//============================================================================
		//	カーブ編集
		//============================================================================
		// 専用ツールで使うカーブエディタ本体
		static CurveEditResult CurveEditor(const char* id, std::span<CurveChannel> channels,
			CurveEditorState& state, const CurveEditSetting& setting = CurveEditSetting{});
		static CurveEditResult CurveEditor(const char* id, std::span<CurveChannelRef> channels,
			CurveEditorState& state, const CurveEditSetting& setting = CurveEditSetting{});
		static CurveEditResult CurveEditor(const char* id, CurveFloat& curve,
			CurveEditorState& state, const CurveEditSetting& setting = CurveEditSetting{});
		static CurveEditResult CurveEditor(const char* id, CurveVector3& curve,
			CurveEditorState& state, const CurveEditSetting& setting = CurveEditSetting{});
		static CurveEditResult CurveEditor(const char* id, CurveColor3& curve,
			CurveEditorState& state, const CurveEditSetting& setting = CurveEditSetting{});
		static CurveEditResult CurveEditor(const char* id, CurveColor4& curve,
			CurveEditorState& state, const CurveEditSetting& setting = CurveEditSetting{});
		static CurveEditResult CurveEditor(const char* id, CurveQuaternion& curve,
			CurveEditorState& state, const CurveEditSetting& setting = CurveEditSetting{});
		// 色カーブの時間範囲の色遷移を帯で表示する
		static void CurveColorGradientBar(std::span<const CurveChannel> channels,
			float timeMin, float timeMax, bool hasAlpha);

		//============================================================================
		//	ギズモ操作
		//============================================================================
		static GizmoEditResult Manipulate2D(const char* id, const GizmoViewContext& context, TransformComponent& transform);
		static GizmoEditResult Manipulate3D(const char* id, const GizmoViewContext& context, TransformComponent& transform);

		//============================================================================
		//	パラメータ変更
		//============================================================================
		// チェックボックス切り替え
		static ValueEditResult CheckboxField(const char* label, bool& value, const PropertyRowSetting& setting = {});
		static bool Checkbox(const char* label, bool& value, const PropertyRowSetting& setting = PropertyRowSetting{});
		static bool SmallCheckbox(const char* id, bool& value);
		// 入力
		static ValueEditResult InputText(const char* label, std::string& text, const TextEditSetting& setting = TextEditSetting{});
		// std::stringのコンボボックス
		static ValueEditResult StringCombo(const char* label, std::string& currentValue,
			std::span<const std::string> items, const char* emptyPreview = "<None>",
			bool allowEmptySelection = false, const ComboEditSetting& setting = ComboEditSetting{});
		// enumのコンボボックス
		template <typename T>
		static ValueEditResult EnumCombo(const char* label, T& currentValue,
			const ComboEditSetting& setting = ComboEditSetting{}, std::span<const ImGuiUtility::EnumOptionState> options = {});

		//============================================================================
		//	アセット参照
		//============================================================================
		// アセットID編集フィールドを描画する
		static ValueEditResult AssetReferenceField(const char* label, AssetID& value, const AssetDatabase* assetDatabase,
			const std::initializer_list<AssetType>& acceptedTypes = {}, const AssetEditSetting& setting = AssetEditSetting{});
		// HierarchyのEntity UUID編集フィールドを描画する
		static ValueEditResult EntityReferenceField(const char* label, UUID& value, ECSWorld* world,
			const EntityEditSetting& setting = EntityEditSetting{});
		// オブジェクトと指定した種類のアセットを同じ欄で受け付ける
		static ValueEditResult ObjectOrAssetReferenceField(const char* label, UUID& object, AssetID& asset,
			ECSWorld* world, const AssetDatabase* database, const std::initializer_list<AssetType>& acceptedTypes,
			const EntityEditSetting& setting = {}, const std::function<const char*(AssetID)>& validateAsset = {});
	};

	//============================================================================
	//	MyGUI templateMethos
	//============================================================================
	template <typename T>
	inline ValueEditResult MyGUI::EnumCombo(const char* label, T& currentValue,
		const ComboEditSetting& setting, std::span<const ImGuiUtility::EnumOptionState> options) {

		ValueEditResult result{};

		if (!BeginPropertyRow(label, setting.propertyRow)) {
			return result;
		}

		const float width = ImGui::GetContentRegionAvail().x - setting.reserveRightWidth;
		ImGui::SetNextItemWidth(width <= 1.0f ? 1.0f : width);
		result.valueChanged = Engine::ImGuiUtility::EnumCombo<T>("##Value", &currentValue, options);
		result.anyItemActive = ImGui::IsItemActive();
		result.editFinished = result.valueChanged || ImGui::IsItemDeactivatedAfterEdit();

		EndPropertyRow();
		return result;
	}
} // Engine
