#include "stdafx.h"
#include "MCTest.h"
#include "platform/MCPresenter.h"
#include "platform/MCRefreshSteps.h"

#include <random>

namespace
{
    constexpr double NsPerMs = 1e6;
    constexpr double NsPerSecond = 1e9;

    constexpr int64_t Ns(double ms)
    {
        return static_cast<int64_t>(ms * NsPerMs);
    }

    /// <summary>
    /// The game's loop without vsync, on a screen whose compositor shows the newest picture done at each refresh, as
    /// MCGuiSystem::Run and MCSdlPresenter::Present have it: a frame's work, its show, then the hold until the next starts.
    /// What a picture shows is the battle as the frame started, so the view moves evenly where each refresh's picture
    /// started a refresh after the last one's.
    /// </summary>
    struct MCStagedLoop
    {
        /// <summary>How the frames are held: as MCScreenPacing has it, or as it was (to 80% of a refresh).</summary>
        enum class MCHold : uint8_t
        {
            Now,
            Before,
        };

        MCHold Hold = MCHold::Now;
        /// <summary>The rate Windows says, and the screen's own, a little apart as most are.</summary>
        double Hz = 75.0;
        double TrueHz = 74.98;
        /// <summary>A frame's work (ms), as much more or less by chance, and its show's own time.</summary>
        double WorkMs = 3.0;
        double WorkSpreadMs = 1.0;
        /// <summary>The work goes up by this much (ms) and back every four seconds (a fight coming and going).</summary>
        double WorkSwingMs = 0.0;
        double ShowMs = 0.7;
        /// <summary>How often a second a show is held up, and for how long (ms).</summary>
        double StallsPerSecond = 0.0;
        double StallLeastMs = 14.0;
        double StallMostMs = 27.0;
        /// <summary>How long after a refresh the compositor takes the picture; how late a hold ends, at most.</summary>
        double PickUpMs = 0.3;
        double OversleptMs = 0.2;
        /// <summary>What Windows' clock says, given the true times (as they are, unless a test says).</summary>
        std::function<std::optional<MCRefreshTimes>(MCRefreshTimes, std::mt19937&)> Clock =
            [](MCRefreshTimes times, std::mt19937&) { return std::optional(times); };

        /// <summary>What the player saw of a run.</summary>
        struct MCSeen
        {
            /// <summary>The share (%) of refreshes that moved the view by one refresh's worth, and frames a second.</summary>
            double Even = 0.0;
            double Fps = 0.0;
            /// <summary>The refreshes a second that didn't move it, and that moved it by two or more.</summary>
            double Still = 0.0;
            double Jumps = 0.0;
        };

        MCSeen Run(double seconds) const
        {
            constexpr uint32_t Seed = 5;
            constexpr int64_t BeginNs = Ns(5'000.0);
            constexpr double FirstRefreshMs = 5'004.0;
            std::mt19937 random(Seed);
            const auto between = [&random](double least, double most)
            {
                return least +
                       (most - least) * static_cast<double>(random()) / static_cast<double>(std::mt19937::max());
            };

            const auto refreshNs = [this](int64_t index)
            { return Ns(FirstRefreshMs) + std::llround(static_cast<double>(index) * NsPerSecond / TrueHz); };

            MCScreenPacing pacing;
            constexpr bool Is = true;
            pacing.Limit(Is);
            pacing.Composed(Is);
            pacing.Reaches(SDL_WINDOW_FULLSCREEN | SDL_WINDOW_INPUT_FOCUS, static_cast<uint64_t>(BeginNs));

            int64_t nowNs = BeginNs;
            const int64_t endNs = BeginNs + Ns(seconds * 1000.0);
            std::optional<int64_t> readNs;
            int64_t stallNs = StallsPerSecond > 0.0 ? BeginNs + Ns(1000.0 / StallsPerSecond) : endNs;
            // The newest picture done and the one on the screen, by when their frames started; the next refresh.
            std::optional<int64_t> done;
            std::optional<int64_t> shown;
            int64_t refresh = 0;
            int frames = 0;
            int refreshes = 0;
            int even = 0;
            int still = 0;
            int jumps = 0;

            const auto pass = [&](int64_t untilNs)
            {
                while (refreshNs(refresh) + Ns(PickUpMs) < untilNs)
                {
                    ++refresh;

                    if (!done.has_value())
                    {
                        continue;
                    }

                    if (shown.has_value())
                    {
                        // Even: within a third of a refresh of one refresh's worth.
                        constexpr double EvenShare = 0.35;
                        const double moved = static_cast<double>(*done - *shown) * TrueHz / NsPerSecond;
                        ++refreshes;
                        even += std::abs(moved - 1.0) < EvenShare ? 1 : 0;
                        still += moved <= 1.0 - EvenShare ? 1 : 0;
                        jumps += moved >= 1.0 + EvenShare ? 1 : 0;
                    }

                    shown = done;
                }

                nowNs = untilNs;
            };

            while (nowNs < endNs)
            {
                const int64_t startedNs = nowNs;
                constexpr double SwingNs = 4e9;
                const double swing =
                    WorkSwingMs / 2.0 * (1.0 - std::cos(2.0 * std::numbers::pi * static_cast<double>(nowNs) / SwingNs));
                pass(nowNs + Ns(std::max(0.1, swing + between(WorkMs - WorkSpreadMs, WorkMs + WorkSpreadMs))));
                double showMs = ShowMs;

                if (nowNs >= stallNs)
                {
                    showMs += between(StallLeastMs, StallMostMs);
                    // The next, half as soon or half as late again.
                    stallNs = nowNs + Ns(1000.0 / StallsPerSecond * between(0.5, 1.5));
                }

                pass(nowNs + Ns(showMs));
                done = startedNs;
                ++frames;
                pacing.Shown(showMs, false, Hz, static_cast<uint64_t>(nowNs));

                if (!readNs.has_value() || nowNs - *readNs >= MCRefreshSteps::ReadEveryNs)
                {
                    readNs = nowNs;
                    pacing.Timed(Clock({.VBlankNs = refreshNs(refresh), .PeriodNs = Ns(1000.0 / TrueHz)}, random),
                                 static_cast<uint64_t>(nowNs));
                }

                const double spentMs = static_cast<double>(nowNs - startedNs) / NsPerMs;
                pacing.Took(spentMs);
                const double leftMs = Hold == MCHold::Now ? pacing.HoldLeftMs(spentMs, static_cast<uint64_t>(nowNs))
                                                          : 1000.0 / Hz * MCScreenPacing::UnheldShare - spentMs;

                if (leftMs > 0.0)
                {
                    pass(nowNs + Ns(leftMs + between(0.0, OversleptMs)));
                }
            }

            const double shownRefreshes = std::max(refreshes, 1);
            return {.Even = 100.0 * even / shownRefreshes,
                    .Fps = frames / seconds,
                    .Still = still / seconds,
                    .Jumps = jumps / seconds};
        }

        /// <summary>A run held as it is now and one as it was, printed.</summary>
        std::pair<MCSeen, MCSeen> NowAndBefore(std::string_view what)
        {
            constexpr double Seconds = 120.0;
            Hold = MCHold::Now;
            const MCSeen now = Run(Seconds);
            Hold = MCHold::Before;
            const MCSeen before = Run(Seconds);
            Hold = MCHold::Now;
            std::printf(
                "  %-46s now %5.1f%% even, %5.1f fps, still %4.1f/s, jumps %4.1f/s | before %5.1f%%, %5.1f fps, "
                "still %4.1f/s, jumps %4.1f/s\n",
                std::string(what).c_str(), now.Even, now.Fps, now.Still, now.Jumps, before.Even, before.Fps,
                before.Still, before.Jumps);
            return {now, before};
        }
    };
}

TEST_CASE("refresh steps: a frame a refresh in step with the screen moves the view evenly, where 80% of one didn't")
{
    for (const auto& [hz, trueHz] : {std::pair(75.0, 74.98), std::pair(60.0, 59.94), std::pair(144.0, 143.98)})
    {
        MCStagedLoop loop;
        loop.Hz = hz;
        loop.TrueHz = trueHz;
        loop.WorkMs = 2.6;
        const auto [now, before] = loop.NowAndBefore(std::format("{:.0f} Hz", hz));
        CHECK(now.Even > 99.0);
        CHECK(before.Even < 85.0);
        CHECK(std::abs(now.Fps - trueHz) < 0.5);
    }
}

TEST_CASE("refresh steps: with no clock to go by, or a senseless one, a frame a refresh by the screen's rate")
{
    MCStagedLoop loop;
    loop.Clock = [](MCRefreshTimes, std::mt19937&) { return std::nullopt; };
    CHECK(loop.NowAndBefore("no clock").first.Even > 90.0);

    // A driver's nonsense (Chromium notes a period of 29 us), a period of another screen, and one long asleep.
    loop.Clock = [](MCRefreshTimes times, std::mt19937&)
    { return std::optional(MCRefreshTimes{.VBlankNs = times.VBlankNs, .PeriodNs = 29'000}); };
    CHECK(loop.NowAndBefore("a period of 29 us").first.Even > 90.0);
    loop.Clock = [](MCRefreshTimes times, std::mt19937&)
    { return std::optional(MCRefreshTimes{.VBlankNs = times.VBlankNs, .PeriodNs = Ns(1000.0 / 60.0)}); };
    CHECK(loop.NowAndBefore("another screen's period").first.Even > 90.0);
    loop.Clock = [](MCRefreshTimes times, std::mt19937&)
    { return std::optional(MCRefreshTimes{.VBlankNs = Ns(1.0), .PeriodNs = times.PeriodNs}); };
    CHECK(loop.NowAndBefore("a clock that stopped").first.Even > 90.0);
}

TEST_CASE("refresh steps: readings off now and then, noisy or all over the place cost next to nothing")
{
    MCStagedLoop loop;
    loop.Clock = [](MCRefreshTimes times, std::mt19937& random)
    {
        // Half a millisecond either way, and one in five anywhere in the refresh.
        constexpr uint32_t OneIn = 5;
        const int64_t off = random() % OneIn == 0 ? static_cast<int64_t>(random() % 13'000'000)
                                                  : static_cast<int64_t>(random() % 1'000'000) - 500'000;
        return std::optional(MCRefreshTimes{.VBlankNs = times.VBlankNs + off, .PeriodNs = times.PeriodNs});
    };

    CHECK(loop.NowAndBefore("a noisy clock").first.Even > 98.0);

    loop.Clock = [](MCRefreshTimes times, std::mt19937& random)
    {
        return std::optional(MCRefreshTimes{.VBlankNs = times.VBlankNs + static_cast<int64_t>(random() % 13'000'000),
                                            .PeriodNs = times.PeriodNs});
    };

    CHECK(loop.NowAndBefore("a clock at random").first.Even > 90.0);
}

TEST_CASE("refresh steps: a frame too slow for the screen keeps its own rate, never half the screen's")
{
    for (const double workMs : {5.0, 8.0, 10.0, 11.0, 12.0, 12.5, 13.0, 13.5, 15.0, 18.0, 20.0})
    {
        MCStagedLoop loop;
        loop.WorkMs = workMs;
        const auto [now, before] = loop.NowAndBefore(std::format("{:.1f} ms of work at 75 Hz", workMs));
        const double ownFps = std::min(loop.TrueHz, 1000.0 / (workMs + loop.ShowMs));
        CHECK(now.Fps > ownFps * 0.97);
        // One whose slowest frames fit is as even as a light one's; none is less even than it was.
        constexpr double WorkThatFitsMs = 11.5;
        CHECK(now.Even > (workMs < WorkThatFitsMs ? 99.0 : before.Even - 0.5));
    }
}

TEST_CASE("refresh steps: frames of uneven work, and work that comes and goes, move the view no worse than before")
{
    for (const auto& [workMs, spreadMs, swingMs] :
         {std::tuple(6.0, 3.0, 0.0), std::tuple(8.0, 5.0, 0.0), std::tuple(5.0, 1.0, 13.0), std::tuple(4.0, 1.0, 9.0)})
    {
        MCStagedLoop loop;
        loop.WorkMs = workMs;
        loop.WorkSpreadMs = spreadMs;
        loop.WorkSwingMs = swingMs;
        const auto [now, before] = loop.NowAndBefore(
            std::format("{:.0f} +- {:.0f} ms of work, {:.0f} more and back", workMs, spreadMs, swingMs));
        CHECK(now.Even > before.Even);
    }
}

TEST_CASE("refresh steps: the compositor taking its picture somewhat before or after the refresh changes nothing")
{
    for (const double pickUpMs : {-1.0, 0.0, 0.9, 3.0})
    {
        MCStagedLoop loop;
        loop.PickUpMs = pickUpMs;
        const auto [now, before] = loop.NowAndBefore(std::format("taken {:.1f} ms after the refresh", pickUpMs));
        CHECK(now.Even > 99.0);
        CHECK(now.Even > before.Even);
    }
}

TEST_CASE("refresh steps: shows held up several times a second cost their own refreshes alone")
{
    MCStagedLoop loop;
    loop.StallsPerSecond = 6.0;
    const auto [now, before] = loop.NowAndBefore("shows of 14-27 ms, 6 a second");
    CHECK(now.Even > before.Even + 10.0);
    loop.StallsPerSecond = 8.0;
    loop.NowAndBefore("shows of 14-27 ms, 8 a second");
}

TEST_CASE("refresh steps: the screen's rate changed is followed, and the clock's step")
{
    constexpr int64_t EveryNs = MCRefreshSteps::ReadEveryNs;
    constexpr int64_t Period75 = Ns(1000.0 / 75.0);
    constexpr int64_t Period60 = Ns(1000.0 / 60.0);
    MCRefreshSteps steps;
    int64_t nowNs = Ns(1000.0);
    CHECK(steps.ReadDue(nowNs));
    CHECK(!steps.InStep());
    // Without a clock: a refresh after the last.
    CHECK_EQ(steps.NextStartNs(nowNs, Period75), nowNs + Period75);

    steps.Read(MCRefreshTimes{.VBlankNs = nowNs, .PeriodNs = Period75}, 75.0, nowNs);
    CHECK(steps.InStep());
    CHECK(!steps.ReadDue(nowNs + EveryNs - 1));
    CHECK(steps.ReadDue(nowNs + EveryNs));
    CHECK_EQ(steps.NextStartNs(nowNs + Ns(1.0), Period75), nowNs + Period75 + MCRefreshSteps::LeadNs);
    // Started late in a refresh: the next one's all the same.
    CHECK_EQ(steps.NextStartNs(nowNs + Ns(12.0), Period75), nowNs + Period75 + MCRefreshSteps::LeadNs);
    CHECK_EQ(steps.NextStartNs(nowNs - Ns(2.0), Period75), nowNs + MCRefreshSteps::LeadNs);

    // Another rate: nothing kept of the old, the new one's times followed at once.
    nowNs += EveryNs;
    steps.Read(MCRefreshTimes{.VBlankNs = nowNs, .PeriodNs = Period75}, 60.0, nowNs);
    CHECK(!steps.InStep());
    int readings = 0;

    while (!steps.InStep() && ++readings < MCRefreshSteps::MostBad)
    {
        nowNs += EveryNs;
        steps.Read(MCRefreshTimes{.VBlankNs = nowNs, .PeriodNs = Period60}, 60.0, nowNs);
    }

    CHECK_EQ(readings, 1);

    // The same rate, its refreshes moved by half of one: taken as the screen's once enough say so.
    const int64_t movedNs = nowNs + Period60 / 2;

    for (int i = 1; i <= MCRefreshSteps::OutOfStepToFollow; ++i)
    {
        steps.Read(MCRefreshTimes{.VBlankNs = movedNs + i * Period60, .PeriodNs = Period60}, 60.0, nowNs);
    }

    CHECK(steps.InStep());
    CHECK_EQ(steps.NextStartNs(movedNs, Period60), movedNs + Period60 + MCRefreshSteps::LeadNs);

#ifndef _WIN32
    CHECK(!WindowsComposes());
    CHECK(!WindowsRefreshTimes().has_value());
#endif
}
