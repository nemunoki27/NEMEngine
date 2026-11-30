namespace NEMEngine;

// 自動生成される PrimitiveRenderer wrapper の gameplay method 拡張（生成ファイルは編集しない）。
// 形状ごとのパラメータは prim.Ring.EndAngle のようにネストしたアクセサ経由で扱う。
// 低レベルの生成 property（PlaneSize 等）は internal なので、ここから委譲する。
public enum Primitive2DType {
    Plane,
    Ring,
}

public sealed partial class PrimitiveRenderer {

    public Primitive2DType Type {
        get => NativeType == PrimitiveType.Ring ? Primitive2DType.Ring : Primitive2DType.Plane;
        set => NativeType = value == Primitive2DType.Ring ? PrimitiveType.Ring : PrimitiveType.Plane;
    }

	private RendererMaterialAccess materialAccess => new(native, RendererMaterialTarget.Primitive, 1);
	public Material? sharedMaterial { get => materialAccess.Read(0, false); set => materialAccess.Write(0, value); }
	public Material? material { get => materialAccess.Read(0, true); set => materialAccess.Write(0, value); }
	public Material?[] sharedMaterials { get => materialAccess.ReadAll(false); set => materialAccess.WriteAll(value); }
	public Material?[] materials { get => materialAccess.ReadAll(true); set => materialAccess.WriteAll(value); }
	public void SetPropertyBlock(MaterialPropertyBlock? block, int materialIndex = -1) => materialAccess.WriteBlock(block, materialIndex);
	public void GetPropertyBlock(MaterialPropertyBlock block, int materialIndex = -1) => materialAccess.ReadBlock(block, materialIndex);


    public MaterialInstance MaterialInstance =>
        new(gameObject, RendererMaterialTarget.Primitive);

    // 形状ごとのアクセサ、生成 wrapper 1 つにつき遅延生成してキャッシュする
    private PlaneAccessor? plane_;
    private RingAccessor? ring_;

    public PlaneAccessor Plane => plane_ ??= new PlaneAccessor(this);
    public RingAccessor Ring => ring_ ??= new RingAccessor(this);

    // マテリアル color を上書きする。
    public void SetColor(Color4 color) {
        MaterialInstance.SetColor(MaterialParameterIDs.BaseColor, MaterialParameterNames.BaseColor, color);
    }
    public void SetColor(Color3 color) {
        SetColor(new Color4(color.r, color.g, color.b, 1.0f));
    }

    // 現在のマテリアル color を取得する。
    public Color4 GetColor() {
        return MaterialInstance.TryGetColor(MaterialParameterNames.BaseColor, out Color4 color)
            ? color
            : new Color4(1.0f, 1.0f, 1.0f, 1.0f);
    }

    // Plane 形状パラメータ
    public sealed class PlaneAccessor {
        private readonly PrimitiveRenderer r;
        internal PlaneAccessor(PrimitiveRenderer r) { this.r = r; }
        public Vector2 Size { get => r.PlaneSize; set => r.PlaneSize = value; }
        public Vector2 Pivot { get => r.PlanePivot; set => r.PlanePivot = value; }
        public PrimitivePlaneAxis Axis { get => r.PlaneAxis; set => r.PlaneAxis = value; }
        public int DivideX { get => r.PlaneDivideX; set => r.PlaneDivideX = value; }
        public int DivideY { get => r.PlaneDivideY; set => r.PlaneDivideY = value; }
    }

    // Ring 形状パラメータ
    public sealed class RingAccessor {
        private readonly PrimitiveRenderer r;
        internal RingAccessor(PrimitiveRenderer r) { this.r = r; }
        public float OuterRadius { get => r.RingOuterRadius; set => r.RingOuterRadius = value; }
        public float InnerRadius { get => r.RingInnerRadius; set => r.RingInnerRadius = value; }
        public float StartAngle { get => r.RingStartAngle; set => r.RingStartAngle = value; }
        public float EndAngle { get => r.RingEndAngle; set => r.RingEndAngle = value; }
        public int Divide { get => r.RingDivide; set => r.RingDivide = value; }
    }

}
