#include "stdafx.h"
#include "logistics/MCReadAtResults.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "main/MCSystemConfig.h"

MCReadAtResults::MCReadAtResults()
    : _Logistics(MCLogistics::MakeToRead())
    , _Scenarios(Mission()->Scenarios)
    , _Movies(Mission()->Movies)
    , _Scenario(Mission()->CurrentScenario)
    , _Movie(Mission()->CurrentMovie)
    , _Last(Mission()->LastScenario)
    , _WaitTime(Mission()->WaitTime)
    , _Name(MissionName)
    , _LastPlayed(LastLogisticsMissionState)
{
    SetGlobalLog(_Logistics);
    // (A save is packed from the mission's own: MCMissionLogisticsBridge::PackSaveGame.)
    Mission()->Logistics = _Logistics;
}

MCReadAtResults::~MCReadAtResults()
{
    Mission()->Logistics.reset();
    SetGlobalLog({});
    Mission()->Scenarios = std::move(_Scenarios);
    Mission()->Movies = std::move(_Movies);
    Mission()->CurrentScenario = _Scenario;
    Mission()->CurrentMovie = _Movie;
    Mission()->LastScenario = _Last;
    Mission()->WaitTime = _WaitTime;
    MissionName = _Name;
    LastLogisticsMissionState = _LastPlayed;
}
