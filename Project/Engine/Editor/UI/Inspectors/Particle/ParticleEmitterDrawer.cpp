#include "ParticleEmitterDrawer.h"
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorPresentation.h>

//============================================================================
//	include
//============================================================================
#include "ParticleMaterialResolver.h"
#include "ParticleTextureDrawer.h"
#include "ParticleSurfaceDrawer.h"
#include "ParticleSourceDrawer.h"
#include "GUI/ParticleGUIHelpers.h"
#include "ParticleEditorDescriptorRegistry.h"
#include "ShapeParams/ParticlePrimitiveShapeDrawerRegistry.h"
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Core/Rendering/Particle/Emitter/Base/ParticleEmitterShapeRegistry.h>
#include <Engine/Core/World/Components/Rendering/ParticleSystemComponent.h>
#include <Engine/Core/Assets/BuiltinAssetIDs.h>
#include <Engine/Core/Foundation/Utility/Enum/EnumAdapter.h>

// c++
#include <algorithm>

using namespace Engine;
using namespace Engine::ParticleMaterialResolver;
using Engine::ParticleGUI::MakeDragSetting;

ParticleEmitterDrawer::ParticleEmitterDrawer(ParticleSettingsEditSession& session, std::string& status) :
	session_(session), statusMessage_(status) {}

bool ParticleEmitterDrawer::DrawMaterialFields(const EditorPanelContext& context, ParticleSystemSettings& group) {

	AssetEditSetting setting{};
	setting.defaultAssetID = group.space == PrimitiveRenderSpace::Screen2D ?
		BuiltinAssets::Materials::DefaultParticle2D : BuiltinAssets::Materials::DefaultParticle;
	setting.acceptAsset = [&](AssetID id) {
		std::string message;
		return ValidateParticleMaterialSelection(context, id, message);
	};
	AssetID material = group.material;
	bool changed = false;
	if (MyGUI::AssetReferenceField("Material", material,
		context.editorContext->assetDatabase, { AssetType::Material }, setting).valueChanged) {
		std::string message;
		if (ValidateParticleMaterialSelection(context, material, message)) {
			group.material = material;
			changed = true;
			statusMessage_.clear();
		} else {
			statusMessage_ = "Cannot assign the particle material: " + message;
		}
	}

	const bool hasOverrides = std::ranges::any_of(group.phases, [](const ParticlePhaseSettings& phase) {
		return !phase.material && ParticleTextureDrawer::HasOverrides(phase.materialSettings);
	});
	ImGui::PushID("EmitterMaterial");
	if (MaterialParameterEditor::DrawReloadButton(hasOverrides)) {
		for (auto& phase : group.phases) {
			if (!phase.material) phase.materialSettings = {};
		}
		changed = true;
	}
	ImGui::PopID();
	return changed;
}

bool ParticleEmitterDrawer::Draw(const EditorPanelContext& context, ParticleSystemSettings& group,
	ParticleSimulationTarget simulationTarget) {

	AssetDatabase* assetDatabase = context.editorContext->assetDatabase;
	bool changed = false;

	//============================================================================
	//	エミッター編集
	//============================================================================
	if (ImGui::BeginTabItem("Emitter")) {
		if (simulationTarget == ParticleSimulationTarget::GPU) changed |= ParticleSourceDrawer::Draw(context, group.source);
		//========================================================================================================================================================
		if (MyGUI::CollapsingHeader("Emission Settings", false)) {
			MyGUI::ScopedPropertyLabelWidth labelWidth("EmitterEmissionSettings");

			changed |= MyGUI::DragFloat("Emission Interval", group.emitter.emitInterval, MakeDragSetting(0.001f, 60.0f)).valueChanged;
			changed |= MyGUI::Checkbox(Engine::GetInspectorLabel(Engine::InspectorFieldID::Loop), group.looping);
			changed |= ParticleGUI::DrawParticleValueUInt("Emission Count", group.emitter.emitCount);
			{
				int32_t maxParticles = static_cast<int32_t>(group.emitter.maxParticles);
				if (MyGUI::DragInt("Max Count", maxParticles).valueChanged) {

					group.emitter.maxParticles = static_cast<uint32_t>((std::max)(1, maxParticles));
					changed = true;
				}

			}
			ImGui::Spacing();

			changed |= ParticleGUI::DrawParticleValueFloat("Initial Emission Velocity", group.emitter.speed, MakeDragSetting(0.0f, 10000.0f));
			changed |= ParticleGUI::DrawParticleValueVector3("Emission Offset", group.emitter.emitOffset, MakeDragSetting(-10000.0f, 10000.0f));
		}
		//========================================================================================================================================================
		if (MyGUI::CollapsingHeader("Emitter Shape Settings", false)) {
			MyGUI::ScopedPropertyLabelWidth labelWidth("EmitterShapeSettings");

			// 空間で使える形状だけを選択候補にする
			const bool is2D = session_.GetDraft().space == PrimitiveRenderSpace::Screen2D;
			ParticleEmitterShapeRegistry& shapeRegistry = ParticleEmitterShapeRegistry::GetInstance();
			const std::vector<ParticleEmitterShape> shapes = shapeRegistry.GetShapes(is2D);

			// 空間に合わない形状は先頭へフォールバック
			int32_t currentIndex = 0;
			bool found = false;
			for (int32_t i = 0; i < static_cast<int32_t>(shapes.size()); ++i) {
				if (shapes[i] == group.emitter.shape) { currentIndex = i; found = true; break; }
			}
			if (!found && !shapes.empty()) {

				group.emitter.shape = shapes.front();
				changed = true;
			}

			if (!shapes.empty() && MyGUI::BeginPropertyRow("Emitter Shape")) {

				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
				if (ImGui::BeginCombo("##Value", ImGuiUtility::GetEnumDisplayName("ParticleEmitterShape", EnumAdapter<ParticleEmitterShape>::ToString(shapes[currentIndex])))) {
					for (int32_t i = 0; i < static_cast<int32_t>(shapes.size()); ++i) {
						if (ImGui::Selectable(ImGuiUtility::GetEnumDisplayName("ParticleEmitterShape", EnumAdapter<ParticleEmitterShape>::ToString(shapes[i])), i == currentIndex)) {

							group.emitter.shape = shapes[i];
							changed = true;
						}
					}
					ImGui::EndCombo();
				}
				MyGUI::EndPropertyRow();
			}

			// 形状別パラメータ
			if (const IParticleEmitterShape* shape = shapeRegistry.Find(group.emitter.shape)) {
				changed |= ParticleEditorDescriptorRegistry::GetInstance().DrawEmitterShape(
					group.emitter.shape, *shape, group.emitter);
			}
		}
		//========================================================================================================================================================
		if (MyGUI::CollapsingHeader("Render Settings", false)) {
			MyGUI::ScopedPropertyLabelWidth labelWidth("ParticleRenderSettings");

			if (MyGUI::EnumCombo("Render Space", session_.GetDraft().space).valueChanged) {

				{
					ParticleSystemSettings& effectGroup = group;

					const IParticleEmitterShape* emitterShape =
						ParticleEmitterShapeRegistry::GetInstance().Find(effectGroup.emitter.shape);
					if (session_.GetDraft().space == PrimitiveRenderSpace::Screen2D) {
						if (!emitterShape || !emitterShape->Supports2D()) {
							effectGroup.emitter.shape = ParticleEmitterShape::Circle;
						}
						if (effectGroup.shape != PrimitiveType::Plane && effectGroup.shape != PrimitiveType::Ring) {
							effectGroup.shape = PrimitiveType::Plane;
						}
					} else if (!emitterShape || !emitterShape->Supports3D()) {
						effectGroup.emitter.shape = ParticleEmitterShape::Sphere;
					}
				}
				changed = true;
			}
			changed |= MyGUI::EnumCombo("Shape", group.shape).valueChanged;

			// 形状ごとのパラメータ
			if (const IParticlePrimitiveShapeDrawer* drawer =
				ParticlePrimitiveShapeDrawerRegistry::GetInstance().Find(group.shape)) {
				changed |= drawer->DrawImGui(group);
			}
			// 描画設定
			{
				AssetEditSetting setting{};
				changed |= MyGUI::AssetReferenceField("Model", group.model, assetDatabase, { AssetType::Mesh }, setting).valueChanged;
			}
			changed |= MyGUI::EnumCombo(Engine::GetInspectorLabel(Engine::InspectorFieldID::BlendMode), group.blendMode).valueChanged;
			changed |= MyGUI::EnumCombo(Engine::GetInspectorLabel(Engine::InspectorFieldID::RenderQueue), group.queue).valueChanged;
			// ビルボード軸
			{
				const Axis axes[] = { Axis::X, Axis::Y, Axis::Z };
				const char* axisLabels[] = { "Billboard X", "Billboard Y", "Billboard Z" };
				for (int32_t i = 0; i < 3; ++i) {

					bool enabled = std::find(group.billboardAxes.begin(), group.billboardAxes.end(), axes[i]) != group.billboardAxes.end();
					if (MyGUI::Checkbox(axisLabels[i], enabled)) {

						if (enabled) {
							group.billboardAxes.emplace_back(axes[i]);
						} else {
							std::erase(group.billboardAxes, axes[i]);
						}
						changed = true;
					}
				}
			}

			if (simulationTarget == ParticleSimulationTarget::GPU) changed |= ParticleSurfaceDrawer::Draw(context, group.surface);

			ImGui::SeparatorText("Trail");
			changed |= MyGUI::Checkbox("Render Trails", group.trail.enabled);
			if (group.trail.enabled) {

				changed |= MyGUI::Checkbox("Render Original Shape", group.trail.drawSource);
				const bool keepAfterParticleDeath = group.trail.keepAfterParticleDeath;
				changed |= MyGUI::Checkbox("Keep Trails After Particle Death", group.trail.keepAfterParticleDeath);
				if (!keepAfterParticleDeath && group.trail.keepAfterParticleDeath &&
					group.trail.pointLifetime <= 0.0f) {

					group.trail.pointLifetime = ParticleTrailSettings::kDefaultPointLifetime;
					changed = true;
				}
				changed |= MyGUI::EnumCombo("Method", group.trail.mode).valueChanged;
				changed |= MyGUI::EnumCombo("UV Mode", group.trail.textureMode).valueChanged;
				changed |= MyGUI::DragFloat("Repeat Distance", group.trail.tileLength, MakeDragSetting(0.001f, 100.0f)).valueChanged;
				int32_t capacity = static_cast<int32_t>(group.trail.maxTrails);
				if (MyGUI::DragInt("Max Trails", capacity).valueChanged) { group.trail.maxTrails = (std::max)(1, capacity); changed = true; }
				int32_t budget = static_cast<int32_t>(group.trail.memoryBudgetMB);
				if (MyGUI::DragInt("Point Memory Limit (MB)", budget).valueChanged) { group.trail.memoryBudgetMB = std::clamp(budget, 1, 256); changed = true; }
				changed |= MyGUI::DragFloat("Start Width", group.trail.startWidth, MakeDragSetting(0.0f, 100.0f)).valueChanged;
				changed |= MyGUI::DragFloat("End Width", group.trail.endWidth, MakeDragSetting(0.0f, 100.0f)).valueChanged;
				changed |= MyGUI::ColorEdit("Start Color", group.trail.startColor).valueChanged;
				changed |= MyGUI::ColorEdit("End Color", group.trail.endColor).valueChanged;
				changed |= MyGUI::DragInt("Max Trail Points", group.trail.maxPoints).valueChanged;
				changed |= MyGUI::DragFloat("Min Travel Distance", group.trail.minDistance, MakeDragSetting(0.001f, 100.0f)).valueChanged;
				changed |= MyGUI::DragFloat("Point Lifetime", group.trail.pointLifetime, MakeDragSetting(0.0f, 60.0f)).valueChanged;
				{
					// 未設定なら粒子と同じマテリアルを使う
					AssetEditSetting setting{};
					setting.acceptAsset = [&](AssetID id) {
						std::string message;
						return ValidateParticleMaterialSelection(context, id, message);
					};
					AssetID material = group.trail.material;
					if (MyGUI::AssetReferenceField("Trail Material", material,
						assetDatabase, { AssetType::Material }, setting).valueChanged) {

						std::string message{};
						if (ValidateParticleMaterialSelection(context, material, message)) {
							group.trail.material = material;
							changed = true;
							statusMessage_.clear();
						} else {
							statusMessage_ = "Cannot assign the trail material: " + message;
						}
					}
				}
			}
		}
		ImGui::EndTabItem();
	}
	return changed;
}
