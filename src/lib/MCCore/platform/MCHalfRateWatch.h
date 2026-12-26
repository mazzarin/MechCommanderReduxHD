#pragma once

#include <cstdint>

/// <summary>
/// Port-only (Redux HD): whether vsync holds a battle at half its screen's refresh. On Direct3D 9 a frame that just
/// misses a refresh can wait out the whole of the next, frame after frame: a player's PC (75 Hz, a frame's work close to
/// its 13.3 ms) played 19 of its 41 battles at 37 frames a second, the others at 75. It counts a battle's frames
/// (<see cref="Frame"/>): one held so lasts about two refreshes, enough of it the wait to show it that it would have come
/// sooner without vsync. A frame whose work alone lasts about as long isn't: vsync doesn't slow it.
/// </summary>
class MCHalfRateWatch
{
public:
    /// <summary>
    /// A frame of the battle: <paramref name="frameMs"/> long, <paramref name="showMs"/> of it the wait to show it, on a
    /// screen at <paramref name="refreshHz"/> (0, not known: the frame isn't counted).
    /// </summary>
    void Frame(double frameMs, double showMs, double refreshHz);

    /// <summary>
    /// The battle is over, and the next counts from nothing: whether vsync held it at half the refresh, that is, it was
    /// <see cref="LeastBattleMs"/> long at least and <see cref="HeldShare"/> of its frames were held.
    /// </summary>
    bool EndBattle();

    /// <summary>A frame held lasts this many refreshes at least, and at most this many.</summary>
    static constexpr double LeastRefreshes = 1.75;
    static constexpr double MostRefreshes = 2.5;
    /// <summary>
    /// And its work, the wait to show it left out, this many at most: past one, as the work that just misses is a little
    /// longer than a refresh.
    /// </summary>
    static constexpr double MostWorkRefreshes = 1.5;
    static constexpr double LeastBattleMs = 120'000.0;
    static constexpr double HeldShare = 0.5;

private:
    double _BattleMs = 0.0;
    uint64_t _Frames = 0;
    uint64_t _Held = 0;
};
