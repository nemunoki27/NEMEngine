using System.Text.Json.Nodes;

namespace NEMEngine;

public sealed partial class Light2D {

	public Vector2[] GetFreeformPoints() {
		JsonArray shape = ComponentSettingsTransfer.Read(native, componentTypeID)["shape"]!.AsArray();
		Vector2[] points = new Vector2[shape.Count];
		for (int i = 0; i < points.Length; ++i) {
			JsonNode point = shape[i]!;
			points[i] = new Vector2(point["x"]!.GetValue<float>(), point["y"]!.GetValue<float>());
		}
		return points;
	}

	public void SetFreeformPoints(ReadOnlySpan<Vector2> points) {
		if (points.Length < 3 || 16 < points.Length) throw new ArgumentOutOfRangeException(nameof(points));

		JsonArray shape = new();
		foreach (Vector2 point in points) {
			if (!float.IsFinite(point.x) || !float.IsFinite(point.y)) throw new ArgumentOutOfRangeException(nameof(points));
			shape.Add(new JsonArray(point.x, point.y));
		}
		ComponentSettingsTransfer.Apply(native, componentTypeID, new JsonObject { ["shape"] = shape });
	}
}
