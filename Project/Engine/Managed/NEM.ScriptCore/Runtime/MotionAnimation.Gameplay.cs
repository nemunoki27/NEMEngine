using System.Text.Json;
using System.Text.Json.Nodes;

namespace NEMEngine;

public sealed unsafe partial class MotionAnimation {

    public MotionAnimationSettings GetSettings() => ComponentSettingsTransfer.Read(native, componentTypeID)
        .Deserialize<MotionAnimationSettings>(MotionAnimationTransfer.Options)!;

    public void SetSettings(MotionAnimationSettings settings) {
        ArgumentNullException.ThrowIfNull(settings);
        ComponentSettingsTransfer.Apply(native, componentTypeID,
            JsonSerializer.SerializeToNode(settings, MotionAnimationTransfer.Options)!.AsObject());
    }

    public TimeSourceSettings TimeSource {
        get => ComponentTimeSource.Read(native, componentTypeID);
        set => ComponentTimeSource.Apply(native, componentTypeID, value);
    }

    public MotionAnimationState GetState() => new() {
        Time = CurrentTime, Position = CurrentPosition, Rotation = CurrentRotation,
        DeltaPosition = DeltaPosition, DeltaRotation = DeltaRotation,
        IsPlaying = IsPlaying, IsPaused = IsPaused, IsFinished = IsFinished,
        Cycles = Cycles, Diagnostic = Diagnostic
    };

    public void Play() => Command(1);
    public void Pause() => Command(2);
    public void Resume() => Command(3);
    public void Stop() => Command(4);
    public void Reset() => Command(5);
    public void Seek(double seconds) {
        if (!double.IsFinite(seconds) || seconds < 0) throw new ArgumentOutOfRangeException(nameof(seconds));
        Command(6, seconds);
    }
    public void RecaptureOrigin() => Command(7);
    public void FreezeTarget() => Command(8);
    public void CaptureTarget() => Command(9);

    public void SetTarget(GameObject? target, bool capture = true) => ComponentSettingsTransfer.Apply(native, componentTypeID,
        new JsonObject { ["targetNative"] = JsonSerializer.SerializeToNode(GameObject.RawNative(target), MotionAnimationTransfer.Options), ["capture"] = capture });
    public void SetSpline(GameObject? spline) => ComponentSettingsTransfer.Apply(native, componentTypeID,
        new JsonObject { ["splineNative"] = JsonSerializer.SerializeToNode(GameObject.RawNative(spline), MotionAnimationTransfer.Options) });

    // 通知を格納できたときだけ消費する
    public MotionAnimationEvents ConsumeEvents() {
        if (NativeAPI.ConsumeMotionAnimationEvents == null) throw new NotSupportedException("MotionAnimation APIが接続されていません");
        ulong[] segments = [];
        while (true) {
            ulong cycles, completions;
            int count;
            fixed (ulong* data = segments) {
                count = NativeAPI.ConsumeMotionAnimationEvents(native, data, segments.Length, &cycles, &completions);
            }
            if (count < 0) throw new InvalidOperationException("MotionAnimationの通知を取得できません");
            if (count <= segments.Length) {
                if (count != segments.Length) Array.Resize(ref segments, count);
                return new MotionAnimationEvents { Segments = segments, Cycles = cycles, Completions = completions };
            }
            segments = new ulong[count];
        }
    }

    private void Command(int command, double time = 0) {
        if (NativeAPI.MotionAnimationCommand == null || NativeAPI.MotionAnimationCommand(native, command, time) == 0)
            throw new InvalidOperationException("MotionAnimationを操作できません");
    }
}
