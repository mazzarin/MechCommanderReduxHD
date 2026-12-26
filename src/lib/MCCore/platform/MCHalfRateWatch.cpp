#include "stdafx.h"
#include "platform/MCHalfRateWatch.h"

#include <utility>

void MCHalfRateWatch::Frame(double frameMs, double showMs, double refreshHz)
{
    if (refreshHz <= 0.0)
    {
        return;
    }

    constexpr double MsPerSecond = 1000.0;
    const double refreshMs = MsPerSecond / refreshHz;
    const bool held = frameMs >= refreshMs * LeastRefreshes && frameMs <= refreshMs * MostRefreshes &&
                      frameMs - showMs <= refreshMs * MostWorkRefreshes;
    _BattleMs += frameMs;
    ++_Frames;
    _Held += held ? 1 : 0;
}

bool MCHalfRateWatch::EndBattle()
{
    const MCHalfRateWatch battle = std::exchange(*this, {});
    static const char* const ProbeMs = SDL_getenv("MC_PROBE_BATTLE_MS");
    return battle._BattleMs >= (ProbeMs != nullptr ? SDL_atof(ProbeMs) : LeastBattleMs) &&
           static_cast<double>(battle._Held) >= static_cast<double>(battle._Frames) * HeldShare;
}
