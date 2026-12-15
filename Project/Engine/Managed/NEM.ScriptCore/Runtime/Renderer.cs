namespace NEMEngine;

// 描画コンポーネントでマテリアル操作を共有する
public abstract class Renderer : Component {

	internal abstract RendererMaterialAccess GetMaterialAccess();

	public virtual int sortingLayerID { get => 0; set => throw new NotSupportedException($"{GetType().Name} は sortingLayerID に対応していません"); }
	public virtual int sortingOrder { get => 0; set => throw new NotSupportedException($"{GetType().Name} は sortingOrder に対応していません"); }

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
