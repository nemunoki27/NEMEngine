using System.Text.Json.Nodes;

namespace NEMEngine;

// 曲線の編集結果はSetAppearanceでまとめて適用する
public sealed class TrailAppearance : SettingsObject {

	internal TrailAppearance(JsonObject values) : base(values) { }
	public CurveSettings WidthCurve => new(Child("widthCurve"));
	public CurveChannelsSettings ColorGradient => new(values, "colorGradient", 4);

	internal static void Apply(NativeEntity native, int componentTypeID, TrailAppearance appearance) {
		ArgumentNullException.ThrowIfNull(appearance);
		ComponentSettingsTransfer.Apply(native, componentTypeID, new JsonObject {
			["widthCurve"] = appearance.values["widthCurve"]!.DeepClone(),
			["colorGradient"] = appearance.values["colorGradient"]!.DeepClone()
		});
	}
}

public sealed unsafe partial class TrailRenderer {

	public override int sortingLayerID { get => Layer; set => Layer = value; }
	public override int sortingOrder { get => Order; set => Order = value; }

	internal override RendererMaterialAccess GetMaterialAccess() => new(native, RendererMaterialTarget.Trail);

	internal MaterialInstance MaterialInstance => new(gameObject, RendererMaterialTarget.Trail);

	public bool Emitting {
		get => Command(5) != 0;
		set => Command(value ? 3 : 4);
	}
	public int PositionCount => Command(6);

	public GameObject? Root {
		get => GameObject.FromNative(NativeAPI.GetTrailEndpoint(native, 0));
		set => SetEndpoint(0, value);
	}
	public GameObject? Tip {
		get => GameObject.FromNative(NativeAPI.GetTrailEndpoint(native, 1));
		set => SetEndpoint(1, value);
	}

	public TimeSourceSettings TimeSource {
		get => ComponentTimeSource.Read(native, componentTypeID);
		set => ComponentTimeSource.Apply(native, componentTypeID, value);
	}

	internal RendererRenderSettings GetRenderSettings() => ComponentRenderSettings.Read(native, componentTypeID);
	internal void SetRenderSettings(RendererRenderSettings settings) => ComponentRenderSettings.Apply(native, componentTypeID, settings);

	public TrailAppearance GetAppearance() => new(ComponentSettingsTransfer.Read(native, componentTypeID));
	public void SetAppearance(TrailAppearance appearance) => TrailAppearance.Apply(native, componentTypeID, appearance);

	public void Clear() => Command(0);
	public void AddPosition(Vector3 position) => Command(1, position);
	public void AddSegment(Vector3 root, Vector3 tip) => Command(2, root, tip);

	private int Command(int command, Vector3 a = default, Vector3 b = default) {
		int result = NativeAPI.TrailCommand(native, command, NativeVector3.From(a), NativeVector3.From(b));
		if (result < 0) throw new InvalidOperationException("TrailRendererの操作に失敗しました。描画方式と座標を確認してください");
		return result;
	}

	private void SetEndpoint(int tip, GameObject? point) {
		if (NativeAPI.SetTrailEndpoint(native, tip, GameObject.RawNative(point)) == 0)
			throw new ArgumentException("同じシーンの有効なオブジェクトを指定してください", nameof(point));
	}
}
