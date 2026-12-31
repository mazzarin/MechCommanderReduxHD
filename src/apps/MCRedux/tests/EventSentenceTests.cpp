// Port-only (Redux HD; the workspace's SPEC-mission-events.md): what a mission's events say in words
// (mission/MCEventSentence.h), each kind of condition and action, so and not so, in a match and in a solo mission.
#include "stdafx.h"
#include "MCTest.h"

#include "mission/MCEventSentence.h"
#include "mission/MCMissionSource.h"

#include <cstddef>
#include <format>
#include <string>
#include <string_view>

namespace
{
    constexpr std::string_view MatchHead = R"({
  "format": 1, "kind": "match", "title": "Words", "time limit": "20:00",
  "drop zones": { "team 1": [[10, 10], [16, 10], [22, 10]], "team 2": [[10, 90], [16, 90], [22, 90]] },
  "buildings": {
    "depot": { "type": "Processing Plant", "at": [50, 50] }, "Lab 2": { "type": "Processing Plant", "at": [60, 50] },
    "the old mill": { "type": "Processing Plant", "at": [70, 50] }, "gate": { "type": "Large Gate", "at": [80, 50] }
  },
  "units": {
    "guard 1": { "type": "Bulldog", "at": [50, 60], "side": "team 2" }, "scout": { "type": "Bulldog", "at": [52, 60], "side": "team 2" },
    "Wolf": { "type": "Bulldog", "at": [54, 60], "side": "team 2" }, "late": { "type": "Bulldog", "at": [56, 60], "side": "team 2", "comes in at": "never" },
    "sleeper": { "type": "Bulldog", "at": [58, 60], "side": "team 2", "comes in at": "asleep" }
  },
  "objectives": {
    "team 1": [{ "do": "capture buildings", "targets": ["depot"], "description": "Take the depot" }, { "do": "decided by events" }],
    "team 2": [{ "do": "destroy all enemies" }]
  },
  "events": { "tower": )";
    constexpr std::string_view SoloHead = R"({
  "format": 1, "kind": "solo", "title": "Words", "drop zones": [[10, 10]],
  "buildings": { "depot": { "type": "Processing Plant", "at": [50, 50] } },
  "objectives": [{ "do": "destroy all enemies", "description": "Destroy the enemy" }],
  "events": { "tower": )";
    constexpr std::string_view Tail = " } }";
    constexpr std::string_view AnAlarm = R"({ "alarm": "on" })";
    constexpr std::string_view AnyTime = R"({ "time": 0 })";

    MCMissionSource MissionOf(std::string_view head, std::string_view when, std::string_view act)
    {
        const MCMissionReading reading =
            MCReadMission(std::format(R"({}{{ "when": {}, "do": {} }}{})", head, when, act, Tail));
        REQUIRE_EQ(reading.Mission.Events.size(), 1U);
        return reading.Mission;
    }

    /// <summary>What the conditions <paramref name="when"/> say, a line each.</summary>
    std::string Asked(std::string_view head, std::string_view when)
    {
        const MCMissionSource mission = MissionOf(head, when, AnAlarm);
        std::string lines;

        for (const MCEventCondition& ask : mission.Events.front().When)
        {
            lines += MCEventSentence(ask, mission) + "\n";
        }

        return lines;
    }

    std::string Done(std::string_view head, std::string_view act)
    {
        const MCMissionSource mission = MissionOf(head, AnyTime, act);
        std::string lines;

        for (const MCEventAction& one : mission.Events.front().Do)
        {
            lines += MCEventSentence(one, mission) + "\n";
        }

        return lines;
    }
}

TEST_CASE("Event sentences: each condition of a match says what it asks")
{
    CHECK_EQ(Asked(MatchHead, R"([
        { "time": "0:00" }, { "time": "5:00" }, { "time left": "2:05" }, { "time left": "0:00" },
        { "captured": "depot", "by": "team 1" }, { "captured": "Lab 2" }, { "captured": "the old mill", "by": "third side" },
        { "destroyed": "depot" }, { "destroyed": ["depot", [12, 69]] },
        { "destroyed": ["depot", "Lab 2", "the old mill"], "at least": 1 }, { "destroyed": ["depot", "Lab 2", "the old mill"], "at least": 2 },
        { "damaged": "depot", "to": 50 } ])"),
             "The mission begins\n"
             "The mission has run for 5:00\n"
             "The time left is 2:05 or less\n"
             "The time left is 0:00\n"
             "The depot is captured by team 1\n"
             "Lab 2 is captured\n"
             "The old mill is captured by the third side\n"
             "The depot is destroyed\n"
             "The depot and the wall or bridge at [12, 69] are destroyed\n"
             "At least 1 of these is destroyed: the depot, Lab 2 and the old mill\n"
             "At least 2 of these are destroyed: the depot, Lab 2 and the old mill\n"
             "The depot is at least 50 % damaged\n");
    CHECK_EQ(Asked(MatchHead, R"([
        { "near": "depot", "who": "team 1" }, { "near": [230, 118], "within": 60, "who": "third side", "at least": "all" },
        { "near": "depot", "who": "team 2", "at least": 3 }, { "near": "depot", "who": "scout" },
        { "near": "depot", "who": ["scout", "guard 1"] }, { "near": "depot", "who": ["scout", "guard 1"], "at least": "all" },
        { "near": "depot", "who": ["scout", "guard 1", "Wolf"], "at least": 2 },
        { "units left": "team 2", "at most": 1 }, { "units left": "team 1" }, { "units left": ["scout"] },
        { "units left": ["scout", "guard 1", "Wolf", "late", "sleeper"], "at most": 2 }, { "fighting": "scout" },
        { "fighting": ["scout", "guard 1"] }, { "fighting": ["scout", "guard 1", "Wolf"], "at least": 2 },
        { "fighting": ["scout", "guard 1"], "at least": "all" }, { "not": { "fighting": ["scout", "guard 1"] } } ])"),
             "One of team 1's units is within 100 m of the depot\n"
             "All of the third side's units are within 60 m of the place at [230, 118]\n"
             "At least 3 of team 2's units are within 100 m of the depot\n"
             "The scout is within 100 m of the depot\n"
             "The scout or guard 1 is within 100 m of the depot\n"
             "The scout and guard 1 are within 100 m of the depot\n"
             "At least 2 of these units are within 100 m of the depot: the scout, guard 1 and Wolf\n"
             "Units of team 2 left: 1 or fewer\n"
             "Units of team 1 left: none\n"
             "The scout is no longer in play\n"
             "Left of the scout, guard 1, Wolf, the late and 1 more: 2 or fewer\n"
             "The scout is fighting\n"
             "The scout or guard 1 is fighting\n"
             "At least 2 of these units are fighting: the scout, guard 1 and Wolf\n"
             "The scout and guard 1 are fighting\n"
             "None of these units is fighting: the scout and guard 1\n");
    CHECK_EQ(Asked(MatchHead, R"([
        { "after": "fall" }, { "after": "fall", "seconds": 1 }, { "after": "fall", "seconds": 90 },
        { "objective": 1, "of": "team 1", "is": "done" }, { "objective": 2, "of": "team 1", "is": "failed" },
        { "objective": 4, "of": "team 2", "is": "done" }, { "chance": 25 },
        { "any of": [{ "time": "5:00" }, { "captured": "depot" }, { "any of": [{ "time": "6:00" }, { "after": "fall" }] }] } ])"),
             "\"fall\" has happened\n"
             "1 second has passed since \"fall\"\n"
             "90 seconds have passed since \"fall\"\n"
             "Objective 1 of team 1 (Take the depot) is done\n"
             "Objective 2 of team 1 (decided by events) has failed\n"
             "Objective 4 of team 2 is done\n"
             "25 % of the time\n"
             "Any of these: the mission has run for 5:00; the depot is captured; "
             "(any of these: the mission has run for 6:00; \"fall\" has happened)\n");
}

TEST_CASE("Event sentences: a condition turned round says what must not be so")
{
    CHECK_EQ(Asked(MatchHead, R"([
        { "not": { "time": "5:00" } }, { "not": { "time left": "2:00" } }, { "not": { "captured": "depot", "by": "team 1" } },
        { "not": { "destroyed": "depot" } }, { "not": { "destroyed": ["depot", "Lab 2"] } },
        { "not": { "destroyed": ["depot", "Lab 2", "gate"], "at least": 2 } }, { "not": { "damaged": "depot", "to": 50 } } ])"),
             "The mission hasn't run for 5:00\n"
             "The time left is more than 2:00\n"
             "The depot isn't captured by team 1\n"
             "The depot isn't destroyed\n"
             "Not all of these are destroyed: the depot and Lab 2\n"
             "Fewer than 2 of these are destroyed: the depot, Lab 2 and the gate\n"
             "The depot is less than 50 % damaged\n");
    CHECK_EQ(Asked(MatchHead, R"([
        { "not": { "near": "depot", "who": "team 1" } }, { "not": { "near": "depot", "who": "team 1", "at least": "all" } },
        { "not": { "near": "depot", "who": "team 1", "at least": 2 } }, { "not": { "near": "depot", "who": "scout" } },
        { "not": { "near": "depot", "who": ["scout", "Wolf"] } }, { "not": { "units left": "team 2", "at most": 1 } },
        { "not": { "units left": ["scout"] } }, { "not": { "after": "fall" } }, { "not": { "after": "fall", "seconds": 5 } },
        { "not": { "objective": 1, "of": "team 1", "is": "done" } }, { "not": { "objective": 1, "of": "team 1", "is": "failed" } },
        { "not": { "chance": 25 } }, { "not": { "any of": [{ "time": "5:00" }, { "captured": "depot" }] } },
        { "not": { "not": { "captured": "depot" } } } ])"),
             "None of team 1's units is within 100 m of the depot\n"
             "Not all of team 1's units are within 100 m of the depot\n"
             "Fewer than 2 of team 1's units are within 100 m of the depot\n"
             "The scout isn't within 100 m of the depot\n"
             "None of these units is within 100 m of the depot: the scout and Wolf\n"
             "Units of team 2 left: more than 1\n"
             "The scout is still in play\n"
             "\"fall\" hasn't happened\n"
             "5 seconds haven't passed since \"fall\"\n"
             "Objective 1 of team 1 (Take the depot) isn't done\n"
             "Objective 1 of team 1 (Take the depot) hasn't failed\n"
             "75 % of the time\n"
             "None of these: the mission has run for 5:00; the depot is captured\n"
             "The depot is captured\n");
}

TEST_CASE("Event sentences: each action of a match says what it does")
{
    CHECK_EQ(Done(MatchHead, R"([
        { "wait": "0:01" }, { "wait": "0:30" }, { "wait": "2:50" }, { "wake": ["sleeper", "guard 1"] }, { "bring in": "late" },
        { "say": "Hold the tower.", "to": "team 1" }, { "say": "The gate is open." },
        { "voice": "two minutes left", "to": "team 2" }, { "voice": "objective complete" }, { "alarm": "on" }, { "alarm": "off" } ])"),
             "Wait 1 second\n"
             "Wait 30 seconds\n"
             "Wait 2:50\n"
             "Wake the sleeper and guard 1\n"
             "Bring in the late\n"
             "Say to team 1: Hold the tower.\n"
             "Say to both teams: The gate is open.\n"
             "The computer's voice to team 2: Two minutes left\n"
             "The computer's voice to both teams: Objective complete\n"
             "Sound the alarm\n"
             "Stop the alarm\n");
    CHECK_EQ(Done(MatchHead, R"([
        { "destroy": ["depot", [102, 69]] }, { "damage": "depot", "to": 40 }, { "side": "depot", "is": "team 1" },
        { "side": "depot", "is": "team 2" }, { "side": ["depot", "gate"], "is": "third side" }, { "side": "depot", "is": "neutral" },
        { "capture": "depot", "is": "allowed" }, { "capture": "depot", "is": "refused" },
        { "gate": "gate", "is": "open" }, { "gate": "gate", "is": "closed" }, { "gate": "gate", "is": "free" },
        { "objective": 2, "of": "team 1", "is": "done" }, { "objective": 1, "of": "team 2", "is": "failed" },
        { "reveal": "depot", "within": 80, "to": "team 1" }, { "reveal": [120, 121] },
        { "marker": 1, "of": "team 1", "at": [180, 181] } ])"),
             "Destroy the depot and the wall or bridge at [102, 69]\n"
             "Make the depot 40 % damaged\n"
             "Give the depot to team 1\n"
             "Give the depot to team 2\n"
             "Give the depot and the gate to the third side\n"
             "Make the depot neutral\n"
             "Allow the capture of the depot\n"
             "Refuse the capture of the depot\n"
             "Keep the gate open\n"
             "Keep the gate closed\n"
             "Let the gate open and close by itself\n"
             "Mark objective 2 of team 1 (decided by events) as done\n"
             "Mark objective 1 of team 2 (destroy all enemies) as failed\n"
             "Show team 1 the map within 80 m of the depot\n"
             "Show both teams the map within 100 m of the place at [120, 121]\n"
             "Move the marker of objective 1 of team 1 (Take the depot) to [180, 181]\n");
}

TEST_CASE("Event sentences: a solo mission has its player, its enemy and its allies")
{
    CHECK_EQ(Asked(SoloHead, R"([
        { "captured": "depot", "by": "player" }, { "near": "depot", "who": "allied" }, { "near": "depot", "who": "player" },
        { "units left": "enemy", "at most": 3 }, { "objective": 1, "is": "done" } ])"),
             "The depot is captured by the player\n"
             "One of the allies' units is within 100 m of the depot\n"
             "One of the player's units is within 100 m of the depot\n"
             "Units of the enemy left: 3 or fewer\n"
             "Objective 1 (Destroy the enemy) is done\n");
    CHECK_EQ(Done(SoloHead, R"([
        { "say": "They come." }, { "voice": "artillery available" }, { "side": "depot", "is": "allied" }, { "side": "depot", "is": "enemy" },
        { "objective": 1, "is": "done" }, { "reveal": "depot" }, { "reveal": [5, 6, 12, -5], "to": "enemy" }, { "strike": [5, 6] }, { "strike": "depot", "with": "small artillery" } ])"),
             "Say: They come.\n"
             "The computer's voice: Artillery available\n"
             "Give the depot to the player and the allies\n"
             "Give the depot to the enemy\n"
             "Mark objective 1 (Destroy the enemy) as done\n"
             "Show the player the map within 100 m of the depot\n"
             "Show the enemy the map within 100 m of the place at [5, 6]\n"
             "Call a large artillery strike on the place at [5, 6]\n"
             "Call a small artillery strike on the depot\n");
}

TEST_CASE("Event sentences: an earthquake, and new orders for units")
{
    MCEventAction quake{.Act = MCEventAct::Earthquake, .Number = 40, .Within = 300};
    quake.Things = {{.Name = "depot"}};
    const MCMissionSource mission;
    CHECK_EQ(MCEventSentence(quake, mission), "Make an earthquake of 40 % within 300 m of the depot");

    MCEventAction orders{.Act = MCEventAct::Orders, .Units = {"guard 1"}};
    orders.Orders = {{.Do = MCUnitOrder::GoTo}, {.Do = MCUnitOrder::Ambush}, {.Do = MCUnitOrder::Attack}};
    CHECK_EQ(MCEventSentence(orders, mission), "Give guard 1 new orders: go to, ambush then attack");
}

TEST_CASE("Event sentences: a train is run at a speed, or stopped")
{
    const MCMissionSource mission;
    CHECK_EQ(MCEventSentence(MCEventAction{.Act = MCEventAct::TrainSpeed, .Number = 8, .Train = 2}, mission),
             "Run train 2 at 8 m/s");
    CHECK_EQ(MCEventSentence(MCEventAction{.Act = MCEventAct::TrainSpeed, .Train = 1}, mission), "Stop train 1");
}

TEST_CASE("Event sentences: a part with nothing chosen yet still reads")
{
    const MCMissionSource mission;

    for (size_t ask = 0; ask < MCEventWords::Asks.size(); ask++)
    {
        CHECK(!MCEventSentence(MCEventCondition{.Ask = static_cast<MCEventAsk>(ask)}, mission).empty());
    }

    for (size_t act = 0; act < MCEventWords::Acts.size(); act++)
    {
        CHECK(!MCEventSentence(MCEventAction{.Act = static_cast<MCEventAct>(act)}, mission).empty());
    }

    CHECK_EQ(MCEventSentence(MCEventAction{.Act = MCEventAct::Destroy}, mission), "Destroy no building");
    CHECK_EQ(MCEventSentence(MCEventCondition{.Ask = MCEventAsk::AnyOf}, mission), "Any of these: none");
}
