// Built without the precompiled header on Windows (MCCore.vcxproj): windows.h must not meet the game's Win32 stand-ins.

#include "platform/MCRefreshPacing.h"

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
    constexpr double NsPerMs = 1e6;
    /// <summary>SDL's name for its Direct3D 9 renderer (its Direct3D 11 one is "direct3d11").</summary>
    constexpr std::string_view Direct3D9Renderer = "direct3d";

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
}

bool MCRefreshPacing::Suits(std::string_view renderer, bool composed)
{
    return composed && renderer == Direct3D9Renderer;
}

std::optional<MCRefreshPacing> MCRefreshPacing::Begin(MCWorld world, double refreshHz)
{
    MCRefreshPacing pacing(std::move(world));
    const std::optional<MCRefreshTimes> times = pacing._World.Read();

    // An old reading will do: the compositor may have slept until the game's first frame.
    if (!times.has_value() || !Fits(*times, refreshHz))
    {
        return std::nullopt;
    }

    pacing._Refresh = *times;
    return pacing;
}

bool MCRefreshPacing::Fits(const MCRefreshTimes& times, double refreshHz)
{
    if (refreshHz <= 0.0 || times.PeriodNs <= 0)
    {
        return false;
    }

    const double screenNs = NsPerSecond / refreshHz;
    return std::abs(static_cast<double>(times.PeriodNs) - screenNs) <= screenNs * PeriodApartShare;
}

void MCRefreshPacing::Read(double refreshHz, int64_t nowNs)
{
    const std::optional<MCRefreshTimes> times = _World.Read();
    _LeftOut = false;

    // The refreshes go on as they were meanwhile.
    if (!times.has_value() || !Fits(*times, refreshHz) || std::abs(nowNs - times->VBlankNs) > OldNs)
    {
        LeaveOut();
        return;
    }

    const int64_t periodNs = _Refresh.PeriodNs;
    const bool newRate = std::abs(times->PeriodNs - periodNs) > ShareOf(periodNs, PeriodApartShare);
    // The refresh of ours nearest the reading, and how far from it the reading is.
    const int64_t nearestNs =
        _Refresh.VBlankNs + FloorOver(times->VBlankNs - _Refresh.VBlankNs + periodNs / 2, periodNs) * periodNs;
    const int64_t apartNs = times->VBlankNs - nearestNs;

    if (std::abs(apartNs) > ShareOf(periodNs, OutOfStepShare))
    {
        ++_OutOfStep;
    }
    else
    {
        _OutOfStep = 0;
    }

    if (newRate || _OutOfStep >= OutOfStepToFollow)
    {
        _Refresh = *times;
        _OutOfStep = 0;
    }
    else if (_OutOfStep > 0)
    {
        LeaveOut();
    }
    else
    {
        _Refresh.VBlankNs = nearestNs + ShareOf(apartNs, FollowShare);
        _Refresh.PeriodNs += ShareOf(times->PeriodNs - periodNs, FollowShare);
        _Bad = std::max(_Bad - 1, 0);
    }
}

void MCRefreshPacing::LeaveOut()
{
    _LeftOut = true;
    _Bad = std::min(_Bad + 1, MostBad);
}

int64_t MCRefreshPacing::EdgeAfter(int64_t atNs) const
{
    const int64_t firstNs = _Refresh.VBlankNs + std::min(PickUpNs, ShareOf(_Refresh.PeriodNs, PickUpShare));
    return firstNs + (FloorOver(atNs - firstNs, _Refresh.PeriodNs) + 1) * _Refresh.PeriodNs;
}

bool MCRefreshPacing::ShowWaits() const
{
    return Now() < ShowFromNs();
}

int64_t MCRefreshPacing::ShowFromNs() const
{
    return _TakenNs.has_value() ? *_TakenNs + std::min(SettleNs, ShareOf(_Refresh.PeriodNs, SettleShare)) : 0;
}

bool MCRefreshPacing::StartWaits() const
{
    return !_Ahead && !_Late && _TakenNs.has_value() && Now() < *_TakenNs;
}

void MCRefreshPacing::WaitToStart()
{
    SleepUntil(_TakenNs.value_or(0));
}

void MCRefreshPacing::WaitToShow()
{
    SleepUntil(ShowFromNs());
}

void MCRefreshPacing::SleepUntil(int64_t untilNs)
{
    for (int sleeps = 0; sleeps < MostSleeps; ++sleeps)
    {
        const int64_t nowNs = Now();

        if (nowNs >= untilNs)
        {
            return;
        }

        _World.Sleep(std::max(static_cast<uint64_t>(untilNs - nowNs), ShortestSleepNs));
    }
}

uint64_t MCRefreshPacing::Shown(double refreshHz)
{
    const int64_t nowNs = Now();
    Read(refreshHz, nowNs);
    const std::optional<int64_t> lastNs = _TakenNs;
    // Shown once the last was taken, so in the refresh after that one, however the readings have moved it since.
    const int64_t shownNs = lastNs.has_value() ? std::max(nowNs, *lastNs + _Refresh.PeriodNs / 2) : nowNs;
    const int64_t takenNs = EdgeAfter(shownNs);
    _TakenNs = takenNs;
    _TakenGapMs = lastNs.has_value() ? static_cast<double>(takenNs - *lastNs) / NsPerMs : 0.0;
    _Late = lastNs.has_value() && nowNs >= *lastNs + _Refresh.PeriodNs;
    return static_cast<uint64_t>(std::max<int64_t>(takenNs - nowNs, 0));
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

namespace
{
    /// <summary>
    /// The compositor's times (dwmapi.h's DWM_TIMING_INFO), from its performance counter to SDL's clock. The window is
    /// null, as Windows 8.1 and later ask: which screen's these then are isn't documented; they're taken as the main
    /// one's (MCSdlPresenter::ScreenNow), and only where their period is that of its rate.
    /// </summary>
    std::optional<MCRefreshTimes> ReadCompositor()
    {
        DWM_TIMING_INFO timing{};
        timing.cbSize = sizeof(timing);
        LARGE_INTEGER frequency{};
        LARGE_INTEGER counter{};

        if (const HRESULT read = DwmGetCompositionTimingInfo(nullptr, &timing); FAILED(read))
        {
            if (static bool logged = false; !std::exchange(logged, true))
            {
                SDL_Log("MCRefreshPacing: Windows gave no times for the screen's refreshes (0x%08x)",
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
            .VBlankNs =
                static_cast<int64_t>(SDL_GetTicksNS()) + std::llround(static_cast<double>(sinceNow) * nsPerCount),
            .PeriodNs = std::llround(static_cast<double>(timing.qpcRefreshPeriod) * nsPerCount),
        };
    }
}

#else

bool WindowsComposes()
{
    return false;
}

namespace
{
    std::optional<MCRefreshTimes> ReadCompositor()
    {
        return std::nullopt;
    }
}

#endif

MCRefreshPacing::MCWorld WindowsRefreshes()
{
    // One sleep to the time, never SDL_DelayPrecise, which spins the last of it: a PC this is for may have two cores,
    // one of them recording.
    return {.Now = SDL_GetTicksNS, .Sleep = SDL_DelayNS, .Read = ReadCompositor};
}
