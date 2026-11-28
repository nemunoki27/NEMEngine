#pragma once

#include <Engine/Core/Foundation/Math/Matrix4x4.h>
#include <Engine/Core/Foundation/Math/Vector3.h>
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace Engine::SurfaceBrushOverlay {

	inline ImVec2 ToScreen(const Vector3& position, const Matrix4x4& matrix, ImVec2 origin, ImVec2 size) {

		const Vector3 ndc = Vector3::Transform(position, matrix);
		return {origin.x + (0.5f + 0.5f * ndc.x) * size.x, origin.y + (0.5f - 0.5f * ndc.y) * size.y};
	}

	inline void DrawCircle(const Vector3& center, Vector3 normal, float radius, const Matrix4x4& matrix,
		ImVec2 origin, ImVec2 size, ImU32 color) {

		const Vector3 right = Vector3::Cross(std::abs(normal.y) < 0.9f ? Vector3(0,1,0) : Vector3(0,0,1), normal).Normalize();
		const Vector3 up = Vector3::Cross(normal, right);
		constexpr int segments = 48;
		Vector3 ring[segments];
		ImVec2 points[segments];
		float depths[segments][2];
		bool allVisible = true;
		for (int i = 0; i < segments; ++i) {
			const float angle = (2 * std::numbers::pi_v<float> * i) / segments;
			const Vector3 p = center + right * (radius * std::cos(angle)) + up * (radius * std::sin(angle));
			ring[i] = p;
			const float z = p.x * matrix.m[0][2] + p.y * matrix.m[1][2] + p.z * matrix.m[2][2] + matrix.m[3][2];
			const float w = p.x * matrix.m[0][3] + p.y * matrix.m[1][3] + p.z * matrix.m[2][3] + matrix.m[3][3];
			depths[i][0] = z;
			depths[i][1] = w - z;
			if (0 <= z && z <= w) points[i] = ToScreen(p, matrix, origin, size);
			else allVisible = false;
		}
		auto* draw = ImGui::GetWindowDrawList();
		if (allVisible) {
			draw->AddPolyline(points, segments, color, ImDrawFlags_Closed, 1.5f);
			return;
		}

		// カメラの手前をまたぐ線分は透視除算の前に切る
		for (int i = 0; i < segments; ++i) {
			const int next = (i + 1) % segments;
			float begin = 0, end = 1;
			for (int plane = 0; plane < 2; ++plane) {
				const float a = depths[i][plane], b = depths[next][plane];
				if (a < 0 && b < 0) { end = 0; break; }
				if (a < 0) begin = (std::max)(begin, a / (a - b));
				if (b < 0) end = (std::min)(end, a / (a - b));
			}
			if (begin < end) {
				draw->AddLine(ToScreen(Vector3::Lerp(ring[i], ring[next], begin), matrix, origin, size),
					ToScreen(Vector3::Lerp(ring[i], ring[next], end), matrix, origin, size), color, 1.5f);
			}
		}
	}
}
