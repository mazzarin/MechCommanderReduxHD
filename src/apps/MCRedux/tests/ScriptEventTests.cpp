// Port-only (Redux HD; the workspace's SPEC-mission-events.md): what a map maker's own part of a script does by hand, made
// into the mission's events (MCEditor/ScriptTree.h, ScriptRules.h, ScriptTranslator.h). Built as MissionFileTests.cpp is.
#ifndef _WIN32

#include "../../MCEditor/stdafx.h"
#include "MCTest.h"

#include "../../MCEditor/GameFiles.h"
#include "../../MCEditor/MissionScriptText.h"
#include "../../MCEditor/ScriptTranslator.h"

#include "mission/MCEventSentence.h"
#include "mission/MCMissionSource.h"

#include <algorithm>
#include <cstdint>
#include <expected>
#include <format>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    // What the scripts below are about: buildings from the game's first number for one, and units from theirs.
    constexpr int32_t FirstBuilding = 0x1000;
    constexpr int32_t FirstUnit = 512;
    constexpr int32_t Sleeper = 900;

    /// <summary>A mission with two objectives, whose buildings all are there, but for number 5000.</summary>
    ScriptWorld World()
    {
        constexpr int32_t Gone = 5000;
        ScriptWorld world{.constant = [](const std::string& name) -> std::optional<double>
                          {
                              static const std::map<std::string, double> Known = {
                                  {"clan", -1.0},          {"neutral", 0.0},       {"inner_sphere", 1.0},
                                  {"success", 1.0},        {"failed", 2.0},        {"player_force", 0.0},
                                  {"clan_force", 1.0},     {"allied_force", 2.0},  {"scenario_timer_1", 7},
                                  {"scenario_timer_2", 8}, {"scenario_timer_3", 9}};
                              const auto found = Known.find(name);
                              return found != Known.end() ? std::optional(found->second) : std::nullopt;
                          },
                          .thing = [](int32_t number) -> std::optional<MCEventThing>
                          {
                              return number >= FirstBuilding && number != Gone
                                         ? std::optional(MCEventThing{.Name = std::format("#{}", number)})
                                         : std::nullopt;
                          },
                          .unit =
                              [](int32_t number)
                          {
                              return number >= FirstUnit && number < FirstBuilding
                                         ? std::optional(std::format("Unit {}", number))
                                         : std::nullopt;
                          },
                          .isAsleep = [](int32_t number) { return number == Sleeper; },
                          .place = [](double x, double y) -> std::optional<MCEventThing>
                          {
                              constexpr double Cell = 128.0 / 3.0;
                              return MCEventThing{.Cell = MCMapCell{.Col = static_cast<int32_t>(x / Cell) + 100,
                                                                    .Row = 100 - static_cast<int32_t>(y / Cell)}};
                          },
                          .isPastEveryCorner = [](double, double, double) { return false; },
                          .cellOf = [](int32_t) { return std::optional<MCMapCell>(); },
                          .marker = [](int32_t) { return std::optional<MCEventThing>(); },
                          .railAcross = [](double) { return std::optional<double>(); },
                          .part = [](int32_t) { return std::optional<std::string>(); },
                          .joining = [](int32_t) { return std::vector<int32_t>(); },
                          .objectives = {{.isPrimary = true, .counts = true}, {.isPrimary = false, .counts = false}}};
        world.strength = {4, 4, 0};
        return world;
    }

    std::string Listed(const std::vector<MCEventCondition>& asks, const MCMissionSource& mission,
                       std::string_view before)
    {
        std::string said;
        std::ranges::for_each(asks, [&](const MCEventCondition& ask)
                              { said += std::format("{}{}\n", before, MCEventSentence(ask, mission)); });
        return said;
    }

    /// <summary>
    /// The events of the own part whose pass is <paramref name="pass"/>, one after the other: what each waits for, what it
    /// asks just then, and what it does. Or why there are none.
    /// </summary>
    std::string EventsOf(std::string_view names, std::string_view pass, const ScriptWorld& world = World())
    {
        const std::string part = std::format("function OwnPass;\nvar\n{}\ncode\n{}\nendfunction;\n", names, pass);
        const GameFileReader read = [&part](std::string_view path) -> std::optional<std::vector<uint8_t>>
        {
            return path.ends_with(".abl") ? std::optional(std::vector<uint8_t>(part.begin(), part.end()))
                                          : std::nullopt;
        };

        const MissionScript script(read, "part");
        const std::expected<std::vector<ScriptFunction>, std::string> functions = scriptFunctionsOf(script.lines);

        if (!functions.has_value())
        {
            return "unread: " + functions.error();
        }

        std::expected<ScriptRules, std::string> rules = scriptRulesOf(*functions, world);

        if (!rules.has_value())
        {
            return "no rules: " + rules.error();
        }

        const std::expected<std::vector<MCMissionEvent>, std::string> events =
            eventsOfRules(std::move(*rules), world, {});

        if (!events.has_value())
        {
            return "no events: " + events.error();
        }

        MCMissionSource mission;
        mission.Kind = MCMissionKind::Solo;
        mission.Objectives[0].resize(world.objectives.size());
        mission.Events = *events;
        std::string said;

        for (const MCMissionEvent& event : *events)
        {
            said += event.Always ? "All the while\n" : event.Again ? "Each time\n" : "Once\n";
            said += Listed(event.When, mission, "  when ");
            said += Listed(event.OnlyIf, mission, "  only if ");
            std::ranges::for_each(event.Do, [&](const MCEventAction& act)
                                  { said += std::format("  - {}\n", MCEventSentence(act, mission)); });
        }

        return said;
    }

    struct Made
    {
        std::string_view What;
        std::string_view Names;
        std::string_view Pass;
        std::string_view Events;
    };

    void Check(const Made& made, const ScriptWorld& world = World())
    {
        CHECK_EQ(std::format("{}:\n{}", made.What, EventsOf(made.Names, made.Pass, world)),
                 std::format("{}:\n{}", made.What, made.Events));
    }
}

/// <summary>
/// A script does things once with a switch of its own, or a timer that it starts once: an event happens once by itself, and
/// what such a switch passes on is asked where it's needed.
/// </summary>
TEST_CASE("script events: what a script does once is an event, without the switch that it does it with")
{
    Check({"a flag of its own", "static boolean Shown;",
           "if ((isDead(4200)) and (not Shown)) then\nplayBetty(23);\nShown = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - The computer's voice: Sensor probe available\n"});
    Check({"a flag that another waits for", "static boolean Gone;\nstatic boolean Told;",
           "if (isDead(4200) and isDead(4208)) then\nGone = TRUE;\nendif;\n"
           "if (Gone and (not Told)) then\nplayBetty(23);\nTold = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  when #4208 is destroyed\n"
           "  - The computer's voice: Sensor probe available\n"});
    Check({"a timer started once", "static boolean Started;\nstatic boolean Over;",
           "if ((isDead(4200)) and (not Started)) then\nsetTimer(scenario_timer_2,30);\nStarted = TRUE;\nendif;\n"
           "if (Started and (checkTimer(scenario_timer_2) == 0) and (not Over)) then\nobjectCreate(520);\nOver = "
           "TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Start the timer \"Timer 2\" at 30 seconds\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  when The timer \"Timer 2\" has run out\n"
           "  - Bring in Unit 520\n"});
    Check({"each time that it is so", "static boolean Near;",
           "if (distanceToObject(512,4200) < 500) then\nif (not Near) then\nplayBetty(23);\nNear = TRUE;\nendif;\n"
           "else\nNear = FALSE;\nendif;",
           "Each time\n"
           "  when Unit 512 is within 500 m of #4200\n"
           "  when The switch \"Near\" is off\n"
           "  - The computer's voice: Sensor probe available\n"
           "  - Turn the switch \"Near\" on\n"
           "Each time\n"
           "  when Unit 512 isn't within 500 m of #4200\n"
           "  - Turn the switch \"Near\" off\n"});
    Check({"what stays so", "static integer Unused;", "if (isDead(4200)) then\nsetObjectActive(4208,FALSE);\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Turn off #4208\n"});
}

/// <summary>
/// A variable that the script doesn't keep starts each pass empty, as in the game ("boolean Near;"); one that it does keep has
/// what the last pass gave it ("static boolean Near;").
/// </summary>
TEST_CASE("script events: a variable that a script does not keep starts each pass empty")
{
    constexpr std::string_view Pass = "if (distanceToObject(512,4200) < 500) then\nNear = TRUE;\nendif;\n"
                                      "if (isDead(4208) and Near) then\nobjectCreate(520);\nendif;";
    Check({"kept", "static boolean Near;", Pass,
           "Once\n"
           "  when Unit 512 is within 500 m of #4200\n"
           "  - Turn the switch \"Near\" on\n"
           "Once\n"
           "  when #4208 is destroyed\n"
           "  when The switch \"Near\" is on\n"
           "  - Bring in Unit 520\n"});
    Check({"not kept", "boolean Near;", Pass,
           "All the while\n"
           "  when The mission begins\n"
           "  - Turn the switch \"Near\" off\n"
           "All the while\n"
           "  when Unit 512 is within 500 m of #4200\n"
           "  - Turn the switch \"Near\" on\n"
           "Once\n"
           "  when #4208 is destroyed\n"
           "  when The switch \"Near\" is on\n"
           "  - Bring in Unit 520\n"});
    Check({"asked before it is given", "boolean Near;",
           "if (isDead(4208) and Near) then\nobjectCreate(520);\nendif;\n"
           "if (distanceToObject(512,4200) < 500) then\nNear = TRUE;\nendif;",
           ""});
}

/// <summary>What a script asks as its switch goes on is asked at that moment alone: "only if".</summary>
TEST_CASE("script events: what a script asks at one moment is asked then alone")
{
    Check({"a gate as its control is destroyed", "static integer Side;",
           "if (isDead(4200) and (Side <> -2)) then\n"
           "if (isGateOpen(4208)) then\nLockGateOpen(4208);\nSide = -2;\n"
           "else\nLockGateClosed(4208);\nobjectChangeSides(4208,INNER_SPHERE);\nSide = -2;\nendif;\nendif;",
           "Each time\n"
           "  when #4200 is destroyed\n"
           "  when The counter \"Side\" isn't -2\n"
           "  when #4208 is open\n"
           "  - Keep #4208 open\n"
           "  - Set the counter \"Side\" to -2\n"
           "Each time\n"
           "  when #4200 is destroyed\n"
           "  when The counter \"Side\" isn't -2\n"
           "  when #4208 isn't open\n"
           "  - Keep #4208 closed\n"
           "  - Give #4208 to the player and the allies\n"
           "  - Set the counter \"Side\" to -2\n"});
    Check({"a place as an objective is won", "static boolean Won;",
           "if (isDead(4200) and (not Won)) then\nif (isAlive(4208)) then\nobjectCreate(520);\nendif;\n"
           "playBetty(23);\nWon = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  only if #4208 isn't destroyed\n"
           "  - Bring in Unit 520\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - The computer's voice: Sensor probe available\n"});
}

/// <summary>
/// One timer for two things, which the game keeps apart by what else is so, is two: an event's timer starts over when it is
/// started again.
/// </summary>
TEST_CASE("script events: a timer started for two things is two")
{
    Check({"two uses", "static boolean A;\nstatic boolean B;\nstatic boolean ADone;\nstatic boolean BDone;",
           "if (isDead(4200) and (not A)) then\nsetTimer(scenario_timer_2,30);\nA = TRUE;\nendif;\n"
           "if (A and (checkTimer(scenario_timer_2) == 0) and (not ADone)) then\nobjectCreate(520);\nADone = "
           "TRUE;\nendif;\n"
           "if (isDead(4208) and (not B)) then\nsetTimer(scenario_timer_2,60);\nB = TRUE;\nendif;\n"
           "if (B and (checkTimer(scenario_timer_2) == 0) and (not BDone)) then\nobjectCreate(521);\nBDone = "
           "TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Start the timer \"Timer 2\" at 30 seconds\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  when The timer \"Timer 2\" has run out\n"
           "  - Bring in Unit 520\n"
           "Once\n"
           "  when #4208 is destroyed\n"
           "  - Start the timer \"Timer 2, 2\" at 60 seconds\n"
           "Once\n"
           "  when #4208 is destroyed\n"
           "  when The timer \"Timer 2, 2\" has run out\n"
           "  - Bring in Unit 521\n"});
}

/// <summary>
/// An event says and plays what an objective has by itself. A script's that says nothing is silent, and its own voice is
/// kept.
/// </summary>
TEST_CASE("script events: an objective has the voice that its script gives it, or none")
{
    constexpr std::string_view Flag = "eternal boolean Objective_0_Decided;";
    Check({"the usual", Flag,
           "if ((isDead(4200)) and (not Objective_0_Decided)) then\nSetObjectiveStatus(0,SUCCESS);\nplayBetty(4);\n"
           "playDigitalMusic(10);\nVictoryLevel = VictoryLevel + 1;\nObjective_0_Decided = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Mark objective 1 (destroy all enemies) as done\n"});
    Check({"silence", Flag,
           "if ((isDead(4200)) and (not Objective_0_Decided)) then\nSetObjectiveStatus(0,SUCCESS);\n"
           "VictoryLevel = VictoryLevel + 1;\nObjective_0_Decided = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Mark objective 1 (destroy all enemies) as done, without a voice or music\n"});
}

/// <summary>
/// Beside perimeter alarms, a script's alarm sounds for as long as it asks for it: the event that starts it has another that
/// stops it.
/// </summary>
TEST_CASE("script events: an alarm stops where its script no longer asks for it")
{
    constexpr std::string_view Pass =
        "if (isDead(4200)) then\nGeneralAlarm = TRUE;\nendif;\n"
        "if (GeneralAlarm and (GeneralAlarmCounter < 60)) then\nPlayGASound = TRUE;\nendif;";
    constexpr std::string_view Names = "eternal boolean GeneralAlarm;\neternal integer GeneralAlarmCounter;\n"
                                       "eternal boolean PlayGASound;";
    Check({"no perimeter alarms", Names, Pass,
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Raise a silent alarm\n"
           "Once\n"
           "  when The alarm was raised\n"
           "  when The alarm wasn't raised at least 60 seconds ago\n"
           "  - Sound the alarm\n"});
    ScriptWorld world = World();
    world.hasPerimeterAlarms = true;
    Check({"perimeter alarms", Names, Pass,
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Raise a silent alarm\n"
           "Each time\n"
           "  when The alarm was raised\n"
           "  when The alarm wasn't raised at least 60 seconds ago\n"
           "  - Sound the alarm\n"
           "Each time\n"
           "  when The alarm was raised\n"
           "  when The alarm was raised at least 60 seconds ago\n"
           "  - Stop the alarm\n"},
          world);
}

/// <summary>What no event has words for is said, and no event is made of any of it.</summary>
TEST_CASE("script events: a script that events cannot do says why")
{
    Check({"a function of the game's", "static integer A;",
           "A = getSalvage(512);\nif (A == 1) then\nobjectCreate(520);\nendif;",
           "no rules: line 5: (getsalvage(512) == 1)"});
    Check({"another function", "static integer A;", "Report(512);", "no rules: line 4: report(512)"});
    Check({"a loop without end", "static integer A;", "while (A < 5) do\nA = A + isDead(4200);\nendwhile;",
           "no rules: line 4: while"});
    Check({"no end", "static integer A;", "if (A == 1) then\nA = 2;", "unread: the end"});
}

/// <summary>A counter, a number that comes from another, and what a script lists and goes through one by one.</summary>
TEST_CASE("script events: counters, lists and loops are events too")
{
    Check({"a counter", "static integer Killed;\nstatic boolean One;\nstatic boolean Two;",
           "if (isDead(4200) and (not One)) then\nKilled = Killed + 1;\nOne = TRUE;\nendif;\n"
           "if (isDead(4208) and (not Two)) then\nKilled = Killed + 1;\nTwo = TRUE;\nendif;\n"
           "if (Killed >= 2) then\nobjectCreate(520);\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Add 1 to the counter \"Killed\"\n"
           "Once\n"
           "  when #4208 is destroyed\n"
           "  - Add 1 to the counter \"Killed\"\n"
           "Once\n"
           "  when The counter \"Killed\" is at least 2\n"
           "  - Bring in Unit 520\n"});
    Check({"a list", "static integer[3] Guards;\nstatic integer i;\nstatic boolean CarriedPartStarted;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nGuards[0] = 4200;\nGuards[1] = "
           "4208;\nGuards[2] = 4216;\nendif;\n"
           "if (isDead(4224)) then\nfor i = 0 to 2 do\nsetObjectActive(Guards[i],FALSE);\nendfor;\nendif;",
           "Once\n"
           "  when #4224 is destroyed\n"
           "  - Turn off #4200, #4208 and #4216\n"});
    Check({"a unit asleep and one awake", "static boolean Come;",
           "if (isDead(4200) and (not Come)) then\nobjectCreate(520);\nobjectCreate(900);\n"
           "Come = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Bring in Unit 520\n"
           "  - Bring in Unit 900, asleep\n"});
    Check({"contacts", "static integer A;",
           "if (isDead(4200)) "
           "then\nsetPotentialContact(4208,2);\nsetPotentialContact(4216,1);\nsetPotentialContact(4224,0);\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Show #4208 as a contact\n"
           "  - Show #4216 as a contact, on sensors too\n"
           "  - Stop showing #4224 as a contact\n"});
}

#endif
