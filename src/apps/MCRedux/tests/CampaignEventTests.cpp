// Port-only (Redux HD; the workspace's SPEC-mission-events.md, "The check"): 1998's first mission beside the same one
// with its triggers made of the map editor's events: both change the same things, in the same order, within a second.
// Built as MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"
#include "EditorTestFiles.h"

#include "engine/MCByteFlag.h"
#include "mission/MCEventsScript.h"
#include "mission/MCMission.h"
#include "object/MCMechWarrior.h"
#include "object/MCTrainCar.h"
#include "sound/MCSoundSystem.h"
#include "terrain/MCTerrain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    using namespace MCEditorPlay;
    using namespace MCEditorTestFiles;

    /// <summary>1998's first mission: its place among the campaign's scenarios, from 1, and its file.</summary>
    constexpr int32_t FirstMission = 1;
    constexpr std::string_view FirstMissionFile = "mis0101.fit";

    /// <summary>
    /// Mission 1-1's buildings on their own cells, the unit an objective is about, and each trigger of 1998's script as an
    /// event. Left out, as no event says them: the shown names of two buildings, and the gas tower's animation.
    /// </summary>
    constexpr std::string_view InTheBeginning = R"text({
  "format": 1,
  "kind": "solo",
  "title": "In the Beginning",
  "drop zones": [[135, 146]],
  "buildings": {
    "gas tower": { "type": "Natural Gas Tower", "at": [190, 148] },
    "camp alpha": { "type": "Support Building", "at": [186, 145] },
    "garrison 1": { "type": "Command Station", "at": [241, 193] },
    "garrison 2": { "type": "Field Office", "at": [248, 196] },
    "garrison 3": { "type": "Field Storage", "at": [235, 193] },
    "camp beta": { "type": "Support Building", "at": [232, 109] },
    "rack store": { "type": "Container Stack", "at": [163, 77], "salvage": { "LRM Rack": 2 } },
    "bunker": { "type": "Resource Bunker (Full)", "at": [127, 214], "salvage": { "Laser": 2 } }
  },
  "units": {
    "uller": { "type": "Uller W", "at": [246, 114], "side": "enemy", "orders": { "do": "none" } },
    "car": { "type": "Armored Car", "at": [178, 160], "side": "enemy", "orders": { "do": "none" } }
  },
  "events": {
    "the clans' buildings": {
      "when": { "time": "0:00" },
      "do": {
        "side": [
          "gas tower", "camp alpha", "garrison 1", "garrison 2", "garrison 3", "camp beta", "rack store", "bunker"
        ],
        "is": "enemy"
      }
    },
    "the markers": {
      "when": { "time": "0:00" },
      "do": [{ "marker": 1, "at": [190, 148] }, { "marker": 2, "at": [235, 193] }, { "marker": 3, "at": [232, 109] }]
    },
    "the lookout point": {
      "when": { "near": [173, 142], "within": 25, "who": "player" },
      "do": { "reveal": [173, 142], "within": 200 }
    },
    "camp alpha falls": {
      "when": { "destroyed": ["gas tower", "camp alpha"] }, "do": { "objective": 1, "is": "done" }
    },
    "the garrisons fall": {
      "when": { "destroyed": ["garrison 1", "garrison 2", "garrison 3"] }, "do": { "objective": 2, "is": "done" }
    },
    "camp beta falls": {
      "when": [{ "destroyed": "camp beta" }, { "units left": ["uller"], "at most": 0 }],
      "do": { "objective": 3, "is": "done" }
    }
  },
  "objectives": [
    { "do": "decided by events", "description": "Destroy Camp Alpha HQ and the gas tower" },
    { "do": "decided by events", "description": "Destroy all three garrison buildings" },
    { "do": "decided by events", "description": "Destroy Camp Beta HQ and its guard" }
  ]
}
)text";

    /// <summary>What 1998's own mission starts with, and what it changes and when (in seconds), by the steps below.</summary>
    constexpr std::string_view AtTheStart = "bunker's side: -1\n"
                                            "camp alpha's side: -1\n"
                                            "camp beta's side: -1\n"
                                            "garrison 1's side: -1\n"
                                            "garrison 2's side: -1\n"
                                            "garrison 3's side: -1\n"
                                            "gas tower's side: -1\n"
                                            "lookout seen: 0\n"
                                            "marker 1: 190, 148\n"
                                            "marker 2: 235, 193\n"
                                            "marker 3: 232, 109\n"
                                            "objectives: ...\n"
                                            "rack store's side: -1\n"
                                            "result: 0\n";

    struct Change
    {
        float At;
        std::string_view What;
    };

    constexpr std::array Changes = {Change{4.1f, "lookout seen: 1"}, Change{6.1f, "objectives: W.."},
                                    Change{9.1f, "objectives: WW."}, Change{11.1f, "objectives: WWW"},
                                    Change{13.1f, "result: 5"}};

    MCVector3D MiddleOf(MCMapCell cell)
    {
        constexpr float Middle = 0.5f;
        const float half = WorldUnitsMapSide / 2.0f;
        return {(static_cast<float>(cell.Col) + Middle) * CellSize - half,
                half - (static_cast<float>(cell.Row) + Middle) * CellSize, 0.0f};
    }

    std::string CellText(const MCVector3D& at)
    {
        const float half = WorldUnitsMapSide / 2.0f;
        return std::format("{}, {}", static_cast<int32_t>((at.X + half) / CellSize),
                           static_cast<int32_t>((half - at.Y) / CellSize));
    }

    float Apart(const MCVector3D& from, const MCVector3D& to)
    {
        return std::hypot(from.X - to.X, from.Y - to.Y);
    }

    /// <summary>Mission 1-1 in play, 1998's own or the rebuilt one: their things found by where they stand.</summary>
    class PlayedCampaign
    {
    public:
        PlayedCampaign()
        {
            const MCMissionReading reading = MCReadMission(InTheBeginning);
            REQUIRE_EQ(LinesOf(reading.Mistakes), "");
            REQUIRE(MCTestGame::StartMission(FirstMission));
            GamePaused = false;

            for (const MCMissionBuilding& building : reading.Mission.Buildings)
            {
                _Buildings[building.Name] = BuildingAt(MiddleOf(building.At));
            }

            const MCVector3D uller = MiddleOf(reading.Mission.FindUnit("uller")->get().At);

            for (int32_t part = MCMover::FirstPartId; part < MCMover::EndPartId; part++)
            {
                const std::shared_ptr<MCMover> unit = GetMoverFromPartId(part);

                if (unit == nullptr || unit->IsMarine())
                {
                    continue;
                }

                // Only what the mission's script does counts: no unit moves or fires of itself.
                if (const std::shared_ptr<MCMechWarrior> pilot = unit->GetPilot(); pilot != nullptr)
                {
                    pilot->Brain = nullptr;
                }

                if (Apart(unit->Position, uller) <= CellSize)
                {
                    _Uller = unit;
                }
                else if (unit->GetAlignment() != ClansSide && _Lead == nullptr)
                {
                    _Lead = unit;
                }
            }

            REQUIRE(_Lead != nullptr);
            REQUIRE(_Uller != nullptr);
            _Start = ActualTime;
            _Now = State();

            for (const auto& [what, value] : _Now)
            {
                Before += std::format("{}: {}\n", what, value);
            }
        }

        /// <summary>
        /// Plays until <paramref name="seconds"/> after the start, noting each change, or until the mission has its result,
        /// where its clock stops.
        /// </summary>
        void Until(float seconds)
        {
            while (ActualTime - _Start < seconds && Scenario()->ScenarioBrain->ReturnValue() == 0)
            {
                MCTestGame::RunFrame(1.0f / static_cast<float>(FramesPerSecond));
                std::map<std::string, std::string> now = State();

                for (const auto& [what, value] : now)
                {
                    if (_Now[what] != value)
                    {
                        Seen.emplace_back(ActualTime - _Start, std::format("{}: {}", what, value));
                    }
                }

                _Now = std::move(now);
            }
        }

        void DestroyBuilding(const std::string& name) { Destroy(_Buildings.at(name)); }
        void DestroyUller() { Destroy(_Uller); }

        /// <summary>Puts the player's first unit so many meters west of the lookout point.</summary>
        void StandWestOfLookout(float meters)
        {
            MCVector3D place = MiddleOf(Lookout);
            place.X -= meters / MetersPerWorldUnit;
            _Lead->SetPosition(place);
        }

        std::string Before;
        std::vector<std::pair<float, std::string>> Seen;

    private:
        static constexpr int32_t ClansSide = -1;
        static constexpr MCMapCell Lookout{.Col = 173, .Row = 142};

        static std::shared_ptr<MCGameObject> BuildingAt(const MCVector3D& at)
        {
            std::shared_ptr<MCGameObject> nearest;
            float best = CellSize * 1.5f;

            for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
            {
                for (const std::shared_ptr<MCBaseObject> object : *list)
                {
                    if (object->ObjectClass != MCObjectClass::Building &&
                        object->ObjectClass != MCObjectClass::TreeBuilding)
                    {
                        continue;
                    }

                    const auto building = std::static_pointer_cast<MCGameObject>(object);

                    if (const float apart = Apart(building->PlacedPosition(), at); apart < best)
                    {
                        best = apart;
                        nearest = building;
                    }
                }
            }

            REQUIRE(nearest != nullptr);
            return nearest;
        }

        std::map<std::string, std::string> State() const
        {
            std::map<std::string, std::string> state = {
                {"objectives", Stand()},
                {"result", std::to_string(static_cast<int32_t>(Scenario()->ScenarioBrain->ReturnValue()))}};

            for (const auto& [name, building] : _Buildings)
            {
                state[name + "'s side"] = std::to_string(building->GetAlignment());
            }

            for (int32_t i = 0; i < Scenario()->Objectives.Count(); i++)
            {
                const auto& marker = Scenario()->Objectives[i].Position;
                state[std::format("marker {}", i + 1)] = CellText({marker[0], marker[1], 0.0f});
            }

            // A tile the reveal shows and the unit beside it doesn't see of itself.
            constexpr int32_t PlayersSight = 1;
            constexpr MCMapCell Shown{.Col = 173, .Row = 122};
            const MCByteFlag* seen = Terrain()->SideVisibleBits(PlayersSight);
            REQUIRE(seen != nullptr);
            state["lookout seen"] = std::to_string(static_cast<int32_t>(seen->GetFlag(
                static_cast<uint32_t>(Shown.Row / CellsPerTile), static_cast<uint32_t>(Shown.Col / CellsPerTile))));
            return state;
        }

        static constexpr int32_t CellsPerTile = 3;

        std::map<std::string, std::shared_ptr<MCGameObject>> _Buildings;
        std::shared_ptr<MCMover> _Lead;
        std::shared_ptr<MCMover> _Uller;
        std::map<std::string, std::string> _Now;
        float _Start = 0.0f;
    };

    /// <summary>The same steps in both missions, and the same changes from them.</summary>
    void PlaysAsIn1998()
    {
        constexpr float FarOff = 40.0f;
        constexpr float InSight = 15.0f;
        constexpr float MostApart = 1.0f;
        PlayedCampaign played;
        CHECK_EQ(played.Before, AtTheStart);

        // Not near enough to the lookout point, then near enough.
        played.Until(2.0f);
        played.StandWestOfLookout(FarOff);
        played.Until(4.0f);
        played.StandWestOfLookout(InSight);
        played.Until(5.0f);
        played.DestroyBuilding("gas tower");
        played.Until(6.0f);
        played.DestroyBuilding("camp alpha");
        played.Until(7.0f);
        played.DestroyBuilding("garrison 1");
        played.Until(8.0f);
        played.DestroyBuilding("garrison 2");
        played.Until(9.0f);
        played.DestroyBuilding("garrison 3");
        played.Until(10.0f);
        played.DestroyBuilding("camp beta");
        played.Until(11.0f);
        played.DestroyUller();
        played.Until(14.0f);
        std::string seen;
        std::string expected;

        for (const auto& [at, what] : played.Seen)
        {
            seen += what + "\n";
        }

        for (const Change& change : Changes)
        {
            expected += std::format("{}\n", change.What);
        }

        REQUIRE_EQ(seen, expected);

        for (size_t i = 0; i < Changes.size(); i++)
        {
            CHECK(std::fabs(played.Seen[i].first - Changes[i].At) <= MostApart);
        }
    }

    /// <summary>
    /// The mission <paramref name="fit"/> with a Commando of the player's at its drop zone: a campaign's mission has the
    /// player's units in its file, where a single-player map's come from the force the player buys.
    /// </summary>
    std::string WithPlayersUnit(std::string fit)
    {
        constexpr std::string_view Counts[] = {"ul NumWarriors = ", "ul NumParts = "};
        std::array<int32_t, 2> added{};

        for (size_t i = 0; i < added.size(); i++)
        {
            const size_t found = fit.find(Counts[i]);
            REQUIRE(found != std::string::npos);
            const size_t at = found + Counts[i].size();
            size_t digits = 0;
            added[i] = std::stoi(fit.substr(at), &digits) + 1;
            fit.replace(at, digits, std::to_string(added[i]));
        }

        fit = With(
            fit, "[Parts]",
            std::format("[Warrior{}]\r\nst Profile = \"PMW00072\"\r\nst Brain = \"pbrain\"\r\n\r\n[Parts]", added[0]));
        return With(fit, "[Commander1Group:0]",
                    std::format("[Part{0}]\r\nul ObjectNumber = 44\r\nul ControlType = 2\r\nb PlayerPart = True\r\n"
                                "ul ControlDataType = 1\r\nc MyIcon = 0\r\nc TeamID = 0\r\nc CommanderID = 0\r\n"
                                "st ObjectProfile = \"PM100100\"\r\nul Pilot = {1}\r\nf PositionX = -1900\r\n"
                                "f PositionY = 1410\r\nf PositionZ = -1.0\r\nf Rotation = 45\r\nul Gesture = 2\r\n"
                                "f Velocity = 0.0\r\nl Active = 1\r\nl Exists = 1\r\n\r\n"
                                "[Commander0Group:0]\r\nl[12] Mates = {0}, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\r\n\r\n"
                                "[Commander1Group:0]",
                                added[1], added[0]));
    }
}

namespace
{
    /// <summary>
    /// Two plants, one for the allies to take and one for the player, each with an event for either; and an enemy's two
    /// trucks, which only orders wait to see captured: an ally's own, and those an event gives another.
    /// </summary>
    constexpr std::string_view Captors = R"text({
  "format": 1,
  "kind": "solo",
  "title": "Captors",
  "drop zones": [[135, 146]],
  "buildings": {
    "mill": { "type": "Processing Plant", "at": [160, 200] },
    "depot": { "type": "Processing Plant", "at": [160, 240] }
  },
  "units": {
    "friend": { "type": "Bulldog", "at": [150, 200], "side": "allied", "orders": { "do": "none" } },
    "waiter": {
      "type": "Bulldog", "at": [100, 200], "side": "allied",
      "orders": [
        { "do": "none", "until": { "captured": "truck" } },
        { "do": "go to", "path": [[115, 200]], "speed": "run" }
      ]
    },
    "told": { "type": "Bulldog", "at": [100, 230], "side": "allied", "orders": { "do": "none" } },
    "truck": { "type": "Sedan", "at": [160, 270], "side": "enemy", "orders": { "do": "none" } },
    "second truck": { "type": "Sedan", "at": [180, 270], "side": "enemy", "orders": { "do": "none" } },
    "foe": { "type": "Sedan", "at": [250, 100], "side": "enemy", "orders": { "do": "none" } }
  },
  "events": {
    "mill, player": { "when": { "captured": "mill", "by": "player" }, "do": { "alarm": "on" } },
    "mill, allies": { "when": { "captured": "mill", "by": "allied" }, "do": { "alarm": "on" } },
    "depot, player": { "when": { "captured": "depot", "by": "player" }, "do": { "alarm": "on" } },
    "depot, allies": { "when": { "captured": "depot", "by": "allied" }, "do": { "alarm": "on" } },
    "wait": {
      "when": { "time": "0:01" },
      "do": {
        "orders": [
          { "do": "none", "until": { "captured": "second truck" } },
          { "do": "go to", "path": [[115, 230]], "speed": "run" }
        ],
        "for": ["told"]
      }
    }
  },
  "objectives": [{ "do": "destroy all enemies" }]
}
)text";
    constexpr size_t CaptorsEvents = 4;

    /// <summary>How many times each of the mission's events has happened, in its order.</summary>
    std::string Happened()
    {
        std::string times;

        for (size_t place = 0; place < CaptorsEvents; place++)
        {
            const std::optional<int32_t> count =
                Scenario()->ScenarioBrain->StaticInteger(MCEventsScript::VariableOf(place, MCEventCount::Times));
            REQUIRE(count.has_value());
            times += std::to_string(*count);
        }

        return times;
    }
}

/// <summary>
/// The player and the allies are of one side in a solo mission: an event about the captures of one isn't about the other's.
/// </summary>
TEST_CASE_ISOLATED("Map editor: a solo mission's events tell the player's captures from the allies'")
{
    if (!MCEditorTestGame::HasEditor() || !MCTestGame::Available())
    {
        return;
    }

    PlayedMission played = GiveMap(Captors);
    const MCScratchFolder campaign("mc_editor", "captors");
    WriteBytes(campaign.Path() / "Missions" / FirstMissionFile,
               WithPlayersUnit(Written(std::format("{}.FIT", PlayedMap))));
    const GivenFiles asFirstMission(campaign.Path());
    REQUIRE(MCTestGame::StartMission(FirstMission));
    GamePaused = false;
    Play(1);

    // The player's one unit stands by the plant it takes.
    constexpr std::string_view Players = "player's";

    for (int32_t number = MCMover::FirstPartId; number < MCMover::EndPartId; number++)
    {
        if (const std::shared_ptr<MCMover> unit = GetMoverFromPartId(number);
            unit != nullptr && unit->GetCommanderId() == 0 && !unit->IsMarine())
        {
            played.Parts.emplace(Players, number);
        }
    }

    MCVector3D besideDepot = MiddleOf({.Col = 150, .Row = 240});
    played.Unit(Players)->SetPosition(besideDepot);
    CHECK_EQ(Happened(), "0000");
    Capture(played, "friend", "mill");
    Play(10);
    CHECK_EQ(Happened(), "0100");
    Capture(played, Players, "depot");
    Play(15);
    CHECK_EQ(Happened(), "0110");

    // A vehicle is captured too, and the orders that wait for it go on.
    CHECK(played.IsAt("waiter", 100.0f, 200.0f));
    CHECK(played.IsAt("told", 100.0f, 230.0f));

    for (const std::string_view truck : {"truck", "second truck"})
    {
        CHECK_EQ(played.Unit(truck)->IsCaptured(), 0);
        Capture(played, Players, truck);
        Play(25);
        CHECK(played.Unit(truck)->IsCaptured() != 0);
    }

    CHECK(played.IsAt("waiter", 115.0f, 200.0f));
    CHECK(played.IsAt("told", 115.0f, 230.0f));
}

/// <summary>
/// EDITOR.md's lines for an objective that a mission's own part decides (Your Part of the Script of a Mission) win the
/// mission. The status alone leaves it without an end.
/// </summary>
TEST_CASE_ISOLATED("Map editor: a solo mission's own part decides an objective as the guide says")
{
    if (!MCEditorTestGame::HasEditor() || !MCTestGame::Available())
    {
        return;
    }

    static constexpr std::string_view Decided = R"({
  "format": 1,
  "kind": "solo",
  "title": "Decided",
  "drop zones": [[170, 290]],
  "units": { "enemy": { "type": "Bulldog", "at": [140, 110], "side": "enemy" } },
  "objectives": [{ "do": "decided by events", "own script": true }]
}
)";
    static constexpr std::string_view Lines = R"(function OwnPass;

    code

        if ((gametime > 5.0) AND (checkObjectiveStatus(0) == INCOMPLETE)) then
            setObjectiveStatus(0, SUCCESS);
            Objective_0_Decided = TRUE;
            VictoryLevel = VictoryLevel + 1;
        endif;

endfunction;
)";
    constexpr int32_t DecidedSeconds = 15;
    // A result past it is a victory (ScenarioResult).
    constexpr uint32_t QuitResult = 3;

    const PlayedMission played = GiveMap(Decided, 2, {{std::format("{}_OWN.abi", PlayedMap), std::string(Lines)}});
    const MCScratchFolder campaign("mc_editor", "decided");
    WriteBytes(campaign.Path() / "Missions" / FirstMissionFile,
               WithPlayersUnit(Written(std::format("{}.FIT", PlayedMap))));
    const GivenFiles asFirstMission(campaign.Path());
    REQUIRE(MCTestGame::StartMission(FirstMission));
    GamePaused = false;
    Play(1);
    CHECK_EQ(Stand(), ".");
    CHECK_EQ(ScenarioResult, 0u);
    Play(DecidedSeconds);
    CHECK_EQ(Stand(), "W");
    CHECK(ScenarioResult > QuitResult);
}

/// <summary>
/// A bay that an event closes mends nobody: a unit goes to the other one. And an objective that waits for the one above it is
/// won without its voice and music where its event says so.
/// </summary>
TEST_CASE_ISOLATED("Map editor: a solo mission's events close a repair bay, and win an objective without a word")
{
    if (!MCEditorTestGame::HasEditor() || !MCTestGame::Available())
    {
        return;
    }

    static constexpr std::string_view Bays = R"({
  "format": 1,
  "kind": "solo",
  "title": "Bays",
  "drop zones": [[170, 290]],
  "buildings": {
    "near bay": { "type": "Mech Repair Bay", "at": [160, 120], "side": "enemy" },
    "other bay": { "type": "Mech Repair Bay", "at": [160, 180], "side": "enemy" }
  },
  "units": {
    "cat": { "type": "Mad Cat W", "at": [160, 130], "side": "enemy", "repairs at": 90, "orders": { "do": "sentry" } }
  },
  "events": {
    "closes": { "when": { "time": "0:01" }, "do": { "close repair bay": "near bay" } },
    "quietly": { "when": { "time": "0:02" }, "do": { "objective": 2, "is": "done", "silent": true } }
  },
  "objectives": [
    { "do": "destroy all enemies" },
    { "do": "decided by events", "complete previous": true }
  ]
}
)";
    const PlayedMission played = GiveMap(Bays);
    const std::string script = Written(std::format("{}.ABL", PlayedMap));
    const size_t waiting = script.find("function GiveWaitingObjectives");
    REQUIRE(waiting != std::string::npos);
    CHECK(!script.substr(waiting, script.find("endfunction;", waiting) - waiting).contains("playBetty"));
    const MCScratchFolder campaign("mc_editor", "bays");
    WriteBytes(campaign.Path() / "Missions" / FirstMissionFile,
               WithPlayersUnit(Written(std::format("{}.FIT", PlayedMap))));
    const GivenFiles asFirstMission(campaign.Path());
    REQUIRE(MCTestGame::StartMission(FirstMission));
    GamePaused = false;
    Play(3);
    MCMover& cat = *played.Unit("cat");
    TakeHalfArmor(cat);
    constexpr int32_t MostSeconds = 180;
    constexpr float ByBay = 15.0f;
    float nearest = 1000.0f;

    for (int32_t second = 0; second < MostSeconds && !IsWhole(cat); second++)
    {
        Play(1);
        const Place place = played.At("cat");
        nearest = std::min(nearest, std::hypot(place.Col - 160.0f, place.Row - 180.0f));
    }

    CHECK(IsWhole(cat));
    CHECK(nearest < ByBay);
}

/// <summary>
/// An objective that waits for the one above it can be won in several ways: its voice is that of the event that won it, not of
/// the first that could.
/// </summary>
TEST_CASE_ISOLATED("Map editor: a solo mission's objective that waited has the voice of the event that won it")
{
    if (!MCEditorTestGame::HasEditor() || !MCTestGame::Available())
    {
        return;
    }

    static constexpr std::string_view Ways = R"({
  "format": 1,
  "kind": "solo",
  "title": "Ways",
  "drop zones": [[170, 290]],
  "units": {
    "foe": { "type": "Sedan", "at": [250, 100], "side": "enemy", "orders": { "do": "none" } }
  },
  "events": {
    "without a word": { "when": { "time": "9:00" }, "do": { "objective": 2, "is": "done", "silent": true } },
    "with its own": { "when": { "time": "0:20" }, "do": { "objective": 2, "is": "done", "spoken": 22 } },
    "the usual one": { "when": { "time": "0:21" }, "do": { "objective": 2, "is": "done" } },
    "the first": { "when": { "time": "0:24" }, "do": { "objective": 1, "is": "done" } }
  },
  "objectives": [
    { "do": "decided by events" },
    { "do": "decided by events", "complete previous": true },
    { "do": "destroy all enemies" }
  ]
}
)";
    const PlayedMission played = GiveMap(Ways);
    const MCScratchFolder campaign("mc_editor", "ways");
    WriteBytes(campaign.Path() / "Missions" / FirstMissionFile,
               WithPlayersUnit(Written(std::format("{}.FIT", PlayedMap))));
    const GivenFiles asFirstMission(campaign.Path());
    REQUIRE(MCTestGame::StartMission(FirstMission));
    GamePaused = false;
    std::string heard;
    REQUIRE(SoundSystem() != nullptr);
    SoundSystem()->OnAsked = [&heard](const MCAskedSound& sound)
    { heard += sound.Kind == MCAskedSound::MCKind::Betty ? std::format("{} ", sound.Id) : std::string(); };
    constexpr float BothWon = 23.0f;
    constexpr float FirstWon = 26.0f;
    REQUIRE(ScenarioTime < BothWon);

    while (ScenarioTime < BothWon)
    {
        Play(1);
    }

    CHECK_EQ(heard, "");
    CHECK_EQ(Stand(), "...");

    while (ScenarioTime < FirstWon)
    {
        Play(1);
    }

    SoundSystem()->OnAsked = nullptr;
    CHECK_EQ(heard, "4 22 ");
    CHECK_EQ(Stand(), "WW.");
}

/// <summary>
/// Where a unit is, an event can ask in any state, asleep too, or only of those that are awake. And a gate in ruins stands
/// open.
/// </summary>
TEST_CASE_ISOLATED(
    "Map editor: a solo mission's events know where a unit is that sleeps, and that a gate in ruins is open")
{
    if (!MCEditorTestGame::HasEditor() || !MCTestGame::Available())
    {
        return;
    }

    static constexpr std::string_view States = R"({
  "format": 1,
  "kind": "solo",
  "title": "States",
  "drop zones": [[170, 290]],
  "buildings": { "gate": { "type": "Gate", "at": [150, 240] } },
  "units": {
    "sleeper": { "type": "Bulldog", "at": [140, 110], "side": "enemy", "comes in at": "asleep" },
    "foe": { "type": "Sedan", "at": [250, 100], "side": "enemy", "orders": { "do": "none" } }
  },
  "events": {
    "anyone there": {
      "when": { "near": [140, 112], "within": 60, "who": ["sleeper"], "any state": true },
      "do": { "objective": 1, "is": "done" }
    },
    "awake there": {
      "when": { "near": [140, 112], "within": 60, "who": ["sleeper"] },
      "do": { "objective": 2, "is": "done" }
    },
    "one of them there": {
      "when": { "near": [140, 112], "within": 60, "who": "enemy", "any state": true },
      "do": { "objective": 2, "is": "failed" }
    },
    "open": { "when": { "gate": "gate", "is": "open" }, "do": { "objective": 3, "is": "done" } },
    "breaks": { "when": { "time": "0:05" }, "do": { "destroy": "gate" } }
  },
  "objectives": [
    { "do": "decided by events" },
    { "do": "decided by events" },
    { "do": "decided by events" },
    { "do": "destroy all enemies" }
  ]
}
)";
    const PlayedMission played = GiveMap(States);
    const MCScratchFolder campaign("mc_editor", "states");
    WriteBytes(campaign.Path() / "Missions" / FirstMissionFile,
               WithPlayersUnit(Written(std::format("{}.FIT", PlayedMap))));
    const GivenFiles asFirstMission(campaign.Path());
    REQUIRE(MCTestGame::StartMission(FirstMission));
    GamePaused = false;
    Play(2);
    CHECK_EQ(Stand(), "W...");
    Play(6);
    CHECK_EQ(Stand(), "W.W.");
}

/// <summary>An event runs the train it names, no other, and another stops it.</summary>
TEST_CASE_ISOLATED("Map editor: a solo mission's events run a train and stop it")
{
    if (!MCEditorTestGame::HasEditor() || !MCTestGame::Available())
    {
        return;
    }

    static constexpr std::string_view Trains = R"({
  "format": 1,
  "kind": "solo",
  "title": "Trains",
  "drop zones": [[170, 290]],
  "units": { "enemy": { "type": "Bulldog", "at": [140, 110], "side": "enemy", "orders": { "do": "none" } } },
  "train cars": [
    { "file": "engine", "x": 1280, "y": 1280, "rotation": 45 },
    { "file": "engine", "train": 2, "x": 0, "y": 0, "rotation": 45 },
    { "file": "trainone", "train": 2, "x": 0, "y": 0, "rotation": 45 }
  ],
  "events": {
    "leaves": { "when": { "time": "0:03" }, "do": { "train speed": 8, "train": 2 } },
    "arrives": { "when": { "time": "0:15" }, "do": { "train speed": 0, "train": 2 } }
  },
  "objectives": [{ "do": "destroy all enemies" }]
}
)";
    constexpr float Speed = 8.0f;
    const PlayedMission played = GiveMap(Trains);
    const std::string script = Written(std::format("{}.ABL", PlayedMap));
    CHECK(script.contains("setTrainSpeed(512100, 8.0);"));
    CHECK(script.contains("setTrainSpeed(512100, 0.0);"));
    const MCScratchFolder campaign("mc_editor", "trains");
    WriteBytes(campaign.Path() / "Missions" / FirstMissionFile,
               WithPlayersUnit(Written(std::format("{}.FIT", PlayedMap))));
    const GivenFiles asFirstMission(campaign.Path());
    REQUIRE(MCTestGame::StartMission(FirstMission));
    GamePaused = false;

    const auto engineOf = [](int32_t train)
    {
        const std::shared_ptr<MCBaseObject> car = ObjectList()->FindObjectFromPart(MCTrainPartId(train, 0));
        REQUIRE(car != nullptr);
        REQUIRE(car->ObjectClass == MCObjectClass::TrainCar);
        return std::static_pointer_cast<MCTrainCar>(car);
    };

    const auto metersFrom = [](const MCTrainCar& car, const MCVector3D& start)
    { return std::hypot(car.Position.X - start.X, car.Position.Y - start.Y) / WorldUnitsPerMeter; };
    const std::shared_ptr<MCTrainCar> still = engineOf(0);
    const std::shared_ptr<MCTrainCar> train = engineOf(1);
    const MCVector3D stillStart = still->Position;
    const MCVector3D start = train->Position;
    Play(12);
    CHECK_EQ(train->Speed, Speed);
    // Some of the seconds it had, in meters.
    CHECK(metersFrom(*train, start) > 4 * Speed);
    CHECK(metersFrom(*train, start) < 12 * Speed);
    CHECK_EQ(metersFrom(*still, stillStart), 0.0f);
    Play(18);
    CHECK_EQ(train->Speed, 0.0f);
    const MCVector3D stopped = train->Position;
    Play(3);
    CHECK_EQ(metersFrom(*train, stopped), 0.0f);
}

/// <summary>What the events are held to: 1998's own script.</summary>
TEST_CASE_ISOLATED("Map editor: 1998's first mission changes what it did, when it did")
{
    if (MCTestGame::Available())
    {
        PlaysAsIn1998();
    }
}

/// <summary>The first mission's triggers as events change the same things, in the same order, within a second.</summary>
TEST_CASE_ISOLATED("Map editor: the first mission's triggers as events do as 1998's script")
{
    if (!MCEditorTestGame::HasEditor() || !MCTestGame::Available())
    {
        return;
    }

    const PlayedMission rebuilt = GiveMap(InTheBeginning);
    const MCScratchFolder campaign("mc_editor", "campaign");
    WriteBytes(campaign.Path() / "Missions" / FirstMissionFile,
               WithPlayersUnit(Written(std::format("{}.FIT", PlayedMap))));
    const GivenFiles asFirstMission(campaign.Path());
    PlaysAsIn1998();
}
#endif
