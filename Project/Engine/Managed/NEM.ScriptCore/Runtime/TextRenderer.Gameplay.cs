namespace NEMEngine;

// 自動生成される TextRenderer wrapper の gameplay method 拡張（生成ファイルは編集しない）。
// マテリアルの color を C# から get/set する。パラメータ名は color→baseColor→albedo の順で自動解決する。
public sealed partial class TextRenderer {

	private RendererMaterialAccess materialAccess => new(native, RendererMaterialTarget.Text, 1);
	public Material? sharedMaterial { get => materialAccess.Read(0, false); set => materialAccess.Write(0, value); }
	public Material? material { get => materialAccess.Read(0, true); set => materialAccess.Write(0, value); }
	public Material?[] sharedMaterials { get => materialAccess.ReadAll(false); set => materialAccess.WriteAll(value); }
	public Material?[] materials { get => materialAccess.ReadAll(true); set => materialAccess.WriteAll(value); }
	public void SetPropertyBlock(MaterialPropertyBlock? block, int materialIndex = -1) => materialAccess.WriteBlock(block, materialIndex);
	public void GetPropertyBlock(MaterialPropertyBlock block, int materialIndex = -1) => materialAccess.ReadBlock(block, materialIndex);


    public DynamicBuffer<TextCharacterTransform> CharacterTransforms =>
        gameObject.GetBuffer<TextCharacterTransform>();

    public MaterialInstance MaterialInstance =>
        new(gameObject, RendererMaterialTarget.Text);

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
}
