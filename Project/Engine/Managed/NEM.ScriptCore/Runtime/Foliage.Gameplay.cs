using System.Text.Json.Nodes;

namespace NEMEngine;

public sealed partial class FoliageMotion {

	public void Push(Vector3 position, Vector3 direction, float radius, float strength) =>
		FoliageInteraction.Push(native, componentTypeID, position, direction, radius, strength);
}

public record struct FoliageInstance(Vector3 position, Quaternion rotation, float scale = 1f);

public sealed partial class FoliageRenderer {

	public int layerCount => Layer(0, 0, out _);
	public AssetGUID GetLayer(int index) {
		Layer(1, index, out var id);
		return id;
	}
	public int AddLayer(AssetGUID foliage) => Layer(2, 0, out _, foliage);
	public void SetLayer(int index, AssetGUID foliage) => Layer(3, index, out _, foliage);
	public void RemoveLayer(int index) => Layer(4, index, out _);

	public int GetInstanceCount(int layer) => Layer(1, layer, out _);
	public FoliageInstance GetInstance(int layer, int index) {
		Instance(1, layer, index, out var value);
		return value;
	}
	public int AddInstance(int layer, FoliageInstance value) => Instance(2, layer, 0, out _, value);
	public void SetInstance(int layer, int index, FoliageInstance value) => Instance(3, layer, index, out _, value);
	public void RemoveInstance(int layer, int index) => Instance(4, layer, index, out _);

	private unsafe int Layer(int action, int index, out AssetGUID asset, AssetGUID value = default) {
		int result = NativeAPI.FoliageLayer(native, action, index, &value);
		if (result < 0) throw new ArgumentException("植生レイヤーの番号かアセットが無効です");
		asset = value;
		return result;
	}

	private unsafe int Instance(int action, int layer, int index, out FoliageInstance instance, FoliageInstance value = default) {
		var position = NativeVector3.From(value.position);
		var rotation = NativeQuaternion.From(value.rotation);
		float scale = value.scale;
		int result = NativeAPI.FoliageInstance(native, action, layer, index, &position, &rotation, &scale);
		if (result < 0) throw new ArgumentException("植生の番号か配置値が無効です");
		instance = new(position.ToVector3(), rotation.ToQuaternion(), scale);
		return result;
	}


	public void Push(Vector3 position, Vector3 direction, float radius, float strength) =>
		FoliageInteraction.Push(native, componentTypeID, position, direction, radius, strength);
}

internal static class FoliageInteraction {

	internal static void Push(NativeEntity entity, int type, Vector3 position, Vector3 direction, float radius, float strength) {
		if (!float.IsFinite(radius) || radius <= 0) throw new ArgumentOutOfRangeException(nameof(radius));
		if (!float.IsFinite(strength)) throw new ArgumentOutOfRangeException(nameof(strength));
		ComponentSettingsTransfer.Apply(entity, type, new JsonObject { ["push"] = new JsonObject {
			["position"] = WriteVector(position), ["direction"] = WriteVector(direction), ["radius"] = radius, ["strength"] = strength
		}});
	}

	private static JsonObject WriteVector(Vector3 value) {
		if (!float.IsFinite(value.x) || !float.IsFinite(value.y) || !float.IsFinite(value.z))
			throw new ArgumentOutOfRangeException(nameof(value));
		return new JsonObject { ["x"] = value.x, ["y"] = value.y, ["z"] = value.z };
	}
}
