using System;
using System.Diagnostics;
using NEMEngine;
using Debug = NEMEngine.Debug;

namespace NeecSample;

public sealed class BoardExample : MonoBehaviour {
    [SerializeField] private GameObject timerDisplay = null!;

    private readonly NeecBoard board = new();
    private readonly BoardRace race = new();
    private TextRenderer? timerText;
    private BoardRace.Stage? ledStage;
    private long displayedTime;
    private bool boardReady;
    private string lastError = "";

    private void Start() {
        timerText = timerDisplay?.GetComponent<TextRenderer>();
        if (timerText != null) timerText.Text = BoardRace.FormatTime(0);
        board.SwitchPressed += OnSwitchPressed;
        board.DistanceSampleReceived += OnDistanceSample;
        board.Connect();
    }

    private void Update() {
        if (lastError != board.Error) {
            lastError = board.Error;
            if (lastError.Length != 0) Debug.Log(lastError);
        }

        if (PrepareBoard()) {
            UpdateLed();
        } else if (!board.IsConnected) {
            boardReady = false;
            ledStage = null;
            if (race.Cancel()) Debug.Log("基板との接続が切れたため計測を中断しました");
        }

        long elapsed = race.ElapsedCentiseconds(Stopwatch.GetTimestamp());
        if (timerText != null && displayedTime != elapsed) {
            displayedTime = elapsed;
            timerText.Text = BoardRace.FormatTime(elapsed);
        }
    }

    private bool PrepareBoard() {
        if (!board.IsConnected) return false;
        if (!boardReady) boardReady = board.SetServoAngle(BoardRace.StartAngle);
        return boardReady;
    }

    private void OnSwitchPressed() {
        Debug.Log("スイッチが押されました");
        if (!PrepareBoard()) return;

        if (race.State == BoardRace.Stage.Ready) {
            race.Start(Stopwatch.GetTimestamp());
            Debug.Log("スタート");
        } else if (board.SetServoAngle(BoardRace.StartAngle)) {
            race.Reset();
        }
    }

    private void OnDistanceSample(int millimeters) {
        if (race.State != BoardRace.Stage.Running || !board.IsConnected) return;
        long now = Stopwatch.GetTimestamp();
        if (race.ObserveDistance(millimeters, now, board.SetServoAngle)) {
            Debug.Log($"ゴール {BoardRace.FormatTime(race.ElapsedCentiseconds(now))}");
        }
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
        board.SwitchPressed -= OnSwitchPressed;
        board.DistanceSampleReceived -= OnDistanceSample;
        board.Dispose();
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

    internal bool ObserveDistance(int millimeters, long now, Func<int, bool> moveServo) {
        if (State != Stage.Running) return false;
        if (millimeters == -1 || FarMinMm <= millimeters) {
            farSamples = Math.Min(farSamples + 1, FarSamplesRequired);
            if (farSamples == FarSamplesRequired) gestureArmed = true;
            return false;
        }

        farSamples = 0;
        if (!gestureArmed || millimeters < NearMinMm || NearMaxMm < millimeters) return false;
        if (lastGestureAt is long last && Stopwatch.GetElapsedTime(last, now).TotalMilliseconds < GestureIntervalMs)
            return false;

        int nextAngle = Math.Min(servoAngle + StepAngle, GoalAngle);
        if (!moveServo(nextAngle)) return false;
        servoAngle = nextAngle;
        gestureArmed = false;
        lastGestureAt = now;
        if (servoAngle < GoalAngle) return false;

        finishedAt = now;
        State = Stage.Finished;
        return true;
    }

    internal long ElapsedCentiseconds(long now) {
        if (State == Stage.Ready) return 0;
        long end = State == Stage.Finished ? finishedAt : now;
        return Stopwatch.GetElapsedTime(startedAt, end).Ticks / (TimeSpan.TicksPerMillisecond * 10);
    }

    internal static string FormatTime(long centiseconds) =>
        FormattableString.Invariant($"{centiseconds / 100:D2}:{centiseconds % 100:D2}");
}

