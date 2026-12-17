using System;
using NEMEngine;

namespace NeecSample;

public sealed class BoardSession : MonoBehaviour {
    [SerializeField] private float fadeOutSeconds = 0.5f;
    [SerializeField] private float fadeInSeconds = 0.5f;

    private const string LiveName = "NEEC Board - Live Session";
    private BoardSceneTransition? transition;
    private long retryAt;
    private string lastError = "";
    private bool released;

    internal NeecBoard Board { get; } = new();
    internal BoardRanking Ranking { get; } = new();

    internal BoardSession Open(GameObject layout, GameObject? timer = null) {
        FitScreen(layout.transform, timer);

        var current = GameObject.Find(LiveName)?.GetComponent<BoardSession>();
        if (current != null && current != this) {
            gameObject.SetActive(false);
            gameObject.Destroy();
            return current;
        }

        var curtain = gameObject.GetComponentInChildren<SpriteRenderer>();
        if (curtain == null || curtain.transform.parent == null)
            throw new InvalidOperationException("Board Sessionの子にBlack Fadeを設定してください");

        FitScreen(curtain.transform.parent, null);
        if (!SceneManager.DontDestroyOnLoad(gameObject))
            throw new InvalidOperationException("NeecBoardのシーン遷移を初期化できません");

        gameObject.name = LiveName;
        transition = new BoardSceneTransition(curtain, fadeOutSeconds, fadeInSeconds);
        Connect();
        return this;
    }

    private static void FitScreen(Transform canvas, GameObject? timer) {
        const float width = 1904, height = 1041;
        float screenWidth = Screen.width, screenHeight = Screen.height;
        float scale = Math.Min(screenWidth / width, screenHeight / height);
        var offset = new Vector3((screenWidth - width * scale) * 0.5f, (screenHeight - height * scale) * 0.5f, 0);
        canvas.localScale = new Vector3(scale, scale, 1);
        canvas.localPosition = offset;
        if (timer == null) return;
        var transform = timer.transform;
        transform.localScale = canvas.localScale;
        transform.localPosition = transform.localPosition * scale + offset;
    }

    private void Connect() {
        retryAt = Environment.TickCount64 + 2000;
        Board.Connect();
    }

    private void Update() {
        if (transition == null) return;
        transition.Update();
        if (lastError != Board.Error) {
            lastError = Board.Error;
            if (lastError.Length != 0) {
                Debug.Log(lastError);
                retryAt = Environment.TickCount64 + 2000;
            }
        }
        if (Board.Error.Length != 0 && retryAt <= Environment.TickCount64) Connect();
        if (!Board.IsConnected || transition.IsPlaying) released = false;
        else if (!Board.Switch.IsPressed && !Board.Switch.WasPressedThisFrame) released = true;
    }

    internal bool Pressed() {
        if (!released || !Board.IsConnected || transition?.IsPlaying != false || !Board.Switch.WasPressedThisFrame) return false;
        released = false;
        Debug.Log("スイッチが押されました");
        return true;
    }

    internal void ChangeScene(SceneAsset? scene) {
        if (transition == null || transition.IsPlaying) return;
        if (scene == null || !scene.exists) {
            Debug.Log("遷移先のシーンを設定してください");
            return;
        }
        released = false;
        transition.Begin(scene);
    }

    internal string ConnectionMessage => Board.Error.Length == 0 ? "CONNECTING..." : "CHECK BOARD CONNECTION";

    private void OnDestroy() {
        Board.Dispose();
    }
}

internal sealed class BoardSceneTransition {
    private enum Phase { Idle, FadeOut, Black, Loading, FadeIn }

    private readonly SpriteRenderer curtain;
    private readonly MaterialPropertyBlock tint = new();
    private readonly float fadeOut;
    private readonly float fadeIn;
    private Phase phase;
    private SceneAsset? destination;
    private SceneHandle request;
    private float elapsed;

    internal bool IsPlaying => phase != Phase.Idle;

    internal BoardSceneTransition(SpriteRenderer curtain, float fadeOut, float fadeIn) {
        this.curtain = curtain;
        this.fadeOut = Math.Max(0.01f, fadeOut);
        this.fadeIn = Math.Max(0.01f, fadeIn);
        curtain.Visible = false;
    }

    internal void Begin(SceneAsset scene) {
        destination = scene;
        elapsed = 0;
        phase = Phase.FadeOut;
        SetOpacity(0);
        curtain.Visible = true;
    }

    private void SetOpacity(float alpha) {
        tint.SetColor("color", new Color4(0, 0, 0, alpha));
        curtain.SetPropertyBlock(tint);
    }

    internal void Update() {
        if (phase == Phase.Idle) return;
        elapsed += Time.unscaledDeltaTime;
        switch (phase) {
            case Phase.FadeOut:
                SetOpacity(Mathf.SmoothStep(0, 1, Math.Min(1, elapsed / fadeOut)));
                if (fadeOut <= elapsed) phase = Phase.Black;
                break;
            case Phase.Black:
                // 全面が黒になった次のフレームで切り替える
                request = SceneManager.LoadScene(destination);
                destination = null;
                elapsed = 0;
                phase = Phase.Loading;
                break;
            case Phase.Loading:
                if (!request.IsValid) {
                    if (!request.Equals(default(SceneHandle)) && elapsed < 10) return;
                    Debug.Log("NeecBoardのシーンを読み込めませんでした");
                }
                elapsed = 0;
                phase = Phase.FadeIn;
                break;
            case Phase.FadeIn:
                SetOpacity(Mathf.SmoothStep(1, 0, Math.Min(1, elapsed / fadeIn)));
                if (fadeIn <= elapsed) {
                    curtain.Visible = false;
                    phase = Phase.Idle;
                }
                break;
        }
    }
}
