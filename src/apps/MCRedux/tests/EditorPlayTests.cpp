// Port-only (Redux HD; the workspace's SPEC-mission-files.md): missions the map editor's core saves, played in the game: a
// match map's preview (main/MCPreviewMap.h), its units on their own orders with nobody playing. Built as
// MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"
#include "MCTestGuest.h"

#include "../../MCEditor/BuildingLooks.h"
#include "../../MCEditor/ObjectLibrary.h"
#include "../../MCEditor/PieceCatalog.h"
#include "../../MCEditor/UnitBrain.h"

#include "ai/MCMoveSystem.h"
#include "gui/MCGuiGlobals.h"
#include "main/MCGameStrings.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCOrdersScript.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerHandlers.h"
#include "network/MCWorldStateChunk.h"
#include "object/MCGate.h"
#include "object/MCMechGameSystem.h"
#include "object/MCMechWarrior.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTurret.h"
#include "sprite/MCVfxAppearance.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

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

    /// <summary>A unit at a bay's way in, where one that comes to be mended stops.</summary>
    constexpr std::string_view AtTheDoor = R"({
  "format": 1,
  "kind": "match",
  "title": "At the Door",
  "description": "A unit that has no way to go to its bay.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "mech bay": { "type": "Mech Repair Bay", "at": [160, 120], "side": "team 1" } },
  "units": {
    "cat": { "type": "Mad Cat W", "at": [160, 125], "side": "team 1", "repairs at": 90, "orders": { "do": "sentry" } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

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
            TakeHalfArmor(*played.Unit(name));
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
/// One far from its bay goes there too, from either side: the game plans a long way by the map's areas, and the ground under
/// a building is in none.
/// </summary>
TEST_CASE_ISOLATED("game: a map maker's damaged units go to a repair bay far from them")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view FarBay = R"({
  "format": 1,
  "kind": "match",
  "title": "Far Bay",
  "description": "A bay on the other side of the map.",
  "drop zones": { "team 1": [[40, 66], [46, 66], [52, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "mech bay": { "type": "Mech Repair Bay", "at": [160, 120], "side": "team 1" } },
  "units": {
    "north": { "type": "Mad Cat W", "at": [160, 60], "side": "team 1", "repairs at": 90 },
    "south": { "type": "Mad Cat W", "at": [160, 180], "side": "team 1", "repairs at": 90 }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
    const PlayedMission played = GiveMap(FarBay);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    Play(2);
    MCMover& north = *played.Unit("north");
    MCMover& south = *played.Unit("south");
    TakeHalfArmor(north);
    TakeHalfArmor(south);
    constexpr int32_t MostSeconds = 180;

    for (int32_t second = 0; second < MostSeconds && !(IsWhole(north) && IsWhole(south)); second++)
    {
        Play(1);
    }

    CHECK(IsWhole(north));
    CHECK(IsWhole(south));
}

/// <summary>
/// A plant that stands still turns off what is linked to it once it is destroyed, a control with what that has, and nothing
/// else: not the control of a turret that is linked to it by itself, nor that control's other turrets.
/// </summary>
TEST_CASE_ISOLATED("game: a map maker's power plant turns off what is linked to it and no more")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Plant = R"MAP({
  "format": 1,
  "kind": "match",
  "title": "Plant",
  "description": "What a plant feeds.",
  "drop zones": { "team 1": [[60, 60], [66, 60], [72, 60]], "team 2": [[300, 60], [306, 60], [312, 60]] },
  "buildings": {
    "plant": {
      "type": "Auxiliary Power (Off)", "at": [200, 120], "side": "third side",
      "controls": ["gun one", "lone gun", "mast", "sensors"]
    },
    "guns": { "type": "Turret Control", "at": [140, 150], "side": "third side", "controls": ["gun one", "gun two"] },
    "sensors": { "type": "Sensor Control", "at": [200, 150], "side": "third side", "controls": ["far mast"] },
    "gun one": { "type": "Missile Turret", "at": [150, 160] },
    "gun two": { "type": "Missile Turret", "at": [156, 160] },
    "far mast": { "type": "Sensor Tower", "at": [220, 160] },
    "lone gun": { "type": "Missile Turret", "at": [210, 130], "side": "third side" },
    "mast": { "type": "Sensor Tower", "at": [220, 130] },
    "other mast": { "type": "Sensor Tower", "at": [240, 130] }
  },
  "events": { "it falls": { "when": { "time": "0:04" }, "do": [{ "destroy": "plant" }] } },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)MAP";
    const PlayedMission played = GiveMap(Plant);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    const auto working = [&played]
    {
        std::string names;

        for (const std::string_view name :
             {"guns", "gun one", "gun two", "sensors", "far mast", "lone gun", "mast", "other mast"})
        {
            if (played.Building(name)->GetAwake() != 0)
            {
                names += std::format("{}{}", names.empty() ? "" : ", ", name);
            }
        }

        return names;
    };

    Play(2);
    CHECK_EQ(working(), "guns, gun one, gun two, sensors, far mast, lone gun, mast, other mast");
    Play(6);
    CHECK_EQ(working(), "guns, gun two, other mast");
}

namespace
{
    /// <summary>A type of building with animations, and how many the editor says it has.</summary>
    struct AnimatedType
    {
        std::string Name;
        int32_t Animations = 0;
    };

    std::vector<AnimatedType> AnimatedTypes()
    {
        const MCEditorTestGame game("editor-animated");
        MapDocument document;
        MakeMap(document, MCMissionSource{});
        std::vector<AnimatedType> types;

        for (const PieceKind& kind : kindsOf(PiecePage::Buildings))
        {
            for (const Piece& piece : piecesOf(PiecePage::Buildings, kind.value))
            {
                const AnimatedType type{.Name = objectTypeName(piece.art.id),
                                        .Animations = objectLibrary->animationsOf(piece.art.id)};

                if (type.Animations > 0 && !std::ranges::contains(types, type.Name, &AnimatedType::Name))
                {
                    types.push_back(type);
                }
            }
        }

        return types;
    }
}

/// <summary>
/// Every type of building with animations has as many in the game's sprites as the editor lets a map maker choose, and plays
/// the one it is given. A building has the name its map maker gave it: one of the game's own texts or not, a gate too.
/// </summary>
TEST_CASE_ISOLATED("game: a map maker's buildings have their names and play their animations")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::vector<AnimatedType> types = AnimatedTypes();
    CHECK(types.size() > 5);
    std::string buildings;

    for (size_t i = 0; i < types.size(); i++)
    {
        constexpr size_t Across = 5;
        constexpr size_t Apart = 30;
        buildings +=
            std::format(R"MAP(    "b{0}": {{ "type": "{1}", "at": [{2}, {3}], "label": "{4}", "animation": {5} }},)MAP"
                        "\n",
                        i, types[i].Name, 120 + i % Across * Apart, 90 + i / Across * Apart,
                        i % 2 == 0 ? std::format("Number {}", i) : std::string("Sensor power"), types[i].Animations);
    }

    const std::string text = MCEditorPlay::With(R"MAP({
  "format": 1,
  "kind": "match",
  "title": "Names",
  "description": "What a building shows.",
  "drop zones": { "team 1": [[60, 60], [66, 60], [72, 60]], "team 2": [[300, 60], [306, 60], [312, 60]] },
  "buildings": {
    BUILDINGS
    "gate": { "type": "Gate", "at": [150, 240], "label": "Sensor Power" },
    "gun": { "type": "Missile Turret", "at": [180, 240], "label": "The Gun" },
    "plain": { "type": "Main Power (Off)", "at": [210, 240] }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)MAP",
                                                "    BUILDINGS\n", buildings);
    const PlayedMission played = GiveMap(text);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    Play(1);

    for (size_t i = 0; i < types.size(); i++)
    {
        const std::shared_ptr<MCGameObject> object = played.Building(std::format("b{}", i));
        REQUIRE(object->ObjectClass == MCObjectClass::TreeBuilding);
        const auto& building = static_cast<const MCTreeBuilding&>(*object);
        CHECK_EQ(building.Name, i % 2 == 0 ? std::format("Number {}", i) : std::string("Sensor Power"));
        CHECK_EQ(building.Appearance->AppearType->SubStates.size(), static_cast<size_t>(types[i].Animations));
        CHECK_EQ(building.Appearance->CurrentSubState, static_cast<uint8_t>(types[i].Animations - 1));
        // One that it doesn't have, as a script can ask for, is the plain one.
        building.Appearance->SetTypeId(MCActorState::Normal, static_cast<uint8_t>(types[i].Animations));
        CHECK(building.Appearance->CurrentSubState == NoSubState);
    }

    CHECK_EQ(static_cast<const MCGate&>(*played.Building("gate")).Name, "Sensor Power");
    CHECK_EQ(static_cast<const MCTurret&>(*played.Building("gun")).Name, "The Gun");
    const auto& plain = static_cast<const MCTreeBuilding&>(*played.Building("plain"));
    CHECK(plain.Name != "Sensor Power");
    CHECK(plain.Appearance->CurrentSubState == NoSubState);
    // Every name of the game's that the editor knows is that text, by its number.
    constexpr int32_t LastText = 1000;
    int32_t known = 0;

    for (int32_t number = 0; number < LastText; number++)
    {
        if (const std::optional<std::string> label = buildingLabelOf(std::to_string(number)); label.has_value())
        {
            CHECK_EQ(LoadGameString(static_cast<uint32_t>(number), 0xfe), *label);
            CHECK_EQ(gameTextOf(*label).value_or(0), number);
            known++;
        }
    }

    CHECK_EQ(known, 19);
}

namespace
{
    /// <summary>
    /// A guard on an enemy, until another comes in that two units of its side are sent after: nearer, but not so much that
    /// the guard would leave the first for it by itself. One more away from them has an enemy of its own.
    /// </summary>
    constexpr std::string_view Guards = R"({
  "format": 1,
  "kind": "match",
  "title": "Guards",
  "description": "Units that focus their fire.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "first": { "type": "Mad Cat W", "at": [92, 102], "side": "team 1", "orders": { "do": "none" } },
    "late": { "type": "Mad Cat W", "at": [104, 106], "side": "team 1", "comes in at": "0:03", "orders": { "do": "none" } },
    "far off": { "type": "Mad Cat W", "at": [250, 200], "side": "team 1", "orders": { "do": "none" } },
    "guard": { "type": "Mad Cat W", "at": [100, 110], "side": "team 2", "focus fire": true, "orders": { "do": "sentry" } },
    "outpost": { "type": "Mad Cat W", "at": [250, 210], "side": "team 2", "focus fire": true, "orders": { "do": "sentry" } },
    "hunter 1": {
      "type": "Mad Cat W", "at": [114, 104], "side": "team 2", "focus fire": true,
      "orders": [{ "do": "none", "until": { "seconds": 4 } }, { "do": "destroy unit", "target": "late" }]
    },
    "hunter 2": {
      "type": "Mad Cat W", "at": [114, 110], "side": "team 2", "focus fire": true,
      "orders": [{ "do": "none", "until": { "seconds": 4 } }, { "do": "destroy unit", "target": "late" }]
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>Whether <paramref name="name"/> has fired at <paramref name="enemy"/> last.</summary>
    bool FiresAt(const PlayedMission& played, std::string_view name, std::string_view enemy)
    {
        return played.Unit(name)->GetPilot()->PeekLastTarget() == played.Unit(enemy);
    }

    /// <summary>Starts the map of <paramref name="text"/>, long enough for the late enemy to be fired at.</summary>
    PlayedMission PlayGuards(std::string_view text)
    {
        constexpr int32_t ToCome = 11;
        PlayedMission played = GiveMap(text);
        REQUIRE(MCTestGame::StartPreview(PlayedMap));
        GamePaused = false;
        Play(ToCome);
        return played;
    }
}

/// <summary>
/// The guard leaves its enemy for the one that most of them fire at, here the hunters'. One away from them stays at its own.
/// </summary>
TEST_CASE_ISOLATED("game: a map maker's units that focus their fire come to the same enemy")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = PlayGuards(Guards);
    CHECK(FiresAt(played, "guard", "late"));
    CHECK(FiresAt(played, "hunter 1", "late"));
    CHECK(FiresAt(played, "outpost", "far off"));
    CHECK(played.IsAt("outpost", 250.0f, 210.0f));
}

namespace
{
    /// <summary>
    /// Three units, each sent after the farther of two enemies in its reach: until it is destroyed, for some seconds, and
    /// until an event gives it other orders.
    /// </summary>
    constexpr std::string_view Hunters = R"({
  "format": 1,
  "kind": "match",
  "title": "Hunters",
  "description": "Units sent after another.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "near one": { "type": "Mad Cat W", "at": [100, 104], "side": "team 1", "orders": { "do": "none" } },
    "far one": { "type": "Harasser", "at": [110, 104], "side": "team 1", "orders": { "do": "none" } },
    "near two": { "type": "Mad Cat W", "at": [250, 204], "side": "team 1", "orders": { "do": "none" } },
    "far two": { "type": "Mad Cat W", "at": [260, 204], "side": "team 1", "orders": { "do": "none" } },
    "near three": { "type": "Mad Cat W", "at": [40, 204], "side": "team 1", "orders": { "do": "none" } },
    "far three": { "type": "Mad Cat W", "at": [50, 204], "side": "team 1", "orders": { "do": "none" } },
    "to the end": {
      "type": "Mad Cat W", "at": [102, 112], "side": "team 2",
      "orders": [{ "do": "destroy unit", "target": "far one" }, { "do": "sentry" }]
    },
    "for a while": {
      "type": "Mad Cat W", "at": [252, 212], "side": "team 2",
      "orders": [{ "do": "destroy unit", "target": "far two", "until": { "seconds": 10 } }, { "do": "sentry" }]
    },
    "called off": {
      "type": "Mad Cat W", "at": [42, 212], "side": "team 2", "orders": { "do": "destroy unit", "target": "far three" }
    }
  },
  "events": {
    "call it off": { "when": { "time": "0:10" }, "do": [{ "orders": { "do": "sentry" }, "for": ["called off"] }] }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>How many enemies the unit rates above its other targets: the library's I_TARGETS_TO_REMEMBER.</summary>
    int32_t RatedBy(const PlayedMission& played, std::string_view name)
    {
        constexpr int32_t TargetsToRemember = 19;
        return played.Unit(name)->GetPilot()->MemoryCell(TargetsToRemember)->get().Integer;
    }
}

/// <summary>
/// A unit sent after another fires at that one with another enemy nearer; once the order is over, whatever ends it, it
/// chooses for itself.
/// </summary>
TEST_CASE_ISOLATED("game: a map maker's units sent after an enemy fire at it before a nearer one")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(Hunters);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    Play(1);

    for (const auto& [hunter, sought] : {std::pair("to the end", "far one"), std::pair("for a while", "far two"),
                                         std::pair("called off", "far three")})
    {
        CHECK(FiresAt(played, hunter, sought));
        CHECK_EQ(RatedBy(played, hunter), 1);
    }

    Play(13);
    CHECK(played.Unit("far one")->IsDisabled() != 0);
    CHECK(FiresAt(played, "to the end", "near one"));

    for (const std::string_view hunter : {"to the end", "for a while", "called off"})
    {
        CHECK_EQ(RatedBy(played, hunter), 0);
    }
}

/// <summary>One whose only order that is goes after it too, as one with an order after it does.</summary>
TEST_CASE_ISOLATED("game: a map maker's unit whose only order is to destroy another fires at that one")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played =
        GiveMap(With(Hunters, R"("orders": [{ "do": "destroy unit", "target": "far one" }, { "do": "sentry" }])",
                     R"("orders": { "do": "destroy unit", "target": "far one" })"));
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    Play(1);
    CHECK(FiresAt(played, "to the end", "far one"));
}

namespace
{
    /// <summary>One unit sent after an enemy and one that focuses its fire, by it, with a bay to be mended at.</summary>
    constexpr std::string_view Mended = R"({
  "format": 1,
  "kind": "match",
  "title": "Mended",
  "description": "Units that go to be mended in a fight.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "bay": { "type": "Mech Repair Bay", "at": [160, 120], "side": "team 2" } },
  "units": {
    "mark": { "type": "Mad Cat W", "at": [120, 125], "side": "team 1", "orders": { "do": "none" } },
    "sent": {
      "type": "Mad Cat W", "at": [116, 135], "side": "team 2", "repairs at": 90,
      "orders": { "do": "destroy unit", "target": "mark" }
    },
    "guard": {
      "type": "Mad Cat W", "at": [124, 135], "side": "team 2", "repairs at": 90, "focus fire": true,
      "orders": { "do": "sentry" }
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
}

/// <summary>A unit that leaves its order to be mended takes nothing of it along: it fires back at whoever it would.</summary>
TEST_CASE_ISOLATED("game: a map maker's units on their way to be mended prefer no enemy")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::array<std::string_view, 2> Both = {"sent", "guard"};
    const PlayedMission played = GiveMap(Mended);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    Play(3);

    for (const std::string_view name : Both)
    {
        CHECK_EQ(RatedBy(played, name), 1);
        TakeHalfArmor(*played.Unit(name));
    }

    Play(5);

    for (const std::string_view name : Both)
    {
        CHECK(!IsWhole(*played.Unit(name)));
        CHECK_EQ(RatedBy(played, name), 0);
    }

    CHECK(!played.IsAt("sent", 116.0f, 135.0f));
}

/// <summary>
/// The enemies that a unit's side fires at out of its reach, here sixteen of them, don't keep it from counting those within.
/// </summary>
TEST_CASE_ISOLATED("game: a map maker's units that focus their fire do so however many fights their side is in")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t Fights = 16;
    constexpr int32_t AcrossMost = 4;
    constexpr int32_t Apart = 10;
    std::string others;

    for (int32_t i = 0; i < Fights; i++)
    {
        const int32_t col = 196 + i % AcrossMost * Apart;
        const int32_t row = 62 + i / AcrossMost * Apart;
        others += std::format("    \"apart {0}\": {{ \"type\": \"Sedan\", \"at\": [{1}, {2}], \"side\": \"team 2\", "
                              "\"orders\": {{ \"do\": \"none\" }} }},\n"
                              "    \"other {0}\": {{ \"type\": \"Sedan\", \"at\": [{3}, {2}], \"side\": \"team 1\", "
                              "\"orders\": {{ \"do\": \"none\" }} }},\n",
                              i, col, row, col + Apart / 2);
    }

    constexpr int32_t ToCome = 11;
    const PlayedMission played = GiveMap(With(Guards, "  \"units\": {\n", "  \"units\": {\n" + others));
    REQUIRE(MCTestGame::StartPreview(PlayedMap));

    for (int32_t i = 0; i < Fights; i++)
    {
        // They are counted first, by their numbers.
        const std::shared_ptr<MCMover> unit = played.Unit(std::format("apart {}", i));
        CHECK(unit->PartId < played.Unit("guard")->PartId);
        unit->GetPilot()->SetLastTarget(played.Unit(std::format("other {}", i)));
    }

    GamePaused = false;
    Play(ToCome);

    for (int32_t i = 0; i < Fights; i++)
    {
        CHECK(FiresAt(played, std::format("apart {}", i), std::format("other {}", i)));
    }

    CHECK(FiresAt(played, "guard", "late"));
}

/// <summary>Without the setting the guard stays on the enemy it is firing at.</summary>
TEST_CASE_ISOLATED("game: a map maker's units that don't focus their fire choose for themselves")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    std::string text(Guards);

    for (constexpr std::string_view Setting = "\"focus fire\": true, "; text.contains(Setting);)
    {
        text.erase(text.find(Setting), Setting.size());
    }

    text = With(text, "\"focus fire\": true,\n", "\n");
    const PlayedMission played = PlayGuards(text);
    CHECK(FiresAt(played, "guard", "first"));
    CHECK(FiresAt(played, "hunter 1", "late"));
}

namespace
{
    /// <summary>
    /// Two guards by an enemy of little worth, the first to take on only one of more, and one by a 'Mech that it is to take
    /// on, being worth it. An event has the first take any.
    /// </summary>
    constexpr std::string_view Choosers = R"({
  "format": 1,
  "kind": "match",
  "title": "Choosers",
  "description": "Units that choose their enemies.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "small one": { "type": "Harasser", "at": [100, 104], "side": "team 1", "orders": { "do": "none" } },
    "small two": { "type": "Harasser", "at": [250, 104], "side": "team 1", "orders": { "do": "none" } },
    "big one": { "type": "Mad Cat W", "at": [40, 204], "side": "team 1", "orders": { "do": "none" } },
    "chooses": {
      "type": "Mad Cat W", "at": [100, 112], "side": "team 2",
      "orders": { "do": "sentry", "least value": 200 }
    },
    "takes any": { "type": "Mad Cat W", "at": [250, 112], "side": "team 2", "orders": { "do": "sentry" } },
    "chooses too": {
      "type": "Mad Cat W", "at": [40, 212], "side": "team 2",
      "orders": { "do": "sentry", "least value": 200, "chase": 700 }
    }
  },
  "events": {
    "take any": { "when": { "time": "0:10" }, "do": [{ "orders": { "do": "sentry" }, "for": ["chooses"] }] }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>The number the unit's script has in <paramref name="cell"/> of its memory.</summary>
    float RealOf(const PlayedMission& played, std::string_view name, int32_t cell)
    {
        return played.Unit(name)->GetPilot()->MemoryCell(cell)->get().Real;
    }
}

/// <summary>
/// A unit with a least value leaves a small vehicle alone and takes on a 'Mech, until other orders have it take any.
/// </summary>
TEST_CASE_ISOLATED("game: a map maker's units leave an enemy that is worth little to them alone")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    // The library's R_MIN_ACTION and R_DISENGAGE_RADIUS.
    constexpr int32_t LeastCell = 1;
    constexpr int32_t ChaseCell = 3;
    const PlayedMission played = GiveMap(Choosers);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    Play(8);
    CHECK(played.Unit("chooses")->GetPilot()->PeekLastTarget() == nullptr);
    CHECK(played.Unit("small one")->IsDisabled() == 0);
    CHECK(played.Unit("small two")->IsDisabled() != 0);
    CHECK(FiresAt(played, "chooses too", "big one"));
    CHECK_EQ(RealOf(played, "chooses", LeastCell), 200.0f);
    CHECK_EQ(RealOf(played, "chooses", ChaseCell), 650.0f);
    CHECK_EQ(RealOf(played, "takes any", LeastCell), 1.0f);
    CHECK_EQ(RealOf(played, "chooses too", ChaseCell), 700.0f);

    // Told to do what it does, it goes on with it, in the new way.
    Play(10);
    CHECK_EQ(RealOf(played, "chooses", LeastCell), 1.0f);
    CHECK(played.Unit("small one")->IsDisabled() != 0);
}

namespace
{
    /// <summary>
    /// Two guards that go to an enemy 320 m from their places, which another unit sees, and are then told to go for none
    /// past 150 m; the first also to follow none past 300 m.
    /// </summary>
    constexpr std::string_view Chasers = R"({
  "format": 1,
  "kind": "match",
  "title": "Chasers",
  "description": "Units that follow their enemies.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "enemy one": { "type": "Atlas A", "at": [98, 228], "side": "team 1", "orders": { "do": "none" } },
    "enemy two": { "type": "Atlas A", "at": [288, 228], "side": "team 1", "orders": { "do": "none" } },
    "sees one": { "type": "Mad Cat W", "at": [98, 222], "side": "team 2", "orders": { "do": "none" } },
    "sees two": { "type": "Mad Cat W", "at": [288, 222], "side": "team 2", "orders": { "do": "none" } },
    "lets go": { "type": "Harasser", "at": [60, 228], "side": "team 2", "orders": { "do": "sentry", "engage": 400 } },
    "holds on": { "type": "Harasser", "at": [250, 228], "side": "team 2", "orders": { "do": "sentry", "engage": 400 } }
  },
  "events": {
    "stay near": { "when": { "time": "0:20" }, "do": [
      { "orders": { "do": "sentry", "engage": "short", "chase": 300 }, "for": ["lets go"] },
      { "orders": { "do": "sentry", "engage": "short" }, "for": ["holds on"] }
    ] }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
}

/// <summary>A unit with a chase range lets go of its enemy past it and goes back to its place; one without stays on it.</summary>
TEST_CASE_ISOLATED("game: a map maker's units let go of an enemy that is past their chase range")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(Chasers);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    Play(18);
    CHECK(FiresAt(played, "lets go", "enemy one"));
    CHECK(FiresAt(played, "holds on", "enemy two"));
    const float lastX = played.Unit("holds on")->GetPosition().X;
    CHECK(!played.IsAt("lets go", 60.0f, 228.0f));
    Play(42);
    CHECK(played.IsAt("lets go", 60.0f, 228.0f));
    CHECK_EQ(played.Unit("holds on")->GetPosition().X, lastX);
    CHECK(played.Unit("enemy two")->IsDisabled() == 0);
}

/// <summary>One that stands at the bay's way in already is mended as one that comes there is.</summary>
TEST_CASE_ISOLATED("game: a map maker's damaged unit that stands at its repair bay's way in is mended")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(AtTheDoor);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    // Where a repair order sends a unit (MCTacticalOrder::Execute).
    int32_t row = 0;
    int32_t col = 0;
    WorldCoordToMapTile(played.Building("mech bay")->GetPosition(), row, col);
    MCVector3D wayIn = MapTileCellToWorldPos(row, col, 2, 1);
    const std::shared_ptr<MCMover> cat = played.Unit("cat");
    cat->SetPosition(wayIn);
    REQUIRE(static_cast<float>(cat->DistanceFrom(wayIn)) < MoveMarginOfError[1]);
    TakeHalfArmor(*cat);

    constexpr int32_t MostSeconds = 90;

    for (int32_t second = 0; second < MostSeconds && !IsWhole(*cat); second++)
    {
        Play(1);
    }

    CHECK(IsWhole(*cat));
}

namespace
{
    /// <summary>Orders that end other than by being done, each beside what ends it.</summary>
    constexpr std::string_view Endings = R"({
  "format": 1,
  "kind": "match",
  "title": "Endings",
  "description": "Orders that come to an end.",
  "third side": { "name": "Garrison", "fights": "alongside team 1" },
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "plant": { "type": "Processing Plant", "at": [230, 250] } },
  "units": {
    "still": {
      "type": "Bulldog", "at": [115, 135], "side": "team 1", "orders": { "do": "patrol linear", "path": [[125, 135]] }
    },
    "leaver": { "type": "Bulldog", "at": [60, 165], "side": "team 1", "orders": { "do": "withdraw" } },
    "mourner": {
      "type": "Bulldog", "at": [100, 165], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "destroyed": "leaver" } },
        { "do": "go to", "path": [[115, 165]], "speed": "run" }
      ]
    },
    "chaser": {
      "type": "Bulldog", "at": [100, 225], "side": "team 2",
      "orders": [
        { "do": "destroy unit", "target": "leaver" },
        { "do": "go to", "path": [[120, 225]], "speed": "run" }
      ]
    },
    "escort": {
      "type": "Bulldog", "at": [65, 185], "side": "team 1",
      "orders": [
        { "do": "escort", "target": "leaver", "direction": "behind" },
        { "do": "go to", "path": [[85, 190]], "speed": "run" }
      ]
    },
    "riser": {
      "type": "Mad Cat W", "at": [230, 110], "side": "team 1", "orders": { "do": "none", "until": { "seconds": 5 } }
    },
    "mark": { "type": "Sedan", "at": [240, 110], "side": "team 2", "orders": { "do": "none" } },
    "harmless": {
      "type": "Mad Cat W", "at": [205, 250], "side": "team 1", "equipment": {},
      "orders": [
        { "do": "destroy structure", "target": "plant" },
        { "do": "go to", "path": [[205, 235]], "speed": "run" }
      ]
    },
    "bare": {
      "type": "Mad Cat W", "at": [140, 100], "side": "team 1", "equipment": {},
      "orders": [
        { "do": "none", "until": { "damaged to": 1 } },
        { "do": "go to", "path": [[155, 100]], "speed": "run" }
      ]
    },
    "ghost": { "type": "Sedan", "at": [285, 180], "side": "team 2", "orders": { "do": "none" } },
    "seeker": {
      "type": "Mad Cat W", "at": [205, 180], "side": "team 1",
      "orders": [
        { "do": "destroy unit", "target": "ghost", "speed": "run" },
        { "do": "go to", "path": [[205, 200]], "speed": "run" }
      ]
    },
    "far eye": { "type": "Bulldog", "at": [170, 140], "side": "team 1", "orders": { "do": "sentry", "engage": 1000 } },
    "partner": {
      "type": "Bulldog", "at": [145, 270], "side": "third side",
      "orders": [
        { "do": "none", "until": { "enemy within": 200 } },
        { "do": "go to", "path": [[145, 255]], "speed": "run" }
      ]
    },
    "mate": { "type": "Bulldog", "at": [150, 270], "side": "team 1", "orders": { "do": "none" } }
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
    /// <summary>Lets no unit on the ground within <paramref name="tiles"/> of <paramref name="place"/>.</summary>
    void CloseGround(MCVector3D place, int32_t tiles)
    {
        // Each cell's passable bit (MCMapTile::Cells).
        constexpr uint32_t EveryCell = 0x55554000;
        int32_t row = 0;
        int32_t col = 0;
        MCScenarioMap::WorldToMapTilePos(place, row, col);
        MCScenarioMap& map = GameMap();

        for (int32_t tileR = row - tiles; tileR <= row + tiles; tileR++)
        {
            for (int32_t tileC = col - tiles; tileC <= col + tiles; tileC++)
            {
                if (map.OnMap(tileR, tileC))
                {
                    map.TileAt(tileR, tileC).Cells &= ~EveryCell;
                }
            }
        }
    }
}

/// <summary>
/// An order ends when what it is about has withdrawn, or when it can't be done, and the next begins; past the last the
/// unit fights again. Nothing else ends one: not an ally near, nor the damage a unit without weapons hasn't taken.
/// </summary>
TEST_CASE_ISOLATED("game: orders of a map maker's units end when what they are about is gone or can't be done")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(Endings);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    Play(1);

    // Nowhere to stand within any weapon's range of it.
    constexpr int32_t OutOfReach = 14;
    CloseGround(played.Unit("ghost")->Position, OutOfReach);

    Play(25);
    CHECK(played.Unit("leaver")->HasWithdrawn());
    CHECK(played.IsAt("still", 125.0f, 135.0f));
    CHECK(played.IsAt("mourner", 115.0f, 165.0f));
    CHECK(played.Unit("mark")->IsDestroyed() != 0);

    Play(60);
    CHECK(played.IsAt("chaser", 120.0f, 225.0f));
    CHECK(played.IsAt("escort", 85.0f, 190.0f));
    CHECK(played.IsAt("harmless", 205.0f, 235.0f));
    CHECK_EQ(played.Building("plant")->IsDestroyed(), 0);
    CHECK(played.IsAt("bare", 140.0f, 100.0f));
    CHECK(played.Unit("bare")->GetTotalEffectiveness() > 0.0f);
    CHECK(played.IsAt("seeker", 205.0f, 200.0f));
    CHECK_EQ(played.Unit("ghost")->IsDestroyed(), 0);
    CHECK(played.IsAt("partner", 145.0f, 270.0f));

    // As far as the map maker said, not to where a unit stops following what it fights.
    constexpr size_t EngageRadiusCell = 2;
    const std::shared_ptr<MCMechWarrior> pilot = played.Unit("far eye")->GetPilot();
    REQUIRE(pilot != nullptr);
    CHECK_EQ(pilot->Memory[EngageRadiusCell].Real, 1000.0f);
}

namespace
{
    /// <summary>Units whose orders their repairs come between.</summary>
    constexpr std::string_view Interrupted = R"({
  "format": 1,
  "kind": "match",
  "title": "Interrupted",
  "description": "Repairs in the middle of an order.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "plant": { "type": "Processing Plant", "at": [240, 150] },
    "mech bay": { "type": "Mech Repair Bay", "at": [150, 140], "side": "team 1" },
    "close bay": { "type": "Vehicle Repair Bay", "at": [100, 200], "side": "team 1" },
    "other bay": { "type": "Vehicle Repair Bay", "at": [205, 210], "side": "team 1" }
  },
  "units": {
    "breaker": {
      "type": "Mad Cat W", "at": [225, 150], "side": "team 1", "repairs at": 90,
      "orders": [
        { "do": "destroy structure", "target": "plant", "speed": "run" },
        { "do": "go to", "path": [[225, 170]], "speed": "run" }
      ]
    },
    "holder": {
      "type": "Mad Cat W", "at": [120, 120], "side": "team 1", "repairs at": 90,
      "orders": [
        { "do": "sentry", "until": { "damaged to": 90 } },
        { "do": "go to", "path": [[120, 140]], "speed": "run" }
      ]
    },
    "limper": {
      "type": "Bulldog", "at": [150, 200], "side": "team 1", "repairs at": 90, "orders": { "do": "sentry", "speed": "run" }
    },
    "taker": { "type": "Bulldog", "at": [220, 270], "side": "team 2", "orders": { "do": "none" } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>
    /// Plays until <paramref name="is"/>, asked each second for <paramref name="seconds"/> at most; whether it came to be.
    /// </summary>
    template <typename Condition> bool PlayUntil(int32_t seconds, Condition&& is)
    {
        for (int32_t second = 0; second < seconds; second++)
        {
            if (is())
            {
                return true;
            }

            Play(1);
        }

        return is();
    }
}

namespace
{
    /// <summary>
    /// A guard by the way out that units of both sides leave the battle by, with two of its own side that stay; another
    /// enemy in its reach is farther.
    /// </summary>
    constexpr std::string_view Leavers = R"({
  "format": 1,
  "kind": "match",
  "title": "Leavers",
  "description": "Units that leave a fight.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "first": { "type": "Mad Cat W", "at": [66, 165], "side": "team 1", "orders": { "do": "none" } },
    "other": { "type": "Mad Cat W", "at": [66, 180], "side": "team 1", "orders": { "do": "none" } },
    "gone": { "type": "Sedan", "at": [60, 160], "side": "team 1", "orders": { "do": "withdraw" } },
    "left 1": { "type": "Sedan", "at": [60, 190], "side": "team 2", "orders": { "do": "withdraw" } },
    "left 2": { "type": "Sedan", "at": [60, 194], "side": "team 2", "orders": { "do": "withdraw" } },
    "here 1": { "type": "Sedan", "at": [100, 220], "side": "team 2", "orders": { "do": "none" } },
    "here 2": { "type": "Sedan", "at": [104, 220], "side": "team 2", "orders": { "do": "none" } },
    "guard": {
      "type": "Mad Cat W", "at": [64, 170], "side": "team 2", "focus fire": true, "comes in at": "1:00",
      "orders": { "do": "sentry" }
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>The enemy the unit rates above its other targets: the library's FIRST_TARGET_CELL.</summary>
    int32_t FirstRatedBy(const PlayedMission& played, std::string_view name)
    {
        constexpr int32_t FirstTarget = 40;
        return played.Unit(name)->GetPilot()->MemoryCell(FirstTarget)->get().Integer;
    }
}

/// <summary>
/// A unit that has withdrawn keeps the target it had, and is one's still; it neither counts nor is counted as if it fought.
/// </summary>
TEST_CASE_ISOLATED("game: a map maker's units that focus their fire leave those that have withdrawn out of it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(Leavers);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    REQUIRE(PlayUntil(55,
                      [&]
                      {
                          return std::ranges::all_of(std::array{"gone", "left 1", "left 2"}, [&](std::string_view name)
                                                     { return played.Unit(name)->HasWithdrawn(); });
                      }));

    REQUIRE(PlayUntil(70, [&] { return RatedBy(played, "guard") > 0; }));
    const bool isAtFirst = FiresAt(played, "guard", "first");
    const auto own = played.Unit(isAtFirst ? "first" : "other")->PartId;
    const std::shared_ptr<MCMover> other = played.Unit(isAtFirst ? "other" : "first");
    // Two of its script's turns and more.
    constexpr int32_t Frames = 5 * FramesPerSecond;

    for (int32_t frame = 0; frame < Frames; frame++)
    {
        for (const std::string_view name : {"left 1", "left 2"})
        {
            played.Unit(name)->GetPilot()->SetLastTarget(other);
        }

        for (const std::string_view name : {"here 1", "here 2"})
        {
            played.Unit(name)->GetPilot()->SetLastTarget(played.Unit("gone"));
        }

        MCTestGame::RunFrame(1.0f / static_cast<float>(FramesPerSecond));
        CHECK(FirstRatedBy(played, "guard") == own);
    }
}

/// <summary>
/// A unit mended in the middle of an order goes back to what it was attacking; one whose order lasts until it is damaged
/// goes on to its next; and one on its way to a bay the enemy takes turns to another.
/// </summary>
TEST_CASE_ISOLATED("game: a map maker's units take up their orders again after repairs")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t MostSeconds = 120;
    const PlayedMission played = GiveMap(Interrupted);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    const std::shared_ptr<MCGameObject> plant = played.Building("plant");
    REQUIRE(PlayUntil(MostSeconds, [&] { return plant->GetDamage() > 0.0f; }));
    REQUIRE_EQ(plant->IsDestroyed(), 0);

    for (const std::string_view name : {"breaker", "holder", "limper"})
    {
        TakeHalfArmor(*played.Unit(name));
    }

    // On its way, and the bay is another side's.
    constexpr float Underway = 140.0f;
    CHECK(PlayUntil(MostSeconds, [&] { return played.At("limper").Col < Underway; }));
    played.Building("close bay")->SetAlignment(played.Unit("taker")->GetAlignment());
    float nearest = Underway;
    const auto isMended = [&](std::string_view name)
    {
        nearest = (std::min)(nearest, played.At("limper").Col);
        return IsWhole(*played.Unit(name));
    };

    CHECK(PlayUntil(MostSeconds, [&] { return isMended("limper"); }));
    CHECK(PlayUntil(MostSeconds, [&] { return isMended("breaker"); }));
    CHECK(PlayUntil(MostSeconds, [&] { return isMended("holder"); }));
    // The one it was on its way to is at column 100.
    CHECK(nearest > 125.0f);
    CHECK_EQ(plant->IsDestroyed(), 0);

    CHECK(PlayUntil(MostSeconds, [&] { return plant->IsDestroyed() != 0; }));
    Play(30);
    CHECK(played.IsAt("breaker", 225.0f, 170.0f));
    CHECK(played.IsAt("holder", 120.0f, 140.0f));
}

namespace
{
    /// <summary>Units told to destroy a unit or a building, for all but one to run out of ammunition.</summary>
    constexpr std::string_view Spent = R"({
  "format": 1,
  "kind": "match",
  "title": "Spent",
  "description": "A unit without ammunition.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "plant": { "type": "Processing Plant", "at": [230, 250] } },
  "units": {
    "idle": { "type": "Sedan", "at": [178, 110], "side": "team 2", "orders": { "do": "none" } },
    "spent": {
      "type": "Mad Cat W", "at": [160, 110], "side": "team 1", "equipment": { "Machine Gun": 2 },
      "orders": [
        { "do": "destroy unit", "target": "idle", "speed": "run" },
        { "do": "go to", "path": [[160, 125]], "speed": "run" }
      ]
    },
    "breaker": {
      "type": "Mad Cat W", "at": [205, 250], "side": "team 1", "equipment": { "Machine Gun": 2 },
      "orders": [
        { "do": "destroy structure", "target": "plant", "speed": "run" },
        { "do": "go to", "path": [[205, 235]], "speed": "run" }
      ]
    },
    "rock": { "type": "Mad Cat W", "at": [178, 210], "side": "team 2", "orders": { "do": "none" } },
    "picker": {
      "type": "Mad Cat W", "at": [160, 210], "side": "team 1",
      "orders": [
        { "do": "destroy unit", "target": "rock", "speed": "run" },
        { "do": "go to", "path": [[160, 225]], "speed": "run" }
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

/// <summary>
/// A unit that comes to its target, a unit or a building, with nothing left to fire goes on to its next order; one that can
/// still fire stays with it until it is destroyed, though its weapons reload between shots.
/// </summary>
TEST_CASE_ISOLATED("game: a map maker's unit without ammunition goes on from the one it was to destroy")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(Spent);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;

    for (const std::string_view name : {"spent", "breaker"})
    {
        for (MCAmmoTally& ammo : played.Unit(name)->AmmoTypeTotal)
        {
            ammo.CurAmount = 0;
        }
    }

    Play(45);
    CHECK(played.IsAt("spent", 160.0f, 125.0f));
    CHECK_EQ(played.Unit("idle")->IsDestroyed(), 0);
    CHECK(played.IsAt("breaker", 205.0f, 235.0f));
    CHECK_EQ(played.Building("plant")->IsDestroyed(), 0);

    constexpr int32_t MostSeconds = 180;
    const auto goesOn = [&]
    { return played.Unit("picker")->GetPilot()->Brain->StaticInteger(MCOrdersScriptOrder) != 1; };
    CHECK(PlayUntil(MostSeconds, goesOn));
    CHECK(played.Unit("rock")->IsDestroyed() != 0);
}

namespace
{
    /// <summary>A unit with two bays to go to, both lost while it is in them.</summary>
    constexpr std::string_view LostBays = R"({
  "format": 1,
  "kind": "match",
  "title": "Lost Bays",
  "description": "Repair bays lost while they mend.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "near bay": { "type": "Mech Repair Bay", "at": [100, 120], "side": "team 1" },
    "other bay": { "type": "Mech Repair Bay", "at": [150, 120], "side": "team 1" }
  },
  "units": {
    "cat": {
      "type": "Mad Cat W", "at": [100, 140], "side": "team 1", "repairs at": 90, "orders": { "do": "sentry", "speed": "run" }
    },
    "taker": { "type": "Bulldog", "at": [170, 270], "side": "team 2", "orders": { "do": "none" } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
}

/// <summary>
/// A unit whose bay the enemy takes, or destroys, while it is mended there powers up: it goes to another of its side's
/// with what was mended, or without one back to its order.
/// </summary>
TEST_CASE_ISOLATED("game: a map maker's unit whose repair bay is lost while it is mended powers up and goes on")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t MostSeconds = 120;
    constexpr uint8_t MendingStage = 3;
    constexpr int8_t ShutDown = 5;
    const PlayedMission played = GiveMap(LostBays);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    const std::shared_ptr<MCMover> cat = played.Unit("cat");
    TakeHalfArmor(*cat);
    const auto isMendedAt = [&](std::string_view bay)
    {
        const MCTacticalOrder& order = cat->GetPilot()->CurTacOrder;
        return order.Code == MCTacticalOrderCode::GetFixed && order.Stage == MendingStage &&
               LockObject(cat->RefitBuddy) == played.Building(bay);
    };

    const auto armor = [&cat]
    {
        float sum = 0.0f;

        for (int32_t location = 0; location < cat->NumArmorLocations(); location++)
        {
            sum += cat->Armor[location].CurArmor;
        }

        return sum;
    };

    const float hurt = armor();
    REQUIRE(PlayUntil(MostSeconds, [&] { return isMendedAt("near bay") && armor() > hurt; }));
    const float mended = armor();
    played.Building("near bay")->SetAlignment(played.Unit("taker")->GetAlignment());
    CHECK(PlayUntil(MostSeconds, [&] { return isMendedAt("other bay"); }));
    CHECK(armor() >= mended);

    Destroy(played.Building("other bay"));
    CHECK(PlayUntil(MostSeconds, [&] { return played.IsAt("cat", 100.0f, 140.0f); }));
    CHECK(static_cast<int8_t>(cat->Status) != ShutDown);
    CHECK(!IsWhole(*cat));
}

namespace
{
    /// <summary>
    /// A unit two objectives are about, which the editor puts in a group of its own: the mission numbers the groups after
    /// it without the gap that leaves.
    /// </summary>
    constexpr std::string_view Regrouped = R"({
  "format": 1,
  "kind": "match",
  "title": "Regrouped",
  "description": "A unit two objectives are about.",
  "time limit": 20,
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "mark": { "type": "Sedan", "at": [200, 230], "side": "team 2", "orders": { "do": "none" } },
    "guard": {
      "type": "Bulldog", "at": [200, 195], "side": "team 2",
      "orders": { "do": "escort", "target": "mark", "direction": "right", "speed": "run" }
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy units", "targets": ["mark"] }],
    "team 2": [{ "do": "guard units", "targets": ["mark"] }]
  }
}
)";
}

TEST_CASE_ISOLATED("game: a match map's unit goes after the one its order names, whatever the objectives are about")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(Regrouped);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    GamePaused = false;
    Play(40);
    CHECK(played.At("guard").Row > 215.0f);
}

namespace
{
    /// <summary>
    /// Units a new host takes over in the middle of their orders: of their own, of an event's, on the first yet, and one
    /// still to come in.
    /// </summary>
    constexpr std::string_view Rollover = R"({
  "format": 1,
  "kind": "match",
  "title": "Rollover",
  "description": "Units another game takes over.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "bay": { "type": "Mech Repair Bay", "at": [150, 150], "side": "team 1" },
    "plant": { "type": "Processing Plant", "at": [240, 150] }
  },
  "units": {
    "holder": {
      "type": "Bulldog", "at": [100, 110], "side": "team 1",
      "orders": [
        { "do": "go to", "path": [[115, 110]], "speed": "run" },
        { "do": "none", "until": { "seconds": 30 } },
        { "do": "go to", "path": [[100, 125]], "speed": "run" }
      ]
    },
    "sent": {
      "type": "Bulldog", "at": [100, 150], "side": "team 1", "repairs at": 10, "orders": { "do": "sentry" }
    },
    "missed": { "type": "Bulldog", "at": [145, 270], "side": "team 1", "orders": { "do": "sentry" } },
    "waiter": {
      "type": "Bulldog", "at": [160, 210], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "captured": "plant" } },
        { "do": "go to", "path": [[160, 225]], "speed": "run" }
      ]
    },
    "mended": {
      "type": "Mad Cat W", "at": [150, 180], "side": "team 1", "repairs at": 90,
      "orders": [
        { "do": "sentry", "until": { "damaged to": 90 } },
        { "do": "go to", "path": [[150, 195]], "speed": "run" }
      ]
    },
    "starter": {
      "type": "Bulldog", "at": [100, 230], "side": "team 1",
      "orders": [{ "do": "none", "until": { "seconds": 40 } }, { "do": "go to", "path": [[115, 230]], "speed": "run" }]
    },
    "late": {
      "type": "Bulldog", "at": [100, 190], "side": "team 1", "comes in at": "0:45",
      "orders": [{ "do": "none", "until": { "seconds": 15 } }, { "do": "go to", "path": [[115, 190]], "speed": "run" }]
    },
    "foe": { "type": "Bulldog", "at": [240, 260], "side": "team 2", "orders": { "do": "none" } }
  },
  "events": {
    "called": {
      "when": { "time": "0:05" },
      "do": [
        {
          "orders": [
            { "do": "go to", "path": [[115, 150]], "speed": "run" },
            { "do": "none", "until": { "seconds": 30 } },
            { "do": "go to", "path": [[100, 165]], "speed": "run" }
          ],
          "for": ["sent"]
        },
        { "orders": { "do": "go to", "path": [[145, 255]], "speed": "run" }, "for": ["missed"] }
      ]
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>Gives this game, a match's guest, the host's word of the mission's script: a message of that code and value.</summary>
    void HearFromHost(const MCMultiPlayer& game, int32_t code, int32_t value)
    {
        // The header, how many there are, a byte that isn't read, and each.
        constexpr size_t CountAt = 8;
        constexpr size_t ChunksAt = 10;
        MCWorldStateChunk chunk;
        chunk.BuildMissionScriptMessage(code, value);
        chunk.Pack();
        std::vector<uint8_t> message(ChunksAt);
        message[CountAt] = 1;
        const auto bytes = std::bit_cast<std::array<uint8_t, sizeof(chunk.Data)>>(chunk.Data);
        message.insert(message.end(), bytes.begin(), bytes.end());
        HandleAppWorldStateUpdate(game.ServerID, message);
    }

    /// <summary>
    /// Makes <paramref name="unit"/> the host's in this game, a guest, where it does nothing that the host doesn't say.
    /// </summary>
    /// <returns>Its number in the script of the units' orders.</returns>
    int32_t GiveToHost(MCMultiPlayer& game, const std::shared_ptr<MCMover>& unit)
    {
        // A guest's unit's control (MCMover::SetControl), until its game is the host.
        constexpr uint32_t NetworkControl = 3;
        constexpr uint32_t OwnControlData = 0xffffffff;
        game.AddToMoverRoster(unit);
        // The preview, its own host, ran their script as the mission began; in a guest's game it never ran.
        MCMechWarrior& pilot = *unit->GetPilot();
        const std::optional<int32_t> number = pilot.Brain->StaticInteger(MCOrdersScriptUnit);
        REQUIRE(number.has_value());
        pilot.SetBrain(pilot.Brain->Handle());
        pilot.Brain->SetStaticInteger(MCOrdersScriptUnit, *number);
        pilot.ClearMoveOrders();
        REQUIRE_EQ(unit->SetControl(NetworkControl, OwnControlData, -1), 0);
        return *number;
    }
}

/// <summary>
/// A game that becomes the host has the computer units go on with the orders they are on, the time each has had counted:
/// the host before told every game which one each began. A unit still to come in begins its orders as it comes, one that an
/// event gave orders the host left too soon to begin begins them, and one that waits for a capture knows of it.
/// </summary>
TEST_CASE_ISOLATED("game: a match's new host has its units go on with the orders they are on")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(Rollover);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    // A guest: another game's units, which do nothing here that the host doesn't say.
    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch("29040", "ANN", "ROLLOVER", 2);
    NumLanPlayers = 2;
    game->InMission = true;
    game->IsServer = false;
    std::map<std::string_view, int32_t> numbers;

    for (const std::string_view name : {"holder", "sent", "missed", "waiter", "mended", "starter", "late"})
    {
        numbers[name] = GiveToHost(*game, played.Unit(name));
    }

    // The value a unit's message has: its number, and its order's.
    const std::string script = Written(std::format("Warriors/{}Orders.abl", PlayedMap));
    constexpr std::string_view Factor = "UnitNumber * ";
    const size_t factor = script.find(Factor);
    REQUIRE(factor != std::string::npos);
    const int32_t orders = std::stoi(script.substr(factor + Factor.size()));
    const auto valueOf = [&](std::string_view name, int32_t order)
    {
        constexpr int32_t Least = -32000;
        return numbers.at(name) * orders + order + Least;
    };

    GamePaused = false;

    for (const std::string_view name : {"starter", "missed", "waiter", "mended"})
    {
        HearFromHost(*game, MCOrdersTold::Code, valueOf(name, 1));
    }

    Play(8);
    HearFromHost(*game, MCOrdersTold::Code, valueOf("holder", 2));
    // The next message is of the plant, which team 1 takes, then the event's own; its orders come after the unit's one and
    // the end of that list.
    constexpr int32_t PlantCode = MCOrdersTold::Code + 1;
    constexpr int32_t EventCode = PlantCode + 1;
    HearFromHost(*game, PlantCode, 1);
    HearFromHost(*game, EventCode, 1);
    HearFromHost(*game, MCOrdersTold::Code, valueOf("sent", 4));
    Play(15);

    // The host is gone, and this game is it. What it says from now on stays with it, to be looked at.
    game->SetServer(game->SessionManager->MyPlayer()->Id);
    REQUIRE(game->IsServer);
    game->WorldStateChunks.clear();
    constexpr float Never = 1.0e6f;
    game->NextWorldStateUpdateTime = Never;
    game->NextEarlyShotsTime = Never;
    const auto timesTold = [&](std::string_view name, int32_t order)
    {
        return std::ranges::count_if(game->WorldStateChunks,
                                     [&](uint32_t data)
                                     {
                                         MCWorldStateChunk chunk;
                                         chunk.Data = data;
                                         REQUIRE(chunk.Unpack());
                                         return chunk.Type == MCWorldStateChunk::MissionScriptMessage &&
                                                chunk.Param1 == MCOrdersTold::Code &&
                                                chunk.Param2 == valueOf(name, order);
                                     });
    };

    TakeHalfArmor(*played.Unit("mended"));
    Play(10);
    // It goes to be mended first, which undoes what ended its order: a host after this one has to know.
    const auto& mended = *played.Unit("mended")->GetPilot()->Brain;
    CHECK_EQ(mended.StaticInteger(MCOrdersScriptOrder).value_or(0), 2);
    CHECK_EQ(mended.StaticInteger("Stage").value_or(-1), 0);
    CHECK(timesTold("mended", 2) > 0);
    CHECK(played.IsAt("holder", 100.0f, 110.0f));
    CHECK(played.IsAt("sent", 100.0f, 150.0f));
    CHECK(played.IsAt("starter", 100.0f, 230.0f));

    Play(23);
    CHECK(played.IsAt("holder", 100.0f, 125.0f));
    CHECK(played.IsAt("sent", 100.0f, 165.0f));
    CHECK(played.IsAt("starter", 115.0f, 230.0f));
    CHECK(played.IsAt("late", 100.0f, 190.0f));
    CHECK(played.IsAt("missed", 145.0f, 255.0f));
    CHECK(played.IsAt("waiter", 160.0f, 225.0f));

    Play(24);
    CHECK(played.IsAt("late", 115.0f, 190.0f));

    // What each began since, told to the games left; nothing of those that went on.
    for (const auto& [name, order] : {std::pair("holder", 3), std::pair("sent", 5), std::pair("starter", 2),
                                      std::pair("late", 1), std::pair("late", 2)})
    {
        CHECK(timesTold(name, order) > 0);
    }

    CHECK_EQ(timesTold("holder", 2), 0);
    CHECK_EQ(timesTold("sent", 4), 0);
    NumLanPlayers = 1;
}

namespace
{
    /// <summary>A match without events, one of its units waiting for a capture.</summary>
    constexpr std::string_view Waiting = R"({
  "format": 1,
  "kind": "match",
  "title": "Waiting",
  "description": "A unit waits for a capture.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "plant": { "type": "Processing Plant", "at": [240, 150] } },
  "units": {
    "waiter": {
      "type": "Bulldog", "at": [160, 210], "side": "team 1",
      "orders": [
        { "do": "none", "until": { "captured": "plant" } },
        { "do": "go to", "path": [[160, 225]], "speed": "run" }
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

/// <summary>
/// A match without events tells every game too what was captured for its units' orders that wait for it: any of them may be
/// the next host.
/// </summary>
TEST_CASE_ISOLATED("game: a match without events tells its games what its units' orders wait to see captured")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = GiveMap(Waiting);
    REQUIRE(MCTestGame::StartPreview(PlayedMap));
    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch("29041", "ANN", "WAITING", 2);
    NumLanPlayers = 2;
    game->InMission = true;
    game->IsServer = false;
    GiveToHost(*game, played.Unit("waiter"));
    GamePaused = false;
    Play(1);
    CHECK_EQ(played.Building("plant")->IsCaptured(), 0);

    HearFromHost(*game, MCOrdersTold::Code + 1, 1);
    Play(1);
    CHECK(played.Building("plant")->IsCaptured() != 0);
    NumLanPlayers = 1;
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
