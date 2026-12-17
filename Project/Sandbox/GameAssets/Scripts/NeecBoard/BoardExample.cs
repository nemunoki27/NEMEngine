using System;
using System.Diagnostics;
using NEMEngine;
using Debug = NEMEngine.Debug;

namespace NeecSample;

public sealed class BoardExample : MonoBehaviour {
    [SerializeField] private GameObject timerDisplay = null!;
    [SerializeField] private GameObject player = null!;
    [SerializeField] private GameObject startPoint = null!;
    [SerializeField] private GameObject goalPoint = null!;
    [SerializeField] private GameObject sessionRoot = null!;
    [SerializeField] private GameObject layout = null!;
    [SerializeField] private GameObject prompt = null!;
    [SerializeField] private GameObject goalLabel = null!;
    [SerializeField] private SceneAsset? titleScene = null;

    private BoardSession session = null!;
    private BoardResult result = null!;
    private NeecBoard board = null!;
    private readonly BoardRace race = new();
    private TextRenderer? timerText;
    private TextRenderer message = null!;
    private Transform? playerTransform;
    private Vector3 startPosition;
    private Vector3 goalPosition;
    private float? displayedProgress;
    private BoardRace.Stage? ledStage;
    private long displayedTime;
    private bool boardReady;
    private string displayed = "";

    private void Start() {
        session = sessionRoot.GetComponent<BoardSession>()!.Open(layout, timerDisplay);
        result = gameObject.GetComponent<BoardResult>()!;
        board = session.Board;
        timerText = timerDisplay?.GetComponent<TextRenderer>();
        if (timerText != null) timerText.Text = BoardRace.FormatTime(0);
        message = prompt.GetComponentInChildren<TextRenderer>()!;
        goalLabel.SetActive(false);
        PrepareCourse();
        board.DistanceSampleReceived += OnDistanceSample;
        SceneManager.PreloadScene(titleScene);
    }

    private void Update() {
        bool ready = PrepareBoard();
        if (!board.IsConnected) {
            boardReady = false;
            ledStage = null;
            if (race.Cancel()) Debug.Log("基板との接続が切れたため計測を中断しました");
        }

        bool pressed = ready && session.Pressed();
        if (result.IsVisible) {
            if (result.IsComplete && pressed) session.ChangeScene(titleScene);
            result.Advance(Time.unscaledDeltaTime);
            if (ready) UpdateLed();
            SetPrompt(!result.IsComplete ? "" : ready ? "PRESS SWITCH TO TITLE" : session.ConnectionMessage);
            return;
        }

        if (pressed && race.State == BoardRace.Stage.Finished) {
            timerDisplay.SetActive(false);
            goalLabel.SetActive(false);
            SetPrompt("");
            result.Show(session.Ranking);
            return;
        }
        if (pressed) OnSwitchPressed();
        long now = Stopwatch.GetTimestamp();
        UpdatePlayer(race.Advance(now, out bool finished));
        long elapsed = race.ElapsedCentiseconds(now);
        if (timerText != null && displayedTime != elapsed) {
            displayedTime = elapsed;
            timerText.Text = BoardRace.FormatTime(elapsed);
        }
        if (finished) {
            session.Ranking.Record(elapsed);
            goalLabel.SetActive(true);
            Debug.Log($"ゴール {BoardRace.FormatTime(elapsed)}");
        }
        if (ready) UpdateLed();
        string text = !ready ? session.ConnectionMessage : race.State switch {
            BoardRace.Stage.Ready => "PRESS SWITCH TO START",
            BoardRace.Stage.Running => "",
            _ => "PRESS SWITCH FOR RESULTS"
        };
        SetPrompt(text);
    }

    private void SetPrompt(string text) {
        if (displayed != text) {
            displayed = text;
            message.Text = text;
            prompt.SetActive(text.Length != 0);
        }
    }

    private void PrepareCourse() {
        if (player == null || startPoint == null || goalPoint == null) {
            Debug.Log("Player、Start、Goalを設定してください");
            return;
        }

        playerTransform = player.transform;
        startPosition = startPoint.transform.position;
        goalPosition = goalPoint.transform.position;
        float heightOffset = playerTransform.position.y - startPosition.y;
        startPosition.y += heightOffset;
        goalPosition.y += heightOffset;
        UpdatePlayer(0.0f);
    }

    private void UpdatePlayer(float progress) {
        if (playerTransform == null || displayedProgress == progress) return;
        playerTransform.position = progress == 1.0f ? goalPosition : Vector3.Lerp(startPosition, goalPosition, progress);
        displayedProgress = progress;
    }

    private bool PrepareBoard() {
        if (!board.IsConnected) return false;
        if (!boardReady) boardReady = board.SetServoAngle(BoardRace.StartAngle);
        return boardReady;
    }

    private void OnSwitchPressed() {
        if (race.State == BoardRace.Stage.Ready) {
            race.Start(Stopwatch.GetTimestamp());
            Debug.Log("スタート");
        } else if (race.State == BoardRace.Stage.Running && board.SetServoAngle(BoardRace.StartAngle)) {
            race.Reset();
        }
    }

    private void OnDistanceSample(int millimeters) {
        if (!board.IsConnected) return;
        race.ObserveDistance(millimeters, Stopwatch.GetTimestamp(), board.SetServoAngle);
    }

    private void UpdateLed() {
        if (ledStage == race.State) return;
        bool sent = race.State switch {
            BoardRace.Stage.Ready => board.SetLedColor(255, 255, 0),
            BoardRace.Stage.Running => board.SetLedColor(0, 255, 0),
            _ => board.SetLedColor(0, 0, 255)
        };
        if (sent) ledStage = race.State;
    }

    private void OnDestroy() {
        if (board != null) board.DistanceSampleReceived -= OnDistanceSample;
    }
}

internal sealed class BoardRace {
    internal enum Stage { Ready, Running, Finished }

    internal const int StartAngle = 10;
    private const int GoalAngle = 170;
    private const int StepAngle = 10;
    private const int NearMinMm = 30;
    private const int NearMaxMm = 120;
    private const int FarMinMm = 220;
    private const int FarSamplesRequired = 2;
    private const int GestureIntervalMs = 300;
    private const int StepMoveMs = 150;

    private int servoAngle = StartAngle;
    private int farSamples;
    private bool gestureArmed;
    private long? lastGestureAt;
    private long startedAt;
    private long finishedAt;

    internal Stage State { get; private set; }

    internal void Start(long now) {
        startedAt = now;
        State = Stage.Running;
    }

    internal void Reset() {
        servoAngle = StartAngle;
        farSamples = 0;
        gestureArmed = false;
        lastGestureAt = null;
        State = Stage.Ready;
    }

    internal bool Cancel() {
        if (State != Stage.Running) return false;
        Reset();
        return true;
    }

    internal void ObserveDistance(int millimeters, long now, Func<int, bool> moveServo) {
        if (State != Stage.Running || servoAngle == GoalAngle) return;
        if (millimeters == -1 || FarMinMm <= millimeters) {
            farSamples = Math.Min(farSamples + 1, FarSamplesRequired);
            if (farSamples == FarSamplesRequired) gestureArmed = true;
            return;
        }

        farSamples = 0;
        if (!gestureArmed || millimeters < NearMinMm || NearMaxMm < millimeters) return;
        if (lastGestureAt is long last && Stopwatch.GetElapsedTime(last, now).TotalMilliseconds < GestureIntervalMs)
            return;

        int nextAngle = Math.Min(servoAngle + StepAngle, GoalAngle);
        if (!moveServo(nextAngle)) return;
        servoAngle = nextAngle;
        gestureArmed = false;
        lastGestureAt = now;
    }

    internal float Advance(long now, out bool finished) {
        finished = false;
        if (State == Stage.Finished) return 1.0f;
        if (lastGestureAt is not long gestureAt) return 0.0f;

        double elapsedMs = Stopwatch.GetElapsedTime(gestureAt, now).TotalMilliseconds;
        if (servoAngle == GoalAngle && StepMoveMs <= elapsedMs) {
            finishedAt = now;
            State = Stage.Finished;
            finished = true;
            return 1.0f;
        }

        float step = Mathf.SmoothStep(0.0f, 1.0f, (float)(elapsedMs / StepMoveMs));
        return (servoAngle - StepAngle - StartAngle + StepAngle * step) / (GoalAngle - StartAngle);
    }

    internal long ElapsedCentiseconds(long now) {
        if (State == Stage.Ready) return 0;
        long end = State == Stage.Finished ? finishedAt : now;
        return Stopwatch.GetElapsedTime(startedAt, end).Ticks / (TimeSpan.TicksPerMillisecond * 10);
    }

    internal static string FormatTime(long centiseconds) =>
        FormattableString.Invariant($"{centiseconds / 100:D2}:{centiseconds % 100:D2}");
}
