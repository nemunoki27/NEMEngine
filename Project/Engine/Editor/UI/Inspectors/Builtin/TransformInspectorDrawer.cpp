#include "TransformInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/World/Components/Transform/TransformComponent.h>
#include <Engine/Core/World/Systems/Transform/TransformWorldUtility.h>
#include <Engine/Editor/Commands/Transform/SetTransformCommand.h>
#include <Engine/Editor/Animation/AnimationPropertyEditCapture.h>
#include <Engine/Editor/Commands/Transform/TransformEditUtility.h>
#include <Engine/Editor/UI/Panels/Core/IEditorPanelHost.h>
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/Utility/EditorSourceNavigation.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>

//============================================================================
//	TransformInspectorDrawer classMethods
//============================================================================
Engine::TransformInspectorDrawer::~TransformInspectorDrawer() {

	RestorePreview();
}

void Engine::TransformInspectorDrawer::Draw(const EditorPanelContext& context, ECSWorld& world, const Entity& entity) {

	// 描画できない場合は何もしない
	if (!CanDraw(world, entity)) {
		return;
	}

	// ドラフトのエンティティが変わった、または編集状態でない場合はワールドからドラフトを更新する
	const UUID stableUUID = world.GetUUID(entity);
	const auto editingWorld = editingWorld_.lock();
	bool shouldSyncFromWorld = !editingWorld || editingWorld != world.GetLifetime() ||
		editingEntityStableUUID_ != stableUUID;
	if (!shouldSyncFromWorld && !isEditing_) {

		const auto& worldTransform = world.GetComponent<TransformComponent>(entity);
		// ワールド側のtransformが外部で変化したらドラフトを同期する
		shouldSyncFromWorld = !SetTransformCommand::NearlyEqualTransform(worldTransform, draftTransform_);
	}
	if (shouldSyncFromWorld) {
		SyncDraftFromWorld(world, entity);
	}

	// 折り畳み中でも編集元を開けるようにする
	const bool headerOpen = DrawInspectorComponentHeader("Transform", "Transform");
	if (ImGui::BeginPopupContextItem()) {
		InspectorDrawerCommon::DrawComponentSourceMenu(GetEditorSourceFile());
		InspectorDrawerCommon::DrawComponentManualMenu("Transform");
		ImGui::EndPopup();
	}
	if (!headerOpen) {
		return;
	}

	// アイテムを操作しているか
	bool anyItemActive = false;

	auto dimensionResult = MyGUI::EnumCombo("Dimension", draftTransform_.dimension);
	if (dimensionResult.valueChanged) {
		previewRequested_ = true;
	}
	anyItemActive |= dimensionResult.anyItemActive;
	commitRequested_ |= dimensionResult.editFinished;

	bool is3D = draftTransform_.dimension == Dimension::Type3D;

	// ドラッグ編集の設定
	FloatEditSetting editSetting{ .minValue = -10000.0f,.maxValue = 10000.0f,.closeOnProperty = false,.reserveRightWidth = 80.0f };
	// ボタンサイズ
	ImVec2 resetButtonSize = ImVec2(editSetting.reserveRightWidth, ImGui::GetFrameHeight());

	//============================================================================
	//	座標編集
	//============================================================================
	{
		editSetting.dragSpeed = is3D ? 0.01f : 1.0f;

		auto editResult = MyGUI::DragVector3("Position", draftTransform_.localPos, editSetting);
		// リセット
		ImGui::SameLine();
		if (ImGui::Button("Reset##DragPosition", resetButtonSize)) {
			draftTransform_.localPos.Init();
			editResult.valueChanged = true;
			editResult.editFinished = true;
		}
		MyGUI::EndPropertyRow();
		if (editResult.valueChanged) {
			draftTransform_.isDirty = true;
			previewRequested_ = true;
		}
		anyItemActive |= editResult.anyItemActive;
		commitRequested_ |= editResult.editFinished;
		ImGui::Separator();
	}
	//============================================================================
	//	回転編集
	//============================================================================
	{
		editSetting.dragSpeed = 0.1f;

		ValueEditResult editResult{};
		if (is3D) {

			editResult = MyGUI::DragVector3("Rotation", draftEulerDegrees_, editSetting);
		} else {

			editSetting.floatAxis = Axis::Z;
			editResult = MyGUI::DragFloat("Rotation", draftEulerDegrees_.z, editSetting);
			editSetting.floatAxis = std::nullopt;
		}
		// リセット
		ImGui::SameLine();
		if (ImGui::Button("Reset##DragRotation", resetButtonSize)) {
			draftEulerDegrees_.Init();
			editResult.valueChanged = true;
			editResult.editFinished = true;
		}
		MyGUI::EndPropertyRow();
		if (editResult.valueChanged) {

			draftTransform_.isDirty = true;
			previewRequested_ = true;
		}
		anyItemActive |= editResult.anyItemActive;
		commitRequested_ |= editResult.editFinished;
		ImGui::Separator();
	}
	//============================================================================
	//	スケール編集
	//============================================================================
	{
		editSetting.dragSpeed = 0.01f;

		ValueEditResult editResult{};
		if (is3D) {

			editResult = MyGUI::DragVector3("Scale", draftTransform_.localScale, editSetting);
		} else {

			Vector2 scale2D{ draftTransform_.localScale.x, draftTransform_.localScale.y };
			editResult = MyGUI::DragVector2("Scale", scale2D, editSetting);
			draftTransform_.localScale.x = scale2D.x;
			draftTransform_.localScale.y = scale2D.y;
		}
		// リセット
		ImGui::SameLine();
		if (ImGui::Button("Reset##DragScale", resetButtonSize)) {
			draftTransform_.localScale = Vector3::AnyInit(1.0f);
			editResult.valueChanged = true;
			editResult.editFinished = true;
		}
		MyGUI::EndPropertyRow();
		if (editResult.valueChanged) {
			draftTransform_.isDirty = true;
			previewRequested_ = true;
		}
		anyItemActive |= editResult.anyItemActive;
		commitRequested_ |= editResult.editFinished;
		ImGui::Separator();
	}

	//============================================================================
	//	親追従設定
	//============================================================================
	{
		// 親エンティティやスキンメッシュのジョイントへ追従する際、回転とスケールを任意で無視できる
		// 座標は常に追従するので位置の無視フラグは設けない
		bool changed = false;
		changed |= MyGUI::Checkbox("Ignore Parent Rotation", draftTransform_.ignoreParentRotation);
		changed |= MyGUI::Checkbox("Ignore Parent Scale", draftTransform_.ignoreParentScale);
		if (changed) {

			draftTransform_.isDirty = true;
			previewRequested_ = true;
			commitRequested_ = true;
		}
		ImGui::Separator();
	}

	// プレビューが必要なら適用
	ApplyPreviewIfNeeded(world, entity);

	//============================================================================
	//	行列
	//============================================================================

	const auto& currentTransform = world.GetComponent<TransformComponent>(entity);
	ResolvedWorldTransform resolved;
	const Matrix4x4& worldMatrix = currentTransform.isDirty &&
		TransformWorldUtility::ResolveWorldTransform(world, entity, resolved) ? resolved.matrix : currentTransform.worldMatrix;
	MyGUI::TextMatrix4x4("World Matrix", worldMatrix);

	// アイテムを操作している場合は編集状態にする
	isEditing_ = anyItemActive;

	// 編集内容の同期
	CommitTransformIfNeeded(context, world, entity);
}

bool Engine::TransformInspectorDrawer::CanDraw(ECSWorld& world, const Entity& entity) const {

	return world.HasComponent<TransformComponent>(entity);
}

void Engine::TransformInspectorDrawer::SyncDraftFromWorld(ECSWorld& world, const Entity& entity) {

	if (!world.IsAlive(entity) || !world.HasComponent<TransformComponent>(entity)) {
		return;
	}

	const UUID stableUUID = world.GetUUID(entity);
	const auto editingWorld = editingWorld_.lock();
	if (!editingWorld || editingWorld != world.GetLifetime() || editingEntityStableUUID_ != stableUUID) {
		RestorePreview();
	}
	const auto& transform = world.GetComponent<TransformComponent>(entity);

	const Vector3 rawEulerDegrees = Quaternion::ToEulerAngles(transform.localRotation);

	draftTransform_ = transform;
	draftTransform_.worldMatrix = transform.worldMatrix;

	if (editingEntityStableUUID_ == stableUUID) {
		draftEulerDegrees_ = Vector3::MakeContinuousDegrees(rawEulerDegrees, draftEulerDegrees_);
	} else {
		draftEulerDegrees_ = rawEulerDegrees;
	}

	editingEntityStableUUID_ = stableUUID;
	editingWorld_ = world.GetLifetime();
	editingWorldPointer_ = &world;

	previewActive_ = false;
	previewRequested_ = false;
	previewBeginTransform_ = {};
}

void Engine::TransformInspectorDrawer::CommitTransformIfNeeded(
	const EditorPanelContext& context, ECSWorld& world, const Entity& entity) {

	if (!commitRequested_) {
		return;
	}
	commitRequested_ = false;

	// エンティティが存在しない、またはトランスフォームコンポーネントがない場合は何もしない
	if (!world.IsAlive(entity) || !world.HasComponent<TransformComponent>(entity)) {
		return;
	}

	// 変更前トランスフォーム
	const TransformComponent beforeTransform = previewActive_ ? previewBeginTransform_ : world.GetComponent<TransformComponent>(entity);
	// 変更後トランスフォーム
	TransformComponent afterTransform = draftTransform_;
	afterTransform.localRotation = Quaternion::Normalize(Quaternion::EulerToQuaternion(draftEulerDegrees_));
	afterTransform.isDirty = true;

	// トランスフォームが変更されていない場合はコマンドを実行せず、ドラフトをワールドから再同期する
	if (SetTransformCommand::NearlyEqualTransform(beforeTransform, afterTransform)) {

		AnimationPropertyEditCapture::Cancel(world, entity, "Transform");
		previewActive_ = false;
		draftTransform_ = afterTransform;
		return;
	}

	// コマンドを作成して実行
	if (AnimationPropertyEditCapture::Commit(world, entity, "Transform")) {
		afterTransform = world.GetComponent<TransformComponent>(entity);
		if (SetTransformCommand::NearlyEqualTransform(beforeTransform, afterTransform)) {
			previewActive_ = false;
			draftTransform_ = afterTransform;
			return;
		}
	}
	context.host->ExecuteEditorCommand(std::make_unique<SetTransformCommand>(entity, beforeTransform, afterTransform));
	previewActive_ = false;
	if (world.IsAlive(entity) && world.HasComponent<TransformComponent>(entity)) {

		draftTransform_ = world.GetComponent<TransformComponent>(entity);
	} else {

		draftTransform_ = afterTransform;
	}
}

void Engine::TransformInspectorDrawer::ApplyPreviewIfNeeded(ECSWorld& world, const Entity& entity) {

	if (!previewRequested_) {
		return;
	}
	previewRequested_ = false;

	if (!world.IsAlive(entity) || !world.HasComponent<TransformComponent>(entity)) {
		return;
	}
	// プレビューがアクティブでない場合はプレビュー開始時のトランスフォームを保存する
	if (!previewActive_) {
		AnimationPropertyEditCapture::Begin(world, entity, "Transform");
		previewBeginTransform_ = world.GetComponent<TransformComponent>(entity);
		previewActive_ = true;
	}

	// プレビュー用のトランスフォームを作成してワールドに即座に適用する
	TransformComponent previewTransform = draftTransform_;
	previewTransform.localRotation = Quaternion::Normalize(Quaternion::EulerToQuaternion(draftEulerDegrees_));
	previewTransform.isDirty = true;
	if (TransformEditUtility::ApplyImmediate(world, entity, previewTransform)) {

		draftTransform_ = previewTransform;
	}
}

void Engine::TransformInspectorDrawer::RestorePreview() {

	const auto lifetime = editingWorld_.lock();
	if (previewActive_ && lifetime && lifetime->IsAlive() && editingWorldPointer_) {
		const Entity entity = editingWorldPointer_->FindByUUID(editingEntityStableUUID_);
		if (editingWorldPointer_->IsAlive(entity) && editingWorldPointer_->HasComponent<TransformComponent>(entity)) {
			AnimationPropertyEditCapture::Cancel(*editingWorldPointer_, entity, "Transform");
			// World切替やPanel破棄では未確定値を残さない
			TransformEditUtility::ApplyImmediate(*editingWorldPointer_, entity, previewBeginTransform_);
		}
	}
	previewActive_ = false;
	previewRequested_ = false;
	previewBeginTransform_ = {};
	editingWorld_.reset();
	editingWorldPointer_ = nullptr;
	editingEntityStableUUID_ = {};
}
