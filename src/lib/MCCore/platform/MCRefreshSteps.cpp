// Built without the precompiled header on Windows (MCCore.vcxproj): windows.h must not meet the game's Win32 stand-ins.

#include "platform/MCRefreshSteps.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include <SDL3/SDL.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <VersionHelpers.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#endif

namespace
{
    constexpr double NsPerSecond = 1e9;

    int64_t ShareOf(int64_t ns, double share)
    {
        return std::llround(static_cast<double>(ns) * share);
    }

    /// <summary><paramref name="value"/> over <paramref name="by"/> (above 0), rounded down for one below 0 too.</summary>
    int64_t FloorOver(int64_t value, int64_t by)
    {
        const int64_t whole = value / by;
        return value % by < 0 ? whole - 1 : whole;
    }

    /// <summary>Whether <paramref name="periodNs"/> can be the refresh of a screen of <paramref name="hz"/>.</summary>
    bool Fits(int64_t periodNs, double hz)
    {
        const int64_t screenNs = hz > 0.0 ? std::llround(NsPerSecond / hz) : 0;
        return screenNs > 0 && std::abs(periodNs - screenNs) <= ShareOf(screenNs, MCRefreshSteps::PeriodApartShare);
    }
}

void MCRefreshSteps::Read(const std::optional<MCRefreshTimes>& times, double hz, int64_t nowNs)
{
    _ReadNs = nowNs;

    if (_Clock.has_value() && !Fits(_Clock->PeriodNs, hz))
    {
        // The screen's rate has changed: its old refreshes say nothing of the new ones.
        _Clock.reset();
        _OutOfStep = 0;
        _InStep = false;
        _LaterNs = 0;
    }

    const bool good =
        times.has_value() && Fits(times->PeriodNs, hz) && std::abs(nowNs - times->VBlankNs) <= OldNs && Follow(*times);
    _Bad = std::clamp(_Bad + (good ? -1 : 1), 0, MostBad);

    if (_Bad == 0 || _Bad == MostBad)
    {
        _InStep = _Bad == 0 && _Clock.has_value();
    }
}

bool MCRefreshSteps::Follow(const MCRefreshTimes& times)
{
    if (!_Clock.has_value())
    {
        _Clock = times;
        return true;
    }

    const int64_t periodNs = _Clock->PeriodNs;
    // The refresh of ours nearest the reading, and how far from it the reading is.
    const int64_t nearestNs =
        _Clock->VBlankNs + FloorOver(times.VBlankNs - _Clock->VBlankNs + periodNs / 2, periodNs) * periodNs;
    const int64_t apartNs = times.VBlankNs - nearestNs;

    if (std::abs(apartNs) <= ShareOf(periodNs, OutOfStepShare))
    {
        _OutOfStep = 0;
        _Clock = MCRefreshTimes{.VBlankNs = nearestNs + ShareOf(apartNs, FollowShare),
                                .PeriodNs = periodNs + ShareOf(times.PeriodNs - periodNs, FollowShare)};
        return true;
    }

    if (++_OutOfStep < OutOfStepToFollow)
    {
        return false;
    }

    _OutOfStep = 0;
    _Clock = times;
    return true;
}

int64_t MCRefreshSteps::NextStartNs(int64_t startedNs, int64_t refreshNs) const
{
    if (!_InStep || !_Clock.has_value())
    {
        return startedNs + refreshNs;
    }

    // Counted from just before the starts themselves, so one a little early or late is never taken for the next one's.
    const int64_t firstNs = _Clock->VBlankNs + _LaterNs;
    const int64_t refreshesPast = FloorOver(startedNs - firstNs, _Clock->PeriodNs);
    return firstNs + (refreshesPast + 1) * _Clock->PeriodNs + Lead();
}

int64_t MCRefreshSteps::Lead() const
{
    return std::min(LeadNs, ShareOf(_Clock->PeriodNs, LeadShare));
}

void MCRefreshSteps::Took(int64_t tookNs)
{
    _Took[_Frames++ % RecentFrames] = tookNs;

    if (_InStep && _Clock.has_value() && _Frames >= RecentFrames && _Frames % PlaceEvery == 0)
    {
        Place();
    }
}

void MCRefreshSteps::Place()
{
    // The usual frame, and one of the quickest; the slow ones taken to be as far from it the other way: a show held up now
    // and then says nothing of the frames, and is followed at once wherever they start.
    constexpr size_t Quick = RecentFrames / 10;
    std::array<int64_t, RecentFrames> took = _Took;
    std::ranges::sort(took);
    const int64_t quickNs = took[Quick];
    const int64_t slowNs = 2 * took[RecentFrames / 2] - quickNs;

    const int64_t periodNs = _Clock->PeriodNs;
    // Back to the usual start only with room to spare, so frames about that long don't move to and fro.
    const int64_t roomNs = _LaterNs > 0 ? RoomToReturnNs : RoomNs;

    if (Lead() + slowNs + roomNs <= periodNs)
    {
        _LaterNs = 0;
        return;
    }

    // The quickest done once the compositor has taken the picture before, then the slowest have the refresh after for it.
    const int64_t laterNs = std::clamp(periodNs - quickNs + RoomNs, int64_t{0}, periodNs - Lead());

    if (std::abs(laterNs - _LaterNs) >= RoomNs)
    {
        _LaterNs = laterNs;
    }
}

#ifdef _WIN32

bool WindowsComposes()
{
    // Wine's compositor is a stub: a window's frames go to the host's screen as they're shown, and its times are made up.
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const bool wine = ntdll != nullptr && GetProcAddress(ntdll, "wine_get_version") != nullptr;
    // From Windows 8 on the compositor can't be turned off (DwmIsCompositionEnabled's documentation).
    return !wine && IsWindows8OrGreater();
}

std::optional<MCRefreshTimes> WindowsRefreshTimes()
{
    // The window is null, as Windows 8.1 and later ask: which screen's these then are isn't documented; they're taken as
    // the main one's (MCScreenPacing::Shown), and only while their period is that of its rate.
    DWM_TIMING_INFO timing{};
    timing.cbSize = sizeof(timing);
    LARGE_INTEGER frequency{};
    LARGE_INTEGER counter{};

    if (const HRESULT read = DwmGetCompositionTimingInfo(nullptr, &timing); FAILED(read))
    {
        if (static bool logged = false; !std::exchange(logged, true))
        {
            SDL_Log("MCRefreshSteps: Windows gave no times for the screen's refreshes (0x%08x)",
                    static_cast<unsigned>(read));
        }

        return std::nullopt;
    }

    if (timing.qpcVBlank == 0 || !QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&counter))
    {
        return std::nullopt;
    }

    const double nsPerCount = NsPerSecond / static_cast<double>(frequency.QuadPart);
    // Unsigned, and one still to come is after now: the difference is taken signed.
    const auto sinceNow = static_cast<int64_t>(timing.qpcVBlank - static_cast<uint64_t>(counter.QuadPart));
    return MCRefreshTimes{
        .VBlankNs = static_cast<int64_t>(SDL_GetTicksNS()) + std::llround(static_cast<double>(sinceNow) * nsPerCount),
        .PeriodNs = std::llround(static_cast<double>(timing.qpcRefreshPeriod) * nsPerCount),
    };
}

#else

bool WindowsComposes()
{
    return false;
}

std::optional<MCRefreshTimes> WindowsRefreshTimes()
{
    return std::nullopt;
}

#endif
