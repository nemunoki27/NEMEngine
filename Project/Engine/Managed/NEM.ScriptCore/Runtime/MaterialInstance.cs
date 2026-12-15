using System.Text;
using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace NEMEngine;

// HLSL名またはShader Graphの公開UUIDから得る安定パラメータID
public readonly struct MaterialParameterID : IEquatable<MaterialParameterID> {

    public readonly ulong value;

    public MaterialParameterID(ulong value) {
        this.value = value;
    }

    public bool isValid => value != 0ul;

    // C++側と同じUTF-8 FNV-1aで既存HLSL変数名をID化する
    public static MaterialParameterID FromName(string name) {

        ArgumentException.ThrowIfNullOrEmpty(name);
        int byteCount = Encoding.UTF8.GetByteCount(name);
        Span<byte> bytes = byteCount <= 256
            ? stackalloc byte[byteCount]
            : new byte[byteCount];
        Encoding.UTF8.GetBytes(name, bytes);

        ulong hash = 14695981039346656037ul;
        foreach (byte value in bytes) {
            hash ^= value;
            hash *= 1099511628211ul;
        }
        return new MaterialParameterID(hash != 0ul ? hash : 1ul);
    }

    // Shader Graphエディターに表示される16桁IDから生成する
    public static MaterialParameterID FromHex(string value) {

        ArgumentException.ThrowIfNullOrEmpty(value);
        if (value.Length != 16 ||
            !ulong.TryParse(
            value, NumberStyles.HexNumber,
            CultureInfo.InvariantCulture,
            out ulong parsed) ||
            parsed == 0ul) {

            throw new FormatException(
                "Material parameter ID must be a non-zero 16-digit hexadecimal value.");
        }
        return new MaterialParameterID(parsed);
    }

    public bool Equals(MaterialParameterID other) => value == other.value;
    public override bool Equals(object? obj) =>
        obj is MaterialParameterID other && Equals(other);
    public override int GetHashCode() => value.GetHashCode();
    public static bool operator ==(MaterialParameterID left, MaterialParameterID right) =>
        left.Equals(right);
    public static bool operator !=(MaterialParameterID left, MaterialParameterID right) =>
        !left.Equals(right);
}

// 標準PBRシェーダーと共有する公開パラメータ名
public static class MaterialParameterNames {

    public const string BaseColor = "color";
    public const string BaseColorTexture = "baseColorTexture";
    public const string NormalTexture = "normalTexture";
    public const string Metallic = "metallic";
    public const string MetallicRoughnessTexture = "metallicRoughnessTexture";
    public const string Roughness = "roughness";
    public const string AmbientOcclusion = "ambientOcclusion";
    public const string AmbientOcclusionTexture = "occlusionTexture";
    public const string EmissiveColor = "emissiveColor";
    public const string EmissiveTexture = "emissiveTexture";
    public const string EmissiveIntensity = "emissiveIntensity";
    public const string Opacity = "opacity";
    public const string AlphaClip = "alphaClip";
}

// 標準PBRパラメータの安定ID
public static class MaterialParameterIDs {

    public static readonly MaterialParameterID BaseColor =
        MaterialParameterID.FromName(MaterialParameterNames.BaseColor);
    public static readonly MaterialParameterID BaseColorTexture =
        MaterialParameterID.FromName(MaterialParameterNames.BaseColorTexture);
    public static readonly MaterialParameterID NormalTexture =
        MaterialParameterID.FromName(MaterialParameterNames.NormalTexture);
    public static readonly MaterialParameterID Metallic =
        MaterialParameterID.FromName(MaterialParameterNames.Metallic);
    public static readonly MaterialParameterID MetallicRoughnessTexture =
        MaterialParameterID.FromName(MaterialParameterNames.MetallicRoughnessTexture);
    public static readonly MaterialParameterID Roughness =
        MaterialParameterID.FromName(MaterialParameterNames.Roughness);
    public static readonly MaterialParameterID AmbientOcclusion =
        MaterialParameterID.FromName(MaterialParameterNames.AmbientOcclusion);
    public static readonly MaterialParameterID AmbientOcclusionTexture =
        MaterialParameterID.FromName(MaterialParameterNames.AmbientOcclusionTexture);
    public static readonly MaterialParameterID EmissiveColor =
        MaterialParameterID.FromName(MaterialParameterNames.EmissiveColor);
    public static readonly MaterialParameterID EmissiveTexture =
        MaterialParameterID.FromName(MaterialParameterNames.EmissiveTexture);
    public static readonly MaterialParameterID EmissiveIntensity =
        MaterialParameterID.FromName(MaterialParameterNames.EmissiveIntensity);
    public static readonly MaterialParameterID Opacity =
        MaterialParameterID.FromName(MaterialParameterNames.Opacity);
    public static readonly MaterialParameterID AlphaClip =
        MaterialParameterID.FromName(MaterialParameterNames.AlphaClip);
}

// Rendererへの一時的なマテリアル上書きをまとめる
public sealed class MaterialPropertyBlock {

	private JsonArray values = new();
	private readonly Dictionary<string, JsonObject> records = new(StringComparer.Ordinal);
	private byte[]? encoded;

	internal byte[] Encode() => isEmpty ? [] : encoded ??= JsonSerializer.SerializeToUtf8Bytes(values);

	internal void Decode(ReadOnlySpan<byte> data) {
		values = JsonNode.Parse(data)?.AsArray() ?? new JsonArray();
		records.Clear();
		foreach (var entry in values.OfType<JsonObject>()) records[entry["name"]!.GetValue<string>()] = entry;
		encoded = null;
	}

	public bool isEmpty => values.Count == 0;
	public void Clear() {
		values.Clear();
		records.Clear();
		encoded = null;
	}
	public void SetFloat(string name, float value) => Set(name, FloatValue(value));
	public void SetInt(string name, int value) => Set(name, JsonValue.Create(value));
	public void SetUInt(string name, uint value) => Set(name, new JsonObject { ["valueType"] = "uint", ["value"] = value });
	public void SetBool(string name, bool value) => Set(name, JsonValue.Create(value));
	public void SetVector(string name, Vector2 value) => Set(name, new JsonArray(value.x, value.y));
	public void SetVector(string name, Vector3 value) => Set(name, new JsonArray(value.x, value.y, value.z));
	public void SetVector(string name, Vector4 value) => Set(name, new JsonArray(value.x, value.y, value.z, value.w));
	public void SetColor(string name, Color4 value) => Set(name,
		new JsonObject { ["r"] = value.r, ["g"] = value.g, ["b"] = value.b, ["a"] = value.a });
	public void SetTexture(string name, Texture? value) => Set(name, JsonValue.Create(value?.assetID.ToString() ?? ""));

	public float GetFloat(string name) => ReadValue<float>(Read(name));
	public int GetInt(string name) => ReadValue<int>(Read(name));
	public uint GetUInt(string name) => Read(name) is JsonObject data ? ReadValue<uint>(data["value"]) : 0u;
	public bool GetBool(string name) => ReadValue<bool>(Read(name));
	public Vector4 GetVector(string name) {
		return Read(name) is JsonArray value ? new Vector4(ReadComponent(value, 0), ReadComponent(value, 1),
			ReadComponent(value, 2), ReadComponent(value, 3)) : new Vector4(0, 0, 0, 0);
	}
	public Color4 GetColor(string name) {
		return Read(name) is JsonObject value && value.ContainsKey("r") ? new Color4(ReadValue<float>(value["r"]),
			ReadValue<float>(value["g"]), ReadValue<float>(value["b"]), ReadValue<float>(value["a"])) : new Color4(0, 0, 0, 0);
	}
	public Texture? GetTexture(string name) {
		AssetGUID id = AssetGUID.Parse(ReadValue<string?>(Read(name)));
		return id.isValid ? new Texture(id) : null;
	}

	public void SetFloat(int nameID, float value) => SetFloat(Shader.GetPropertyName(nameID), value);
	public float GetFloat(int nameID) => GetFloat(Shader.GetPropertyName(nameID));
	public void SetInt(int nameID, int value) => SetInt(Shader.GetPropertyName(nameID), value);
	public int GetInt(int nameID) => GetInt(Shader.GetPropertyName(nameID));
	public void SetVector(int nameID, Vector4 value) => SetVector(Shader.GetPropertyName(nameID), value);
	public Vector4 GetVector(int nameID) => GetVector(Shader.GetPropertyName(nameID));
	public void SetColor(int nameID, Color value) => SetColor(Shader.GetPropertyName(nameID), value);
	public Color GetColor(int nameID) => GetColor(Shader.GetPropertyName(nameID));
	public void SetTexture(int nameID, Texture? value) => SetTexture(Shader.GetPropertyName(nameID), value);
	public Texture? GetTexture(int nameID) => GetTexture(Shader.GetPropertyName(nameID));

	private void Set(string name, JsonNode? value) {
		ArgumentException.ThrowIfNullOrEmpty(name);
		name = Material.ResolvePropertyName(name);
		var record = Find(name);
		if (record == null) {
			record = new JsonObject { ["name"] = name };
			values.Add(record);
			records.Add(name, record);
		}
		record["value"] = value;
		encoded = null;
	}
	private JsonObject? Find(string name) => records.GetValueOrDefault(name);
	private JsonNode? Read(string name) => Find(Material.ResolvePropertyName(name))?["value"];
	private static float ReadComponent(JsonArray value, int index) => index < value.Count ? ReadValue<float>(value[index]) : 0f;

	private static T ReadValue<T>(JsonNode? node) =>
		node is JsonValue value && value.TryGetValue<T>(out var result) ? result : default!;
	private static JsonNode FloatValue(float value) {
		if (!float.IsFinite(value)) throw new ArgumentOutOfRangeException(nameof(value));
		string number = value.ToString("R", CultureInfo.InvariantCulture);
		if (!number.Contains('.') && !number.Contains('E')) number += ".0";
		return JsonNode.Parse(number)!;
	}
}

// Renderer上のMaterial Assetへ重ねるGameObject固有パラメータ
public readonly struct MaterialInstance {

    private readonly GameObject gameObject;
    private readonly RendererMaterialTarget target;
    private readonly int subMeshIndex;
	private readonly Material? sharedMaterial;

	internal MaterialInstance(Material material) {
		sharedMaterial = material;
		gameObject = null!;
		target = default;
		subMeshIndex = -1;
	}

    internal MaterialInstance(
        GameObject gameObject, RendererMaterialTarget target, int subMeshIndex = -1) {

        this.gameObject = gameObject;
        this.target = target;
        this.subMeshIndex = subMeshIndex;
		sharedMaterial = null;
    }

    public bool SetFloat(string name, float value) =>
        SetFloat(MaterialParameterID.FromName(name), name, value);

    public bool SetFloat(MaterialParameterID id, string name, float value) {
        NativeMaterialParameterValue native = new() {
            x = value,
            type = NativeMaterialParameterValueType.Float
        };
        return Set(id, name, native);
    }

    public bool SetVector(string name, Vector2 value) =>
        SetVector(MaterialParameterID.FromName(name), name, value);

    public bool SetVector(MaterialParameterID id, string name, Vector2 value) {
        NativeMaterialParameterValue native = new() {
            x = value.x,
            y = value.y,
            type = NativeMaterialParameterValueType.Vector2
        };
        return Set(id, name, native);
    }

    public bool SetVector(string name, Vector3 value) =>
        SetVector(MaterialParameterID.FromName(name), name, value);

    public bool SetVector(MaterialParameterID id, string name, Vector3 value) {
        NativeMaterialParameterValue native = new() {
            x = value.x,
            y = value.y,
            z = value.z,
            type = NativeMaterialParameterValueType.Vector3
        };
        return Set(id, name, native);
    }

    public bool SetVector(string name, Vector4 value) =>
        SetVector(MaterialParameterID.FromName(name), name, value);

    public bool SetVector(MaterialParameterID id, string name, Vector4 value) {
        NativeMaterialParameterValue native = new() {
            x = value.x,
            y = value.y,
            z = value.z,
            w = value.w,
            type = NativeMaterialParameterValueType.Vector4
        };
        return Set(id, name, native);
    }

    public bool SetColor(string name, Color4 value) =>
        SetColor(MaterialParameterID.FromName(name), name, value);

    public bool SetColor(MaterialParameterID id, string name, Color4 value) {
        NativeMaterialParameterValue native = new() {
            x = value.r,
            y = value.g,
            z = value.b,
            w = value.a,
            type = NativeMaterialParameterValueType.Color
        };
        return Set(id, name, native);
    }

    public bool SetTexture(string name, Texture? value) =>
        SetTexture(MaterialParameterID.FromName(name), name, value);

    public bool SetTexture(MaterialParameterID id, string name, Texture? value) {
        NativeMaterialParameterValue native = new() {
            assetID = value?.assetID ?? AssetGUID.None,
            type = NativeMaterialParameterValueType.Texture
        };
        return Set(id, name, native);
    }

    public bool SetInt(string name, int value) =>
        SetInt(MaterialParameterID.FromName(name), name, value);

    public bool SetInt(MaterialParameterID id, string name, int value) {
        NativeMaterialParameterValue native = new() {
            intValue = value,
            type = NativeMaterialParameterValueType.Int
        };
        return Set(id, name, native);
    }

    public bool SetUInt(string name, uint value) =>
        SetUInt(MaterialParameterID.FromName(name), name, value);

    public bool SetUInt(MaterialParameterID id, string name, uint value) {
        NativeMaterialParameterValue native = new() {
            uintValue = value,
            type = NativeMaterialParameterValueType.UInt
        };
        return Set(id, name, native);
    }

    public bool SetBool(string name, bool value) =>
        SetBool(MaterialParameterID.FromName(name), name, value);

    public bool SetBool(MaterialParameterID id, string name, bool value) {
        NativeMaterialParameterValue native = new() {
            intValue = value ? 1 : 0,
            type = NativeMaterialParameterValueType.Bool
        };
        return Set(id, name, native);
    }

    public bool TryGetFloat(string name, out float value) {
        bool found = TryGet(MaterialParameterID.FromName(name), out NativeMaterialParameterValue native);
        value = found && native.type == NativeMaterialParameterValueType.Float ? native.x : 0.0f;
        return found && native.type == NativeMaterialParameterValueType.Float;
    }

    public bool TryGetVector2(string name, out Vector2 value) {
        bool found = TryGet(MaterialParameterID.FromName(name), out NativeMaterialParameterValue native);
        value = found && native.type == NativeMaterialParameterValueType.Vector2
            ? new Vector2(native.x, native.y)
            : Vector2.zero;
        return found && native.type == NativeMaterialParameterValueType.Vector2;
    }

    public bool TryGetVector3(string name, out Vector3 value) {
        bool found = TryGet(MaterialParameterID.FromName(name), out NativeMaterialParameterValue native);
        value = found && native.type == NativeMaterialParameterValueType.Vector3
            ? new Vector3(native.x, native.y, native.z)
            : Vector3.zero;
        return found && native.type == NativeMaterialParameterValueType.Vector3;
    }

    public bool TryGetVector4(string name, out Vector4 value) {
        bool found = TryGet(MaterialParameterID.FromName(name), out NativeMaterialParameterValue native);
        value = found && native.type == NativeMaterialParameterValueType.Vector4
            ? new Vector4(native.x, native.y, native.z, native.w)
            : Vector4.zero;
        return found && native.type == NativeMaterialParameterValueType.Vector4;
    }

    public bool TryGetColor(string name, out Color4 value) {
        bool found = TryGet(MaterialParameterID.FromName(name), out NativeMaterialParameterValue native);
        bool compatible = found &&
            (native.type == NativeMaterialParameterValueType.Color ||
                native.type == NativeMaterialParameterValueType.Vector4);
        value = compatible
            ? new Color4(native.x, native.y, native.z, native.w)
            : new Color4(1.0f, 1.0f, 1.0f, 1.0f);
        return compatible;
    }

    public bool TryGetTexture(string name, out Texture? value) {
        bool found = TryGet(MaterialParameterID.FromName(name), out NativeMaterialParameterValue native);
        bool compatible = found && native.type == NativeMaterialParameterValueType.Texture;
        value = compatible && native.assetID.isValid
            ? new Texture(native.assetID)
            : null;
        return compatible;
    }

    public bool TryGetInt(string name, out int value) {
        bool found = TryGet(MaterialParameterID.FromName(name), out NativeMaterialParameterValue native);
        value = found && native.type == NativeMaterialParameterValueType.Int ? native.intValue : 0;
        return found && native.type == NativeMaterialParameterValueType.Int;
    }

    public bool TryGetUInt(string name, out uint value) {
        bool found = TryGet(MaterialParameterID.FromName(name), out NativeMaterialParameterValue native);
        value = found && native.type == NativeMaterialParameterValueType.UInt ? native.uintValue : 0u;
        return found && native.type == NativeMaterialParameterValueType.UInt;
    }

    public bool TryGetBool(string name, out bool value) {
        bool found = TryGet(MaterialParameterID.FromName(name), out NativeMaterialParameterValue native);
        value = found && native.type == NativeMaterialParameterValueType.Bool &&
            native.intValue != 0;
        return found && native.type == NativeMaterialParameterValueType.Bool;
    }

    public bool Clear(string name) =>
        Clear(MaterialParameterID.FromName(name));

    public bool Clear(MaterialParameterID id) {
		if (sharedMaterial != null) return NativeAssetSettingsAPI.Clear(sharedMaterial.assetID, id.value);
        return NativeRenderingAPI.ClearRendererMaterialParameterValue(
            gameObject.native, target, subMeshIndex, id.value);
    }

    private bool Set(
        MaterialParameterID id, string name,
        NativeMaterialParameterValue value) {

        ArgumentException.ThrowIfNullOrEmpty(name);
		if (sharedMaterial != null) return NativeAssetSettingsAPI.Write(sharedMaterial.assetID, id.value, name, value);
        return NativeRenderingAPI.WriteRendererMaterialParameter(
            gameObject.native, target, subMeshIndex, id.value, name, value);
    }

    private bool TryGet(
        MaterialParameterID id,
        out NativeMaterialParameterValue value) {
		if (sharedMaterial != null) return NativeAssetSettingsAPI.Read(sharedMaterial.assetID, id.value, out value);

        return NativeRenderingAPI.ReadRendererMaterialParameter(
            gameObject.native, target, subMeshIndex, id.value, out value);
    }
}
