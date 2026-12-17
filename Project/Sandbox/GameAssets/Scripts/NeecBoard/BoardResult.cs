using System;
using NEMEngine;

namespace NeecSample;

public sealed class BoardResult : MonoBehaviour {
    [SerializeField] private GameObject panel = null!;
    [SerializeField] private GameObject heading = null!;
    [SerializeField] private GameObject timeLabel = null!;
    [SerializeField] private GameObject rankingRows = null!;
    [SerializeField] private GameObject highlight = null!;
    [SerializeField] private float rowInterval = 0.2f;
    [SerializeField] private float slideSeconds = 0.3f;
    [SerializeField] private float slideDistance = 160.0f;

    private const float FirstRowAt = 0.65f;
    private readonly MaterialPropertyBlock tint = new();
    private readonly Transform[] rows = new Transform[BoardRanking.Capacity];
    private readonly Vector3[] destinations = new Vector3[BoardRanking.Capacity];
    private SpriteRenderer backdrop = null!;
    private TextRenderer title = null!;
    private TextRenderer time = null!;
    private Vector3 titlePosition;
    private float elapsed;
    private float highlightAt;
    private bool ranked;

    internal bool IsVisible { get; private set; }
    internal bool IsComplete { get; private set; }

    internal void Show(BoardRanking ranking) {
        IsVisible = true;
        panel.SetActive(true);
        backdrop = panel.GetComponent<SpriteRenderer>()!;
        title = heading.GetComponent<TextRenderer>()!;
        titlePosition = heading.transform.localPosition;
        time = timeLabel.GetComponent<TextRenderer>()!;
        time.Text = $"TIME   {BoardRace.FormatTime(ranking.LastTime)}";

        for (int i = 0; i < rows.Length; ++i) {
            var row = rankingRows.transform.GetChild(i);
            rows[i] = row;
            destinations[i] = row.localPosition;
            row.gameObject.GetComponent<TextRenderer>()!.Text = ranking.GetTimeText(i);
            row.gameObject.SetActive(false);
        }

        ranked = ranking.LastIndex != -1;
        highlight.SetActive(false);
        if (ranked) {
            var position = highlight.transform.localPosition;
            position.y = destinations[ranking.LastIndex].y;
            highlight.transform.localPosition = position;
        }
        rowInterval = Math.Max(0, rowInterval);
        slideSeconds = Math.Max(0.01f, slideSeconds);
        highlightAt = FirstRowAt + (rows.Length - 1) * rowInterval + slideSeconds + 0.05f;
        Advance(0);
    }

    internal void Advance(float deltaTime) {
        if (IsComplete) return;
        float previous = elapsed;
        elapsed += deltaTime;
        if (previous < 0.3f) {
            float fade = Mathf.SmoothStep(0, 1, Math.Min(1, elapsed / 0.3f));
            SetColor(backdrop, new Color4(0.006f, 0.016f, 0.038f, 0.78f * fade));
        }
        if (previous < 0.45f) {
            float fade = Mathf.SmoothStep(0, 1, Math.Clamp((elapsed - 0.15f) / 0.3f, 0, 1));
            heading.transform.localPosition = titlePosition - new Vector3(0, 40 * (1 - fade), 0);
            SetColor(title, new Color4(1, 1, 1, fade));
        }
        if (previous < FirstRowAt) {
            float fade = Math.Clamp((elapsed - 0.4f) / 0.25f, 0, 1);
            SetColor(time, new Color4(1, 0.39f, 0.033f, fade));
        }

        for (int i = 0; i < rows.Length; ++i) {
            float start = FirstRowAt + i * rowInterval;
            if (elapsed < start) break;
            if (start + slideSeconds <= previous) continue;
            if (previous < start) rows[i].gameObject.SetActive(true);
            float remaining = 1 - Math.Min(1, (elapsed - start) / slideSeconds);
            float offset = slideDistance * remaining * remaining * remaining;
            rows[i].localPosition = destinations[i] - new Vector3(offset, 0, 0);
        }
        if (ranked && previous < highlightAt && highlightAt <= elapsed) highlight.SetActive(true);
        IsComplete = highlightAt + 0.3f <= elapsed;
    }

    private void SetColor(Renderer renderer, Color4 color) {
        tint.SetColor(MaterialParameterNames.BaseColor, color);
        renderer.SetPropertyBlock(tint);
    }
}
