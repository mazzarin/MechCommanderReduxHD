#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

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
/// Port-only (Redux HD): when the next frame starts without vsync (MCScreenPacing::HoldLeftMs): one a refresh, in step
/// with the compositor's own clock, so each refresh shows one frame more and the view moves by even steps. Held to 80%
/// of a refresh, as they were (some 94 a second on a 75 Hz screen), one refresh in four or five passed over a frame, and
/// the view moved two frames' worth: 75% of its steps were even on the HP laptop (60 Hz, 26 Dec, PresentMon).
/// <list type="bullet">
/// <item>A frame starts just after a refresh (<see cref="LeadNs"/>), once the compositor has taken the one before, so its
/// work has the rest of the refresh to be done and shown in, and its input is as fresh as that allows.</item>
/// <item>Frames that take nearly a whole refresh would be done now just before a refresh and now just after, the view
/// standing still and jumping in turn: those start later in it, to be done after the next one every time.</item>
/// <item>A frame whose work is done late is followed at once, not at the next refresh: one just too slow keeps its own
/// rate, never half the screen's. Once the frames fit again they're back in step by themselves.</item>
/// <item>Nothing waits on Windows: its clock is only read, now and then (<see cref="ReadEveryNs"/>), and followed here. A
/// reading out of step with those before it is left out (Firefox notes Windows' times on Intel's chips are "all over the
/// place once in a while"; Chromium, periods of no screen).</item>
/// <item>With no clock to go by (another system, another screen than the main one, readings that don't fit), a frame
/// starts a refresh after the last one did.</item>
/// </list>
/// </summary>
class MCRefreshSteps
{
public:
    /// <summary>Whether Windows' clock is to be read again at <paramref name="nowNs"/>.</summary>
    bool ReadDue(int64_t nowNs) const { return !_ReadNs.has_value() || nowNs - *_ReadNs >= ReadEveryNs; }

    /// <summary>
    /// What Windows' clock said at <paramref name="nowNs"/> (none: nothing, or not this screen's), for a screen of
    /// <paramref name="hz"/> (0: not known).
    /// </summary>
    void Read(const std::optional<MCRefreshTimes>& times, double hz, int64_t nowNs);

    /// <summary>Whether the frames start by the compositor's clock (else a refresh after one another).</summary>
    bool InStep() const { return _InStep; }

    /// <summary>A frame was done and shown <paramref name="tookNs"/> after its start: where in a refresh they start best.</summary>
    void Took(int64_t tookNs);

    /// <summary>
    /// The earliest the next frame starts, the last one having started at <paramref name="startedNs"/>, on a screen whose
    /// refresh is said to be <paramref name="refreshNs"/> (used with no clock to go by).
    /// </summary>
    int64_t NextStartNs(int64_t startedNs, int64_t refreshNs) const;

    /// <summary>
    /// How long after a refresh a frame starts, unless they need nearly all of one: this, and at most
    /// <see cref="LeadShare"/> of a refresh. The compositor has taken its picture by then.
    /// </summary>
    static constexpr int64_t LeadNs = 1'000'000;
    static constexpr double LeadShare = 0.1;
    /// <summary>How often Windows' clock is read: between readings the refreshes are counted on from the last.</summary>
    static constexpr int64_t ReadEveryNs = 100'000'000;
    /// <summary>The most of a refresh Windows' period and the screen's rate may differ by (59 Hz is said for 59.94).</summary>
    static constexpr double PeriodApartShare = 0.025;
    /// <summary>A reading this far (ns) from now is an old one: the compositor has slept.</summary>
    static constexpr int64_t OldNs = 1'000'000'000;
    /// <summary>A reading further than this share of a refresh from where the ones before put it is out of step...</summary>
    static constexpr double OutOfStepShare = 0.1;
    /// <summary>...and this many of them in a row are the screen's new step.</summary>
    static constexpr int OutOfStepToFollow = 5;
    /// <summary>The share of its difference each reading in step moves the refreshes by: one alone is noisy.</summary>
    static constexpr double FollowShare = 0.125;
    /// <summary>With this many more bad readings than good ones the clock isn't gone by, until as many more good ones.</summary>
    static constexpr int MostBad = 10;
    /// <summary>How long (ns) before a refresh the frames are to be done, or after the compositor has taken its picture.</summary>
    static constexpr int64_t RoomNs = 500'000;
    /// <summary>The same for frames that start later in a refresh, before they start at the usual place again.</summary>
    static constexpr int64_t RoomToReturnNs = 1'500'000;
    /// <summary>The frames whose times say where they start best, and how often that's looked at.</summary>
    static constexpr size_t RecentFrames = 32;
    static constexpr size_t PlaceEvery = 8;

private:
    /// <summary>Follows <paramref name="times"/>; whether they were in step, or the screen's new step.</summary>
    bool Follow(const MCRefreshTimes& times);

    /// <summary>Looks again at how much later in a refresh than usual the frames start, from how long the last ones took.</summary>
    void Place();

    /// <summary>How long after a refresh a frame usually starts.</summary>
    int64_t Lead() const;

    /// <summary>The refreshes as followed so far (none: no reading has fitted yet).</summary>
    std::optional<MCRefreshTimes> _Clock;
    std::optional<int64_t> _ReadNs;
    int _OutOfStep = 0;
    int _Bad = 0;
    bool _InStep = false;
    std::array<int64_t, RecentFrames> _Took{};
    size_t _Frames = 0;
    int64_t _LaterNs = 0;
};

/// <summary>
/// Port-only (Redux HD): whether Windows' compositor puts every window on the screen (Windows 8 and later); never on
/// another system, nor in Wine, which gives made-up times for the refreshes.
/// </summary>
bool WindowsComposes();

/// <summary>
/// Port-only (Redux HD): the compositor's clock as it stands, read without waiting; none on another system, or when Windows
/// gives none.
/// </summary>
std::optional<MCRefreshTimes> WindowsRefreshTimes();
