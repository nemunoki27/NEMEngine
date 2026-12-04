#include "InspectorDrawerCommon.h"
#include <Engine/Core/Rendering/Renderer/Queues/RenderQueue.h>

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/ImGui/EditorGuideColors.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanel.h>
#include <Engine/Editor/UI/Common/TextSearchFilter.h>
#include <Engine/Editor/Utility/EditorSourceNavigation.h>
#include <Engine/Editor/Utility/EditorManualNavigation.h>
#include <Engine/Editor/Settings/ProjectRenderingLayerSettings.h>
#include <Engine/Core/World/Components/Camera/CameraComponent.h>
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/World/Components/Lighting/DirectionalLightComponent.h>
#include <Engine/Core/World/Components/Lighting/PointLightComponent.h>
#include <Engine/Core/World/Components/Lighting/RectLightComponent.h>
#include <Engine/Core/Rendering/Renderer/Lighting/GPU/LightGPUConversion.h>
#include <Engine/Core/World/Components/Lighting/SpotLightComponent.h>
#include <Engine/Core/World/Components/Rendering/MeshRendererComponent.h>
#include <Engine/Core/World/Components/Rendering/PrimitiveRendererComponent.h>
#include <Engine/Core/World/Components/Animation/SkinnedAnimationComponent.h>
#include <Engine/Core/World/Components/Scene/SceneObjectComponent.h>
#include <Engine/Core/Rendering/DebugDraw/Lines/LineRenderer.h>
#include <Engine/Core/Rendering/Renderer/Outline/EditorSelectionOutlineRequestService.h>
#include <Engine/Core/Rendering/Renderer/Lighting/Interface/ILightExtractor.h>

// c++
#include <algorithm>
#include <bit>

//============================================================================
//	InspectorDrawerCommon namespaceMethods
//============================================================================
void Engine::InspectorDrawerCommon::DrawComponentSourceMenu(const std::string& sourceFile) {

	// SDKでは編集元を開く項目を表示しない
	if (!EditorSourceNavigation::IsEngineSourceProject()) {
		return;
	}
	const auto source = EditorSourceNavigation::ResolveComponentEditorFile(sourceFile);
	if (ImGui::MenuItem("Open Component Editor Source", nullptr, false, !source.empty())) {
		EditorSourceNavigation::OpenComponentEditor(sourceFile);
	}
}

void Engine::InspectorDrawerCommon::DrawComponentManualMenu(std::string_view component) {

	ImGui::Separator();
	if (ImGui::MenuItem("Open Manual")) EditorManualNavigation::OpenComponent(component);
}

Engine::AssetID Engine::InspectorDrawerCommon::ResolveDefaultMaterial(
	const EditorPanelContext& context, DefaultMaterialSlot slot) {

	if (!context.editorContext || !context.editorContext->assetDatabase) {
		return {};
	}
	// 無効な設定IDは描画側と同じBuiltinへ戻す
	return MaterialResolver{}.ResolveORDefault(*context.editorContext->assetDatabase, {}, slot);
}

void Engine::InspectorDrawerCommon::AccumulateEditResult(const ValueEditResult& result,
	bool& anyItemActive, bool& commitRequested) {

	anyItemActive |= result.anyItemActive;
	commitRequested |= result.editFinished;
}

Engine::ValueEditResult Engine::InspectorDrawerCommon::DrawCheckboxField(const char* label, bool& value,
	const PropertyRowSetting& setting) {

	return MyGUI::CheckboxField(label, value, setting);
}

Engine::ValueEditResult Engine::InspectorDrawerCommon::DrawLayerMaskField(const EditorPanelContext& context,
	const char* label, uint32_t& value) {

	return DrawInspectorMask(context, label, value, InspectorMaskDomain::Rendering);
}

Engine::ValueEditResult Engine::InspectorDrawerCommon::DrawBehaviorTypeField(
	const char* label, std::string& type, ImTextureID searchIcon) {

	ValueEditResult result{};
	if (!MyGUI::BeginPropertyRow(label)) {
		return result;
	}

	// 登録されたBehaviorがなければ選択欄を出さない
	const auto& registry = BehaviorTypeRegistry::GetInstance();
	if (registry.GetBehaviorTypeCount() == 0) {
		Engine::MyGUI::Text("No registered behaviours");
		MyGUI::EndPropertyRow();
		return result;
	}

	// 表示は短い型名、保存は完全修飾名を使う
	const auto toShortName = [](const std::string& fullName) -> std::string {
		const size_t dot = fullName.find_last_of('.');
		return dot == std::string::npos ? fullName : fullName.substr(dot + 1);
	};

	// 選択中の型名を短く表示する
	const std::string preview = type.empty() ? std::string("<None>") : toShortName(type);

	// 開いている選択欄の検索文字を保持する
	static TextSearchFilter typeFilter;

	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	if (ImGui::BeginCombo("##Value", preview.c_str())) {

		// 型一覧の先頭に検索欄を出す
		typeFilter.DrawInput("##BehaviorTypeSearch", searchIcon, "Search...");
		ImGui::Separator();

		for (uint32_t i = 0; i < registry.GetBehaviorTypeCount(); ++i) {

			const auto& info = registry.GetInfo(i);
			if (info.name.empty() || !info.construct) {
				continue;
			}
			const std::string shortName = toShortName(info.name);
			// 短い名前・完全修飾名どちらでも検索一致させる
			if (!typeFilter.Matches(shortName) && !typeFilter.Matches(info.name)) {
				continue;
			}
			const bool selected = (type == info.name);

			ImGui::PushID(static_cast<int>(i));
			if (ImGui::Selectable(shortName.c_str(), selected)) {
				type = info.name;
				result.valueChanged = true;
			}
			// 完全修飾名をTooltipで表示する
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("%s", info.name.c_str());
			}
			if (selected) {
				ImGui::SetItemDefaultFocus();
			}
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	else {
		// 選択欄を閉じたら検索文字を消す
		typeFilter.Clear();
	}

	result.anyItemActive = ImGui::IsItemActive();
	result.editFinished = result.valueChanged || ImGui::IsItemDeactivatedAfterEdit();

	MyGUI::EndPropertyRow();
	return result;
}

void Engine::InspectorDrawerCommon::DrawEntityDebugObject([[maybe_unused]] ECSWorld& world,
	[[maybe_unused]] const Entity& entity, [[maybe_unused]] int32_t selectionSubMeshIndex) {

#if defined(_DEBUG) || defined(_DEVELOPBUILD)
	// 描画できないEntityは除外する
	if (!world.HasComponent<TransformComponent>(entity) ||
		!world.HasComponent<SceneObjectComponent>(entity) ||
		!world.GetComponent<SceneObjectComponent>(entity).activeInHierarchy) {
		return;
	}
	// トランスフォームを取得
	const auto& transform = world.GetComponent<TransformComponent>(entity);

	LineRenderer3D* renderer3D = LineRenderer::GetInstance()->Get3D();

	// 3Dカメラ
	if (world.HasComponent<PerspectiveCameraComponent>(entity)) {

		const auto& camera = world.GetComponent<PerspectiveCameraComponent>(entity);

		// カメラフラスタム描画
		if (camera.common.drawDebug) renderer3D->DrawCameraFrustum(camera.common.viewMatrix, camera.common.aspectRatio, camera.nearClip,
			camera.farClip, Math::DegToRad(camera.fovY), camera.common.editorFrustumScale, Engine::EditorGuideColors::Linear("Guides.cameraBounds"), 1.0f);
	}
	// MeshとPrimitiveの選択Outlineを要求する
	const bool hasMesh = world.HasComponent<MeshRendererComponent>(entity);
	const bool hasPrimitive = world.HasComponent<PrimitiveRendererComponent>(entity);
	if (hasMesh || hasPrimitive) {

		// 選択中のアウトラインはシーン保存対象にしない
		ScreenSpaceOutlineStyle style{};
		style.color = Engine::EditorGuideColors::Linear("Guides.outline");
		style.widthPixels = 4.0f;
		style.priority = 300;
		style.regionMode = ScreenSpaceOutlineRegionMode::ExteriorPreferred;

		// Meshだけ選択中のSubMeshへ制限する
		const int32_t subMeshIndex = hasMesh ? selectionSubMeshIndex : -1;
		EditorSelectionOutlineRequestService::GetInstance().Request(&world, entity, subMeshIndex, style);
	}
	// スキニングアニメーション
	if (world.HasComponent<SkinnedAnimationComponent>(entity)) {

		const auto& animation = world.GetComponent<SkinnedAnimationComponent>(entity);
		if (animation.isDisplayBone) {
			const SkinnedAnimationRuntimeData* runtime =
				TryGetSkinnedAnimationRuntime(world, entity);
			if (runtime) {
				// 更新済みの骨をデバッグ描画へ渡す
				renderer3D->DrawSkeleton(transform.worldMatrix, runtime->skeleton, Engine::EditorGuideColors::Linear("Guides.bone"));
			}
		}
	}
	// 平行光源
	if (world.HasComponent<DirectionalLightComponent>(entity) && world.GetComponent<DirectionalLightComponent>(entity).drawDebug) {

		const auto& directionalLight = world.GetComponent<DirectionalLightComponent>(entity);
		const Vector3 direction =
			LightExtract::GetWorldDirection(directionalLight.direction, transform.worldMatrix);
		const Quaternion rotation = Quaternion::FromToY(direction);

		// 平行光源の向きを矢印で表示する
		renderer3D->DrawArrow(transform.worldMatrix.GetTranslationValue(), 4.0f,
			rotation, directionalLight.color, 1.0f);
	}
	// 矩形面光源
	if (world.HasComponent<RectLightComponent>(entity) && world.GetComponent<RectLightComponent>(entity).drawDebug) {

		const auto& rectLight = world.GetComponent<RectLightComponent>(entity);
		const Vector3 center = transform.worldMatrix.GetTranslationValue();
		// 描画時と同じ光源軸でワイヤーを表示する
		const RectLightGPU geometry = LightGPUConversion::ToGPU(RectLightItem{
			.direction = LightExtract::GetWorldDirection(Vector3(1.0f, 0.0f, 0.0f), transform.worldMatrix),
			.right = LightExtract::GetWorldDirection(Vector3(0.0f, 1.0f, 0.0f), transform.worldMatrix)
		});
		const Vector3 direction = geometry.direction;
		const Vector3 halfRight = geometry.right * (rectLight.sourceWidth * 0.5f);
		const Vector3 halfUp = geometry.up * (rectLight.sourceHeight * 0.5f);
		const Vector3 corner0 = center - halfRight - halfUp;
		const Vector3 corner1 = center + halfRight - halfUp;
		const Vector3 corner2 = center + halfRight + halfUp;
		const Vector3 corner3 = center - halfRight + halfUp;

		// 光源面と照射方向をワイヤー表示する
		renderer3D->DrawLine(corner0, corner1, rectLight.color, 1.0f);
		renderer3D->DrawLine(corner1, corner2, rectLight.color, 1.0f);
		renderer3D->DrawLine(corner2, corner3, rectLight.color, 1.0f);
		renderer3D->DrawLine(corner3, corner0, rectLight.color, 1.0f);
		renderer3D->DrawArrow(center,
			(std::min)(rectLight.attenuationRadius, 4.0f),
			Quaternion::FromToY(direction), rectLight.color, 1.0f);
	}
	// スポットライト
	if (world.HasComponent<SpotLightComponent>(entity) && world.GetComponent<SpotLightComponent>(entity).drawDebug) {

		const auto& spotLight = world.GetComponent<SpotLightComponent>(entity);
		const Vector3 direction =
			LightExtract::GetWorldDirection(spotLight.direction, transform.worldMatrix);
		const Quaternion rotation = Quaternion::FromToY(direction);

		// Spot光源の向きを矢印で表示する
		renderer3D->DrawArrow(transform.worldMatrix.GetTranslationValue(), 4.0f,
			rotation, spotLight.color, 1.0f);
	}
#endif
}

Engine::ValueEditResult Engine::InspectorDrawerCommon::DrawSortingLayerField(int32_t& layer) {

	ValueEditResult result{};
	if (!MyGUI::BeginPropertyRow(GetInspectorLabel(InspectorFieldID::SortLayer))) return result;

	const auto layers = SortingLayers::GetEntries();
	const char* name = "Default";
	for (const auto& entry : layers) {
		if (entry.id == layer) name = entry.name.c_str();
	}
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	if (ImGui::BeginCombo("##Value", name)) {
		for (const auto& entry : layers) {
			if (ImGui::Selectable(entry.name.c_str(), layer == entry.id) && layer != entry.id) {
				layer = entry.id;
				result.valueChanged = result.editFinished = true;
			}
		}
		ImGui::EndCombo();
	}
	MyGUI::EndPropertyRow();
	return result;
}
