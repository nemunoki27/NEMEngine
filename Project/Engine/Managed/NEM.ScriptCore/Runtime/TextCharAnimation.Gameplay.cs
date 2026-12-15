namespace NEMEngine;

public sealed unsafe partial class TextCharAnimation {

    public Object? TranslationSource { get => ReadSource(0); set => SetSource(0, value); }
    public Object? RotationSource { get => ReadSource(1); set => SetSource(1, value); }
    public Object? ScaleSource { get => ReadSource(2); set => SetSource(2, value); }
    public Object? ColorSource { get => ReadSource(3); set => SetSource(3, value); }

    public TimeSourceSettings TimeSource {
        get => ComponentTimeSource.Read(native, componentTypeID);
        set => ComponentTimeSource.Apply(native, componentTypeID, value);
    }

    public float Interval {
        get => IntervalSeconds;
        set => IntervalSeconds = ValidateSeconds(value);
    }

    public float TotalDuration {
        get => TotalSeconds;
        set => TotalSeconds = ValidateSeconds(value);
    }

    public EasingType Easing {
        get => TimingEasing;
        set {
            if (value is not (>= EasingType.Linear and <= EasingType.EaseInCirc or
                >= EasingType.EaseOutSine and <= EasingType.EaseOutCirc or
                >= EasingType.EaseInOutSine and <= EasingType.EaseInOutCirc))
                throw new ArgumentOutOfRangeException(nameof(value));
            TimingEasing = value;
        }
    }

    public void Play() => ControlRequest = 1;
    public void Pause() => ControlRequest = 2;
    public void Resume() => ControlRequest = 3;
    public void Stop() => ControlRequest = 4;

    public void Seek(float seconds) {
        SeekTimeRequest = ValidateSeconds(seconds);
        ControlRequest = 6;
    }

    private Object? ReadSource(int slot) {
        if (NativeAPI.GetTextAnimationSource == null) throw new NotSupportedException("TextCharAnimation APIが接続されていません");
        NativeEntity entity;
        AssetGUID asset;
        return NativeAPI.GetTextAnimationSource(native, slot, &entity, &asset) switch {
            0 => null,
            1 => GameObject.FromNative(entity),
            2 => new Prefab(asset),
            3 => new AnimationClip(asset),
            _ => throw new InvalidOperationException("文字アニメーションの参照先を取得できません")
        };
    }

    private void SetSource(int slot, Object? source) {
        if (NativeAPI.SetTextAnimationSource == null) throw new NotSupportedException("TextCharAnimation APIが接続されていません");
        NativeEntity target = NativeEntity.Null;
        AssetGUID asset = AssetGUID.None;
        switch (source) {
            case null: break;
            case GameObject entity:
                if (!entity) throw new ArgumentException("参照先のオブジェクトが見つかりません", nameof(source));
                target = GameObject.RawNative(entity);
                break;
            case Prefab or AnimationClip:
                asset = ((Asset)source).assetID;
                if (!asset.isValid) throw new ArgumentException("参照先のアセットが見つかりません", nameof(source));
                break;
            default: throw new ArgumentException("GameObject、Prefab、AnimationClipを指定してください", nameof(source));
        }
        if (NativeAPI.SetTextAnimationSource(native, slot, target, asset) == 0)
            throw new InvalidOperationException("文字アニメーションの参照先を変更できません");
    }

    private static float ValidateSeconds(float seconds) {
        if (!float.IsFinite(seconds) || seconds < 0) throw new ArgumentOutOfRangeException(nameof(seconds));
        return seconds;
    }
}
