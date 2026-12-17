namespace NeecSample;

internal sealed class BoardRanking {
    internal const int Capacity = 5;
    private readonly long[] times = new long[Capacity];
    private int count;

    internal long LastTime { get; private set; }
    internal int LastIndex { get; private set; } = -1;

    internal void Record(long centiseconds) {
        LastTime = centiseconds;
        LastIndex = -1;

        // 同タイムなら先にゴールした記録を優先する
        int index = 0;
        while (index < count && times[index] <= centiseconds) ++index;
        if (index == Capacity) return;

        if (count < Capacity) ++count;
        for (int i = count - 1; index < i; --i) times[i] = times[i - 1];
        times[index] = centiseconds;
        LastIndex = index;
    }

    internal string GetTimeText(int index) =>
        index < count ? BoardRace.FormatTime(times[index]) : "--:--";
}
