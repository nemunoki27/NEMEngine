using System;
using NEMEngine;

namespace NeecSample;

public sealed class BoardTitle : MonoBehaviour {
    [SerializeField] private GameObject sessionRoot = null!;
    [SerializeField] private GameObject layout = null!;
    [SerializeField] private GameObject prompt = null!;
    [SerializeField] private SceneAsset? gameScene = null;

    private BoardSession session = null!;
    private TextRenderer message = null!;
    private readonly MaterialPropertyBlock tint = new();
    private bool ready;
    private string displayed = "";

    private void Start() {
        session = sessionRoot.GetComponent<BoardSession>()!.Open(layout);
        message = prompt.GetComponentInChildren<TextRenderer>()!;
        SceneManager.PreloadScene(gameScene);
    }

    private void Update() {
        var board = session.Board;
        if (!board.IsConnected) ready = false;
        else if (!ready) ready = board.SetLedColor(255, 255, 255);

        string text = ready ? "PRESS SWITCH TO START" : session.ConnectionMessage;
        if (displayed != text) {
            displayed = text;
            message.Text = text;
        }
        float alpha = ready ? 0.76f + 0.24f * MathF.Cos(Time.unscaledTime * MathF.PI) : 1;
        tint.SetColor("color", new Color4(1, 1, 1, alpha));
        message.SetPropertyBlock(tint);
        if (ready && session.Pressed()) session.ChangeScene(gameScene);
    }
}
