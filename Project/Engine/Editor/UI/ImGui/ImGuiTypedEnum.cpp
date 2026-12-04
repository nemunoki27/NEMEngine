#include "ImGuiEnum.h"

//============================================================================
//	ImGuiUtility namespaceMethods
//============================================================================
const char* Engine::ImGuiUtility::GetEnumDisplayName(std::string_view type, const char* name) {

	if (type.ends_with("TextCharAnimationOrder")) {
		if (std::string_view(name) == "Simultaneous") return "Simultaneous";
		if (std::string_view(name) == "LeftToRight") return "Left to Right";
		if (std::string_view(name) == "RightToLeft") return "Right to Left";
		if (std::string_view(name) == "EndsToCenter") return "Edges to Center";
		if (std::string_view(name) == "CenterToEnds") return "Center to Edges";
		if (std::string_view(name) == "Random") return "Random";
		return name;
	}
	if (type.ends_with("TextCharAnimationTiming")) {
		if (std::string_view(name) == "Interval") return "Character Interval";
		if (std::string_view(name) == "TotalDuration") return "Total Duration";
		return name;
	}
	if (type.ends_with("TextCharAnimationLines")) {
		if (std::string_view(name) == "WholeText") return "Whole Text";
		if (std::string_view(name) == "PerLine") return "Per Line";
		return name;
	}
	if (type.ends_with("TextCharAnimationRepeat")) return name;
	if (type.ends_with("ShaderGraphValueType")) {
		const std::string_view value = name;
		if (value == "Float") return "float";
		if (value == "Float2") return "Vector2";
		if (value == "Float3") return "Vector3";
		if (value == "Float4") return "Vector4";
		if (value == "Boolean") return "bool";
		if (value == "Integer") return "int";
		if (value == "Matrix2") return "Matrix2x2";
		if (value == "Matrix3") return "Matrix3x3";
		if (value == "Matrix4") return "Matrix4x4";
		return name;
	}
	if (type.ends_with("ShaderGraphPreviewMode")) {
		const std::string_view value = name;
		if (value == "TwoDimensional") return "2D";
		if (value == "ThreeDimensional") return "3D";
		return name;
	}
	if (type.find("ShaderGraph") != std::string_view::npos) { return name; }
	if (type.ends_with("EasingType") || type.ends_with("CurveInterpolationMode") || type.ends_with("RendererFillMode") ||
		type.ends_with("RendererCullMode") || type.ends_with("RendererDepthComparison") ||
		type.ends_with("RendererStencilOperation") || type.ends_with("BlendMode") ||
		type.ends_with("RenderPhase") || type.ends_with("MaterialSurfaceMode") || type.ends_with("MaterialParameterSemantic") ||
		type.ends_with("ShaderGraphSurfaceMode") || type.ends_with("ShaderGraphDomain") ||
		type.ends_with("ShaderGraphTarget") || type.ends_with("MaterialCreateType") ||
		type.ends_with("PrimitiveType") || type.ends_with("ParticleEmitterShape") || type.ends_with("ParticleValueType") ||
		type.ends_with("ColliderShapeType")) return name;
	if (type.ends_with("PrimitiveRenderSpace") || type.ends_with("Dimension") ||
		type.ends_with("SceneViewMode")) {
		const std::string_view value = name;
		if (value == "Screen2D" || value == "Type2D" || value == "Mode2D") return "2D";
		if (value == "World3D" || value == "Type3D" || value == "Mode3D") return "3D";
	}
	// DirectXの選択肢は型の接頭辞だけを除いて英語で表示する
	if (type.starts_with("D3D12_")) {
		for (const std::string_view prefix : { "D3D12_TEXTURE_ADDRESS_MODE_", "D3D12_TEXTURE_ADDRESS_",
			"D3D12_FILL_MODE_", "D3D12_CULL_MODE_", "D3D12_COMPARISON_FUNC_", "D3D12_COMPARISON_",
			"D3D12_FILTER_", "D3D12_DEPTH_WRITE_MASK_", "D3D12_STATIC_BORDER_COLOR_", "D3D12_STENCIL_OP_" }) {
			if (std::string_view(name).starts_with(prefix)) return name + prefix.size();
		}
		return name;
	}
	if (type.ends_with("AntialiasingMethod")) {
		if (std::string_view(name) == "None") return "None";
		return name;
	}
	if (type.ends_with("SceneViewCameraControlStyle") && std::string_view(name) == "Original") return "Original";
	if (type.ends_with("SceneViewCameraControlSource") && std::string_view(name) == "Disabled") return "Do Not Use";

	if (type.ends_with("ParticleLifeEndMode")) {
		const std::string_view value = name;
		if (value == "Advance") return "Advance to Next Phase";
		if (value == "Clamp") return "Hold";
		if (value == "Reset") return "Restart";
		if (value == "Kill") return "End";
		return name;
	}
	if (type.ends_with("ParticleForceFieldType")) {
		if (std::string_view(name) == "Attraction") return "Attract";
		if (std::string_view(name) == "Repulsion") return "Repel";
		if (std::string_view(name) == "Vortex") return "Vortex";
		if (std::string_view(name) == "Wind") return "Wind";
	}
	if (type.ends_with("ParticleSourceKind")) {
		if (std::string_view(name) == "Analytic") return "Primitive Shape";
		if (std::string_view(name) == "MeshVertex") return "Mesh Vertex";
		if (std::string_view(name) == "MeshEdge") return "Mesh Edge";
		if (std::string_view(name) == "MeshSurface") return "Mesh Surface";
		if (std::string_view(name) == "Texture") return "Image";
		if (std::string_view(name) == "CameraSurface") return "Camera Surface";
	}
	if (type.ends_with("ParticleSourceChannel")) {
		if (std::string_view(name) == "Red") return "Red";
		if (std::string_view(name) == "Green") return "Green";
		if (std::string_view(name) == "Blue") return "Blue";
		if (std::string_view(name) == "Luminance") return "Luminance";
	}
	if (type.ends_with("ParticleVectorFieldPreset")) {
		if (std::string_view(name) == "Wind") return "Wind";
		if (std::string_view(name) == "Vortex") return "Vortex";
		if (std::string_view(name) == "Asset") return "FGA";
	}
	if (type.ends_with("ParticleCollisionResponse")) {
		if (std::string_view(name) == "Bounce") return "Bounce";
		if (std::string_view(name) == "Stop") return "Stop";
		if (std::string_view(name) == "Kill") return "Death";
	}
	return GetDisplayName(name);
}
