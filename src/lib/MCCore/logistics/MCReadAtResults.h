#pragma once

#include "mission/MCMission.h"

class MCLogistics;

/// <summary>
/// Port-only (Redux HD): while it lives, a logistics up at a mission's results to read and save campaigns with
/// (MCLogistics::MakeToRead: no screen, no palette), the mission's own place in its campaign kept and put back after: a
/// win saved before its results show, single player's (MCMission::KeepWin) and co-op's (MCCoopSession::SaveWin).
/// </summary>
class MCReadAtResults
{
public:
    MCReadAtResults();
    ~MCReadAtResults();
    MCReadAtResults(const MCReadAtResults&) = delete;
    MCReadAtResults& operator=(const MCReadAtResults&) = delete;

    MCLogistics& Logistics() const { return *_Logistics; }

private:
    std::shared_ptr<MCLogistics> _Logistics;
    decltype(MCMission::Scenarios) _Scenarios;
    decltype(MCMission::Movies) _Movies;
    decltype(MCMission::CurrentScenario) _Scenario;
    decltype(MCMission::CurrentMovie) _Movie;
    decltype(MCMission::LastScenario) _Last;
    decltype(MCMission::WaitTime) _WaitTime;
    std::string _Name;
    /// <summary>The mission the campaign's menus last played (LastLogisticsMissionState).</summary>
    int32_t _LastPlayed;
};
