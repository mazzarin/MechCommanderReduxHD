#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <utility>

/// <summary>
/// Port-only (Redux HD): the screen's refreshes, as Windows' compositor times them: when one of them is (the last, or on
/// Windows 10 mostly the next), and how far apart they are. On SDL_GetTicksNS's clock (before 0 just after the start).
/// </summary>
struct MCRefreshTimes
{
    int64_t VBlankNs = 0;
    int64_t PeriodNs = 0;
};

/// <summary>
/// Port-only (Redux HD): shows a frame a refresh without the renderer's vsync, on SDL's Direct3D 9 renderer (a PC with no
/// Direct3D 11). That renderer has one back buffer, so with its vsync a frame ready just after its refresh waits for the
/// next one before the game can start another: 14 ms of work at 75 Hz showed 37 frames a second. The 1998 game asked
/// for two back buffers in full screen, where a late frame costs its lateness alone; here Windows' compositor holds the
/// frame shown, and the game keeps the time itself:
/// <list type="bullet">
/// <item>A frame shown is taken at the next refresh (<see cref="EdgeAfter"/>). Another shown before then would replace it
/// unseen, so the show waits until it's taken (<see cref="ShowWaits"/>): never more frames than the screen takes.</item>
/// <item>A frame shown in its refresh leaves the next one time to spare: the wait comes before its input is read
/// (<see cref="StartWaits"/>), so the input is as fresh as with vsync.</item>
/// <item>After a frame shown late, or while the frames' work comes near a refresh (<see cref="Ahead"/>), the next starts
/// at once, which makes up the lateness.</item>
/// <item>Only the last frame shown counts, so nothing is caught up after a stall.</item>
/// </list>
/// The refreshes are Windows' own, read after each frame. A reading out of step with those before it is left out (Firefox
/// notes Windows' times on Intel's chips are "all over the place once in a while"). With too many of them, or none to be
/// had, only the screen's rate is left to go by (<see cref="ByRate"/>), until Windows' times are sound again. That drifts
/// through the screen's true refreshes: for some seconds in a minute frames are repeated or lost now and then. It still
/// shows a PC whose frames take near a refresh far more of them than the renderer's vsync, but not one whose frames are
/// in good time, so then it's the renderer's (<see cref="Keeps"/>).
/// </summary>
class MCRefreshPacing
{
public:
    /// <summary>The clock, a sleep and Windows' times (the tests' stand in for them).</summary>
    struct MCWorld
    {
        /// <summary>The time now (SDL_GetTicksNS).</summary>
        std::function<uint64_t()> Now;
        /// <summary>Sleeps for this long (ns), giving the processor up.</summary>
        std::function<void(uint64_t)> Sleep;
        /// <summary>Windows' times now; none when it gives none.</summary>
        std::function<std::optional<MCRefreshTimes>()> Read;
    };

    /// <summary>
    /// Whether frames shown by SDL's renderer <paramref name="renderer"/> (its name) can be paced here: Direct3D 9's alone,
    /// with Windows' compositor putting them on the screen (<paramref name="composed"/>: <see cref="WindowsComposes"/>).
    /// </summary>
    static bool Suits(std::string_view renderer, bool composed);

    /// <summary>The screen the frames are shown on.</summary>
    struct MCScreen
    {
        /// <summary>Its refresh rate, as SDL gives it (0: not known).</summary>
        double Hz = 0.0;
        /// <summary>Whether the refreshes Windows times are this screen's.</summary>
        bool Timed = false;
    };

    /// <summary>
    /// Whether the game keeps the refreshes itself, not the renderer's vsync, on a screen of <paramref name="hz"/>: by Windows'
    /// times (<paramref name="byTimes"/>) always, by the rate alone only while the frames' work is near a refresh
    /// (<paramref name="nearRefresh"/>).
    /// </summary>
    static bool Keeps(double hz, bool byTimes, bool nearRefresh) { return hz > 0.0 && (byTimes || nearRefresh); }

    /// <summary>The pacing for <paramref name="screen"/>; none when its rate isn't known.</summary>
    static std::optional<MCRefreshPacing> Begin(MCWorld world, const MCScreen& screen);

    /// <summary>
    /// Whether each frame starts as soon as the last is shown (<paramref name="ahead"/>), waiting only to be shown: a
    /// refresh more to do its work in, for input up to a refresh older.
    /// </summary>
    void Ahead(bool ahead) { _Ahead = ahead; }

    /// <summary>Whether the next frame is to wait for the screen now, before its input is read.</summary>
    bool StartWaits() const;
    /// <summary>Whether a frame shown now would replace one the screen hasn't taken: it's to wait.</summary>
    bool ShowWaits() const;
    /// <summary>Sleeps until the screen has taken the last frame shown, for the next to start.</summary>
    void WaitToStart();
    /// <summary>Sleeps until the next frame may be shown (<see cref="ShowWaits"/>).</summary>
    void WaitToShow();

    /// <summary>
    /// A frame was shown now, on <paramref name="screen"/>: how long until the screen takes it (ns).
    /// </summary>
    uint64_t Shown(const MCScreen& screen);

    /// <summary>How long after the frame before it the last one shown is taken (ms; 0: there was none).</summary>
    double TakenGapMs() const { return _TakenGapMs; }

    /// <summary>Whether the last frame's reading of Windows' times was left out: none, or not to be relied on.</summary>
    bool LeftOut() const { return _LeftOut; }

    /// <summary>Whether the frames go by the screen's rate alone, Windows' times not to be relied on.</summary>
    bool ByRate() const { return _ByRate; }

    /// <summary>
    /// How long after a refresh the compositor is taken to have picked up the frame shown before it: at most this, and
    /// at most <see cref="PickUpShare"/> of a refresh.
    /// </summary>
    static constexpr int64_t PickUpNs = 1'000'000;
    static constexpr double PickUpShare = 0.1;
    /// <summary>
    /// A frame that waits to be shown waits this much longer after that, at most <see cref="SettleShare"/> of a refresh: on a
    /// busy PC the compositor can be late to pick the last one up, and would pick up this one in its place. The frame after
    /// it starts as much later and has as much longer, so it costs nothing.
    /// </summary>
    static constexpr int64_t SettleNs = 1'000'000;
    static constexpr double SettleShare = 0.075;
    /// <summary>The most of a refresh Windows' period and the screen's rate may differ by (59 Hz is said for 59.94).</summary>
    static constexpr double PeriodApartShare = 0.025;
    /// <summary>A reading this far (ns) from now is an old one: the compositor has slept.</summary>
    static constexpr int64_t OldNs = 1'000'000'000;
    /// <summary>A reading further than this share of a refresh from where the ones before put it is out of step...</summary>
    static constexpr double OutOfStepShare = 0.1;
    /// <summary>...and this many of them in a row are the screen's new step.</summary>
    static constexpr int OutOfStepToFollow = 8;
    /// <summary>The share of its difference each reading in step moves the refreshes by: one alone is noisy.</summary>
    static constexpr double FollowShare = 0.125;
    /// <summary>With this many more bad readings than good ones the screen's rate is used alone, until as many more good ones.</summary>
    static constexpr int MostBad = 60;
    /// <summary>The shortest sleep: where Windows has no finer timer, SDL rounds one under this down to none.</summary>
    static constexpr uint64_t ShortestSleepNs = 1'000'000;
    /// <summary>The most sleeps a wait takes: a timer that doesn't sleep never keeps the processor busy.</summary>
    static constexpr int MostSleeps = 4;

private:
    explicit MCRefreshPacing(MCWorld world) : _World(std::move(world)) {}

    int64_t Now() const { return static_cast<int64_t>(_World.Now()); }
    /// <summary>Reads Windows' times at <paramref name="nowNs"/> and sets the refreshes by them, or by the screen's rate.</summary>
    void Read(const MCScreen& screen, int64_t nowNs);
    /// <summary>Whether <paramref name="periodNs"/> can be the refresh of a screen of <paramref name="hz"/>.</summary>
    static bool Fits(int64_t periodNs, double hz);
    /// <summary>Follows a reading of <paramref name="times"/>; whether it was in step, or the screen's new step.</summary>
    bool Follow(const MCRefreshTimes& times);
    /// <summary>The first time after <paramref name="atNs"/> that the compositor has picked up the frame shown.</summary>
    int64_t EdgeAfter(int64_t atNs) const;
    /// <summary>When the next frame may be shown (none shown yet: at once).</summary>
    int64_t ShowFromNs() const;
    void SleepUntil(int64_t untilNs);

    MCWorld _World;
    /// <summary>The refreshes the frames are kept to, and those followed from Windows' readings: the same unless by the rate.</summary>
    MCRefreshTimes _Refresh;
    MCRefreshTimes _Windows;
    int _OutOfStep = 0;
    int _Bad = 0;
    bool _LeftOut = false;
    bool _ByRate = false;
    bool _Ahead = false;
    /// <summary>When the last frame shown is taken by the screen (none shown yet: none).</summary>
    std::optional<int64_t> _TakenNs;
    /// <summary>Whether that frame missed the refresh after the one before it.</summary>
    bool _Late = false;
    double _TakenGapMs = 0.0;
};

/// <summary>
/// Port-only (Redux HD): whether Windows' compositor puts every window on the screen (Windows 8 and later); never on
/// another system, nor in Wine, which gives made-up times for the refreshes.
/// </summary>
bool WindowsComposes();

/// <summary>Port-only (Redux HD): the clock, sleep and compositor's times of this PC (no times on another system).</summary>
MCRefreshPacing::MCWorld WindowsRefreshes();
