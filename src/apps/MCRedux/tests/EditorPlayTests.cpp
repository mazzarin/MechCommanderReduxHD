// Port-only (Redux HD; the workspace's SPEC-mission-files.md): missions the map editor's core saves, played in the game: a
// match map's preview (main/MCPreviewMap.h), its units on their own orders with nobody playing. Built as
// MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"

#include "../../MCEditor/UnitBrain.h"

#include "ai/MCRefit.h"
#include "gui/MCGuiGlobals.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCScenario.h"
#include "object/MCMechWarrior.h"

#include <cmath>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>

namespace
{
    using namespace MCEditorPlay;

    constexpr std::string_view Lists = R"({
  "format": 1,
  "kind": "match",
  "title": "Orders",
  "description": "Units on their own.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "plant": { "type": "Processing Plant", "at": [160, 250] },
    "depot": { "type": "Processing Plant", "at": [160, 200] }
  },
  "units": {
    "walker": {
      "type": "Bulldog", "at": [140, 110], "side": "team 1",
      "orders": [
        { "do": "go to", "path": [[155, 110]], "speed": "run" },
        { "do": "sentry", "until": { "seconds": 10 } },
        { "do": "go to", "path": [[155, 120], [140, 120]] }
      ]
    },
    "rounds": {
      "type": "Bulldog", "at": [115, 135], "side": "team 1",
      "orders": [
        { "do": "patrol linear", "path": [[125, 135], [135, 135]], "rounds": 1, "speed": "run" },
        { "do": "go to", "path": [[150, 135]], "speed": "run" }
      ]
    },
    "sleeper": {
      "type": "Mad Cat W", "at": [100, 165], "side": "team 1",
      "orders": [
        { "do": "ambush", "until": { "seconds": 15 } },
        { "do": "go to", "path": [[120, 165]], "speed": "run" }
      ]
    },
    "looper": {
      "type": "Bulldog", "at": [100, 185], "side": "team 1",
      "orders": [
        { "do": "go to", "path": [[112, 185]], "speed": "run" },
        { "do": "go to", "path": [[100, 185]], "speed": "run", "delay": 5 },
        { "do": "start over" }
      ]
    },
    "leaver": {
      "type": "Bulldog", "at": [100, 205], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "seconds": 5 } },
        { "do": "withdraw" }
      ]
    },
    "wrecker": {
      "type": "Mad Cat W", "at": [140, 250], "side": "team 1",
      "orders": [
        { "do": "destroy structure", "target": "plant" },
        { "do": "go to", "path": [[140, 235]], "speed": "run" }
      ]
    },
    "waiter": {
      "type": "Bulldog", "at": [115, 225], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "destroyed": "plant" } },
        { "do": "go to", "path": [[130, 225]], "speed": "run" }
      ]
    },
    "keeper": {
      "type": "Bulldog", "at": [140, 200], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "captured": "depot" } },
        { "do": "go to", "path": [[140, 185]], "speed": "run" }
      ]
    },
    "pest": {
      "type": "Armored Car", "at": [262, 195], "side": "team 2", "orders": { "do": "destroy unit", "target": "tough" }
    },
    "calm": {
      "type": "Bulldog", "at": [250, 120], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "damaged to": 97 } },
        { "do": "go to", "path": [[250, 135]], "speed": "run" }
      ]
    },
    "tough": {
      "type": "Mad Cat W", "at": [250, 195], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "hit": true } },
        { "do": "none", "until": { "damaged to": 97 } },
        { "do": "go to", "path": [[250, 210]], "speed": "run" }
      ]
    },
    "lurker": {
      "type": "Mad Cat W", "at": [248, 245], "side": "third side",
      "orders": [
        { "do": "ambush" },
        { "do": "withdraw" }
      ]
    },
    "passer": {
      "type": "Bulldog", "at": [215, 250], "side": "team 1", "orders": { "do": "go to", "path": [[242, 250]], "delay": 15 }
    },
    "prey": { "type": "Sedan", "at": [225, 105], "side": "team 2", "orders": { "do": "none" } },
    "hunter": {
      "type": "Mad Cat W", "at": [195, 105], "side": "team 1",
      "orders": [
        { "do": "destroy unit", "target": "prey" },
        { "do": "go to", "path": [[195, 120]], "speed": "run" }
      ]
    },
    "leader": { "type": "Bulldog", "at": [200, 160], "side": "team 1", "orders": { "do": "go to", "path": [[230, 160]], "delay": 5 } },
    "friend": {
      "type": "Bulldog", "at": [195, 165], "side": "team 1",
      "orders": [
        { "do": "escort", "target": "leader", "direction": "right", "speed": "run", "until": { "seconds": 50 } },
        { "do": "go to", "path": [[195, 190]], "speed": "run" }
      ]
    },
    "bait": { "type": "Sedan", "at": [235, 230], "side": "team 2", "orders": { "do": "go to", "path": [[205, 230]], "delay": 5 } },
    "watch": {
      "type": "Mad Cat W", "at": [190, 230], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "enemy within": 200 } },
        { "do": "go to", "path": [[190, 250]], "speed": "run", "tactic": "run away" }
      ]
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
}

namespace
{
    /// <summary>Whether the unit has gone past the map's edge, which cuts its corners off, and is out of the mission.</summary>
    bool HasLeft(const PlayedMission& played, std::string_view name)
    {
        // Along the columns and the rows together, from the middle of a map of 120 tiles (MCMover::SetPosition).
        constexpr float Middle = 180.0f;
        constexpr float Edge = 149.0f;
        const Place place = played.At(name);
        return played.Unit(name)->HasWithdrawn() &&
               std::fabs(place.Col - Middle) + std::fabs(place.Row - Middle) > Edge;
    }
}

/// <summary>
/// The units of a match map the editor saved, played with nobody at the controls: each does its orders in turn, by the
/// mission's own script: until an enemy, a time or a loss ends one; asleep and awake again; over and over; and off the
/// map.
/// </summary>
TEST_CASE_ISOLATED("game: units of a map the editor saved do their orders one after another")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(Lists);
    // Nothing of the repairs, which none of them goes for, and no value left out.
    const std::string script = Written(std::format("Warriors/{}Orders.abl", PlayedMap));
    CHECK(!script.contains("Bay"));
    CHECK(!script.contains("{"));
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    // The scripts' OBJECT_STATUS_SHUTDOWN.
    constexpr int32_t ShutDown = 5;
    const auto isAsleep = [&played](std::string_view name) { return played.Unit(name)->Status == ShutDown; };

    // Ten seconds in: some are on their first order still.
    Play(10);
    CHECK(played.IsAt("walker", 155.0f, 110.0f));
    CHECK(played.IsAt("sleeper", 100.0f, 165.0f));
    CHECK(isAsleep("sleeper"));
    CHECK(isAsleep("lurker"));
    CHECK(played.IsAt("waiter", 115.0f, 225.0f));
    CHECK(played.IsAt("watch", 190.0f, 230.0f));

    // A round of a patrol there and back ends where it turned first.
    CHECK(GoesThereAndBack(played, "rounds", {.Col = 135.0f, .Row = 135.0f}, {.Col = 125.0f, .Row = 135.0f}, 35));

    // The escort keeps to the right of its leader, which went along the map's columns: down its rows.
    const Place leader = played.At("leader");
    const Place escort = played.At("friend");
    CHECK(played.IsAt("leader", 230.0f, 160.0f));
    CHECK(escort.Row - leader.Row > 3.0f);
    CHECK(std::fabs(escort.Col - leader.Col) < 3.0f);

    // Taken by a team's unit, as the building is marked then.
    CHECK(played.IsAt("keeper", 140.0f, 200.0f));
    played.Building("depot")->SetCaptured();

    Play(45);
    CHECK(played.IsAt("keeper", 140.0f, 185.0f));
    CHECK(played.IsAt("tough", 250.0f, 210.0f));
    // Nothing damaged it.
    CHECK(played.IsAt("calm", 250.0f, 120.0f));
    CHECK(played.IsAt("walker", 140.0f, 120.0f));
    CHECK(played.IsAt("rounds", 150.0f, 135.0f));
    CHECK(played.IsAt("sleeper", 120.0f, 165.0f));
    CHECK(!isAsleep("sleeper"));
    // On its way, with no enemy near to run from.
    CHECK(!played.IsAt("leaver", 100.0f, 205.0f));
    CHECK(played.IsAt("wrecker", 140.0f, 235.0f));
    CHECK(played.IsAt("waiter", 130.0f, 225.0f));
    CHECK(played.Unit("prey")->IsDestroyed() != 0);
    CHECK(played.IsAt("hunter", 195.0f, 120.0f));
    CHECK(played.IsAt("watch", 190.0f, 250.0f));
    // The third side's, woken by a team's unit that came near.
    CHECK(!isAsleep("lurker"));

    // Start over: back and forth between its two places for as long as it's played.
    CHECK(GoesThereAndBack(played, "looper", {.Col = 112.0f, .Row = 185.0f}, {.Col = 100.0f, .Row = 185.0f}, 40));

    // Those that withdrew are off the map, one with no enemy near and one with an enemy there.
    CHECK(HasLeft(played, "leaver"));
    CHECK(HasLeft(played, "lurker"));
}

namespace
{
    constexpr std::string_view Repairs = R"({
  "format": 1,
  "kind": "match",
  "title": "Repairs",
  "description": "Units that are mended.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "mech bay": { "type": "Mech Repair Bay", "at": [160, 120], "side": "team 1" },
    "their bay": { "type": "Mech Repair Bay", "at": [145, 145], "side": "team 2" },
    "truck bay": { "type": "Vehicle Repair Bay", "at": [130, 180], "side": "team 1" }
  },
  "units": {
    "cat": { "type": "Mad Cat W", "at": [145, 135], "side": "team 1", "repairs at": 90 },
    "next": {
      "type": "Mad Cat W", "at": [150, 95], "side": "team 1", "repairs at": 90, "orders": { "do": "sentry", "speed": "run" }
    },
    "truck": {
      "type": "Bulldog", "at": [110, 170], "side": "team 1", "repairs at": 90,
      "orders": { "do": "patrol linear", "path": [[110, 185], [110, 170]], "speed": "run" }
    },
    "whole": { "type": "Bulldog", "at": [150, 180], "side": "team 1", "repairs at": 90 },
    "old": { "type": "Bulldog", "at": [115, 205], "side": "team 1" },
    "stray": { "type": "Bulldog", "at": [145, 240], "side": "team 2", "repairs at": 90 },
    "fixed": { "type": "Bulldog", "at": [165, 240], "side": "team 1", "repairs at": 90, "orders": { "do": "none" } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>Takes half of its armor.</summary>
    void Hurt(MCMover& unit)
    {
        for (int32_t location = 0; location < unit.NumArmorLocations(); location++)
        {
            unit.Armor[location].CurArmor = std::floor(static_cast<float>(unit.Armor[location].MaxArmor) / 2.0f);
        }

        REQUIRE(MCNeedsRefit(unit, false));
    }

    bool IsWhole(MCMover& unit)
    {
        return !MCNeedsRefit(unit, false);
    }

    /// <summary>
    /// Units badly damaged go to the bay of their side for their kind, each in its turn, and back to their orders whole;
    /// not one that has no such bay, that isn't told to, or that has an order to do nothing.
    /// </summary>
    void CheckRepairs(bool walkOut)
    {
        GRepairWalkOut = walkOut ? 1 : 0;
        const PlayedMission played = GiveMap(Repairs);
        REQUIRE(MCTestGame::StartPreview(PlayedMap));
        GamePaused = false;
        Play(2);

        for (const std::string_view name : {"cat", "next", "truck", "old", "stray", "fixed"})
        {
            Hurt(*played.Unit(name));
        }

        constexpr int32_t MostSeconds = 240;
        int32_t seconds = 0;

        while (seconds < MostSeconds &&
               !(IsWhole(*played.Unit("cat")) && IsWhole(*played.Unit("next")) && IsWhole(*played.Unit("truck"))))
        {
            Play(1);
            seconds++;
        }

        CHECK(IsWhole(*played.Unit("cat")));
        CHECK(IsWhole(*played.Unit("next")));
        CHECK(IsWhole(*played.Unit("truck")));

        // Back at what they were at.
        Play(40);
        CHECK(played.IsAt("cat", 145.0f, 135.0f));
        CHECK(played.IsAt("next", 150.0f, 95.0f));
        CHECK(GoesThereAndBack(played, "truck", {.Col = 110.0f, .Row = 185.0f}, {.Col = 110.0f, .Row = 170.0f}, 40));

        CHECK(played.IsAt("whole", 150.0f, 180.0f));

        for (const auto& [name, col, row] : {std::tuple("old", 115.0f, 205.0f), std::tuple("stray", 145.0f, 240.0f),
                                             std::tuple("fixed", 165.0f, 240.0f)})
        {
            const MCTest::Scope scope(name);
            CHECK(played.IsAt(name, col, row));
            CHECK(!IsWhole(*played.Unit(name)));
        }

        GRepairWalkOut = 0;
    }
}

TEST_CASE_ISOLATED("game: a map maker's damaged units go to a repair bay and back to their orders")
{
    if (MCEditorTestGame::HasEditor())
    {
        CheckRepairs(false);
    }
}

TEST_CASE_ISOLATED("game: a map maker's damaged units walk out of their repair bay")
{
    if (MCEditorTestGame::HasEditor())
    {
        CheckRepairs(true);
    }
}

/// <summary>
/// A map in a package (logistics/MCAddedMaps.h), whose files are unpacked in no folder of the game's: it plays from
/// there, its units on their own orders.
/// </summary>
TEST_CASE_ISOLATED("game: an added map plays from where its package was unpacked")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    PlayedMission played = GiveMap(Lists);
    const MCScratchFolder unpacked("mc_editor", "added-play");
    const std::filesystem::path given = MCTestGame::UserFolder();
    MCAddedFiles added;

    for (const auto& entry : std::filesystem::recursive_directory_iterator(given / "data"))
    {
        std::string name = entry.path().filename().string();
        std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        if (!entry.is_regular_file() || !name.starts_with(PlayedMap))
        {
            continue;
        }

        std::string gamePath = entry.path().lexically_relative(given).generic_string();
        std::ranges::transform(gamePath, gamePath.begin(),
                               [](unsigned char c) { return c == '/' ? '\\' : static_cast<char>(std::tolower(c)); });
        const std::filesystem::path to = unpacked.Path() / entry.path().lexically_relative(given);
        std::filesystem::create_directories(to.parent_path());
        std::filesystem::copy_file(entry.path(), to);
        added.emplace(std::move(gamePath), to);
    }

    REQUIRE(!added.empty());
    // Out of the player's folder again: only the unpacked copies are left.
    played.Files.reset();
    const std::string mission = std::format("data\\missions\\{}.fit", PlayedMap);
    REQUIRE(!std::filesystem::exists(MCFileSystem::Resolve(mission)));
    MCFileSystem::SetAddedFiles(added);
    REQUIRE(std::filesystem::exists(MCFileSystem::Resolve(mission)));
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    constexpr int32_t FirstOrderSeconds = 10;
    Play(FirstOrderSeconds);
    CHECK(played.IsAt("walker", 155.0f, 110.0f));
    CHECK(played.IsAt("waiter", 115.0f, 225.0f));
    MCFileSystem::SetAddedFiles({});
}

namespace
{
    constexpr std::string_view OwnScripts = R"({
  "format": 1,
  "kind": "match",
  "title": "Own scripts",
  "description": "A map maker's own scripts.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "walker": { "type": "Bulldog", "at": [140, 110], "side": "team 1", "script": "zzwalker" }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>The map maker's part of the mission's script: a flag of the game's scripts at the start, and one later.</summary>
    constexpr std::string_view OwnPart = R"(// The map maker's.
function OwnStart;

    code

        Flag1 = TRUE;

endfunction;

function OwnPass;

    var

        static integer Passes;

    code

        Passes = Passes + 1;

        if ((Passes > 1) AND (gametime > 10.0)) then
            Flag2 = TRUE;
        endif;

endfunction;
)";

    /// <summary>A unit's: once both flags are up it goes to cell [140, 125] of a map of 120 tiles.</summary>
    constexpr std::string_view OwnUnit = R"(module WBZzwalker : integer;

const
    #include_ "OConst.abi"
    #include_ "UnitConst.abi"

type

var

    integer Walked;

function Init;

    code

        Orders.defaultBrainInit;
        Orders.initOrders;

endfunction;

code

    initOrders;

    if (Flag1 AND Flag2) then
        Walked = MoveTo(-1685.0, 2325.0);
    endif;

    return(1);

endmodule.
)";
}

TEST_CASE_ISOLATED("game: a map maker's own scripts run, a part of the mission's and a unit's")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(OwnScripts, 2,
                                         {{std::format("{}_OWN.abi", PlayedMap), std::string(OwnPart)},
                                          {"Warriors/zzwalker.abl", std::string(OwnUnit)}});
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    Play(6);
    CHECK(played.IsAt("walker", 140.0f, 110.0f));
    Play(40);
    CHECK(played.IsAt("walker", 140.0f, 125.0f));
}

#endif
