#include "stdafx.h"
#include "MCTest.h"
#include "platform/MCPresenter.h"
#include "platform/MCRefreshPacing.h"

namespace
{
    constexpr int64_t MsNs = 1'000'000;
    constexpr double Hz75 = 75.0;
    /// <summary>A 75 Hz screen's refresh as such screens have it (1440x900's 74.98 Hz), not quite the rate SDL gives.</summary>
    constexpr int64_t Refresh75Ns = 13'336'890;
    constexpr int64_t Refresh60Ns = 16'683'350;
    constexpr double Hz60 = 60.0;

    /// <summary>
    /// A PC whose compositor picks the last frame shown up a little after each refresh, and the game's loop on it in the
    /// order MCSdlPresenter has it: the wait before the input, the frame's work, the wait to be shown, the show.
    /// </summary>
    struct MCStagedScreen
    {
        /// <summary>When the compositor picks a frame up after a refresh, how late a sleep ends, a show's own time.</summary>
        int64_t PickUpNs = 400'000;
        int64_t OversleptNs = 300'000;
        int64_t ShowNs = 500'000;

        int64_t NowNs = 5'000 * MsNs;
        int64_t PeriodNs = Refresh75Ns;
        double Hz = Hz75;
        bool Timed = true;
        int64_t NextRefreshNs = 5'004 * MsNs;
        /// <summary>What Windows gives for the times, given the true ones (as they are, unless a test says).</summary>
        std::function<std::optional<MCRefreshTimes>(MCRefreshTimes)> Given = [](MCRefreshTimes times)
        { return std::optional(times); };
        bool Sleeps = true;
        int SleepsAsked = 0;

        MCFrameQueuePacing Queue;
        std::optional<MCRefreshPacing> Pacing;
        int64_t LastShowNs = 0;

        /// <summary>The frame waiting to be picked up (its number; 0: none), and the counts of what the screen did.</summary>
        int Waiting = 0;
        int Shown = 0;
        int Refreshes = 0;
        int Taken = 0;
        int Unseen = 0;
        /// <summary>When the last frame's input was read, and how long before it was picked up that was.</summary>
        int64_t InputNs = 0;
        int64_t InputAgeNs = 0;

        MCStagedScreen() { Begin(); }
        MCStagedScreen(const MCStagedScreen&) = delete;
        MCStagedScreen& operator=(const MCStagedScreen&) = delete;

        MCRefreshPacing::MCWorld World()
        {
            return {.Now = [this] { return static_cast<uint64_t>(NowNs); },
                    .Sleep =
                        [this](uint64_t ns)
                    {
                        ++SleepsAsked;
                        Pass(Sleeps ? static_cast<int64_t>(ns) + OversleptNs : 0);
                    },
                    // Mostly the refresh to come, as Windows 10 gives it.
                    .Read = [this] { return Given({.VBlankNs = NextRefreshNs, .PeriodNs = PeriodNs}); }};
        }

        void Begin() { Pacing = MCRefreshPacing::Begin(World(), {.Hz = Hz, .Timed = Timed}); }

        /// <summary><paramref name="ns"/> pass, the compositor picking up the frame there is after each refresh.</summary>
        void Pass(int64_t ns)
        {
            const int64_t untilNs = NowNs + ns;

            while (NextRefreshNs + PickUpNs <= untilNs)
            {
                ++Refreshes;

                if (std::exchange(Waiting, 0) != 0)
                {
                    ++Taken;
                    InputAgeNs = NextRefreshNs + PickUpNs - InputNs;
                }

                NextRefreshNs += PeriodNs;
            }

            NowNs = untilNs;
        }

        /// <summary>A frame of <paramref name="workMs"/>.</summary>
        void Frame(double workMs)
        {
            if (Pacing->StartWaits())
            {
                const int64_t fromNs = NowNs;
                Pacing->WaitToStart();
                LastShowNs += LastShowNs != 0 ? NowNs - fromNs : 0;
            }

            const int64_t inputNs = NowNs;
            Pass(std::llround(workMs * MsNs));

            if (LastShowNs != 0)
            {
                const double workedMs = static_cast<double>(NowNs - LastShowNs) / MsNs;
                Pacing->Ahead(Queue.Worked(workedMs, Hz, Pacing->TakenGapMs()) > MCFrameQueuePacing::Fewest);
            }

            if (Pacing->ShowWaits())
            {
                Pacing->WaitToShow();
            }

            LastShowNs = NowNs;
            Pass(ShowNs);

            // One the compositor hasn't picked up yet is replaced, never seen.
            Unseen += Waiting != 0 ? 1 : 0;
            Waiting = ++Shown;
            InputNs = inputNs;
            Pacing->Shown({.Hz = Hz, .Timed = Timed});
        }

        void Frames(int count, double workMs)
        {
            for (int i = 0; i < count; ++i)
            {
                Frame(workMs);
            }
        }

        /// <summary>The refreshes with no new frame since the last <see cref="Count"/>.</summary>
        int Repeated() const { return Refreshes - Taken; }
        void Count()
        {
            Refreshes = 0;
            Taken = 0;
            Unseen = 0;
            Shown = 0;
            SleepsAsked = 0;
        }

        /// <summary>The frames a second the screen took since the last <see cref="Count"/>.</summary>
        double Fps() const
        {
            return static_cast<double>(Taken) * 1000.0 * MsNs / (static_cast<double>(Refreshes) * PeriodNs);
        }
    };

    constexpr int TenMinutes = 45'000;
}

TEST_CASE("refresh pacing: only SDL's Direct3D 9 renderer under Windows' compositor is paced")
{
    CHECK(MCRefreshPacing::Suits("direct3d", true));
    CHECK(!MCRefreshPacing::Suits("direct3d", false));

    for (const std::string_view renderer :
         {"direct3d11", "direct3d12", "vulkan", "gpu", "opengl", "metal", "software", ""})
    {
        CHECK(!MCRefreshPacing::Suits(renderer, true));
    }

#ifndef _WIN32
    CHECK(!WindowsComposes());
    CHECK(!WindowsRefreshes().Read().has_value());
#endif
}

TEST_CASE("refresh pacing: without Windows' times, or with another screen's, it goes by the screen's rate alone")
{
    MCStagedScreen screen;
    const auto byRate = [&screen](MCRefreshPacing::MCScreen shown)
    {
        const std::optional<MCRefreshPacing> pacing = MCRefreshPacing::Begin(screen.World(), shown);
        REQUIRE(pacing.has_value());
        return pacing->ByRate();
    };

    CHECK(!byRate({.Hz = Hz75, .Timed = true}));
    // Another screen than the one Windows times, or times of another rate.
    CHECK(byRate({.Hz = Hz75, .Timed = false}));
    CHECK(byRate({.Hz = Hz60, .Timed = true}));
    // Its rate not known: nothing to go by.
    CHECK(!MCRefreshPacing::Begin(screen.World(), {.Hz = 0.0, .Timed = true}).has_value());

    // 59 Hz is said for 59.94.
    screen.PeriodNs = Refresh60Ns;
    CHECK(!byRate({.Hz = 59.0, .Timed = true}));

    screen.Given = [](MCRefreshTimes) { return std::nullopt; };
    CHECK(byRate({.Hz = Hz60, .Timed = true}));
    // A driver's nonsense (Chromium notes a period of 29 us).
    screen.Given = [](MCRefreshTimes times)
    { return std::optional(MCRefreshTimes{.VBlankNs = times.VBlankNs, .PeriodNs = 29'000}); };
    CHECK(byRate({.Hz = Hz60, .Timed = true}));
}

TEST_CASE("refresh pacing: the game keeps the refreshes by Windows' times, or by the rate while the work is near one")
{
    CHECK(MCRefreshPacing::Keeps(Hz75, true, false));
    CHECK(MCRefreshPacing::Keeps(Hz75, true, true));
    CHECK(MCRefreshPacing::Keeps(Hz75, false, true));
    // Frames in good time are shown best by the renderer's vsync, and a screen of an unknown rate by it alone.
    CHECK(!MCRefreshPacing::Keeps(Hz75, false, false));
    CHECK(!MCRefreshPacing::Keeps(0.0, true, true));
}

TEST_CASE(
    "refresh pacing: by the screen's rate alone a late frame still costs its lateness, the drift a frame a minute")
{
    MCStagedScreen screen;
    // Never any times: 75 Hz is all there is to go by, the screen's own 74.98 drifting through it.
    screen.Given = [](MCRefreshTimes) { return std::nullopt; };
    screen.Begin();
    CHECK(screen.Pacing->ByRate());
    screen.Frames(200, 9.0);
    screen.Count();
    screen.Frames(TenMinutes, 9.0);
    CHECK(screen.Fps() > 74.9);
    CHECK(screen.Unseen <= 15);

    screen.Frames(200, 13.5);
    screen.Count();
    screen.Frames(TenMinutes, 13.5);
    CHECK(screen.Fps() > 70.0);
}

TEST_CASE("refresh pacing: frames in good time are shown one a refresh, without drift, their input as fresh as can be")
{
    MCStagedScreen screen;
    screen.Frames(10, 9.0);
    screen.Count();
    screen.Frames(TenMinutes, 9.0);
    CHECK_EQ(screen.Unseen, 0);
    CHECK_EQ(screen.Repeated(), 0);
    CHECK_EQ(screen.Taken, TenMinutes);
    // Read just after the last frame was taken: a refresh before this one is.
    CHECK(screen.InputAgeNs <= screen.PeriodNs);
    // One sleep a frame, and no spinning.
    CHECK_EQ(screen.SleepsAsked, TenMinutes);
}

TEST_CASE("refresh pacing: work slightly over a refresh shows at the work's own rate, not half the screen's")
{
    MCStagedScreen screen;
    // 14 ms with the show's own time.
    constexpr double WorkMs = 13.5;
    screen.Frames(200, WorkMs);
    screen.Count();
    screen.Frames(TenMinutes, WorkMs);
    CHECK_EQ(screen.Unseen, 0);
    CHECK(screen.Fps() > 71.0);
    CHECK(screen.Fps() < 72.0);

    // Half as much again: 48 a second, where whole refreshes would give 37.
    screen.Frames(200, 20.3);
    screen.Count();
    screen.Frames(TenMinutes, 20.3);
    CHECK_EQ(screen.Unseen, 0);
    CHECK(screen.Fps() > 47.5);
}

TEST_CASE("refresh pacing: light and heavy frames in turn still give the screen one each refresh")
{
    MCStagedScreen screen;

    for (int i = 0; i < TenMinutes; ++i)
    {
        if (i == 200)
        {
            screen.Count();
        }

        screen.Frame(i % 2 == 0 ? 7.0 : 16.0);
    }

    CHECK_EQ(screen.Unseen, 0);
    CHECK_EQ(screen.Repeated(), 0);
}

TEST_CASE("refresh pacing: a compositor late to pick a frame up still gets each frame that waits to be shown")
{
    MCStagedScreen screen;
    // Work near a refresh, so each frame is started ahead and waits to be shown.
    screen.Frames(200, 12.0);
    REQUIRE(!screen.Pacing->StartWaits());
    screen.PickUpNs = 1'700'000;
    screen.Count();
    screen.Frames(TenMinutes, 12.0);
    CHECK_EQ(screen.Unseen, 0);
    CHECK_EQ(screen.Repeated(), 0);
}

TEST_CASE("refresh pacing: one late frame costs one refresh, a long stall is not caught up")
{
    MCStagedScreen screen;
    screen.Frames(200, 9.0);
    screen.Count();
    screen.Frame(15.0);
    screen.Frames(200, 9.0);
    CHECK_EQ(screen.Repeated(), 1);
    CHECK_EQ(screen.Unseen, 0);

    // Two seconds, the compositor's times as old as the last frame it showed.
    constexpr double StallMs = 2000.0;
    screen.Count();
    screen.Frame(StallMs);
    const int stalled = screen.Repeated();
    CHECK(stalled >= 149);
    CHECK(stalled <= 151);
    screen.Frames(200, 1.0);
    // Each of the light frames after it had a refresh of its own.
    CHECK_EQ(screen.Unseen, 0);
    CHECK(screen.Repeated() <= stalled + 1);
    CHECK(!screen.Pacing->ByRate());
}

TEST_CASE("refresh pacing: after a frame that missed its refresh the next starts at once, and still never shows early")
{
    MCStagedScreen screen;
    screen.Frames(200, 9.0);
    CHECK(screen.Pacing->StartWaits());
    screen.Frame(15.0);
    CHECK(!screen.Pacing->StartWaits());
    CHECK(screen.Pacing->ShowWaits());
    // The next, light, waits to be shown; it's in its refresh, so the one after it waits before its input again.
    screen.Frame(2.0);
    CHECK(screen.Pacing->StartWaits());
    CHECK_EQ(screen.Unseen, 0);
}

TEST_CASE("refresh pacing: a frame shown the moment the last is taken has that refresh to itself")
{
    MCStagedScreen screen;
    screen.OversleptNs = 0;
    screen.ShowNs = 0;
    screen.Frames(200, 9.0);
    // Shown on time to the ns, as a reading puts the refreshes a little later than thought: not in the last one's.
    screen.Given = [](MCRefreshTimes times)
    { return std::optional(MCRefreshTimes{.VBlankNs = times.VBlankNs + MsNs, .PeriodNs = times.PeriodNs}); };
    screen.Pacing->WaitToStart();
    CHECK(static_cast<int64_t>(screen.Pacing->Shown({.Hz = Hz75, .Timed = true})) > screen.PeriodNs / 2);
}

TEST_CASE("refresh pacing: times out of step now and then are left out, with too many the screen's rate is used")
{
    MCStagedScreen screen;
    int reading = 0;
    screen.Given = [&reading](MCRefreshTimes times)
    {
        // Every reading a little off, one in seven by a good part of a refresh.
        const int64_t noiseNs = (++reading % 5 - 2) * 40'000;
        const int64_t outNs = reading % 7 == 0 ? 5 * MsNs : 0;
        return std::optional(
            MCRefreshTimes{.VBlankNs = times.VBlankNs + noiseNs - outNs, .PeriodNs = times.PeriodNs + noiseNs / 10});
    };

    screen.Begin();
    screen.Frames(200, 9.0);
    screen.Count();
    screen.Frames(TenMinutes, 9.0);
    CHECK_EQ(screen.Unseen, 0);
    CHECK_EQ(screen.Repeated(), 0);
    CHECK(!screen.Pacing->ByRate());

    // All over the place: a different part of a refresh each time.
    screen.Given = [&reading](MCRefreshTimes times)
    {
        return std::optional(MCRefreshTimes{.VBlankNs = times.VBlankNs + (++reading * 37 % 100) * times.PeriodNs / 100,
                                            .PeriodNs = times.PeriodNs});
    };

    screen.Frames(1000, 9.0);
    CHECK(screen.Pacing->ByRate());
    screen.Count();
    screen.Frames(TenMinutes, 9.0);
    CHECK(screen.Fps() > 74.9);
}

TEST_CASE("refresh pacing: Windows' times gone in mid-run, the refreshes go on as they were")
{
    MCStagedScreen screen;
    screen.Frames(200, 9.0);
    const auto given = screen.Given;
    screen.Given = [](MCRefreshTimes) { return std::nullopt; };
    screen.Count();
    CHECK(!screen.Pacing->LeftOut());
    screen.Frames(MCRefreshPacing::MostBad - 1, 9.0);
    CHECK(screen.Pacing->LeftOut());
    CHECK(!screen.Pacing->ByRate());
    CHECK_EQ(screen.Repeated(), 0);
    CHECK_EQ(screen.Unseen, 0);

    // Back in time: as if nothing had happened.
    screen.Given = given;
    screen.Frames(MCRefreshPacing::MostBad, 9.0);
    CHECK(!screen.Pacing->ByRate());

    // Gone for good: the same refreshes, by the rate they had.
    screen.Given = [](MCRefreshTimes) { return std::nullopt; };
    screen.Count();
    screen.Frames(TenMinutes, 9.0);
    CHECK(screen.Pacing->ByRate());
    CHECK_EQ(screen.Unseen, 0);
    CHECK(screen.Repeated() <= 1);

    // And there again, their step another by now: followed once they've been sound for a while.
    screen.Given = given;
    screen.NextRefreshNs += 5 * MsNs;
    screen.Frames(MCRefreshPacing::MostBad * 2, 9.0);
    CHECK(!screen.Pacing->ByRate());
    CHECK(screen.Pacing->StartWaits());
    screen.Count();
    screen.Frames(1000, 9.0);
    CHECK_EQ(screen.Unseen, 0);
    CHECK_EQ(screen.Repeated(), 0);
}

TEST_CASE("refresh pacing: the screen's rate and its refreshes' step may change")
{
    MCStagedScreen screen;
    screen.Frames(200, 9.0);

    // The player sets 60 Hz: SDL says so a few frames before Windows' times do.
    screen.Hz = Hz60;
    screen.Frames(5, 9.0);
    screen.PeriodNs = Refresh60Ns;
    screen.Frames(20, 9.0);
    screen.Count();
    screen.Frames(1000, 9.0);
    CHECK_EQ(screen.Unseen, 0);
    CHECK_EQ(screen.Repeated(), 0);
    CHECK(!screen.Pacing->ByRate());

    // The same rate from another moment (the screen off and on).
    screen.NextRefreshNs += 7 * MsNs;
    screen.Frames(20, 9.0);
    screen.Count();
    screen.Frames(1000, 9.0);
    CHECK_EQ(screen.Unseen, 0);
    CHECK_EQ(screen.Repeated(), 0);

    // A window dragged to a screen Windows' times aren't of.
    screen.Hz = Hz75;
    screen.PeriodNs = Refresh75Ns;
    screen.Timed = false;
    screen.Frames(MCRefreshPacing::MostBad, 9.0);
    CHECK(screen.Pacing->ByRate());
    CHECK(!screen.Pacing->LeftOut());
    screen.Count();
    screen.Frames(TenMinutes, 9.0);
    CHECK(screen.Fps() > 74.9);
}

TEST_CASE("refresh pacing: vsync off and on begins it anew, its first frame not held")
{
    MCStagedScreen screen;
    screen.Frames(50, 9.0);
    CHECK(screen.Pacing->StartWaits());
    // Off, frames go out as they're made; on again:
    screen.Pacing.reset();
    screen.Pass(40 * MsNs);
    screen.Begin();
    REQUIRE(screen.Pacing.has_value());
    CHECK(!screen.Pacing->StartWaits());
    CHECK(!screen.Pacing->ShowWaits());
    CHECK_EQ(screen.Pacing->TakenGapMs(), 0.0);
    screen.Frames(10, 9.0);
    screen.Count();
    screen.Frames(1000, 9.0);
    CHECK_EQ(screen.Unseen, 0);
    CHECK_EQ(screen.Repeated(), 0);
}

TEST_CASE("refresh pacing: a timer that doesn't sleep never keeps the processor busy")
{
    MCStagedScreen screen;
    screen.Frame(1.0);
    REQUIRE(screen.Pacing->ShowWaits());
    screen.Sleeps = false;
    screen.SleepsAsked = 0;
    screen.Pacing->WaitToShow();
    CHECK_EQ(screen.SleepsAsked, MCRefreshPacing::MostSleeps);
}
