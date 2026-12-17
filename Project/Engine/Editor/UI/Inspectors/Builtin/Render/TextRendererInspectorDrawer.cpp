#include "TextRendererInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Common/MaterialParameterEditor.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include <Engine/Editor/Assets/Importer/Font/MSDFFontGenerator.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Editor/Core/EditorContext.h>
#include <Engine/Core/Foundation/Diagnostics/Log.h>

//============================================================================
//	TextRendererInspectorDrawer classMethods
//============================================================================
void Engine::TextRendererInspectorDrawer::DrawFields(const EditorPanelContext& context,
	ECSWorld& world, const Entity& entity, bool& anyItemActive) {

	bool textChanged = false;
	bool otherFieldChanged = false;
	charTransformChanged_ = false;
	const auto applyField = [&](const ValueEditResult& result) {
		otherFieldChanged |= result.valueChanged;
		PushEditResult(result, anyItemActive);
	};
	const auto drawField = [&](auto&& draw) { applyField(draw()); };

	// ドラフトコンポーネントを参照
	auto& draft = GetDraft();
	InspectorDrawerCommon::DrawCommonRenderFields(drawField, draft.layer, draft.order);
	drawField([&]() {
		AssetEditSetting setting{};
		setting.defaultAssetID = InspectorDrawerCommon::ResolveDefaultMaterial(context, DefaultMaterialSlot::Text);
		return MyGUI::AssetReferenceField("Material", draft.material,
			context.editorContext->assetDatabase, { AssetType::Material }, setting);
		});
	const auto materialEdit = materialParameterDrawer_.DrawOverrides(context, draft.material,
		InspectorDrawerCommon::ResolveDefaultMaterial(context, DefaultMaterialSlot::Text), draft.materialOverrides, draft.materialInstance);
	PushEditResult(materialEdit, anyItemActive);

	//============================================================================
	//	アセットファイル
	//============================================================================
	{
		const AssetID previousFont = draft.font;
		drawField([&]() {
			return MyGUI::AssetReferenceField("Font", draft.font,
				context.editorContext->assetDatabase, { AssetType::Font });
			});
		// ソースFontを生成済みの参照へ置き換える
		ResolveFontSourceDrop(context, previousFont);
		otherFieldChanged |= previousFont != draft.font;
	}
	//============================================================================
	//	テキスト見た目パラメータ
	//============================================================================
	{
		const auto textEdit = MyGUI::InputText("Text", draft.text, { .multiLine = true });
		if (AnimationPropertyEditCapture::HasRecorder(world)) {
			textChanged = textEdit.valueChanged;
			PushEditResult(textEdit, anyItemActive);
		} else {
			anyItemActive |= textEdit.anyItemActive;
			if (textEdit.itemActivated || !textEdit.anyItemActive) textEditGroup_ = {};
			if (textEdit.valueChanged) {
				const auto& previous = world.GetComponent<TextRendererComponent>(entity).text;
				if (previous != draft.text) {
					if (!textEditGroup_) textEditGroup_ = UUID::New();
					if (!context.host->ExecuteEditorCommand(std::make_unique<SetSerializedComponentCommand>(
						entity, previous, draft.text, textEditGroup_))) draft.text = previous;
				}
			}
		}
		drawField([&]() {
			return MyGUI::DragFloat("Font Size", draft.fontSize,
				{ .dragSpeed = 0.1f, .minValue = 0.0f, .maxValue = 10000.0f });
			});
		drawField([&]() {
			return MyGUI::DragFloat("Character Interval", draft.charSpacing,
				{ .dragSpeed = 0.01f, .minValue = -1000.0f, .maxValue = 1000.0f });
			});
		drawField([&]() {
			return MyGUI::DragVector2("Pivot", draft.pivot,
				{ .dragSpeed = 0.01f, .minValue = -1.0f, .maxValue = 1.0f });
			});
		drawField([&]() {
			return InspectorDrawerCommon::DrawCheckboxField("Apply UV per Character", draft.uvPerCharacter);
			});
		drawField([&]() {
			return InspectorDrawerCommon::DrawEnumComboField("Render Dimension", draft.dimension);
			});
		// ワールドスケールは3D描画でのみ意味を持つので2Dでは表示しない
		if (draft.dimension == Dimension::Type3D) {
			drawField([&]() {
				return MyGUI::DragFloat("World Scale", draft.worldScale,
					{ .dragSpeed = 0.001f, .minValue = 0.0001f, .maxValue = 1000.0f });
				});
		}
	}

	//============================================================================
	//	文字ごとのトランスフォーム
	//============================================================================
	ImGui::Indent();
	if (MyGUI::CollapsingHeader("Per-Character Transforms", false)) {
		drawField([&]() {
			return MyGUI::DragVector2("Character Pivot", draft.charPivot,
				{ .dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 1.0f });
			});

		// 表示中のグリフ数に合わせて行を用意する、値を編集したときだけコミットされる
		// 非表示などでレイアウト未生成のときはサイズ0で潰さず保存済みデータを温存する
		const size_t glyphCount = GetTextLayoutGlyphs(world, entity).size();
		if (glyphCount == 0) {

			Engine::MyGUI::Text("No visible characters");
		} else {

			for (size_t i = 0; i < glyphCount; ++i) {

				TextCharTransform charTransform = i < charTransformDraft_.size() ? charTransformDraft_[i] : TextCharTransform{};
				ImGui::PushID(static_cast<int>(i));
				if (ImGui::TreeNode("CharTransform", "Character %zu", i)) {

					bool changed = false;
					const auto editTransform = [&](const ValueEditResult& result) {
						changed |= result.valueChanged;
						applyField(result);
					};

					editTransform(MyGUI::DragVector2("Position", charTransform.translation,
						{ .dragSpeed = 0.1f, .minValue = -100000.0f, .maxValue = 100000.0f }));
					editTransform(MyGUI::DragFloat("Rotation", charTransform.rotation,
						{ .dragSpeed = 0.5f, .minValue = -100000.0f, .maxValue = 100000.0f }));
					editTransform(MyGUI::DragVector2("Scale", charTransform.scale,
						{ .dragSpeed = 0.01f, .minValue = -100000.0f, .maxValue = 100000.0f }));
					if (changed) {
						if (charTransformDraft_.size() <= i) charTransformDraft_.resize(i + 1);
						charTransformDraft_[i] = charTransform;
						charTransformChanged_ = true;
					}
					ImGui::TreePop();
				}
				ImGui::PopID();
			}
		}
	}
	ImGui::Unindent();
	textOnlyPreview_ = textChanged && !otherFieldChanged && !materialEdit.valueChanged;
	materialOnlyPreview_ = materialEdit.valueChanged && !textChanged && !otherFieldChanged;
}

void Engine::TextRendererInspectorDrawer::OnSyncDraftFromWorld(
	ECSWorld& world, const Entity& entity,
	[[maybe_unused]] const TextRendererComponent& component) {

	const std::span<const TextCharTransform> transforms =
		GetTextCharTransforms(world, entity);
	charTransformDraft_.assign(transforms.begin(), transforms.end());
}

void Engine::TextRendererInspectorDrawer::SerializeDraft(
	[[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity,
	const TextRendererComponent& component, nlohmann::json& out) const {

	SerializeTextRenderer(component, charTransformDraft_, out);
}

void Engine::TextRendererInspectorDrawer::ApplyPreview(
	ECSWorld& world, const Entity& entity,
	const TextRendererComponent& previewComponent) {

	if (!world.IsAlive(entity) ||
		!world.HasComponent<TextRendererComponent>(entity)) {
		return;
	}
	if (materialOnlyPreview_) {
		world.GetComponent<TextRendererComponent>(entity).materialOverrides = previewComponent.materialOverrides;
		world.MarkComponentModified<TextRendererComponent>(entity);
		return;
	}
	if (textOnlyPreview_) {
		SetTextRendererText(world, entity, previewComponent.text);
		return;
	}
	world.GetComponent<TextRendererComponent>(entity) = previewComponent;
	if (charTransformChanged_) SetTextCharTransforms(world, entity, charTransformDraft_);
	InvalidateTextLayout(world, entity);
	world.MarkComponentModified<TextRendererComponent>(entity);
}

void Engine::TextRendererInspectorDrawer::ResolveFontSourceDrop(const EditorPanelContext& context, AssetID previousFont) {

	auto& draft = GetDraft();

	AssetDatabase* database = context.editorContext ? context.editorContext->assetDatabase : nullptr;
	if (!database || !draft.font) {
		return;
	}

	// 生成済みFontは再生成しない
	const AssetMeta* meta = database->Find(draft.font);
	if (!meta || !MSDFFontGenerator::IsFontSourceExtension(meta->assetPath)) {
		return;
	}

	// 生成失敗時は変更前の参照へ戻す
	const std::filesystem::path sourcePath = database->ResolveFullPath(draft.font);
	const MSDFFontGenerator::Result result = MSDFFontGenerator::EnsureGenerated(*database, sourcePath, false);
	if (result.success) {

		draft.font = result.fontAssetID;
	} else {

		Logger::Output(LogType::Engine, spdlog::level::warn,
			"[TextRendererInspector] Font生成に失敗しました {}", result.message);
		draft.font = previousFont == draft.font ? AssetID{} : previousFont;
	}
	RequestCommit();
}
