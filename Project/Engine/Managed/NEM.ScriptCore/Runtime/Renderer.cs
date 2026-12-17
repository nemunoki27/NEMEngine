namespace NEMEngine;

public enum RendererColorMode { Inherit, Multiply, Override }

// 描画コンポーネントでマテリアル操作を共有する
public abstract class Renderer : Component {

	internal abstract RendererMaterialAccess GetMaterialAccess();

	public virtual int sortingLayerID { get => 0; set => throw new NotSupportedException($"{GetType().Name} は sortingLayerID に対応していません"); }
	public virtual int sortingOrder { get => 0; set => throw new NotSupportedException($"{GetType().Name} は sortingOrder に対応していません"); }

	public RendererColorMode colorMode {
		get => GetMaterialAccess().ReadColorMode();
		set => GetMaterialAccess().WriteColorMode(value);
	}

	// 継承中に色を直接指定すると、そのRendererだけの上書きに切り替える
	public Color4 color {
		get => GetMaterialAccess().ReadColor();
		set => GetMaterialAccess().WriteColor(value);
	}

	public Material? material { get => GetMaterialAccess().Read(0, true); set => GetMaterialAccess().Write(0, value); }
	public Material? sharedMaterial { get => GetMaterialAccess().Read(0, false); set => GetMaterialAccess().Write(0, value); }
	public Material?[] materials { get => GetMaterialAccess().ReadAll(true); set => GetMaterialAccess().WriteAll(value); }
	public Material?[] sharedMaterials { get => GetMaterialAccess().ReadAll(false); set => GetMaterialAccess().WriteAll(value); }

	public void SetPropertyBlock(MaterialPropertyBlock? properties) => GetMaterialAccess().WriteBlock(properties, -1);
	public void SetPropertyBlock(MaterialPropertyBlock? properties, int materialIndex) =>
		GetMaterialAccess().WriteBlock(properties, materialIndex);
	public void GetPropertyBlock(MaterialPropertyBlock properties) => GetMaterialAccess().ReadBlock(properties, -1);
	public void GetPropertyBlock(MaterialPropertyBlock properties, int materialIndex) =>
		GetMaterialAccess().ReadBlock(properties, materialIndex);
}

public sealed partial class SkyboxRenderer {

	internal override RendererMaterialAccess GetMaterialAccess() => new(native, RendererMaterialTarget.Skybox);
}

public sealed class ParticleSystemRenderer : Renderer {

	internal ParticleSystemRenderer(GameObject owner) { gameObject = owner; }
	public override int sortingLayerID { get => gameObject.GetComponent<ParticleSystem>()!.Layer; set => gameObject.GetComponent<ParticleSystem>()!.Layer = value; }
	public override int sortingOrder { get => gameObject.GetComponent<ParticleSystem>()!.Order; set => gameObject.GetComponent<ParticleSystem>()!.Order = value; }
	internal override RendererMaterialAccess GetMaterialAccess() => new(native, RendererMaterialTarget.Particle);
}
