using System.Buffers;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace NEMEngine;

//============================================================================
//	ComponentSettingsTransfer class
//	複合データのSnapshotをNativeと転送する
//============================================================================
internal static unsafe class ComponentSettingsTransfer {

	private const int MaxSize = 16 * 1024 * 1024;

	internal static JsonObject Read(NativeEntity entity, int type) {
		if (NativeAPI.CopyComponentSettings == null) throw new NotSupportedException("Component設定APIが接続されていません");
		// 小さい設定は一度の呼び出しで取得する
		Span<byte> buffer = stackalloc byte[4096];
		int size;
		fixed (byte* data = buffer) size = NativeAPI.CopyComponentSettings(entity, type, data, buffer.Length);
		if (size < 0 || size > MaxSize) throw new InvalidOperationException("Component設定を読み込めません");
		if (size < buffer.Length) return JsonNode.Parse(buffer[..size])!.AsObject();

		byte[] bytes = ArrayPool<byte>.Shared.Rent(size + 1);
		try {
			int written;
			fixed (byte* data = bytes) written = NativeAPI.CopyComponentSettings(entity, type, data, size + 1);
			if (written < 0 || written > size) throw new InvalidOperationException("Component設定を転送できません");
			return JsonNode.Parse(bytes.AsSpan(0, written))!.AsObject();
		} finally {
			ArrayPool<byte>.Shared.Return(bytes);
		}
	}

	internal static void Apply(NativeEntity entity, int type, JsonObject settings) {
		if (NativeAPI.ApplyComponentSettings == null) throw new NotSupportedException("Component設定APIが接続されていません");
		byte[] bytes = JsonSerializer.SerializeToUtf8Bytes(settings);
		fixed (byte* data = bytes) {
			if (NativeAPI.ApplyComponentSettings(entity, type, data, bytes.Length) == 0)
				throw new InvalidOperationException("Component設定を変更できません");
		}
	}
}
