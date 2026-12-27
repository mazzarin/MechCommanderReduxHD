// Port-only (Redux HD): what a building's menu sets, its side among them, in the window of the systems without MFC. Built as
// EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorObject.h"
#include "../../MCEditor/MissionFile.h"
#include "mission/MCMissionSource.h"

#include <format>
#include <string>

namespace
{
    using namespace MCEditorWindowRun;

    /// <summary>A power station with a turret of its own and a turret control with another, near the middle, where the view starts.</summary>
    constexpr std::string_view Mission = R"MAP({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The power station.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "station": { "type": "Main Power (Off)", "at": [176, 170], "side": "team 2", "controls": ["lone gun", "guns"] },
    "lone gun": { "type": "Laser Turret", "at": [186, 176], "side": "team 2" },
    "guns": { "type": "Turret Control", "at": [176, 186], "side": "team 2", "controls": ["gun"] },
    "gun": { "type": "Laser Turret", "at": [186, 186], "side": "team 2" }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)MAP";

    constexpr POINT Station = {176, 170};
    constexpr POINT Control = {176, 186};

    /// <summary>The mission that <paramref name="script"/> saves in the window, once it has opened the map.</summary>
    MCMissionSource SavedBy(const char* name, const std::string& script, std::string_view messages = {})
    {
        const MCEditorTestGame game(name);
        MCTestGame::OpenFastFiles();
        MakeOwnMap(game, Mission);
        RunWindow(game, std::format("menu File > Open...\ntype {}\nkey Enter\n{}key Cmd+S\n", OwnMap, script),
                  messages);
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(CString(std::string(OwnMap).c_str()), true));
        return missionOf(*document.map);
    }

    std::optional<int32_t> SideOf(const MCMissionSource& mission, std::string_view building)
    {
        const auto found = mission.FindBuilding(building);
        REQUIRE(found.has_value());
        return found->get().Side;
    }
}

/// <summary>
/// A side chosen in a building's menu: a control's turrets go with it, what a power station feeds doesn't; and each is a step
/// to undo.
/// </summary>
TEST_CASE_ISOLATED("Building settings: a side chosen in the menu goes to a control's turrets, not a power station's")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::string stationToTeam1 = std::format("click cell {},{} right\nclick \"Team 1\"\n", Station.x, Station.y);
    const MCMissionSource station = SavedBy("building-side-station", stationToTeam1);
    CHECK(SideOf(station, "station") == MCMapSide::Team1);
    CHECK(SideOf(station, "lone gun") == MCMapSide::Team2);
    CHECK(SideOf(station, "guns") == MCMapSide::Team2);

    const MCMissionSource control = SavedBy(
        "building-side-control", std::format("click cell {},{} right\nclick \"Team 1\"\n", Control.x, Control.y));
    CHECK(SideOf(control, "guns") == MCMapSide::Team1);
    // Without one of its own: its control's.
    CHECK(!SideOf(control, "gun").has_value());
    CHECK(SideOf(control, "station") == MCMapSide::Team2);

    const MCMissionSource undone = SavedBy(
        "building-side-undo", stationToTeam1 + "expect menu on Edit > Undo\nkey Cmd+Z\nexpect menu off Edit > Undo\n");
    CHECK(SideOf(undone, "station") == MCMapSide::Team2);
}

#endif
