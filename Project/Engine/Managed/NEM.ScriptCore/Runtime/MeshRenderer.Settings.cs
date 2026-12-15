using System.Text.Json.Nodes;

namespace NEMEngine;

public enum MaterialSurfaceMode { Auto, Opaque, Masked, Transparent }

//============================================================================
//	SubMeshSettings class
//	SubMeshごとの表面と座標を変更する
//============================================================================
public sealed class SubMeshSettings : SettingsObject {

	internal SubMeshSettings(JsonObject values) : base(values) { }
	public UUID stableID => UUID.Parse(Read("stableID", ""));
	public string name { get => Read("name", ""); set => Write("name", value); }
	public bool visible { get => Read("visible", true); set => Write("visible", value); }
	public Material? material { get { var id = ReadAsset("material"); return id.isValid ? new Material(id) : null; } set => WriteAsset("material", value?.assetID ?? AssetGUID.None); }
	public uint sourceSubMeshIndex => Read("sourceSubMeshIndex", 0u);
	public Vector3 sourcePivot => ReadVector3("sourcePivot", Vector3.zero);
	public MaterialSurfaceMode sourceSurfaceMode => ReadEnum("sourceSurfaceMode", MaterialSurfaceMode.Auto);
	public MaterialSurfaceMode surfaceMode { get => ReadEnum("surfaceMode", MaterialSurfaceMode.Auto); set => WriteEnum("surfaceMode", value); }
	public float alphaCutoff { get => Read("alphaCutoff", 0.5f); set => Write("alphaCutoff", Math.Clamp(value, 0f, 1f)); }
	public Vector2 uvPosition { get => ReadVector2("uvPos", Vector2.zero); set => WriteVector2("uvPos", value); }
	public float uvRotation { get => Read("uvRotation", 0f); set => Write("uvRotation", value); }
	public Vector2 uvScale { get => ReadVector2("uvScale", Vector2.one); set => WriteVector2("uvScale", value); }
	public Vector3 localPosition { get => ReadVector3("localPos", Vector3.zero); set => WriteVector3("localPos", value); }
	public Vector3 localRotation { get => ReadVector3("localRotation", Vector3.zero); set => WriteVector3("localRotation", value); }
	public Vector3 localScale { get => ReadVector3("localScale", Vector3.one); set => WriteVector3("localScale", value); }
}

public sealed partial class MeshRenderer {

	public IReadOnlyList<SubMeshSettings> GetSubMeshes() =>
		(ComponentSettingsTransfer.Read(native, componentTypeID)["subMeshes"] as JsonArray ?? new JsonArray())
		.OfType<JsonObject>().Select(value => new SubMeshSettings(value)).ToArray();
	public void SetSubMesh(int index, SubMeshSettings settings) {
		ArgumentNullException.ThrowIfNull(settings);
		if (index < 0) throw new ArgumentOutOfRangeException(nameof(index));
		ComponentSettingsTransfer.Apply(native, componentTypeID, new JsonObject { ["index"] = index, ["value"] = settings.values.DeepClone() });
	}
}

// ペイント済みの面のレイヤーを編集する
public sealed class MaterialPaintLayerSettings : SettingsObject {

	internal MaterialPaintLayerSettings(JsonObject values) : base(values) { }
	public uint channel => Read("channel", 0u);
	public AssetGUID material { get => ReadAsset("paintMaterial"); set => WriteAsset("paintMaterial", value); }
	public bool visible { get => Read("visible", true); set => Write("visible", value); }
	public bool heightBlend { get => Read("heightBlend", false); set => Write("heightBlend", value); }
	public float heightContrast { get => Read("heightContrast", 1f); set => Write("heightContrast", value); }
}

public sealed partial class MaterialPaint {

	public Texture? maskTexture {
		get {
			var id = AssetGUID.Parse(ComponentSettingsTransfer.Read(native, componentTypeID)["maskTexture"]?.GetValue<string>());
			return id.isValid ? new Texture(id) : null;
		}
		set => ComponentSettingsTransfer.Apply(native, componentTypeID, new JsonObject { ["maskTexture"] = value?.assetID.ToString() ?? "" });
	}

	public IReadOnlyList<MaterialPaintLayerSettings> GetLayers() =>
		ComponentSettingsTransfer.Read(native, componentTypeID)["layers"]!.AsArray()
			.OfType<JsonObject>().Select(value => new MaterialPaintLayerSettings(value)).ToArray();

	public void SetLayer(int index, MaterialPaintLayerSettings settings) {
		ArgumentNullException.ThrowIfNull(settings);
		if (index < 0) throw new ArgumentOutOfRangeException(nameof(index));
		ComponentSettingsTransfer.Apply(native, componentTypeID, new JsonObject { ["index"] = index, ["value"] = settings.values.DeepClone() });
	}
}
