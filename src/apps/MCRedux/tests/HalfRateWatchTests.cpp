#include "stdafx.h"
#include "MCTest.h"
#include "platform/MCHalfRateWatch.h"

namespace
{
    constexpr double RefreshHz = 75.0;
    constexpr double RefreshMs = 1000.0 / RefreshHz;
    constexpr double Minute = 60'000.0;

    /// <summary>
    /// <paramref name="ms"/> of a battle's frames at 75 Hz, each <paramref name="workMs"/> of work and then the wait to
    /// show it until <paramref name="frameMs"/>.
    /// </summary>
    void Play(MCHalfRateWatch& watch, double ms, double frameMs, double workMs)
    {
        for (double played = 0.0; played < ms; played += frameMs)
        {
            watch.Frame(frameMs, frameMs - workMs, RefreshHz);
        }
    }

    /// <summary>Whether a battle of <paramref name="ms"/> of such frames was held at half the refresh.</summary>
    bool Held(double ms, double frameMs, double workMs)
    {
        MCHalfRateWatch watch;
        Play(watch, ms, frameMs, workMs);
        return watch.EndBattle();
    }
}

/// <summary>
/// Port-only (Redux HD): a battle vsync held at half the screen's refresh is told from one at its full rate, one whose own
/// work takes two refreshes, one between the two rates and one too short to say; and each battle is counted alone.
/// </summary>
TEST_CASE(
    "half rate: a battle held at two refreshes a frame is told from one on time, one slow of itself and a short one")
{
    constexpr double Battle = 3.0 * Minute;
    // Work that fits a refresh, and work that just misses it, shown a whole refresh later.
    CHECK(Held(Battle, 2.0 * RefreshMs, 10.0));
    CHECK(Held(Battle, 2.0 * RefreshMs, 14.0));
    // The player's: 27 ms at 75 Hz, 28 at its slower.
    CHECK(Held(Battle, 27.0, 12.0));
    CHECK(Held(Battle, 28.0, 12.0));

    CHECK(!Held(Battle, RefreshMs, 10.0));
    // The computer's own work: without vsync its frames would last as long.
    CHECK(!Held(Battle, 2.0 * RefreshMs, 25.0));
    // Some frames a refresh late, as where the screen takes a late frame as it comes (57 a second at 60 Hz).
    CHECK(!Held(Battle, 1.3 * RefreshMs, 12.0));
    // Held to a rate of its own, not to two refreshes.
    CHECK(!Held(Battle, 5.0 * RefreshMs, 10.0));
    CHECK(!Held(Minute, 2.0 * RefreshMs, 10.0));
}

TEST_CASE("half rate: half a battle's frames held are enough, fewer aren't, and each battle is counted alone")
{
    constexpr double Shown = 2.0 * RefreshMs;
    MCHalfRateWatch watch;
    // As many frames of each: 4 minutes held, 2 on time.
    Play(watch, 4.0 * Minute, Shown, 12.0);
    Play(watch, 1.9 * Minute, RefreshMs, 12.0);
    CHECK(watch.EndBattle());
    CHECK(!watch.EndBattle());

    Play(watch, 4.0 * Minute, Shown, 12.0);
    Play(watch, 3.0 * Minute, RefreshMs, 12.0);
    CHECK(!watch.EndBattle());

    // Two halves of one long enough, a battle's end between them.
    Play(watch, 1.5 * Minute, Shown, 12.0);
    CHECK(!watch.EndBattle());
    Play(watch, 1.5 * Minute, Shown, 12.0);
    CHECK(!watch.EndBattle());

    // A screen whose refresh isn't known says nothing.
    for (int i = 0; i < 10'000; i++)
    {
        watch.Frame(Shown, Shown / 2.0, 0.0);
    }

    CHECK(!watch.EndBattle());
}
