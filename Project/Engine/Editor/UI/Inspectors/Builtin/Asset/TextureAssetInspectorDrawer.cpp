#include "TextureAssetInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/EditorPalette.h>
#include <Engine/Editor/UI/Panels/Core/EditorPanelContext.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Core/RenderingCore.h>
#include <Engine/Core/Rendering/Textures/TextureUploadService.h>
#include <Engine/Core/Rendering/Textures/GPUTextureResource.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

// c++
#include <algorithm>
#include <filesystem>
#include <format>
#include <string>

//============================================================================
//	TextureAssetInspectorDrawer internal
//============================================================================
namespace {

	constexpr float kPreviewSize = 256.0f;
	constexpr float kCheckerSize = 12.0f;

	// アセットパスの命名から用途ラベルを推測する
	const char* GuessTextureUsageLabel(const std::string& assetPath) {

		std::string lower = assetPath;
		for (char& ch : lower) {
			if (ch >= 'A' && ch <= 'Z') {
				ch = static_cast<char>(ch + ('a' - 'A'));
			}
		}
		auto has = [&](const char* token) {

			return lower.find(token) != std::string::npos;
		};

		if (has("normal") || has("ddn") || has("_nrm") || has("_norm")) {
			return "Normal Map";
		}
		if (has("basecolor") || has("base_color") || has("albedo") ||
			has("diff") || has("_col") || has("_alb") || has("_bc")) {
			return "Base Color";
		}
		if (has("metal") || has("rough") || has("_mr") ||
			has("_orm") || has("_arm")) {
			return "Metallic / Roughness";
		}
		if (has("specular") || has("_spec") || has("_spc")) {
			return "Specular";
		}
		if (has("emiss") || has("emit")) {
			return "Emission";
		}
		if (has("occlusion") || has("ambientocclusion") ||
			has("_ao") || has("_occ")) {
			return "Occlusion (AO)";
		}
		if (has("height") || has("displace") || has("_disp") || has("_hgt")) {
			return "Height / Displacement";
		}
		return "Unknown";
	}

	// プレビュー背景へチェッカーを描画する
	void DrawCheckerboard(ImDrawList* drawList,
		const ImVec2& min, const ImVec2& max) {

		const ImU32 colors[2]{
			Engine::EditorPalette::U32("Panels.Checker.Dark"),
			Engine::EditorPalette::U32("Panels.Checker.Light"),
		};
		uint32_t row = 0;
		for (float y = min.y; y < max.y; y += kCheckerSize, ++row) {

			uint32_t column = 0;
			for (float x = min.x; x < max.x; x += kCheckerSize, ++column) {

				drawList->AddRectFilled(
					ImVec2(x, y),
					ImVec2((std::min)(x + kCheckerSize, max.x),
						(std::min)(y + kCheckerSize, max.y)),
					colors[(row + column) & 1]);
			}
		}
	}
}

//============================================================================
//	TextureAssetInspectorDrawer classMethods
//============================================================================
void Engine::TextureAssetInspectorDrawer::Draw(
	const EditorPanelContext& context, const AssetMeta& meta) {

	SyncSelection(meta);
	DrawPreview(context, meta);
	ImGui::Spacing();
	DrawImportSettings(context, meta);
}

bool Engine::TextureAssetInspectorDrawer::ApplySettings(
	const EditorPanelContext& context, const AssetMeta& meta) {

	AssetDatabase* database = context.editorContext ? context.editorContext->assetDatabase : nullptr;
	const AssetID id = meta.guid;
	if (!database || !database->UpdateImporterSettings(
		id, ToJson(draftSettings_), kTextureImporterVersion)) {

		statusMessage_ = "Could not apply the settings.";
		return false;
	}
	const std::filesystem::path fullPath = database->ResolveFullPath(id);
	context.graphicsCore->GetTextureUploadService().RequestReloadByFile(
		fullPath, &draftSettings_);
	savedSettings_ = draftSettings_;
	statusMessage_ = "Applied";
	return true;
}

bool Engine::TextureAssetInspectorDrawer::ApplyPendingChanges(
	const EditorPanelContext& context) {

	AssetDatabase* database = context.editorContext ? context.editorContext->assetDatabase : nullptr;
	const AssetMeta* meta = database ? database->Find(selectedAsset_) : nullptr;
	return meta && ApplySettings(context, *meta);
}

void Engine::TextureAssetInspectorDrawer::DiscardPendingChanges() {

	draftSettings_ = savedSettings_;
	statusMessage_.clear();
}

void Engine::TextureAssetInspectorDrawer::SyncSelection(const AssetMeta& meta) {

	if (selectedAsset_ == meta.guid) {
		return;
	}
	selectedAsset_ = meta.guid;
	savedSettings_ = ParseTextureImportSettings(meta.importerSettings);
	draftSettings_ = savedSettings_;
	statusMessage_.clear();
}

void Engine::TextureAssetInspectorDrawer::DrawImportSettings(
	const EditorPanelContext& context, const AssetMeta& meta) {

	ImGui::SeparatorText("Import Settings");
	MyGUI::ScopedPropertyLabelWidth labelWidth("TextureImportSettings");
	const TextureImportPreset previousPreset = draftSettings_.preset;
	if (MyGUI::EnumCombo("Preset", draftSettings_.preset).valueChanged &&
		previousPreset != draftSettings_.preset) {

		draftSettings_ = MakeTextureImportSettings(draftSettings_.preset);
	}
	MyGUI::EnumCombo("Color Space", draftSettings_.colorSpace);
	MyGUI::EnumCombo("Filter", draftSettings_.filter);
	MyGUI::EnumCombo("Address U", draftSettings_.addressU);
	MyGUI::EnumCombo("Address V", draftSettings_.addressV);
	MyGUI::Checkbox("Generate Mipmaps", draftSettings_.generateMipmaps);

	int32_t maxAnisotropy = static_cast<int32_t>(draftSettings_.maxAnisotropy);
	ImGui::BeginDisabled(draftSettings_.filter != TextureFilterMode::Anisotropic);
	if (MyGUI::DragInt("Max Anisotropy", maxAnisotropy,
		{ .dragSpeed = 1.0f,.minValue = 1,.maxValue = 16 }).valueChanged) {

		draftSettings_.maxAnisotropy = static_cast<uint32_t>((std::clamp)(
			maxAnisotropy, 1, 16));
	}
	ImGui::EndDisabled();
	MyGUI::EnumCombo("Normal Map Convention", draftSettings_.normalConvention);
	MyGUI::Checkbox("Alpha Color Bleed", draftSettings_.alphaColorBleed);

	const bool dirty = draftSettings_ != savedSettings_;
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const float width = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;
	ImGui::BeginDisabled(!dirty);
	if (ImGui::Button("Apply", ImVec2(width, 0.0f))) {

		ApplySettings(context, meta);
	}
	ImGui::SameLine();
	if (ImGui::Button("Revert", ImVec2(width, 0.0f))) {

		draftSettings_ = savedSettings_;
		statusMessage_.clear();
	}
	ImGui::EndDisabled();
	if (!statusMessage_.empty()) {
		MyGUI::Text("Status", statusMessage_);
	}
}

void Engine::TextureAssetInspectorDrawer::DrawPreview(
	const EditorPanelContext& context, const AssetMeta& meta) {

	{
		MyGUI::ScopedPropertyLabelWidth labelWidth("TexturePreviewSettings");
		MyGUI::EnumCombo("Preview Color Space", previewColorSpace_);
		MyGUI::EnumCombo("Preview Channel", previewChannel_);
	}

	TextureUploadService& textureService =
		context.graphicsCore->GetTextureUploadService();
	const std::string previewKey = std::format(
		"gui:texture:preview:{}:{}:{}", ToString(meta.guid),
		static_cast<uint32_t>(previewColorSpace_),
		static_cast<uint32_t>(previewChannel_));
	if (textureService.GetState(previewKey) == TextureRequestState::None) {

		TextureFileRequestDesc desc{};
		desc.key = previewKey;
		desc.assetPath = meta.assetPath;
		desc.importSettings = savedSettings_;
		desc.requestedColorSpace = previewColorSpace_;
		desc.overrideImportColorSpace = true;
		desc.previewChannel = previewChannel_;
		textureService.RequestTextureFile(desc);
	}
	const GPUTextureResource* texture = textureService.GetTexture(previewKey);
	if (!texture || !texture->valid || !texture->resource) {

		ImGui::Dummy(ImVec2(kPreviewSize, kPreviewSize));
		Engine::MyGUI::Text("Loading preview...");
		return;
	}

	const D3D12_RESOURCE_DESC resourceDesc = texture->resource->GetDesc();
	const float aspect = static_cast<float>(resourceDesc.Width) /
		static_cast<float>((std::max)(1u, resourceDesc.Height));
	ImVec2 imageSize(kPreviewSize, kPreviewSize);
	if (1.0f < aspect) {
		imageSize.y = kPreviewSize / aspect;
	} else {
		imageSize.x = kPreviewSize * aspect;
	}

	const ImVec2 regionMin = ImGui::GetCursorScreenPos();
	const ImVec2 imageMin(
		regionMin.x + (kPreviewSize - imageSize.x) * 0.5f,
		regionMin.y + (kPreviewSize - imageSize.y) * 0.5f);
	const ImVec2 imageMax(imageMin.x + imageSize.x, imageMin.y + imageSize.y);
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	DrawCheckerboard(drawList, imageMin, imageMax);

	const ImGuiPlatformIO& platformIO = ImGui::GetPlatformIO();
	const bool nearest = savedSettings_.filter == TextureFilterMode::Point;
	const ImDrawCallback setSampler = nearest ?
		platformIO.DrawCallback_SetSamplerNearest :
		platformIO.DrawCallback_SetSamplerLinear;
	if (setSampler) {
		drawList->AddCallback(setSampler);
	}
	drawList->AddImage(static_cast<ImTextureID>(texture->gpuHandle.ptr),
		imageMin, imageMax);
	if (setSampler && platformIO.DrawCallback_SetSamplerLinear) {
		drawList->AddCallback(platformIO.DrawCallback_SetSamplerLinear);
	}
	ImGui::Dummy(ImVec2(kPreviewSize, kPreviewSize));
	ImGui::Separator();

	const std::string_view formatName = EnumAdapter<DXGI_FORMAT>::ToStringView(
		resourceDesc.Format);
	if (!formatName.empty()) {
		MyGUI::Text("Format", std::string(formatName));
	} else {
		MyGUI::Text("Format", std::format("DXGI_FORMAT({})", static_cast<uint32_t>(resourceDesc.Format)));
	}
	MyGUI::Text("Size", std::format("{} x {}", resourceDesc.Width, resourceDesc.Height));
	MyGUI::TextUInt("Mip Count", resourceDesc.MipLevels);
	MyGUI::Text("Detected Usage", GuessTextureUsageLabel(meta.assetPath));
}
