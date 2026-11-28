using System.Text.Json.Nodes;

namespace NEMEngine;

public sealed partial class FoliageMotion {

	public void Push(Vector3 position, Vector3 direction, float radius, float strength) =>
		FoliageInteraction.Push(native, componentTypeID, position, direction, radius, strength);
}

public sealed partial class FoliageRenderer {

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
