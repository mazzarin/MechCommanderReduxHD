// Port-only (Redux HD; the workspace's SPEC-mission-files.md): missions the map editor's core saves, played in the game: a
// match map's preview (main/MCPreviewMap.h), its units on their own orders with nobody playing. Built as
// MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"

#include "../../MCEditor/UnitBrain.h"

#include "gui/MCGuiGlobals.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCScenario.h"
#include "object/MCMechWarrior.h"

#include <memory>
#include <string_view>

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

    /// <summary>
    /// Plays <paramref name="seconds"/>, and whether the unit went to <paramref name="out"/> in them and then to
    /// <paramref name="back"/>.
    /// </summary>
    bool GoesThereAndBack(const PlayedMission& played, std::string_view name, Place out, Place back, int32_t seconds)
    {
        bool isThere = false;
        bool isBack = false;

        for (int32_t second = 0; second < seconds; second++)
        {
            Play(1);
            isThere = isThere || played.IsAt(name, out.Col, out.Row);
            isBack = isBack || (isThere && played.IsAt(name, back.Col, back.Row));
        }

        return isBack;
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
    CHECK(played.IsAt("walker", 140.0f, 120.0f));
    CHECK(played.IsAt("rounds", 150.0f, 135.0f));
    CHECK(played.IsAt("sleeper", 120.0f, 165.0f));
    CHECK(!isAsleep("sleeper"));
    CHECK(played.Unit("leaver")->Withdrawing);
    CHECK(played.IsAt("wrecker", 140.0f, 235.0f));
    CHECK(played.IsAt("waiter", 130.0f, 225.0f));
    CHECK(played.Unit("prey")->IsDestroyed() != 0);
    CHECK(played.IsAt("hunter", 195.0f, 120.0f));
    CHECK(played.IsAt("watch", 190.0f, 250.0f));
    // The third side's, woken by a team's unit that came near.
    CHECK(!isAsleep("lurker"));
    CHECK(played.Unit("lurker")->Withdrawing);

    // Start over: back and forth between its two places for as long as it's played.
    CHECK(GoesThereAndBack(played, "looper", {.Col = 112.0f, .Row = 185.0f}, {.Col = 100.0f, .Row = 185.0f}, 40));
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
#endif
