#include "PrimitiveRendererInspectorDrawer.h"
#include "PrimitiveMeshShapeFields.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Rendering/Materials/MaterialParameter.h>
#include <Engine/Core/Rendering/Materials/MaterialParameterLayout.h>
#include <Engine/Core/Rendering/Renderer/Pipeline/RenderPipelineRunner.h>
#include <Engine/Core/Rendering/Pipelines/Stage/ShaderReflection.h>
#include <Engine/Core/Foundation/Serialization/Json/JsonSerializer.h>

// c++
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <variant>
#include <vector>

//============================================================================
//	PrimitiveRendererInspectorDrawer internal
//============================================================================
namespace {

	// 厚みや角度が潰れた途中値を形状へ適用しない
	bool IsDrawableShape(const Engine::PrimitiveMeshShape& shape) {

		constexpr float kMinimumExtent = 0.00001f;
		if (shape.type == Engine::PrimitiveType::Ring) {
			return kMinimumExtent < std::abs(shape.ring.outerRadius - shape.ring.innerRadius) &&
				kMinimumExtent < std::abs(shape.ring.endAngle - shape.ring.startAngle);
		}
		return kMinimumExtent < std::abs(shape.plane.size.x) && kMinimumExtent < std::abs(shape.plane.size.y);
	}

	// 描画空間に応じた既定マテリアルを返す
	Engine::AssetID EffectiveDefaultMaterial(const Engine::EditorPanelContext& context,
		const Engine::PrimitiveRendererComponent& component) {

		const Engine::DefaultMaterialSlot slot = Engine::IsPrimitiveScreen2D(component) ?
			Engine::DefaultMaterialSlot::Primitive2D : Engine::DefaultMaterialSlot::Primitive;
		return Engine::InspectorDrawerCommon::ResolveDefaultMaterial(context, slot);
	}

}

//============================================================================
//	PrimitiveRendererInspectorDrawer classMethods
//============================================================================
void Engine::PrimitiveRendererInspectorDrawer::DrawFields(const EditorPanelContext& context,
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();

	if (!IsPrimitiveScreen2D(draft)) {
		ImGui::TextUnformatted("Use Mesh Filter and Mesh Renderer for 3D shapes.");
		return;
	}
	InspectorDrawerCommon::DrawCommonRenderFields(
		[&](auto&& field) { DrawField(anyItemActive, field); }, draft.layer, draft.order);
	DrawField(anyItemActive, [&]() {
		AssetEditSetting setting{};
		setting.defaultAssetID = EffectiveDefaultMaterial(context, draft);
		return MyGUI::AssetReferenceField("Material", draft.material,
			context.editorContext->assetDatabase, { AssetType::Material }, setting);
		});
	PushEditResult(materialParameterDrawer_.DrawOverrides(context, draft.material,
		EffectiveDefaultMaterial(context, draft), draft.materialOverrides, draft.materialInstance), anyItemActive);
	DrawField(anyItemActive, [&]() {
		ValueEditResult result{};
		if (!MyGUI::BeginPropertyRow("Shape")) return result;
		const char* const names[] = {"Plane", "Ring"};
		int selected = draft.type == PrimitiveType::Ring ? 1 : 0;
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		result.valueChanged = ImGui::Combo("##PrimitiveShape", &selected, names, 2);
		result.editFinished = result.valueChanged;
		result.anyItemActive = ImGui::IsItemActive();
		if (result.valueChanged) draft.type = selected == 1 ? PrimitiveType::Ring : PrimitiveType::Plane;
		MyGUI::EndPropertyRow();
		return result;
	});
	// 影/反射などのフラグ
	{
		const auto drawFlag = [&](const char* label, MeshRenderFlags flag) {
			DrawField(anyItemActive, [&]() {
				bool value = HasMeshRenderFlag(draft.renderFlags, flag);
				ValueEditResult result = InspectorDrawerCommon::DrawCheckboxField(label, value);
				if (result.valueChanged) {
					SetMeshRenderFlag(draft.renderFlags, flag, value);
				}
				return result;
				});
			};
		drawFlag("Lighting", MeshRenderFlags::Lighting);

		DrawField(anyItemActive, [&]() { return InspectorDrawerCommon::DrawCheckboxField("Receive Decals", draft.receiveDecals); });
		drawFlag("Cast Shadows", MeshRenderFlags::CastShadow);
		drawFlag("Receive Shadows", MeshRenderFlags::ReceiveShadow);
		drawFlag("Visible in Reflections", MeshRenderFlags::CastReflection);
		drawFlag("Receive Reflections", MeshRenderFlags::ReceiveReflection);
	}

	ImGui::SeparatorText("Shape Parameters");

	// 形状ごとのパラメータ
	PrimitiveMeshShapeFields::DrawParameters(draft, [&](auto&& field) {
		DrawField(anyItemActive, [&] {
			const PrimitiveMeshShape before = draft;
			auto result = field();
			if (result.valueChanged && !IsDrawableShape(draft) && IsDrawableShape(before)) {
				static_cast<PrimitiveMeshShape&>(draft) = before;
				result.valueChanged = false;
			}
			return result;
		});
	});

}
