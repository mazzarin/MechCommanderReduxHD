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

    /// <summary>The refresh of a screen of <paramref name="hz"/> (above 0).</summary>
    int64_t PeriodOf(double hz)
    {
        return std::llround(NsPerSecond / hz);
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

std::optional<MCRefreshPacing> MCRefreshPacing::Begin(MCWorld world, const MCScreen& screen)
{
    if (screen.Hz <= 0.0)
    {
        return std::nullopt;
    }

    MCRefreshPacing pacing(std::move(world));
    const std::optional<MCRefreshTimes> times = screen.Timed ? pacing._World.Read() : std::nullopt;

    // An old reading will do: the compositor may have slept until the game's first frame.
    if (times.has_value() && Fits(times->PeriodNs, screen.Hz))
    {
        pacing._Refresh = *times;
        pacing._Windows = *times;
    }
    else
    {
        pacing._Refresh = {.VBlankNs = pacing.Now(), .PeriodNs = PeriodOf(screen.Hz)};
        pacing._Windows = pacing._Refresh;
        pacing._Bad = MostBad;
        pacing._ByRate = true;
    }

    return pacing;
}

bool MCRefreshPacing::Fits(int64_t periodNs, double hz)
{
    const int64_t screenNs = hz > 0.0 ? PeriodOf(hz) : 0;
    return screenNs > 0 && std::abs(periodNs - screenNs) <= ShareOf(screenNs, PeriodApartShare);
}

void MCRefreshPacing::Read(const MCScreen& screen, int64_t nowNs)
{
    const std::optional<MCRefreshTimes> times = screen.Timed ? _World.Read() : std::nullopt;
    const bool followed = times.has_value() && Fits(times->PeriodNs, screen.Hz) &&
                          std::abs(nowNs - times->VBlankNs) <= OldNs && Follow(*times);
    _LeftOut = screen.Timed && !followed;
    _Bad = std::clamp(_Bad + (followed ? -1 : 1), 0, MostBad);

    if (_Bad == 0 || _Bad == MostBad)
    {
        _ByRate = _Bad == MostBad;
    }

    if (followed && !_ByRate)
    {
        _Refresh = _Windows;
    }
    else if (screen.Hz > 0.0 && !Fits(_Refresh.PeriodNs, screen.Hz))
    {
        // Another rate: its own refresh, from now, until Windows' times say when.
        _Refresh = {.VBlankNs = nowNs, .PeriodNs = PeriodOf(screen.Hz)};
    }
}

bool MCRefreshPacing::Follow(const MCRefreshTimes& times)
{
    const int64_t periodNs = _Windows.PeriodNs;
    const bool newRate = std::abs(times.PeriodNs - periodNs) > ShareOf(periodNs, PeriodApartShare);
    // The refresh of ours nearest the reading, and how far from it the reading is.
    const int64_t nearestNs =
        _Windows.VBlankNs + FloorOver(times.VBlankNs - _Windows.VBlankNs + periodNs / 2, periodNs) * periodNs;
    const int64_t apartNs = times.VBlankNs - nearestNs;
    const bool inStep = !newRate && std::abs(apartNs) <= ShareOf(periodNs, OutOfStepShare);
    _OutOfStep = inStep ? 0 : _OutOfStep + 1;

    if (inStep)
    {
        _Windows.VBlankNs = nearestNs + ShareOf(apartNs, FollowShare);
        _Windows.PeriodNs += ShareOf(times.PeriodNs - periodNs, FollowShare);
        return true;
    }

    if (newRate || _OutOfStep >= OutOfStepToFollow)
    {
        _Windows = times;
        _OutOfStep = 0;
        return true;
    }

    return false;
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

uint64_t MCRefreshPacing::Shown(const MCScreen& screen)
{
    const int64_t nowNs = Now();
    Read(screen, nowNs);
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
    /// one's (MCSdlPresenter::ScreenNow), and only while their period is that of its rate.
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
