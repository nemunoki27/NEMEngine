namespace NEMEngine;

[NativeAssetType("Shader")]
public sealed class Shader : Asset {

	private static readonly object gate = new();
	private static readonly Dictionary<string, int> propertyIDs = new(StringComparer.Ordinal);
	private static readonly List<string> propertyNames = new();

	internal Shader(AssetGUID id) : base(id) { }

	public static unsafe Shader? Find(string name) {
		ArgumentException.ThrowIfNullOrEmpty(name);
		byte[] bytes = ManagedUTF8Transfer.GetNullTerminatedBytes(name);
		AssetGUID shader = AssetGUID.None;
		fixed (byte* data = bytes) {
			return NativeAPI.FindMaterialShader != null && NativeAPI.FindMaterialShader(data, &shader) != 0 ? new Shader(shader) : null;
		}
	}

	public static int PropertyToID(string name) {
		ArgumentException.ThrowIfNullOrEmpty(name);
		lock (gate) {
			if (propertyIDs.TryGetValue(name, out var id)) return id;
			id = propertyNames.Count + 1;
			propertyNames.Add(name);
			propertyIDs.Add(name, id);
			return id;
		}
	}

	internal static string GetPropertyName(int id) {
		lock (gate) {
			if (id <= 0 || propertyNames.Count < id) throw new ArgumentOutOfRangeException(nameof(id));
			return propertyNames[id - 1];
		}
	}
}
