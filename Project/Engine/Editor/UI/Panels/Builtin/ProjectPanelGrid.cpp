#include "ProjectPanel.h"
#include "ProjectAssetPreview.h"

//============================================================================
//	include
//============================================================================
#include "ProjectPanelUI.h"
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Editor/Core/EditorContext.h>
#include <Engine/Editor/Core/EditorState.h>
#include <Engine/Editor/Utility/EditorTextureHelper.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

	// 未準備の画像は枠だけ表示する
	bool DrawProjectIconButton(const char* id, ImTextureID texture, float size, const ImVec2& uv0, const ImVec2& uv1) {

		if (texture == ImTextureID{}) {

			const ImVec2 padding = ImGui::GetStyle().FramePadding;
			return ImGui::Button(id, ImVec2(size + padding.x * 2.0f, size + padding.y * 2.0f));
		}
		return ImGui::ImageButton(id, texture, ImVec2(size, size), uv0, uv1, Engine::EditorPalette::Get("Panels.Project.iconBackground"));
	}

	// 透過テクスチャの背景へチェッカーを描画する
	void DrawTextureCheckerboard(ImDrawList* drawList, const ImVec2& min, const ImVec2& max) {

		constexpr float kCellSize = 8.0f;
		const ImU32 colors[2]{
			Engine::EditorPalette::U32("Panels.Checker.Dark"),
			Engine::EditorPalette::U32("Panels.Checker.Light"),
		};
		uint32_t row = 0;
		for (float y = min.y; y < max.y; y += kCellSize, ++row) {

			uint32_t column = 0;
			for (float x = min.x; x < max.x; x += kCellSize, ++column) {

				drawList->AddRectFilled(ImVec2(x, y),
					ImVec2((std::min)(x + kCellSize, max.x), (std::min)(y + kCellSize, max.y)), colors[(row + column) & 1]);
			}
		}
	}

	// アイテムの幅に基づいて利用可能な幅に収まる列数を計算する
	int32_t CalcGridColumnCount(float availableWidth, float itemWidth) {
		if (itemWidth <= 0.0f) {
			return 1;
		}
		return (std::max)(1, static_cast<int32_t>(availableWidth / itemWidth));
	}

	// 長い名前を2行へ収める
	std::string BuildTwoLineLabel(const char* text, float width) {

		ImFont* font = ImGui::GetFont();
		const float fontSize = ImGui::GetFontSize();
		const char* textEnd = text + std::strlen(text);

		// 1行に収まる名前はそのまま返す
		const char* line1End = font->CalcWordWrapPosition(fontSize, text, textEnd, width);
		if (line1End >= textEnd) {
			return std::string(text, textEnd);
		}

		// 折り返し位置の空白を飛ばす
		const char* line2Begin = line1End;
		while (line2Begin < textEnd && *line2Begin == ' ') {
			++line2Begin;
		}
		std::string display(text, line1End);
		display.push_back('\n');

		const char* line2End = font->CalcWordWrapPosition(fontSize, line2Begin, textEnd, width);
		if (line2End >= textEnd) {
			display.append(line2Begin, textEnd);
			return display;
		}

		// 2行を超える部分を省略する
		const float ellipsisWidth = ImGui::CalcTextSize("...").x;
		const float trimWidth = (std::max)(1.0f, width - ellipsisWidth);
		const char* fit = font->CalcWordWrapPosition(fontSize, line2Begin, textEnd, trimWidth);
		display.append(line2Begin, fit);
		display.append("...");
		return display;
	}

	// 名前をアイコンの中央へ揃える
	void DrawCenteredItemLabel(const char* text, float width) {

		// 3行以上にならないよう2行へ省略してから描画する
		const std::string display = BuildTwoLineLabel(text, width);

		const float startX = ImGui::GetCursorPosX();
		// 現在のフォントスケール下での折り返し後サイズを測る
		const ImVec2 textSize = ImGui::CalcTextSize(display.c_str(), nullptr, false, width);
		// 収まる名前だけ中央へ寄せる
		const float offsetX = (width - textSize.x) * 0.5f;
		if (offsetX > 0.0f) {
			ImGui::SetCursorPosX(startX + offsetX);
		}
		ImGui::PushTextWrapPos(startX + width);
		ImGui::TextWrapped("%s", display.c_str());
		ImGui::PopTextWrapPos();
	}

	// Project内のファイル/フォルダ移動用ドラッグソースを描画する
	void DrawProjectFileMoveSource(const std::string& virtualPath, bool isDirectory, const char* displayName) {

		if (!ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
			return;
		}

		Engine::EditorAssetDragDropPayload payload{};
		payload.assetType = Engine::AssetType::Unknown;
		payload.isDirectory = isDirectory ? 1 : 0;
		strncpy_s(payload.assetPath, virtualPath.c_str(), sizeof(payload.assetPath) - 1);

		ImGui::SetDragDropPayload(Engine::IEditorPanel::kProjectAssetDragDropPayloadType, &payload, sizeof(payload));
		ImGui::TextUnformatted(displayName);
		ImGui::TextDisabled("%s", virtualPath.c_str());
		ImGui::EndDragDropSource();
	}
}

using namespace Engine::ProjectPanelUI;

void Engine::ProjectPanel::CollectGridItems(const ProjectDirectoryNode& node, bool search) {

	for (const auto& child : node.GetChildren()) {

		if (!search || fileSearchFilter_.Matches(child.name)) gridFolders_.emplace_back(&child);
		if (search) CollectGridItems(child, true);
	}
	for (const auto& asset : node.assets) {

		if (!search || fileSearchFilter_.Matches(asset.displayName)) gridAssets_.emplace_back(&asset);
	}
}

void Engine::ProjectPanel::DrawGrid(
	const EditorPanelContext& context, AssetDatabase& database, const ProjectDirectoryNode& node) {

	const bool search = fileSearchFilter_.IsActive();
	if (gridDirectory_ != &node || gridFilter_ != fileSearchFilter_.GetText()) {

		gridFolders_.clear();
		gridAssets_.clear();
		CollectGridItems(node, search);
		gridFilter_ = fileSearchFilter_.GetText();
		gridDirectory_ = &node;
	}

	const int folderCount = static_cast<int>(gridFolders_.size());
	const int count = folderCount + static_cast<int>(gridAssets_.size());
	if (count == 0) {

		if (search) ImGui::TextDisabled("No matching files");
		return;
	}

	constexpr float kIconSize = 64.0f;
	const int columns = CalcGridColumnCount(ImGui::GetContentRegionAvail().x, kIconSize + 8.0f);
	if (!ImGui::BeginTable(search ? "##ProjectSearchGrid" : "##ProjectGrid", columns, ImGuiTableFlags_SizingFixedFit)) return;

	const auto& style = ImGui::GetStyle();
	const int rows = (count + columns - 1) / columns;
	// 長い名前でもスクロール位置がずれないように2行分の高さを確保する
	const float rowHeight = std::ceil(kIconSize + 2.0f * (style.FramePadding.y + style.CellPadding.y) +
		style.ItemSpacing.y + 2.0f * std::ceil(ImGui::GetTextLineHeight() * 0.8f));
	ImGuiListClipper clipper;
	clipper.Begin(rows, rowHeight);
	// ドラッグ元や表示中のメニューのIDを維持する
	if (ImGui::GetDragDropPayload() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
		clipper.IncludeItemsByIndex(0, rows);
	}
	if (scrollToAsset_) {

		const auto it = std::find_if(gridAssets_.begin(), gridAssets_.end(),
			[&](const ProjectAssetEntry* asset) { return asset->assetID == scrollToAsset_; });
		if (it != gridAssets_.end()) {
			clipper.IncludeItemByIndex((folderCount + static_cast<int>(it - gridAssets_.begin())) / columns);
		} else {
			scrollToAsset_ = {};
		}
	}
	while (clipper.Step()) {
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {

			ImGui::TableNextRow(ImGuiTableRowFlags_None, rowHeight);
			const int end = (std::min)(count, (row + 1) * columns);
			for (int index = row * columns; index < end; ++index) {

				ImGui::TableNextColumn();
				if (index < folderCount) {
					DrawFolderGridItem(context, database, *gridFolders_[index], kIconSize);
				} else {
					DrawAssetGridItem(context, database, *gridAssets_[index - folderCount], kIconSize);
				}
			}
		}
	}
	ImGui::EndTable();
}

void Engine::ProjectPanel::DrawFolderGridItem(
	[[maybe_unused]] const EditorPanelContext& context, AssetDatabase& database, const ProjectDirectoryNode& node, float iconSize) {

	// フォルダへ移動する、検索中なら検索を解除して通常のフォルダ表示へ戻す
	auto navigate = [&]() {
		selectedDirectory_ = node.virtualPath;
		selectedAsset_ = {};
		fileSearchFilter_.Clear();
	};

	ImGui::PushID(node.virtualPath.c_str());
	ImGui::BeginGroup();

	const bool empty = node.assets.empty() && node.GetChildren().empty();
	if (DrawProjectIconButton("##FolderButton", thumbnailCache_.GetFolderIconTextureID(empty), iconSize,
			ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f))) {

		// Project内のフォルダ移動ではInspectorの選択状態を変更しない
		navigate();
	}
	if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
		// ダブルクリックでもInspectorの選択状態は維持する
		navigate();
	}
	DrawProjectFileMoveSource(node.virtualPath, true, node.name.c_str());

	ImGui::SetWindowFontScale(0.8f);
	DrawCenteredItemLabel(node.name.c_str(), iconSize + ImGui::GetStyle().FramePadding.x * 2.0f);
	ImGui::SetWindowFontScale(1.0f);

	ImGui::EndGroup();
	// アイコンと名前をまとめてHover判定する
	if (ImGui::BeginItemTooltip()) {
		ImGui::TextUnformatted(node.virtualPath.c_str());
		ImGui::EndTooltip();
	}
	DrawProjectItemMoveDropTarget(database, node.virtualPath);
	DrawPrefabCreateDropTarget(node.virtualPath);
	DrawFolderContextMenu(context, database, node);
	ImGui::PopID();
}

ImTextureID Engine::ProjectPanel::ResolveAssetIconTextureID(const EditorPanelContext& context, const ProjectAssetEntry& asset, ImVec2& outUV0, ImVec2& outUV1) {

	outUV0 = ImVec2(0.0f, 0.0f);
	outUV1 = ImVec2(1.0f, 1.0f);

	ImTextureID textureID{};
	if (context.assetPreviews && (asset.type == AssetType::Mesh || asset.type == AssetType::Material)) {
		if (context.assetPreviews->TryGetImage(asset.assetID, textureID, outUV0, outUV1)) return textureID;
		if (asset.type == AssetType::Material) return {};
	}
	if (const AssetActionDescriptor* action = assetActionRegistry_.Find(asset.type)) {
		if (action->iconResolver) textureID = action->iconResolver(thumbnailCache_, asset);
	}
	if (textureID == ImTextureID{}) textureID = ResolveDefaultAssetIcon(thumbnailCache_, asset);
	return textureID;
}

void Engine::ProjectPanel::DrawAssetDragDropSource(const ProjectAssetEntry& asset, ImGuiDragDropFlags flags) {

	if (const AssetActionDescriptor* action = assetActionRegistry_.Find(asset.type)) {
		if (action->onDragSource) {

			action->onDragSource(asset, flags);
			return;
		}
	}
	DrawDefaultAssetDragDropSource(asset, flags);
}

void Engine::ProjectPanel::DrawAssetGridItem(
	const EditorPanelContext& context, AssetDatabase& database, const ProjectAssetEntry& asset, float iconSize) {

	ImGui::PushID(asset.assetPath.c_str());
	ImGui::BeginGroup();

	ImVec2 uv0(0.0f, 0.0f);
	ImVec2 uv1(1.0f, 1.0f);
	// 画面外の画像は読込を要求しない
	const bool visible = ImGui::IsRectVisible(ImVec2(iconSize, iconSize));
	if (visible && context.assetPreviews && (asset.type == AssetType::Mesh || asset.type == AssetType::Material)) {
		context.assetPreviews->Request(asset.assetID);
	}
	ImTextureID textureID = visible ? ResolveAssetIconTextureID(context, asset, uv0, uv1) : ImTextureID{};

	bool clicked = false;
	Vector2 textureSize{};
	if (textureID != ImTextureID{} && asset.type == AssetType::Texture &&
		thumbnailCache_.TryGetAssetTextureSize(asset.assetPath, textureSize)) {

		const ImVec2 buttonMin = ImGui::GetCursorScreenPos();
		const ImVec2 buttonMax(buttonMin.x + iconSize, buttonMin.y + iconSize);
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(buttonMin, buttonMax, ImGui::GetColorU32(ImGuiCol_FrameBg));

		const float aspect = textureSize.x / textureSize.y;
		ImVec2 imageSize(iconSize, iconSize);
		if (1.0f < aspect) {
			imageSize.y = iconSize / aspect;
		} else {
			imageSize.x = iconSize * aspect;
		}
		const ImVec2 imageMin(buttonMin.x + (iconSize - imageSize.x) * 0.5f, buttonMin.y + (iconSize - imageSize.y) * 0.5f);
		const ImVec2 imageMax(imageMin.x + imageSize.x, imageMin.y + imageSize.y);
		DrawTextureCheckerboard(drawList, imageMin, imageMax);

		const ImGuiPlatformIO& platformIO = ImGui::GetPlatformIO();
		const bool nearest = thumbnailCache_.UsesNearestSampling(asset.assetPath);
		const ImDrawCallback setSampler =
			nearest ? platformIO.DrawCallback_SetSamplerNearest : platformIO.DrawCallback_SetSamplerLinear;
		if (setSampler) {
			drawList->AddCallback(setSampler);
		}
		drawList->AddImage(textureID, imageMin, imageMax, uv0, uv1);
		if (setSampler && platformIO.DrawCallback_SetSamplerLinear) {
			drawList->AddCallback(platformIO.DrawCallback_SetSamplerLinear);
		}
		drawList->AddRect(buttonMin, buttonMax, ImGui::GetColorU32(ImGuiCol_Border));
		clicked = ImGui::InvisibleButton("##AssetButton", ImVec2(iconSize, iconSize));
	} else {

		std::string label = "##AssetButton";
		if (textureID == ImTextureID{} && asset.type == AssetType::Material && context.assetPreviews) {
			label = std::string(context.assetPreviews->GetFallbackLabel(asset.assetID)) + "###AssetButton";
		}
		clicked = DrawProjectIconButton(label.c_str(), textureID, iconSize, uv0, uv1);
	}
	const ImVec2 iconMin = ImGui::GetItemRectMin();
	const ImVec2 iconMax = ImGui::GetItemRectMax();
	if (clicked) {

		// 単クリックでProjectの選択を変える
		selectedAsset_ = asset.assetID;
	}
	if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
		// ダブルクリックでInspectorへ表示する
		selectedAsset_ = asset.assetID;
		context.editorState->SelectAsset(asset.assetID);
		HandleAssetDoubleClick(context, asset);
	}

	DrawAssetDragDropSource(asset);

	ImGui::SetWindowFontScale(0.8f);
	DrawCenteredItemLabel(asset.displayName.c_str(), iconSize + ImGui::GetStyle().FramePadding.x * 2.0f);
	ImGui::SetWindowFontScale(1.0f);
	DrawAssetDragDropSource(asset, ImGuiDragDropFlags_SourceAllowNullID);

	ImGui::EndGroup();
	if (selectedAsset_ == asset.assetID) {
		ImGui::GetWindowDrawList()->AddRect(iconMin, iconMax, ImGui::GetColorU32(ImGuiCol_HeaderActive));
	}
	if (scrollToAsset_ == asset.assetID) {
		ImGui::SetScrollHereY();
		scrollToAsset_ = {};
	}
	// アイコンと名前をまとめてHover判定する
	if (ImGui::BeginItemTooltip()) {
		const AssetActionDescriptor* action = assetActionRegistry_.Find(asset.type);
		const char* typeName = action ? action->displayName.c_str() : EnumAdapter<AssetType>::ToString(asset.type);
		ImGui::Text("Path: %s", asset.assetPath.c_str());
		ImGui::Text("Type: %s", typeName);
		ImGui::Text("ID:   %s", Engine::ToString(asset.assetID).c_str());
		ImGui::EndTooltip();
	}
	DrawPrefabCreateDropTarget(selectedDirectory_);
	DrawAssetContextMenu(context, database, asset);
	ImGui::PopID();
}
