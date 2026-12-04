#include "CanvasInspectorDrawer.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Editor/UI/Inspectors/Common/InspectorDrawerCommon.h>
#include <Engine/Editor/UI/ImGui/ImGuiHelpers.h>
#include "CanvasInputEditing.h"
#include "CanvasNavigationEditing.h"

// c++
#include <algorithm>

//============================================================================
//	CanvasInspectorDrawer classMethods
//============================================================================

Engine::CanvasInspectorDrawer::CanvasInspectorDrawer() : SerializedComponentInspectorDrawer("Canvas", "Canvas") {
}

void Engine::CanvasInspectorDrawer::DrawFields([[maybe_unused]] const EditorPanelContext& context, ECSWorld& world,
	const Entity& entity, bool& anyItemActive) {

	auto& draft = GetDraft();

	// 基準解像度は変更不可
	MyGUI::TextVector2("Reference Resolution", draft.referenceResolution, 1);

	DrawField(anyItemActive, [&]() { return MyGUI::DragInt("Sorting Layer", draft.sortingLayer); });
	DrawField(anyItemActive, [&]() { return MyGUI::DragInt(Engine::GetInspectorLabel(Engine::InspectorFieldID::DrawOrder), draft.order); });
	if (ImGui::IsItemHovered()) {
		ImGui::BeginTooltip();

		Engine::MyGUI::Text("Canvas Controls");

		ImGui::EndTooltip();
	}

	ImGui::Indent();
	if (MyGUI::CollapsingHeader("Input Settings", false)) {
		DrawField(anyItemActive,
			[&]() { return InspectorDrawerCommon::DrawEnumComboField("Block Game Input", draft.inputBlockMode); });
		DrawField(anyItemActive, [&]() {
			int32_t playerIndex = static_cast<int32_t>(draft.playerIndex);
			ValueEditResult result = MyGUI::DragInt("Player Index", playerIndex, {.dragSpeed = 1.0f, .minValue = 0, .maxValue = 3});
			draft.playerIndex = static_cast<uint32_t>(std::clamp(playerIndex, 0, 3));
			return result;
		});
		DrawField(anyItemActive,
			[&]() { return InspectorDrawerCommon::DrawCheckboxField("Enable Input in Edit Mode", draft.inputInEditMode); });
		DrawField(anyItemActive, [&]() {
			return InspectorDrawerCommon::DrawCheckboxField("Block Input After Submit", draft.blockInputAfterSubmit);
		});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat(
				"Repeat Delay", draft.repeatDelay, {.dragSpeed = 0.01f, .minValue = 0.0f, .maxValue = 10.0f});
		});
		DrawField(anyItemActive, [&]() {
			return MyGUI::DragFloat(
				"Repeat Interval", draft.repeatInterval, {.dragSpeed = 0.01f, .minValue = 0.01f, .maxValue = 10.0f});
		});
		DrawField(anyItemActive, [&]() {
			return CanvasNavigationEditing::DrawEntityReference("Initial Active UI", world, draft.firstSelectedLocalFileID);
		});

		DrawField(anyItemActive,
			[&]() { return InspectorDrawerCommon::DrawEnumComboField("Navigation Mode", draft.navigationMode); });
		DrawField(anyItemActive,
			[&]() { return InspectorDrawerCommon::DrawCheckboxField("Wrap Navigation", draft.wrapNavigation); });

		ImGui::Indent();
		if (MyGUI::CollapsingHeader("UI Input Device", false)) {
			DrawField(anyItemActive,
				[&]() { return InspectorDrawerCommon::DrawCheckboxField("Enable Keyboard Input", draft.keyboardInputEnabled); });
			DrawField(anyItemActive,
				[&]() { return InspectorDrawerCommon::DrawCheckboxField("Enable Gamepad Input", draft.gamepadInputEnabled); });

			if (ImGui::BeginTabBar("##CanvasUIInputTabs")) {
				if (ImGui::BeginTabItem("Selection")) {
					ImGui::SeparatorText("Keyboard");
					ImGui::PushID("KeyboardNavigation");
					DrawField(anyItemActive,
						[&]() { return CanvasInputEditing::DrawKeyboardBindings("Up", navigationUpKeys_, KeyDIKCode::UP); });
					DrawField(anyItemActive, [&]() {
						return CanvasInputEditing::DrawKeyboardBindings("Down", navigationDownKeys_, KeyDIKCode::DOWN);
					});
					DrawField(anyItemActive, [&]() {
						return CanvasInputEditing::DrawKeyboardBindings("Left", navigationLeftKeys_, KeyDIKCode::LEFT);
					});
					DrawField(anyItemActive, [&]() {
						return CanvasInputEditing::DrawKeyboardBindings("Right", navigationRightKeys_, KeyDIKCode::RIGHT);
					});
					ImGui::PopID();

					ImGui::SeparatorText("Gamepad");
					ImGui::PushID("GamepadNavigation");
					DrawField(anyItemActive, [&]() {
						return InspectorDrawerCommon::DrawCheckboxField("Use Left Stick", draft.gamepadLeftStickEnabled);
					});
					if (draft.gamepadLeftStickEnabled) {
						DrawField(anyItemActive, [&]() {
							return MyGUI::DragFloat("Stick Dead Zone", draft.stickThreshold,
								{.dragSpeed = 0.01f,
									.minValue = 0.0f,
									.maxValue = 1.0f,
									.flags = ImGuiSliderFlags_AlwaysClamp});
						});
					}
					DrawField(anyItemActive, [&]() {
						return CanvasInputEditing::DrawGamepadBindings(
							"Up", navigationUpGamepadButtons_, GamePadButtons::ARROW_UP);
					});
					DrawField(anyItemActive, [&]() {
						return CanvasInputEditing::DrawGamepadBindings(
							"Down", navigationDownGamepadButtons_, GamePadButtons::ARROW_DOWN);
					});
					DrawField(anyItemActive, [&]() {
						return CanvasInputEditing::DrawGamepadBindings(
							"Left", navigationLeftGamepadButtons_, GamePadButtons::ARROW_LEFT);
					});
					DrawField(anyItemActive, [&]() {
						return CanvasInputEditing::DrawGamepadBindings(
							"Right", navigationRightGamepadButtons_, GamePadButtons::ARROW_RIGHT);
					});
					ImGui::PopID();
					ImGui::EndTabItem();
				}
				if (ImGui::BeginTabItem("Submit")) {
					ImGui::SeparatorText("Keyboard");
					DrawField(anyItemActive,
						[&]() { return CanvasInputEditing::DrawKeyboardBindings("Submit", submitKeys_, KeyDIKCode::RETURN); });
					ImGui::SeparatorText("Gamepad");
					DrawField(anyItemActive, [&]() {
						return CanvasInputEditing::DrawGamepadBindings("Submit", submitGamepadButtons_, GamePadButtons::A);
					});
					ImGui::EndTabItem();
				}
				ImGui::EndTabBar();
			}
		}
		ImGui::Unindent();

		if (draft.navigationMode == CanvasNavigationMode::TransitionTable) {
			ImGui::Indent();
			if (MyGUI::CollapsingHeader("Navigation Table", false)) {
				DrawField(anyItemActive, [&]() {
					int32_t rows = navigationTable_.rows;
					ValueEditResult result = MyGUI::DragInt("Vertical", rows, {.dragSpeed = 1.0f, .minValue = 1});
					if (result.valueChanged) {
						if (!ResizeCanvasNavigationTable(navigationTable_, rows, navigationTable_.columns)) {
							result.valueChanged = false;
						}
					}
					return result;
				});
				DrawField(anyItemActive, [&]() {
					int32_t columns = navigationTable_.columns;
					ValueEditResult result = MyGUI::DragInt("Horizontal", columns, {.dragSpeed = 1.0f, .minValue = 1});
					if (result.valueChanged) {
						if (!ResizeCanvasNavigationTable(navigationTable_, navigationTable_.rows, columns)) {
							result.valueChanged = false;
						}
					}
					return result;
				});
				DrawField(anyItemActive,
					[&]() { return CanvasNavigationEditing::DrawNavigationTable(world, entity, navigationTable_); });
			}
			ImGui::Unindent();
		}
	}
	ImGui::Unindent();
}

void Engine::CanvasInspectorDrawer::OnSyncDraftFromWorld(
	ECSWorld& world, const Entity& entity, const CanvasComponent& component) {

	// 前のEntityの入力設定を解除する
	navigationUpKeys_.clear();
	navigationDownKeys_.clear();
	navigationLeftKeys_.clear();
	navigationRightKeys_.clear();
	navigationUpGamepadButtons_.clear();
	navigationDownGamepadButtons_.clear();
	navigationLeftGamepadButtons_.clear();
	navigationRightGamepadButtons_.clear();
	submitKeys_.clear();
	submitGamepadButtons_.clear();

	// Bufferを機器別の編集配列へ展開する
	for (const CanvasInputBinding& binding : GetCanvasInputBindings(world, entity)) {

		if (binding.device == CanvasInputDevice::Keyboard) {
			const KeyDIKCode key = static_cast<KeyDIKCode>(binding.code);
			switch (binding.action) {
			case CanvasInputAction::Up:
				navigationUpKeys_.emplace_back(key);
				break;
			case CanvasInputAction::Down:
				navigationDownKeys_.emplace_back(key);
				break;
			case CanvasInputAction::Left:
				navigationLeftKeys_.emplace_back(key);
				break;
			case CanvasInputAction::Right:
				navigationRightKeys_.emplace_back(key);
				break;
			case CanvasInputAction::Submit:
				submitKeys_.emplace_back(key);
				break;
			}
			continue;
		}

		const GamePadButtons button = static_cast<GamePadButtons>(binding.code);
		switch (binding.action) {
		case CanvasInputAction::Up:
			navigationUpGamepadButtons_.emplace_back(button);
			break;
		case CanvasInputAction::Down:
			navigationDownGamepadButtons_.emplace_back(button);
			break;
		case CanvasInputAction::Left:
			navigationLeftGamepadButtons_.emplace_back(button);
			break;
		case CanvasInputAction::Right:
			navigationRightGamepadButtons_.emplace_back(button);
			break;
		case CanvasInputAction::Submit:
			submitGamepadButtons_.emplace_back(button);
			break;
		}
	}

	// 遷移表の配置をBufferから復元する
	navigationTable_.rows = component.navigationRows;
	navigationTable_.columns = component.navigationColumns;
	navigationTable_.cells.clear();
	for (const CanvasNavigationCell& cell : GetCanvasNavigationCells(world, entity)) {
		navigationTable_.cells.emplace_back(cell.localFileID);
	}
	ResizeCanvasNavigationTable(navigationTable_, navigationTable_.rows, navigationTable_.columns);
}

void Engine::CanvasInspectorDrawer::SerializeDraft([[maybe_unused]] ECSWorld& world, [[maybe_unused]] const Entity& entity,
	const CanvasComponent& component, nlohmann::json& out) const {

	// 機器別の編集値を保存順へまとめる
	std::vector<CanvasInputBinding> bindings;
	auto appendKeys = [&](CanvasInputAction action, const std::vector<KeyDIKCode>& values) {
		for (KeyDIKCode value : values) {
			bindings.emplace_back(CanvasInputBinding{static_cast<uint16_t>(value), action, CanvasInputDevice::Keyboard});
		}
	};
	auto appendButtons = [&](CanvasInputAction action, const std::vector<GamePadButtons>& values) {
		for (GamePadButtons value : values) {
			bindings.emplace_back(CanvasInputBinding{static_cast<uint16_t>(value), action, CanvasInputDevice::Gamepad});
		}
	};
	appendKeys(CanvasInputAction::Up, navigationUpKeys_);
	appendKeys(CanvasInputAction::Down, navigationDownKeys_);
	appendKeys(CanvasInputAction::Left, navigationLeftKeys_);
	appendKeys(CanvasInputAction::Right, navigationRightKeys_);
	appendKeys(CanvasInputAction::Submit, submitKeys_);
	appendButtons(CanvasInputAction::Up, navigationUpGamepadButtons_);
	appendButtons(CanvasInputAction::Down, navigationDownGamepadButtons_);
	appendButtons(CanvasInputAction::Left, navigationLeftGamepadButtons_);
	appendButtons(CanvasInputAction::Right, navigationRightGamepadButtons_);
	appendButtons(CanvasInputAction::Submit, submitGamepadButtons_);

	// セル配置と表の寸法を一緒に保存する
	std::vector<CanvasNavigationCell> cells;
	cells.reserve(navigationTable_.cells.size());
	for (UUID localFileID : navigationTable_.cells) {
		cells.emplace_back(CanvasNavigationCell{localFileID});
	}

	CanvasComponent serialized = component;
	serialized.navigationRows = navigationTable_.rows;
	serialized.navigationColumns = navigationTable_.columns;
	SerializeCanvas(serialized, bindings, cells, out);
}

void Engine::CanvasInspectorDrawer::ApplyPreview(
	ECSWorld& world, const Entity& entity, const CanvasComponent& previewComponent) {

	if (!world.IsAlive(entity) || !world.HasComponent<CanvasComponent>(entity)) {
		return;
	}

	nlohmann::json data;
	SerializeDraft(world, entity, previewComponent, data);

	// 保存と同じ経路でBufferを更新する
	CanvasComponent::DeserializeECS(world, entity, data, world.GetComponent<CanvasComponent>(entity));
	world.MarkComponentModified<CanvasComponent>(entity);
}
