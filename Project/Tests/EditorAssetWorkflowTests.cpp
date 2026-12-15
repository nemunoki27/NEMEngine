#include "EditorAssetWorkflowTests.h"
#include "TestFixtures.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/Assets/Project/ProjectAssetDocumentFactory.h>
#include <Engine/Editor/Core/EditorViewportSizing.h>
#include <Engine/Editor/Assets/Project/ProjectAssetFileUtility.h>
#include <Engine/Editor/Assets/Project/ProjectAssetOperations.h>
#include <Engine/Editor/Assets/Project/ProjectAssetPath.h>
#include <Engine/Editor/Utility/EditorManualNavigation.h>
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <Engine/Core/Animation/Clips/AnimationClipAsset.h>
#include <Engine/Editor/Assets/Project/EditorSceneDefaults.h>
#include <Engine/Editor/Assets/Preview/ModelPreviewUtility.h>
#include <Engine/Core/Rendering/Meshes/GPUResource/MeshResourceTypes.h>
#include <Engine/Core/Rendering/Renderer/Backends/Builtin/Mesh/MeshDrawPathCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/UI/Common/TextSearchFilter.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Rendering/Textures/TextureDecoder.h>
#include <Engine/Core/World/Scene/Serialization/SceneDocument.h>
#include <Engine/Core/Runtime/Paths/RuntimePaths.h>
#include <Engine/Core/Foundation/Utility/ScopedCleanup.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonFile.h>
#include <Engine/Core/Rendering/RenderFeatures/RenderPassesAsset.h>
#include <Engine/Core/World/Scene/Serialization/SceneAssetStorage.h>
#include <Engine/Core/Rendering/Renderer/Views/RenderViewResolver.h>
#include <Engine/Core/Platform/Input/InputViewMapping.h>

// c++
#include <cmath>
#include <cstring>
#include <fstream>
// imgui
#include <imgui_internal.h>

namespace {

	bool CheckProjectFileQueue() {

		using namespace Engine;
		NEMTests::TestDirectory fixture("ProjectFileQueue", RuntimePaths::GetGameAssetsRoot());
		const auto root = fixture.GetPath();
		std::filesystem::create_directories(root / "Source/Empty");
		std::filesystem::create_directory(root / "Target");
		std::ofstream(root / "Source/Note.txt") << "test";
		AssetDatabase database;
		database.Init();
		const std::string source = RuntimePaths::ToAssetPath(root / "Source");
		const std::string target = RuntimePaths::ToAssetPath(root / "Target");
		const std::string original = source + "/Note.txt";
		const AssetID id = database.ImportOrGet(original, AssetType::Text);
		ProjectAssetIndex browser;
		if (!id || !browser.Rebuild(database, ProjectAssetSource::Game)) return false;
		uint64_t revision = database.GetStructureRevision();
		const auto storage = std::make_shared<SceneAssetStorage>();
		ProjectFileQueue jobs;
		const auto finish = [&] {
			jobs.Wait(database, storage);
			return jobs.GetCompletion().result.success && jobs.ApplyChanges(browser, database, revision);
		};
		if (!jobs.Submit({ProjectFileAction::Duplicate, ProjectAssetSource::Game, source, {}, {}}, "project.primary") ||
			!finish()) return false;
		const auto copyRoot = jobs.GetCompletion().result.assetPath;
		const auto* copied = browser.FindAssetByPath(copyRoot + "/Note.txt");
		if (!copied || copied->assetID == id || !browser.FindDirectory(copyRoot + "/Empty")) return false;
		if (!jobs.Submit({ProjectFileAction::Move, ProjectAssetSource::Game, source, {}, target}, "project.primary")) return false;
		jobs.Update(database, storage, true);
		// 操作中に索引が更新されてもファイル操作を二重実行しない
		database.NotifyContentChanged(id);
		if (!finish()) return false;
		const auto movedRoot = jobs.GetCompletion().result.assetPath;
		const auto* moved = browser.FindAssetByPath(movedRoot + "/Note.txt");
		if (!moved || moved->assetID != id || browser.FindDirectory(source) ||
			!browser.FindDirectory(movedRoot + "/Empty") || !PublishedAssetChanges::Matches(database, root / "Source/Note.txt")) {
			return false;
		}
		if (!jobs.Submit({ProjectFileAction::Delete, ProjectAssetSource::Game, movedRoot, {}, {}}, "project.primary") ||
			!finish() || browser.FindDirectory(movedRoot) || database.Find(id)) return false;
		return browser.FindAssetByPath(copyRoot + "/Note.txt") != nullptr;
	}

	bool CheckRenderPassesTemplate() {

		using namespace Engine;
		NEMTests::TestDirectory fixture("RenderPassesTemplate", RuntimePaths::GetGameAssetsRoot());
		const auto folder = RuntimePaths::ToAssetPath(fixture.GetPath());
		const auto templatePath = RuntimePaths::GetEngineAssetsRoot() / "Rendering/Builtin/PostProcess/default.renderpasses.json";
		RenderPassesAsset source, first, second;
		const auto firstFile = ProjectAssetFileUtility::Create(ProjectAssetSource::Game, folder, ProjectAssetFileKind::RenderPasses, "First");
		const auto secondFile = ProjectAssetFileUtility::Create(ProjectAssetSource::Game, folder, ProjectAssetFileKind::RenderPasses, "Second");
		if (!firstFile.success || !secondFile.success || !FromJson(JsonFile::Load(templatePath, false), source) ||
			!FromJson(JsonFile::Load(firstFile.fullPath, false), first) || !FromJson(JsonFile::Load(secondFile.fullPath, false), second) ||
			source.passes.empty() || first.passes.size() != source.passes.size() || second.passes.size() != source.passes.size() ||
			first.name != "First" || second.name != "Second" || first.gameView != source.gameView ||
			first.sceneView != source.sceneView || first.hierarchy.size() != source.hierarchy.size()) return false;
		for (size_t i = 0; i < source.passes.size(); ++i) {
			if (first.passes[i].name != source.passes[i].name || first.passes[i].type != source.passes[i].type ||
				first.passes[i].id == source.passes[i].id || first.passes[i].id == second.passes[i].id) return false;
		}
		AssetDatabase database;
		database.Init();
		const AssetID engineDefault = database.ImportOrGet(RuntimePaths::ToAssetPath(templatePath), AssetType::RenderPasses);
		if (engineDefault != BuiltinAssets::RenderPasses::Default) return false;
		if (RuntimePaths::IsInstalledEngine() && (ProjectAssetIndex::CanBrowseSource(ProjectAssetSource::Engine) ||
			ProjectAssetIndex::ResolveAssetSource(database, engineDefault) || RuntimePaths::CanWritePath(templatePath))) return false;
		const AssetID a = database.ImportOrGet(firstFile.assetPath, AssetType::RenderPasses);
		const AssetID b = database.ImportOrGet(secondFile.assetPath, AssetType::RenderPasses);
		return a && b && a != b && a != BuiltinAssets::RenderPasses::Default && b != BuiltinAssets::RenderPasses::Default;
	}

	// 作成した文書とmetaを揃え、同名の内容を上書きしない
	bool CheckToolAssetCreation() {

		using namespace Engine;
		NEMTests::TestDirectory directory("ToolAssetCreation", RuntimePaths::GetGameAssetsRoot());
		AssetDatabase database;
		database.Init();
		const std::string virtualDirectory = RuntimePaths::ToAssetPath(directory.GetPath());
		std::string diagnostic;
		const AssetID clipID = ProjectAssetFileUtility::CreateRegisteredAsset(database, virtualDirectory,
			ProjectAssetFileKind::AnimationClip, "Motion", diagnostic);
		AnimationClipAsset clip;
		if (!clipID || !LoadAnimationClipAsset(database.ResolveFullPath(clipID), clip) || clip.name != "Motion") return false;
		if (ProjectAssetFileUtility::CreateRegisteredAsset(database, virtualDirectory,
			ProjectAssetFileKind::AnimationClip, "Motion", diagnostic) || diagnostic.empty()) return false;
		if (ProjectAssetFileUtility::CreateRegisteredAsset(database, virtualDirectory,
			ProjectAssetFileKind::AnimationClip, "../Invalid", diagnostic)) return false;
		std::ofstream(directory.GetPath() / "Orphan.animclip.json.meta") << "{}";
		if (ProjectAssetFileUtility::CreateRegisteredAsset(database, virtualDirectory,
			ProjectAssetFileKind::AnimationClip, "Orphan", diagnostic) ||
			std::filesystem::exists(directory.GetPath() / "Orphan.animclip.json")) return false;

		const auto nested = ProjectAssetFileUtility::PlanToolAsset(ProjectAssetFileKind::AnimationClip,
			virtualDirectory + "/Sample/playbackSpeed");
		if (!nested.success || nested.assetPath != virtualDirectory + "/Sample/playbackSpeed.animClip.json" ||
			std::filesystem::exists(nested.fullPath.parent_path())) return false;
		const AssetID nestedID = ProjectAssetFileUtility::CreateRegisteredAsset(database, virtualDirectory,
			ProjectAssetFileKind::AnimationClip, "Sample/playbackSpeed.animClip.json", diagnostic);
		if (!nestedID || !LoadAnimationClipAsset(database.ResolveFullPath(nestedID), clip) || clip.name != "playbackSpeed") return false;
		if (ProjectAssetFileUtility::PlanToolAsset(ProjectAssetFileKind::AnimationClip, nested.assetPath).success) return false;
		const auto timeline = ProjectAssetFileUtility::PlanToolAsset(ProjectAssetFileKind::Timeline,
			virtualDirectory + "/子フォルダー/攻撃.timeline.json");
		if (!timeline.success || timeline.assetPath != virtualDirectory + "/子フォルダー/攻撃.timeline.json") return false;
		const auto slash = ProjectAssetFileUtility::PlanToolAsset(ProjectAssetFileKind::Timeline, virtualDirectory + "/Anims\\Sample");
		if (!slash.success || slash.assetPath != virtualDirectory + "/Anims/Sample.timeline.json") return false;
		for (const auto* invalid : {"../Outside", "Sample/../Outside", "C:/Outside", "/Outside", "Sample/", "CON", "Sample/LPT1", ".timeline.json"})
			if (ProjectAssetFileUtility::PlanToolAsset(ProjectAssetFileKind::Timeline, invalid).success) return false;
		for (const auto kind : {ProjectAssetFileKind::Material, ProjectAssetFileKind::ShaderGraph})
			if (!ProjectAssetFileUtility::PlanToolAsset(kind, virtualDirectory + "/Sample/新規").success) return false;
		if (EditorManualNavigation::GetComponentPage("TimelinePlayer") != "/components/timeline-player" ||
			EditorManualNavigation::GetComponentPage("Rigidbody2D") != "/components/rigidbody2-d" ||
			EditorManualNavigation::GetComponentPage("UISelectable") != "/components/ui-selectable" ||
			EditorManualNavigation::GetComponentPage("Script") != "/manual/scripting") return false;

		// 複合拡張子だけを除き、名前の途中のピリオドを保つ
		return ProjectAssetPath::SplitAssetFileName(Algorithm::PathFromUTF8("火花.v2.prefab.json")).first == "火花.v2" &&
			ProjectAssetPath::SplitAssetFileName("Fire.prefab").first == "Fire" &&
			ProjectAssetPath::SplitAssetFileName("cube.obj").first == "cube";
	}

	// 色付きモデルと画像付きモデルのプレビュー設定を確認する
	bool CheckModelPreviewMaterials() {

		using namespace Engine;
		MeshGPUResource mesh{};
		mesh.subMeshes.resize(2);
		mesh.subMeshes[0].baseColor = Color4(0.2f, 0.4f, 0.6f, 0.8f);
		mesh.subMeshes[1].baseColor = Color4(0.5f, 0.25f, 0.75f, 1.0f);
		const AssetID texture = AssetID::New();
		mesh.subMeshes[1].defaultTextureAssets.baseColorTexture = texture;
		mesh.subMeshes[1].defaultTextureAssets.normalTexture = AssetID::New();
		mesh.subMeshes[1].defaultTextureAssets.roughnessTexture = AssetID::New();
		const auto materials = ModelPreviewUtility::BuildMaterials(mesh.subMeshes);
		if (materials.size() != 2) { return false; }
		for (size_t index = 0; index < materials.size(); ++index) {
			const auto& params = materials[index].materialInstance;
			const auto* color = params.Find(MaterialParameterIDs::BaseColor);
			if (!color || std::get<Color4>(color->value) != mesh.subMeshes[index].baseColor ||
				params.Find(MaterialParameterIDs::NormalTexture) || params.Find(MaterialParameterIDs::RoughnessTexture)) {
				return false;
			}
		}
		return !MeshDrawPathCommon::ResolveSubMeshBaseColorTextureAssetID(mesh, materials, 0) &&
			MeshDrawPathCommon::ResolveSubMeshBaseColorTextureAssetID(mesh, materials, 1) == texture &&
			!MeshDrawPathCommon::ResolveSubMeshNormalTextureAssetID(mesh, materials, 1) &&
			!MeshDrawPathCommon::ResolveSubMeshRoughnessTextureAssetID(mesh, materials, 1);
	}

	// BC5法線のZ復元とY規約を実際のDDSで確認する
	bool CheckNormal(DXGI_FORMAT format) {

		using namespace Engine;
		DirectX::ScratchImage input, compressed;
		if (FAILED(input.Initialize2D(DXGI_FORMAT_R32G32B32A32_FLOAT, 4, 4, 1, 1))) { return false; }
		const bool signedFormat = format == DXGI_FORMAT_BC5_SNORM;
		const float value[] = { signedFormat ? 0.25f : 0.625f, signedFormat ? -0.5f : 0.25f, 1.0f, 1.0f };
		for (size_t index = 0; index < 16; ++index) {
			std::memcpy(input.GetPixels() + index * sizeof(value), value, sizeof(value));
		}
		if (FAILED(DirectX::Compress(*input.GetImage(0, 0, 0), format, DirectX::TEX_COMPRESS_DEFAULT, 1.0f, compressed))) {
			return false;
		}
		DirectX::Blob bytes;
		if (FAILED(DirectX::SaveToDDSMemory(compressed.GetImages(), compressed.GetImageCount(), compressed.GetMetadata(),
			DirectX::DDS_FLAGS_NONE, bytes))) { return false; }
		TextureFileRequestDesc request{};
		request.assetPath = "normal.dds";
		request.snapshotBytes = std::make_shared<const std::string>(static_cast<const char*>(bytes.GetBufferPointer()), bytes.GetBufferSize());
		request.normalMap = true;
		request.importSettings.normalConvention = TextureNormalConvention::DirectX;
		request.importSettings.generateMipmaps = false;
		const auto decoded = TextureDecoder::Decode(request);
		if (!decoded.success || decoded.metadata.format != DXGI_FORMAT_R8G8B8A8_UNORM) { return false; }
		const uint8_t* normal = decoded.image.GetPixels();
		if (std::abs(int(normal[0]) - 159) > 4 || std::abs(int(normal[1]) - 64) > 4 || normal[2] < 225) { return false; }
		request.importSettings.normalConvention = TextureNormalConvention::OpenGL;
		const auto flipped = TextureDecoder::Decode(request);
		if (!flipped.success || flipped.image.GetPixels()[1] < 185 || flipped.image.GetPixels()[2] < 225) { return false; }
		// 同じBC5でもData用途の画像は法線変換しない
		request.normalMap = false;
		const auto data = TextureDecoder::Decode(request);
		return data.success && data.metadata.format == format;
	}

	// 検索文字の正規化結果を入力とクリアに追従させる
	bool CheckSearchFilter() {

		ImGuiContext* previous = ImGui::GetCurrentContext();
		ImGuiContext* context = ImGui::CreateContext();
		ImGui::SetCurrentContext(context);
		Engine::ScopedCleanup cleanup([=]() noexcept { ImGui::DestroyContext(context); ImGui::SetCurrentContext(previous); });
		auto& io = ImGui::GetIO();
		io.IniFilename = nullptr;
		io.DisplaySize = ImVec2(800.0f, 600.0f);
		io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
		io.Fonts->AddFontDefault();
		Engine::TextSearchFilter filter;
		const auto draw = [&](bool focus) {
			ImGui::NewFrame();
			ImGui::SetNextWindowSize(ImVec2(320.0f, 120.0f));
			ImGui::Begin("SearchFilter");
			if (focus) ImGui::SetKeyboardFocusHere();
			filter.DrawInput("##Search", ImTextureID{}, "Search");
			ImGui::End();
			ImGui::EndFrame();
		};
		draw(true);
		draw(false);
		io.AddInputCharactersUTF8("  MiXeD ");
		draw(false);
		if (!filter.IsActive() || !filter.Matches("Mixed case") || filter.Matches("Other")) return false;
		filter.Clear();
		return filter.GetText().empty() && !filter.IsActive() && filter.Matches("Other");
	}

	// 表示行とPreviewのホイール所有を通常のImGui frameで確認する
	bool CheckInspectorInput() {

		ImGuiContext* previous = ImGui::GetCurrentContext();
		ImGuiContext* context = ImGui::CreateContext();
		Engine::ScopedCleanup cleanup([=]() noexcept { ImGui::DestroyContext(context); ImGui::SetCurrentContext(previous); });
		auto& io = ImGui::GetIO();
		io.IniFilename = nullptr;
		io.DisplaySize = ImVec2(800.0f, 600.0f);
		io.DeltaTime = 1.0f / 60.0f;
		unsigned char* pixels = nullptr;
		int width = 0, height = 0;
		io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
		float scroll = 0.0f;
		const auto draw = [&](float wheel) {
			io.AddMousePosEvent(100.0f, 45.0f);
			io.AddMouseWheelEvent(0.0f, wheel);
			ImGui::NewFrame();
			ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
			ImGui::SetNextWindowSize(ImVec2(400.0f, 220.0f));
			ImGui::Begin("InspectorInput", nullptr, ImGuiWindowFlags_NoTitleBar);
			scroll = ImGui::GetScrollY();
			ImGui::InvisibleButton("##MeshPreviewInput", ImVec2(300.0f, 80.0f));
			ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
			ImGui::TextUnformatted("GameAssets/Models/Preview.fbx");
			ImGui::TextUnformatted("Mesh");
			ImGui::TextUnformatted("0123456789abcdef");
			ImGui::Dummy(ImVec2(200.0f, 500.0f));
			ImGui::End();
			ImGui::Render();
		};
		draw(0.0f);
		draw(0.0f);
		draw(-1.0f);
		draw(-1.0f);
		return scroll == 0.0f;
	}

	// ラベルだけを縮小し、入力欄の文字サイズは維持する
	bool CheckPropertyLabels() {

		ImGuiContext* previous = ImGui::GetCurrentContext();
		ImGuiContext* context = ImGui::CreateContext();
		Engine::ScopedCleanup cleanup([=]() noexcept { ImGui::DestroyContext(context); ImGui::SetCurrentContext(previous); });
		auto& io = ImGui::GetIO();
		io.IniFilename = nullptr;
		io.DisplaySize = ImVec2(800.0f, 600.0f);
		io.DeltaTime = 1.0f / 60.0f;
		io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
		io.Fonts->AddFontDefault();
		for (float scale : {1.0f, 1.5f}) {
			for (float width : {80.0f, 168.0f, 220.0f}) {

				ImGui::GetStyle().FontScaleMain = scale;
				ImGui::NewFrame();
				ImGui::SetNextWindowSize(ImVec2(400.0f, 180.0f));
				ImGui::Begin("PropertyLabels", nullptr, ImGuiWindowFlags_NoSavedSettings);
				const float fontSize = ImGui::GetFontSize();
				const bool row = Engine::MyGUI::BeginPropertyRow("Long property label with a complete visible name",
					{ .labelWidth = width });
				if (!row) return false;
				const float labelEnd = ImGui::GetItemRectMax().x;
				const float separator = ImGui::GetCurrentTable()->Columns[0].MaxX;
				const bool valid = labelEnd <= separator - 1.0f && ImGui::GetFontSize() == fontSize;
				ImGui::InputFloat("##Value", &io.DeltaTime);
				Engine::MyGUI::EndPropertyRow();
				ImGui::End();
				ImGui::EndFrame();
				if (!valid) return false;
			}
		}
		return true;
	}

	// GPUを初期化せず画像形式ごとの元サイズを取得する
	bool CheckSourceTextureMetadata() {

		using namespace Engine;
		NEMTests::TestDirectory directory("SourceTextureMetadata");
		DirectX::ScratchImage input, hdr;
		if (FAILED(input.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, 513, 129, 1, 1)) ||
			FAILED(hdr.Initialize2D(DXGI_FORMAT_R32G32B32A32_FLOAT, 97, 43, 1, 1))) return false;
		std::memset(input.GetPixels(), 255, input.GetPixelsSize());
		std::memset(hdr.GetPixels(), 0, hdr.GetPixelsSize());
		const auto ddsPath = directory.GetPath() / "Source.dds";
		const auto tgaPath = directory.GetPath() / "Source.tga";
		const auto hdrPath = directory.GetPath() / "Source.hdr";
		const auto pngPath = directory.GetPath() / "Source.png";
		if (FAILED(DirectX::SaveToDDSFile(input.GetImages(), input.GetImageCount(), input.GetMetadata(),
			DirectX::DDS_FLAGS_NONE, ddsPath.c_str())) ||
			FAILED(DirectX::SaveToTGAFile(*input.GetImage(0, 0, 0), tgaPath.c_str())) ||
			FAILED(DirectX::SaveToHDRFile(*hdr.GetImage(0, 0, 0), hdrPath.c_str()))) return false;
		const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE) return false;
		ScopedCleanup comCleanup([initialized]() noexcept {
			if (SUCCEEDED(initialized)) CoUninitialize();
		});
		if (FAILED(DirectX::SaveToWICFile(*input.GetImage(0, 0, 0), DirectX::WIC_FLAGS_NONE,
			DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), pngPath.c_str()))) return false;
		DirectX::TexMetadata metadata{};
		for (const auto& path : {ddsPath, tgaPath, pngPath}) {
			if (FAILED(TextureDecoder::ReadMetadata(Algorithm::PathToUTF8(path), metadata)) ||
				metadata.width != 513 || metadata.height != 129) return false;
		}
		if (FAILED(TextureDecoder::ReadMetadata(Algorithm::PathToUTF8(hdrPath), metadata)) ||
			metadata.width != 97 || metadata.height != 43) return false;
		std::ofstream(directory.GetPath() / "Broken.png") << "invalid image";
		return FAILED(TextureDecoder::ReadMetadata(Algorithm::PathToUTF8(directory.GetPath() / "Broken.png"), metadata)) &&
			FAILED(TextureDecoder::ReadMetadata(Algorithm::PathToUTF8(directory.GetPath() / "Missing.png"), metadata));
	}

	// サムネイルだけ縮小し、通常画像のサイズは保つ
	bool CheckThumbnail() {

		using namespace Engine;
		DirectX::ScratchImage input;
		if (FAILED(input.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, 128, 64, 1, 1))) { return false; }
		std::memset(input.GetPixels(), 255, input.GetPixelsSize());
		DirectX::Blob bytes;
		if (FAILED(DirectX::SaveToDDSMemory(input.GetImages(), input.GetImageCount(), input.GetMetadata(),
			DirectX::DDS_FLAGS_NONE, bytes))) { return false; }
		TextureFileRequestDesc request{};
		request.assetPath = "thumbnail.dds";
		request.snapshotBytes = std::make_shared<const std::string>(static_cast<const char*>(bytes.GetBufferPointer()), bytes.GetBufferSize());
		request.importSettings.generateMipmaps = false;
		request.previewMaxDimension = 32;
		const auto thumbnail = TextureDecoder::Decode(request);
		request.previewMaxDimension = 0;
		const auto full = TextureDecoder::Decode(request);
		return thumbnail.success && thumbnail.metadata.width == 32 && thumbnail.metadata.height == 16 &&
			full.success && full.metadata.width == 128 && full.metadata.height == 64;
	}
}

bool NEMTests::TestEditorViewportVisibility() {

	using namespace Engine;
	// 描画先は実表示に合わせ、サイズ変更中と非表示中は確定寸法を保つ
	EditorViewportSizing sizing;
	const Vector2I referenceSize{1904, 1041};
	const Vector2 framebufferScale{1.0f, 1.0f};
	if (sizing.Resolve(referenceSize) != Vector2I{}) return false;
	sizing.Update(Vector2{1, 1}, framebufferScale, referenceSize, 0.0, false);
	if (sizing.Resolve(referenceSize) != Vector2I{}) return false;
	sizing.Update(Vector2{555.25f, 303.5f}, framebufferScale, referenceSize, 0.01, false);
	if (sizing.Resolve(referenceSize) != Vector2I{}) return false;
	sizing.Update(Vector2{556.25f, 303.9f}, framebufferScale, referenceSize, 0.2, false);
	if (sizing.Resolve(referenceSize) != Vector2I{560, 304}) return false;
	EditorViewportSizing otherView;
	otherView.Update(Vector2{1200, 700}, framebufferScale, referenceSize, 0.2, false);
	if (otherView.Resolve(referenceSize) != Vector2I{}) return false;
	otherView.Update(Vector2{1200, 700}, framebufferScale, referenceSize, 0.4, false);
	if (otherView.Resolve(referenceSize) != Vector2I{1200, 704} || sizing.Resolve(referenceSize) != Vector2I{560, 304}) return false;
	sizing.Update(Vector2{1000, 550}, framebufferScale, referenceSize, 0.3, true);
	sizing.Update(Vector2{1000, 550}, framebufferScale, referenceSize, 1.0, true);
	if (sizing.Resolve(referenceSize) != Vector2I{560, 304}) return false;
	sizing.Update(Vector2{1000, 550}, framebufferScale, referenceSize, 1.01, false);
	if (sizing.Resolve(referenceSize) != Vector2I{1000, 552}) return false;
	sizing.Update(Vector2{700, 390}, framebufferScale, referenceSize, 1.1, false);
	sizing.Update(Vector2{700, 390}, framebufferScale, referenceSize, 1.2, false);
	if (sizing.Resolve(referenceSize) != Vector2I{1000, 552}) return false;
	sizing.Update(Vector2{700, 390}, framebufferScale, referenceSize, 1.3, false);
	if (sizing.Resolve(referenceSize) != Vector2I{704, 392}) return false;
	sizing.Update(Vector2{}, framebufferScale, referenceSize, 2.0, false);
	sizing.Update(Vector2{NAN, 100}, framebufferScale, referenceSize, 2.0, false);
	if (sizing.Resolve(referenceSize) != Vector2I{704, 392}) return false;
	sizing.Update(Vector2{1200, 700}, Vector2{2, 2}, referenceSize, 2.1, false);
	sizing.Update(Vector2{1200, 700}, Vector2{2, 2}, referenceSize, 2.3, false);
	if (sizing.Resolve(referenceSize) != referenceSize) return false;
	if (sizing.Resolve(Vector2I{800, 600}) != Vector2I{}) return false;
	sizing.Update(Vector2{400, 300}, framebufferScale, Vector2I{800, 600}, 2.4, false);
	if (sizing.Resolve(Vector2I{800, 600}) != Vector2I{}) return false;
	sizing.Update(Vector2{400, 300}, framebufferScale, Vector2I{800, 600}, 2.6, false);
	if (sizing.Resolve(Vector2I{800, 600}) != Vector2I{400, 304}) return false;
	// 画面を隠してもCamera情報とRenderTexture出力を維持する
	ECSWorld world;
	const Entity camera = world.CreateEntity();
	world.AddComponent<TransformComponent>(camera);
	world.AddComponent<PerspectiveCameraComponent>(camera);
	RenderViewRequest request{};
	request.width = 800;
	request.height = 600;
	request.renderDefaultSurfaceThisFrame = false;
	const auto hidden = RenderViewResolver::ResolveGameCameraViews(request, world);
	if (hidden.size() != 1 || !hidden[0].perspective.valid || request.ShouldRender(hidden[0])) return false;
	const auto historyKey = hidden[0].GetHistoryKey();
	request.renderDefaultSurfaceThisFrame = true;
	const auto shown = RenderViewResolver::ResolveGameCameraViews(request, world);
	if (shown.size() != 1 || !request.ShouldRender(shown[0]) || shown[0].GetHistoryKey() != historyKey) return false;
	world.GetComponent<PerspectiveCameraComponent>(camera).common.targetTexture = AssetID::New();
	request.renderDefaultSurfaceThisFrame = false;
	const auto textureViews = RenderViewResolver::ResolveGameCameraViews(request, world);
	if (textureViews.size() != 1 || !textureViews[0].targetTexture || !request.ShouldRender(textureViews[0])) return false;
	request.renderThisFrame = false;
	if (request.ShouldRender(textureViews[0])) return false;

	// 実際のドッキングタブでPanelの可視状態を確認する
	ImGuiContext* previous = ImGui::GetCurrentContext();
	ImGuiContext* gui = ImGui::CreateContext();
	ScopedCleanup cleanup([=]() noexcept { ImGui::DestroyContext(gui); ImGui::SetCurrentContext(previous); });
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	io.DisplaySize = ImVec2(800.0f, 600.0f);
	io.DeltaTime = 1.0f / 60.0f;
	unsigned char* pixels = nullptr;
	int width = 0, height = 0;
	io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
	bool gameVisible = false, sceneVisible = false;
	const ImGuiID dockID = ImHashStr("VisibilityDock");
	ImGui::NewFrame();
	ImGui::DockBuilderAddNode(dockID, ImGuiDockNodeFlags_DockSpace);
	ImGui::DockBuilderSetNodeSize(dockID, io.DisplaySize);
	ImGui::DockBuilderDockWindow("VisibilityGame", dockID);
	ImGui::DockBuilderDockWindow("VisibilityScene", dockID);
	ImGui::DockBuilderFinish(dockID);
	ImGui::EndFrame();
	const auto draw = [&](const char* focused) {
		ImGui::NewFrame();
		ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
		ImGui::SetNextWindowSize(io.DisplaySize);
		ImGui::Begin("VisibilityHost", nullptr, ImGuiWindowFlags_NoTitleBar);
		ImGui::DockSpace(dockID);
		ImGui::End();
		if (focused) ImGui::SetWindowFocus(focused);
		gameVisible = ImGui::Begin("VisibilityGame");
		ImGui::End();
		sceneVisible = ImGui::Begin("VisibilityScene");
		ImGui::End();
		ImGui::Render();
	};
	draw(nullptr);
	for (int frame = 0; frame < 3; ++frame) draw("VisibilityScene");
	if (!sceneVisible || gameVisible) return false;
	for (int frame = 0; frame < 3; ++frame) draw("VisibilityGame");
	if (!gameVisible || sceneVisible) return false;

	// 入力領域の解除が他のViewへ影響しないことを確認する
	InputViewMapping mapping;
	InputDeviceState input{};
	input.mousePos = Vector2(10.0f, 10.0f);
	mapping.SetViewRect(InputViewArea::Game, Vector2(0.0f, 0.0f), Vector2(100.0f, 100.0f),
		Vector2(200.0f, 200.0f), InputViewCoordinateSpace::Client);
	mapping.SetViewRect(InputViewArea::Scene, Vector2(0.0f, 0.0f), Vector2(100.0f, 100.0f),
		Vector2(100.0f, 100.0f), InputViewCoordinateSpace::Client);
	if (!mapping.IsMouseOnView(InputViewArea::Game, input)) return false;
	mapping.ClearViewRect(InputViewArea::Game);
	mapping.ClearViewRect(InputViewArea::Game);
	if (mapping.HasViewRect(InputViewArea::Game) || mapping.IsMouseOnView(InputViewArea::Game, input) ||
		mapping.GetMousePosInView(InputViewArea::Game, input) || !mapping.IsMouseOnView(InputViewArea::Scene, input)) return false;
	mapping.SetViewRect(InputViewArea::Game, Vector2(0.0f, 0.0f), Vector2(100.0f, 100.0f),
		Vector2(200.0f, 200.0f), InputViewCoordinateSpace::Client);
	return mapping.GetMousePosInView(InputViewArea::Game, input) == Vector2(20.0f, 20.0f);
}

bool NEMTests::TestEditorAssetWorkflow() {

	using namespace Engine;
	if (!CheckToolAssetCreation() || !CheckProjectFileQueue() || !CheckRenderPassesTemplate()) return false;
	const auto scene = nlohmann::json::parse(ProjectAssetDocumentFactory::BuildFileContent(ProjectAssetFileKind::Scene, "NewScene"));
	if (!SceneDocument::ValidateSceneFileRoot(scene) || !SceneDocument::ValidateSerializedLocalFileIDs(scene) ||
		scene["Entities"].size() != 2 || scene["Entities"][0]["LocalFileID"] == scene["Entities"][1]["LocalFileID"]) {
		return false;
	}
	const auto camera = scene["Entities"][0]["Components"]["PerspectiveCamera"].get<PerspectiveCameraComponent>();
	if (camera.common.renderPasses != BuiltinAssets::RenderPasses::Default ||
		!scene["Entities"][1]["Components"].contains("DirectionalLight")) { return false; }
	return CheckNormal(DXGI_FORMAT_BC5_UNORM) && CheckNormal(DXGI_FORMAT_BC5_SNORM) &&
		CheckPropertyLabels() && CheckThumbnail() && CheckSourceTextureMetadata() &&
		CheckInspectorInput() && CheckSearchFilter() && CheckModelPreviewMaterials();
}

// Bistroの実画像を編集せず、法線用途とData用途を読み分ける
bool NEMTests::TestBistroNormalTextures() {

	using namespace Engine;
	TextureFileRequestDesc request{};
	request.assetPath = "GameAssets/Models/Bistro/BistroExterior/_resources/0/MASTER_Bistro_Main_Door_Normal.dds";
	NEMTests::TestDirectory fixture("BC5Normal", RuntimePaths::GetGameAssetsRoot());
	if (!std::filesystem::is_regular_file(RuntimePaths::ResolveAssetPath(request.assetPath))) {
		// サンプル未導入の環境でも同じ2チャンネル圧縮形式を検証する
		DirectX::ScratchImage image;
		if (FAILED(image.Initialize2D(DXGI_FORMAT_BC5_UNORM, 4, 4, 1, 1))) return false;
		auto* block = image.GetPixels();
		std::fill_n(block, image.GetPixelsSize(), uint8_t{});
		block[0] = block[1] = 160;
		block[8] = block[9] = 96;
		const auto path = fixture.GetPath() / "normal.dds";
		if (FAILED(DirectX::SaveToDDSFile(image.GetImages(), image.GetImageCount(), image.GetMetadata(),
			DirectX::DDS_FLAGS_NONE, path.c_str()))) return false;
		request.assetPath = RuntimePaths::ToAssetPath(path);
	}
	request.importSettings.generateMipmaps = false;
	const auto source = TextureDecoder::Decode(request);
	request.normalMap = true;
	const auto normal = TextureDecoder::Decode(request);
	if (!source.success || source.metadata.format != DXGI_FORMAT_BC5_UNORM || !normal.success ||
		normal.metadata.format != DXGI_FORMAT_R8G8B8A8_UNORM || source.metadata.width != normal.metadata.width ||
		source.metadata.height != normal.metadata.height || source.metadata.mipLevels != normal.metadata.mipLevels) {
		return false;
	}
	const auto* base = normal.image.GetImage(0, 0, 0);
	for (size_t y = 0; y < base->height; ++y) {
		for (size_t x = 0; x < base->width; ++x) {
			if (base->pixels[y * base->rowPitch + x * 4 + 2] < 127) { return false; }
		}
	}
	return true;
}
