using System.Text.Json.Nodes;

namespace NEMEngine;

//============================================================================
//	Screen class
//	ゲーム画像の出力サイズを操作する
//============================================================================
public static class Screen {

	public static int width => GetSize().width;
	public static int height => GetSize().height;

	public static unsafe (int width, int height) GetSize() {
		int x, y;
		if (NativeAPI.GetScreenSize == null) throw new NotSupportedException("画面サイズAPIが接続されていません");
		if (NativeAPI.GetScreenSize(&x, &y) == 0) throw new InvalidOperationException("画面サイズを取得できません");
		return (x, y);
	}

	public static void SetResolution(int width, int height) {
		if (width < 1 || height < 1) throw new ArgumentOutOfRangeException(nameof(width), "画像サイズは1以上にしてください");
		GraphicsSettings.Change(0, new JsonObject { ["width"] = width, ["height"] = height });
	}
}
