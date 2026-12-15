using System.Text.Json.Nodes;

namespace NEMEngine;

public enum BeamEndpointMode { Local, World, Object }

public readonly record struct BeamEndpoint(BeamEndpointMode Mode, Vector3 Position, GameObject? Object = null) {

	public static BeamEndpoint Local(Vector3 position) => new(BeamEndpointMode.Local, position);
	public static BeamEndpoint World(Vector3 position) => new(BeamEndpointMode.World, position);
	public static BeamEndpoint OnObject(GameObject? target, Vector3 offset = default) => new(BeamEndpointMode.Object, offset, target);
}

public sealed class BeamAppearance : SettingsObject {

	internal BeamAppearance(JsonObject values) : base(values) { }
	public CurveSettings WidthCurve => new(Child("widthCurve"));

	internal static void Apply(NativeEntity native, int componentTypeID, BeamAppearance appearance) {
		ArgumentNullException.ThrowIfNull(appearance);
		ComponentSettingsTransfer.Apply(native, componentTypeID, new JsonObject {
			["widthCurve"] = appearance.values["widthCurve"]!.DeepClone()
		});
	}
}

public sealed unsafe partial class BeamRenderer {

	public override int sortingLayerID { get => Layer; set => Layer = value; }
	public override int sortingOrder { get => Order; set => Order = value; }

	internal override RendererMaterialAccess GetMaterialAccess() => new(native, RendererMaterialTarget.Beam);

	internal MaterialInstance MaterialInstance => new(gameObject, RendererMaterialTarget.Beam);

	public TimeSourceSettings TimeSource {
		get => ComponentTimeSource.Read(native, componentTypeID);
		set => ComponentTimeSource.Apply(native, componentTypeID, value);
	}

	internal RendererRenderSettings GetRenderSettings() => ComponentRenderSettings.Read(native, componentTypeID);
	internal void SetRenderSettings(RendererRenderSettings settings) => ComponentRenderSettings.Apply(native, componentTypeID, settings);

	public BeamAppearance GetAppearance() => new(ComponentSettingsTransfer.Read(native, componentTypeID));
	public void SetAppearance(BeamAppearance appearance) => BeamAppearance.Apply(native, componentTypeID, appearance);

	public BeamEndpoint Start {
		get => ReadPoint(-1);
		set => WritePoint(-1, value);
	}

	public BeamEndpoint End {
		get => ReadPoint(-2);
		set => WritePoint(-2, value);
	}

	public int WaypointCount => Command(3);
	public BeamEndpoint GetWaypoint(int index) => ReadPoint(ValidateIndex(index));
	public void SetWaypoint(int index, BeamEndpoint point) => WritePoint(ValidateIndex(index), point);
	public void AddWaypoint(BeamEndpoint point) => WritePoint(-3, point);
	public void RemoveWaypoint(int index) {
		if (NativeAPI.EditBeamWaypoints(native, 0, index, 0) == 0) throw new ArgumentOutOfRangeException(nameof(index));
	}
	public void MoveWaypoint(int from, int to) {
		if (NativeAPI.EditBeamWaypoints(native, 1, from, to) == 0) throw new ArgumentOutOfRangeException();
	}

	public void Play() => Command(0);
	public void Stop() => Command(1);
	public bool IsPlaying => Command(2) != 0;

	public bool TryGetHit(out RaycastHit hit, out int segmentIndex) {
		NativeRaycastHit result = default;
		int segment = -1;
		bool found = NativeAPI.GetBeamHit(native, &result, &segment) != 0;
		hit = found ? RaycastHit.From(result) : default;
		segmentIndex = segment;
		return found;
	}

	private static int ValidateIndex(int index) => index < 0 ? throw new ArgumentOutOfRangeException(nameof(index)) : index;

	private BeamEndpoint ReadPoint(int index) {
		int mode;
		NativeVector3 position;
		NativeEntity target;
		if (NativeAPI.ReadBeamEndpoint(native, index, &mode, &position, &target) == 0) throw new ArgumentOutOfRangeException(nameof(index));
		return new((BeamEndpointMode)mode, position.ToVector3(), GameObject.FromNative(target));
	}

	private void WritePoint(int index, BeamEndpoint point) {
		if (NativeAPI.WriteBeamEndpoint(native, index, (int)point.Mode, NativeVector3.From(point.Position), GameObject.RawNative(point.Object)) == 0)
			throw new ArgumentException("座標、経由点の番号、対象オブジェクトのシーンを確認してください", nameof(point));
	}

	private int Command(int command) {
		int result = NativeAPI.BeamCommand(native, command);
		if (result < 0) throw new InvalidOperationException("BeamRendererを取得できません");
		return result;
	}
}
