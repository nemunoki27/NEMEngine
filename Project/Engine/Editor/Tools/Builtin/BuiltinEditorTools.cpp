#include "BuiltinEditorTools.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Tools/Registry/ToolRegistry.h>
#include <Engine/Editor/Tools/Builtin/Animation/AnimationClipTool.h>
#include <Engine/Editor/Tools/Builtin/Timeline/TimelineTool.h>
#include <Engine/Editor/Tools/Builtin/Collision/CollisionManagerTool.h>
#include <Engine/Editor/Tools/Builtin/RenderFeatures/RenderFeatureProfileTool.h>
#include <Engine/Editor/Tools/Builtin/Material/MaterialEditorTool.h>
#include <Engine/Editor/Tools/Builtin/MaterialPaint/MaterialPaintTool.h>
#include <Engine/Editor/Tools/Builtin/Foliage/FoliagePlacementTool.h>
#include <Engine/Editor/Tools/Builtin/Texture/SeamlessTextureTool.h>
#include <Engine/Editor/UI/Inspectors/Particle/ParticleEmitterDebugDraw.h>
#include <Engine/Editor/Tools/Builtin/ShaderGraph/ShaderGraphEditorTool.h>
#include <Engine/Editor/Tools/Builtin/Settings/TagManagerTool.h>
#include <Engine/Editor/Tools/Builtin/Input/InputDeviceTool.h>
#include <Engine/Editor/Tools/Builtin/Placement/LogicPlacementTool.h>
#include <Engine/Editor/Tools/Builtin/Scripting/ScriptBuildDiagnosticsTool.h>
#include <Engine/Editor/Tools/Builtin/Scripting/ScriptExceptionListTool.h>
#include <Engine/Editor/Tools/Builtin/Scripting/ScriptExecutionOrderTool.h>
#include <Engine/Editor/Tools/Builtin/Scripting/ScriptProfilerTool.h>
#include <Engine/Editor/Tools/Builtin/Camera/SceneViewCameraController.h>

// c++
#include <memory>
#include <string>

//============================================================================
//	BuiltinEditorTools functions
//============================================================================
namespace {

	// 既に登録済みならそのまま使い、未登録の場合だけ追加する
	template <typename T>
	void RegisterBuiltinEditorTool() {

		auto tool = std::make_unique<T>();
		const std::string id = tool->GetDescriptor().id;
		if (Engine::ToolRegistry::GetInstance().Find(id)) {
			return;
		}

		Engine::ToolRegistry::GetInstance().Register(std::move(tool));
	}
}

void Engine::RegisterBuiltinEditorTools() {

	// 発生形状の補助描画をEditorへ接続する
#if defined(_DEBUG) || defined(_DEVELOPBUILD)
	// LineRendererを使用できる構成だけ補助線を接続する
	ParticleEmitterShapeRegistry::GetInstance().SetDebugDrawFunction(&ParticleEmitterDebugDraw::Draw);
#endif

	RegisterBuiltinEditorTool<SceneViewCameraController>();
	RegisterBuiltinEditorTool<CollisionManagerTool>();
	RegisterBuiltinEditorTool<AnimationClipTool>();
	RegisterBuiltinEditorTool<TimelineTool>();
	RegisterBuiltinEditorTool<RenderFeatureProfileTool>();
	RegisterBuiltinEditorTool<MaterialEditorTool>();
	RegisterBuiltinEditorTool<MaterialPaintTool>();
	RegisterBuiltinEditorTool<FoliagePlacementTool>();
	RegisterBuiltinEditorTool<SeamlessTextureTool>();
	RegisterBuiltinEditorTool<ShaderGraphEditorTool>();
	RegisterBuiltinEditorTool<TagManagerTool>();
	RegisterBuiltinEditorTool<LogicPlacementTool>();
	RegisterBuiltinEditorTool<ScriptExecutionOrderTool>();
	RegisterBuiltinEditorTool<ScriptProfilerTool>();
	RegisterBuiltinEditorTool<InputDeviceTool>();
}
