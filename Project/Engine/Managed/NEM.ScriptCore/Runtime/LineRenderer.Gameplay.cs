using System;

namespace NEMEngine;

// 自動生成されるLineRenderer拡張
public sealed partial class LineRenderer {

	private RendererMaterialAccess materialAccess => new(native, RendererMaterialTarget.Line, 1);
	public Material? sharedMaterial { get => materialAccess.Read(0, false); set => materialAccess.Write(0, value); }
	public Material? material { get => materialAccess.Read(0, true); set => materialAccess.Write(0, value); }
	public Material?[] sharedMaterials { get => materialAccess.ReadAll(false); set => materialAccess.WriteAll(value); }
	public Material?[] materials { get => materialAccess.ReadAll(true); set => materialAccess.WriteAll(value); }
	public void SetPropertyBlock(MaterialPropertyBlock? block, int materialIndex = -1) => materialAccess.WriteBlock(block, materialIndex);
	public void GetPropertyBlock(MaterialPropertyBlock block, int materialIndex = -1) => materialAccess.ReadBlock(block, materialIndex);


    public DynamicBuffer<LineRendererPoint> Points =>
        gameObject.GetBuffer<LineRendererPoint>();

    public MaterialInstance MaterialInstance =>
        new(gameObject, RendererMaterialTarget.Line);

    public void SetColor(Color4 color) {
        MaterialInstance.SetColor(MaterialParameterIDs.BaseColor, MaterialParameterNames.BaseColor, color);
    }

    public Color4 GetColor() {
        return MaterialInstance.TryGetColor(MaterialParameterNames.BaseColor, out Color4 color)
            ? color
            : new Color4(1.0f, 1.0f, 1.0f, 1.0f);
    }

    // 末尾へ1点追加し、indexを採番したLinePointを返す。後でUpdatePointに渡して更新できる
    public LinePoint AddPoint(LinePoint point) {
        point.index = NativeRenderingAPI.LineAddComponentPoint(native, point);
        return point;
    }

    // 末尾へ1点追加し、indexを採番したLinePointを返す
    public LinePoint AddPoint(Vector3 position, Color4 color, float thickness = 1.0f) {
        return AddPoint(new LinePoint(position, color, thickness));
    }

    // AddPointで得たLinePointのindexの点を、座標・色・太さごと更新する
    public void UpdatePoint(LinePoint point) {
        NativeRenderingAPI.LineUpdateComponentPoint(native, point);
    }

    // 点列を差し替える。loopで始点と終点をつなぐ
    public void SetPoints(ReadOnlySpan<LinePoint> points, bool loop = false) {
        NativeRenderingAPI.LineSetComponentPoints(native, points, loop);
    }

    // 点列をクリアする
    public void Clear() {
        NativeRenderingAPI.LineSetComponentPoints(native, ReadOnlySpan<LinePoint>.Empty, false);
    }
}
