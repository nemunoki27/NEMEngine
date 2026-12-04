namespace NEMEngine;

//============================================================================
//	NativeAssetSettingsAPI class
//	共有Assetの実行中変更をNativeへ渡す
//============================================================================
internal static unsafe class NativeAssetSettingsAPI {

	internal static bool Read(AssetGUID asset, ulong id, out NativeMaterialParameterValue value) {
		NativeMaterialParameterValue result = default;
		bool found = NativeAPI.GetAssetRuntimeParameter != null && NativeAPI.GetAssetRuntimeParameter(asset, id, &result) != 0;
		value = result;
		return found;
	}
	internal static bool Write(AssetGUID asset, ulong id, string name, NativeMaterialParameterValue value) {
		if (NativeAPI.SetAssetRuntimeParameter == null) return false;
		byte[] bytes = ManagedUTF8Transfer.GetNullTerminatedBytes(name);
		fixed (byte* data = bytes) return NativeAPI.SetAssetRuntimeParameter(asset, id, data, &value) != 0;
	}
	internal static bool Clear(AssetGUID asset, ulong id) => NativeAPI.ClearAssetRuntimeParameter != null &&
		NativeAPI.ClearAssetRuntimeParameter(asset, id) != 0;
}

public sealed partial class Material {

	internal MaterialInstance parameters => new(this);

	public Color color {
		get => GetColor("_BaseColor");
		set => SetColor("_BaseColor", value);
	}
	public Texture? mainTexture {
		get => GetTexture("_BaseMap");
		set => SetTexture("_BaseMap", value);
	}
	public Shader? shader {
		get => NativeAssetSettingsAPI.Read(id, MaterialParameterID.FromName("__nemMaterialShader").value, out var value) &&
			value.assetID.isValid ? new Shader(value.assetID) : null;
		set {
			ArgumentNullException.ThrowIfNull(value);
			if (!NativeAssetSettingsAPI.Write(id, MaterialParameterID.FromName("__nemMaterialShader").value, "__nemMaterialShader",
				new NativeMaterialParameterValue { type = NativeMaterialParameterValueType.Texture, assetID = value.id }))
				throw new InvalidOperationException("Shaderを変更できません");
		}
	}
	public int renderQueue {
		get => NativeAssetSettingsAPI.Read(id, MaterialParameterID.FromName("__nemRenderQueue").value, out var value) ? value.intValue : -1;
		set {
			if (!NativeAssetSettingsAPI.Write(id, MaterialParameterID.FromName("__nemRenderQueue").value, "__nemRenderQueue",
				new NativeMaterialParameterValue { type = NativeMaterialParameterValueType.Int, intValue = value }))
				throw new ArgumentOutOfRangeException(nameof(value));
		}
	}

	public bool HasProperty(string name) => NativeAssetSettingsAPI.Read(id,
		MaterialParameterID.FromName(ResolvePropertyName(name)).value, out _);
	public bool HasProperty(int nameID) => HasProperty(Shader.GetPropertyName(nameID));
	public void SetInt(string name, int value) => SetInteger(name, value);
	public void SetInt(int nameID, int value) => SetInteger(nameID, value);
	public int GetInt(string name) => GetInteger(name);
	public int GetInt(int nameID) => GetInteger(nameID);
	public void SetUInt(string name, uint value) => parameters.SetUInt(name, value);
	public uint GetUInt(string name) => parameters.TryGetUInt(name, out var value) ? value : 0u;
	public void SetBool(string name, bool value) => parameters.SetBool(name, value);
	public bool GetBool(string name) => parameters.TryGetBool(name, out var value) && value;

	internal static string ResolvePropertyName(string name) => name switch {
		"_BaseColor" or "_Color" => MaterialParameterNames.BaseColor,
		"_BaseMap" or "_MainTex" => MaterialParameterNames.BaseColorTexture,
		"_EmissionColor" => MaterialParameterNames.EmissiveColor,
		"_Metallic" => MaterialParameterNames.Metallic,
		_ => name,
	};

	public void SetFloat(string name, float value) => parameters.SetFloat(ResolvePropertyName(name), value);
	public void SetFloat(int nameID, float value) => SetFloat(Shader.GetPropertyName(nameID), value);
	public float GetFloat(string name) => parameters.TryGetFloat(ResolvePropertyName(name), out var value) ? value : 0f;
	public float GetFloat(int nameID) => GetFloat(Shader.GetPropertyName(nameID));
	public void SetInteger(string name, int value) => parameters.SetInt(ResolvePropertyName(name), value);
	public void SetInteger(int nameID, int value) => SetInteger(Shader.GetPropertyName(nameID), value);
	public int GetInteger(string name) => parameters.TryGetInt(ResolvePropertyName(name), out var value) ? value : 0;
	public int GetInteger(int nameID) => GetInteger(Shader.GetPropertyName(nameID));
	public void SetVector(string name, Vector4 value) => parameters.SetVector(ResolvePropertyName(name), value);
	public void SetVector(int nameID, Vector4 value) => SetVector(Shader.GetPropertyName(nameID), value);
	public Vector4 GetVector(string name) => parameters.TryGetVector4(ResolvePropertyName(name), out var value) ? value : new Vector4(0, 0, 0, 0);
	public Vector4 GetVector(int nameID) => GetVector(Shader.GetPropertyName(nameID));
	public void SetColor(string name, Color value) => parameters.SetColor(ResolvePropertyName(name), value);
	public void SetColor(int nameID, Color value) => SetColor(Shader.GetPropertyName(nameID), value);
	public Color GetColor(string name) => parameters.TryGetColor(ResolvePropertyName(name), out var value) ? (Color)value : Color.clear;
	public Color GetColor(int nameID) => GetColor(Shader.GetPropertyName(nameID));
	public void SetTexture(string name, Texture? value) => parameters.SetTexture(ResolvePropertyName(name), value);
	public void SetTexture(int nameID, Texture? value) => SetTexture(Shader.GetPropertyName(nameID), value);
	public Texture? GetTexture(string name) => parameters.TryGetTexture(ResolvePropertyName(name), out var value) ? value : null;
	public Texture? GetTexture(int nameID) => GetTexture(Shader.GetPropertyName(nameID));

}

public sealed partial class RenderTexture {

	public int width { get => ReadSize("width"); set => WriteSize("width", value); }
	public int height { get => ReadSize("height"); set => WriteSize("height", value); }
	public void Resize(int width, int height) {
		if (width < 1 || height < 1 || width > 16384 || height > 16384) throw new ArgumentOutOfRangeException(nameof(width));
		if (!NativeAssetSettingsAPI.Write(id, MaterialParameterID.FromName("size").value, "size",
			new NativeMaterialParameterValue { type = NativeMaterialParameterValueType.Vector2, x = width, y = height }))
			throw new InvalidOperationException("RenderTextureのサイズを変更できません");
	}
	private int ReadSize(string name) => NativeAssetSettingsAPI.Read(id, MaterialParameterID.FromName(name).value, out var value)
		? value.intValue : throw new InvalidOperationException("RenderTextureを読み込めません");
	private void WriteSize(string name, int value) {
		if (value < 1 || value > 16384) throw new ArgumentOutOfRangeException(nameof(value));
		if (!NativeAssetSettingsAPI.Write(id, MaterialParameterID.FromName(name).value, name,
			new NativeMaterialParameterValue { type = NativeMaterialParameterValueType.Int, intValue = value }))
			throw new InvalidOperationException("RenderTextureのサイズを変更できません");
	}
}
