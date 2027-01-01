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
    // One of the enemy's fourth group that a script brings in.
    constexpr int32_t Reserve = 934;
    constexpr int32_t Gate = 4400;
    // One of the player's own, whoever that is.
    constexpr int32_t PlayersOwn = 530;

    /// <summary>A mission with two objectives, whose buildings all are there, but for number 5000.</summary>
    ScriptWorld World()
    {
        constexpr int32_t Gone = 5000;
        ScriptWorld world{
            .constant = [](const std::string& name) -> std::optional<ScriptValue>
            {
                static const std::map<std::string, double> Known = {
                    {"clan", -1.0},          {"neutral", 0.0},        {"inner_sphere", 1.0},  {"success", 1.0},
                    {"failed", 2.0},         {"player_force", 500.0}, {"clan_force", 501.0},  {"allied_force", 502.0},
                    {"scenario_timer_1", 7}, {"scenario_timer_2", 8}, {"scenario_timer_3", 9}};
                const auto found = Known.find(name);
                return found != Known.end() ? std::optional(ScriptValue::ofNumber(found->second)) : std::nullopt;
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
                return number >= FirstUnit && number < FirstBuilding && number != PlayersOwn
                           ? std::optional(std::format("Unit {}", number))
                           : std::nullopt;
            },
            .isAsleep = [](int32_t number) { return number == Sleeper; },
            .isThere = [](int32_t number) { return number != Reserve; },
            .isGate = [](int32_t number) { return number == Gate; },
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
        world.hasOneJoining = true;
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

        const std::expected<ScriptEvents, std::string> events = eventsOfRules(*rules, world, {});

        if (!events.has_value())
        {
            return "no events: " + events.error();
        }

        MCMissionSource mission;
        mission.Kind = MCMissionKind::Solo;
        mission.Objectives[0].resize(world.objectives.size());
        mission.Events = events->events;
        std::string said;

        for (const MCMissionEvent& event : mission.Events)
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
           "if ((isDead(4200)) and (not Started)) then\nsetTimer(scenario_timer_2,30.0);\nStarted = TRUE;\nendif;\n"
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
           "  when Unit 512 is within 500 m of #4200, in any state\n"
           "  when The switch \"Near\" is off\n"
           "  - The computer's voice: Sensor probe available\n"
           "  - Turn the switch \"Near\" on\n"
           "Each time\n"
           "  when Unit 512 isn't within 500 m of #4200, in any state\n"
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
           "  when Unit 512 is within 500 m of #4200, in any state\n"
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
           "  when Unit 512 is within 500 m of #4200, in any state\n"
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
           "All the while\n"
           "  when #4200 is destroyed\n"
           "  when The counter \"Side\" isn't -2\n"
           "  when #4208 is open\n"
           "  - Keep #4208 open\n"
           "  - Set the counter \"Side\" to -2\n"
           "All the while\n"
           "  when #4200 is destroyed\n"
           "  when The counter \"Side\" isn't -2\n"
           "  when #4208 isn't open\n"
           "  - Keep #4208 closed\n"
           "  - Give #4208 to the player and the allies, with the same contacts as before\n"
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
           "if (isDead(4200) and (not A)) then\nsetTimer(scenario_timer_2,30.0);\nA = TRUE;\nendif;\n"
           "if (A and (checkTimer(scenario_timer_2) == 0) and (not ADone)) then\nobjectCreate(520);\nADone = "
           "TRUE;\nendif;\n"
           "if (isDead(4208) and (not B)) then\nsetTimer(scenario_timer_2,60.0);\nB = TRUE;\nendif;\n"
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
           "A = getSalvage(512);\nif (A == 1) then\nobjectCreate(520);\nendif;", "no rules: getsalvage(512)"});
    Check({"another function", "static integer A;", "Report(512);", "no rules: line 4: report(512)"});
    Check({"a loop without end", "static integer A;", "while (A < 5) do\nA = A + isDead(4200);\nendwhile;",
           "no rules: line 4: while"});
    Check({"no end", "static integer A;", "if (A == 1) then\nA = 2;", "unread: the end"});

    // A script from anywhere: what it leaves out or has far too much of is said, and nothing takes long.
    Check({"a function given nothing", "static integer A;", "if (numWithdrawn() == 1) then\nobjectCreate(520);\nendif;",
           "no rules: numwithdrawn()"});
    Check({"a second given nothing", "static real A;",
           "A = round();\nif ((A/2) == (trunc(A/2))) then\nobjectCreate(520);\nendif;", "no rules: round()"});
    Check({"a place without its number", "static integer[2] A;", "if (A[] == 1) then\nobjectCreate(520);\nendif;",
           "unread: if (A[] == 1) then"});
    Check({"two numbers far apart", "static integer A;",
           "if (numAlive(CLAN_FORCE) < numDead(CLAN_FORCE) + 1000000000) then\nobjectCreate(520);\nendif;",
           "no rules: line 4: (numalive(501) < (numdead(501) + 1e+09))"});
    constexpr int32_t Many = 5000;
    const auto repeated = [](std::string_view text)
    {
        std::string all;

        for (int32_t i = 0; i < Many; i++)
        {
            all += std::format("case {}:{}", i, text);
        }

        return all;
    };

    // What a counter is at the start of a check doubles with each that adds to it in there.
    constexpr int32_t Adding = 60;
    std::string adds;

    for (int32_t i = 0; i < Adding; i++)
    {
        adds += std::format("if (isDead({})) then\nA = A + 1;\nendif;\n", FirstBuilding + i);
    }

    Check({"one check that adds and adds", "static integer A;",
           "if (A < 3) then\n" + adds + "if (A >= 20) then\nobjectCreate(520);\nendif;\nendif;",
           "no rules: line 186: too much"});
    Check({"a choice of thousands", "static integer A;",
           "switch (A)\n" + repeated("\nA = 1;\nendcase;\n") + "endswitch;", "unread: case 100:"});
    Check({"thousands for one choice", "static integer A;",
           "switch (A)\n" + repeated(" ") + "\nA = 1;\nendcase;\nendswitch;", "unread: case 501:"});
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

/// <summary>
/// What a script says of numbers: a whole number divided by one stays whole, nothing divided by 0 is 0, and what is always so
/// needs no asking.
/// </summary>
TEST_CASE("script events: numbers are worked out as the game works them out")
{
    constexpr std::string_view Bring = "objectCreate(520);\nendif;";
    const auto asked =
        [&](std::string_view what, std::string_view names, std::string_view asks, std::string_view events)
    { Check({what, names, std::format("if ({}) then\n{}", asks, Bring), events}); };
    asked("whole numbers divided", "static integer A;", "5 / 2 == 2",
          "Once\n"
          "  when The mission begins\n"
          "  - Bring in Unit 520\n");
    asked("a number with a point divided", "static integer A;", "5.0 / 2 == 2", "");
    asked("divided by nothing", "static integer A;", "1 / 0 == 0",
          "Once\n"
          "  when The mission begins\n"
          "  - Bring in Unit 520\n");
    asked("a number for an answer", "static integer A;", "1",
          "Once\n"
          "  when The mission begins\n"
          "  - Bring in Unit 520\n");
    asked("twice the same", "static boolean A;", "isDead(4200) or isDead(4200)",
          "Once\n"
          "  when #4200 is destroyed\n"
          "  - Bring in Unit 520\n");
    asked("at least none", "static integer A;", "numDead(CLAN_FORCE) + 5 > 0",
          "Once\n"
          "  when The mission begins\n"
          "  - Bring in Unit 520\n");
    asked("a chance", "static integer A;", "random(100) == 50",
          "Once\n"
          "  when 1 % of the time\n"
          "  - Bring in Unit 520\n");
    asked("two chances", "static integer A;", "random(100) < random(50)",
          "no rules: line 4: random twice in one check");
    asked("a building that is gone", "static integer A;", "distanceToObject(512,5000) < 100",
          "Once\n"
          "  when The mission begins\n"
          "  - Bring in Unit 520\n");
    asked("one that is gone, or another", "static integer A;", "isAlive(5000) or isDead(4200)",
          "Once\n"
          "  when #4200 is destroyed\n"
          "  - Bring in Unit 520\n");
    asked("a timer at a moment", "static integer A;", "checkTimer(scenario_timer_2) == 5.0",
          "no rules: line 4: (checktimer(8) == 5)");
    Check({"a unit that a wreck has", "static integer A;",
           "if (isDead(4200) == FALSE) then\nobjectCreate(520);\nendif;",
           "Once\n"
           "  when #4200 isn't destroyed\n"
           "  - Bring in Unit 520\n"});
}

/// <summary>What a script's own names hold: lists, a loop's number after it, and a number that something changed since.</summary>
TEST_CASE("script events: what a script keeps under a name is followed")
{
    Check({"a loop's number after it", "static integer i;\nstatic integer[4] Guards;",
           "for i = 0 to 2 do\nGuards[i] = 4200 + (i * 8);\nendfor;\n"
           "if (isDead(Guards[i])) then\nobjectCreate(520);\nendif;",
           "Once\n"
           "  when #4216 is destroyed\n"
           "  - Bring in Unit 520\n"});
    Check(
        {"a list filled by numbers and asked by a loop's", "integer i;\ninteger[2] Pair;",
         "Pair[0] = 4200;\nPair[1] = 4208;\nfor i = 0 to 1 do\nif (isDead(Pair[i])) then\nobjectCreate(520);\nendif;\n"
         "endfor;",
         "Once\n"
         "  when #4200 is destroyed\n"
         "  - Bring in Unit 520\n"
         "Once\n"
         "  when #4208 is destroyed\n"
         "  - Bring in Unit 520\n"});
    Check({"a loop's buildings given to another side", "static integer i;\nstatic integer[2] Guards;",
           "Guards[0] = 4200;\nGuards[1] = 4208;\nif (isDead(4216)) then\nfor i = 0 to 1 do\n"
           "objectChangeSides(Guards[i],NEUTRAL);\nendfor;\nendif;",
           "Once\n"
           "  when #4216 is destroyed\n"
           "  - Make #4200 and #4208 neutral\n"});
    Check({"a list of lists", "static integer[2,2] Seen;",
           "Seen[0,1] = 4208;\nif (isDead(Seen[0,1])) then\nobjectCreate(520);\nendif;",
           "Once\n"
           "  when #4208 is destroyed\n"
           "  - Bring in Unit 520\n"});
    Check({"a number that is so before it is changed", "static integer K;\nstatic boolean Was;",
           "K = 1;\nif (isDead(4200)) then\nK = K + 1;\nendif;\nif (K == 2) then\nobjectCreate(520);\nendif;",
           "All the while\n"
           "  when The mission begins\n"
           "  - Set the counter \"K\" to 1\n"
           "All the while\n"
           "  when #4200 is destroyed\n"
           "  - Add 1 to the counter \"K\"\n"
           "Once\n"
           "  when The counter \"K\" is 2\n"
           "  - Bring in Unit 520\n"});
    Check(
        {"a time taken before its timer starts", "static boolean A;\nreal Left;",
         "Left = checkTimer(scenario_timer_2);\nif (isDead(4200) and (not A)) then\nsetTimer(scenario_timer_2,30.0);\n"
         "A = TRUE;\nendif;\nif (A and (Left == 0.0)) then\nobjectCreate(520);\nendif;",
         "no rules: line 5: left = checktimer(8)"});
    Check({"the alarm, raised where it was not", "eternal boolean GeneralAlarm;\nstatic boolean A;",
           "if (isDead(4200) and (not GeneralAlarm)) then\nGeneralAlarm = TRUE;\nif (GeneralAlarm) then\n"
           "objectCreate(520);\nendif;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  when The alarm wasn't raised\n"
           "  - Bring in Unit 520\n"
           "  - Raise a silent alarm\n"});
    Check({"one of the player's units", "static integer z;\nstatic integer numforce;\nstatic integer[17] force;",
           "numforce = getUnitMates(PLAYER_FORCE,force);\nfor z = 0 to (numforce - 2) do\n"
           "if (distanceToObject(force[z],4200) < 500) then\nobjectCreate(520);\nendif;\nendfor;",
           "Once\n"
           "  when One of the player's units is within 500 m of #4200, in any state\n"
           "  - Bring in Unit 520\n"});
}

/// <summary>Two throws of the dice are two events, though they ask the same.</summary>
TEST_CASE("script events: chance is asked once for each thing that it decides")
{
    Check({"two by chance", "static boolean A;",
           "if (isDead(4200) and (not A)) then\nif (random(100) < 50) then\nobjectCreate(520);\nendif;\n"
           "if (random(100) < 50) then\nobjectCreate(528);\nendif;\nA = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  only if 50 % of the time\n"
           "  - Bring in Unit 520\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  only if 50 % of the time\n"
           "  - Bring in Unit 528\n"});
}

/// <summary>What a script does that no event does as exactly stays the script's: it says so, and no event is made.</summary>
TEST_CASE("script events: what an event would do in another way stays a script")
{
    Check({"a value alone", "static integer A;", "setObjectivePos[0];", "no rules: line 4: setobjectivepos[0]"});
    Check({"what a call gives, kept", "static integer A;", "if (isDead(4200)) then\nA = objectCreate(520);\nendif;",
           "no rules: objectcreate(520)"});
    Check({"a timer by whole numbers", "static boolean A;",
           "if (isDead(4200) and (not A)) then\nsetTimer(scenario_timer_2,30);\nA = TRUE;\nendif;\n"
           "if (A and (checkTimer(scenario_timer_2) == 0.0)) then\nobjectCreate(520);\nendif;",
           "no rules: line 5: settimer(8,30)"});
    Check({"a timer started again and again", "static boolean A;",
           "if (isDead(4200)) then\nsetTimer(scenario_timer_2,30.0);\nendif;\n"
           "if (checkTimer(scenario_timer_2) == 0.0) then\nobjectCreate(520);\nendif;",
           "no events: a timer that starts again and again"});
    constexpr std::string_view OfForce = "static integer z;\nstatic integer numforce;\nstatic integer[17] force;";
    Check({"one of the player's units far away", OfForce,
           "numforce = getUnitMates(PLAYER_FORCE,force);\nfor z = 0 to (numforce - 2) do\n"
           "if (distanceToObject(force[z],4200) > 500) then\nobjectCreate(520);\nendif;\nendfor;",
           "no rules: line 8: (distancetoobject(a unit of the player's(),4200) > 500)"});
    Check({"one of the player's units not near", OfForce,
           "numforce = getUnitMates(PLAYER_FORCE,force);\nfor z = 0 to (numforce - 2) do\n"
           "if (not (distanceToObject(force[z],4200) < 500)) then\nobjectCreate(520);\nendif;\nendfor;",
           "no rules: line 8: for each of the player's units"});
    Check({"one of the player's units near two things", OfForce,
           "numforce = getUnitMates(PLAYER_FORCE,force);\nfor z = 0 to (numforce - 2) do\n"
           "if (distanceToObject(force[z],4200) < 500) then\nif (distanceToObject(force[z],4208) < 500) then\n"
           "objectCreate(520);\nendif;\nendif;\nendfor;",
           "no rules: line 9: for each of the player's units"});
    Check({"the last of the player's units", OfForce,
           "numforce = getUnitMates(PLAYER_FORCE,force);\nfor z = 0 to (numforce - 2) do\n"
           "if (distanceToObject(force[z],4200) < 500) then\nobjectCreate(520);\nendif;\nendfor;\n"
           "if (distanceToObject(force[z],4208) < 500) then\nobjectCreate(528);\nendif;",
           "no rules: line 12: z"});
    // One of no time beside it changes nothing: it is over at once, and the first goes on.
    Check({"a timer that is stopped", "static boolean A;\nstatic boolean B;",
           "if (isDead(4200) and (not A)) then\nsetTimer(scenario_timer_2,30.0);\nA = TRUE;\nendif;\n"
           "if (isDead(4208) and (not B)) then\nsetTimer(scenario_timer_2,0.0);\nB = TRUE;\nendif;\n"
           "if (A and (checkTimer(scenario_timer_2) == 0.0)) then\nobjectCreate(520);\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Start the timer \"Timer 2\" at 30 seconds\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  when The timer \"Timer 2\" has run out\n"
           "  - Bring in Unit 520\n"});
    // In the game each start is one more: the first runs out all the same.
    Check({"a timer that starts while it runs", "static boolean A;\nstatic boolean B;",
           "if (isDead(4200) and (not A)) then\nsetTimer(scenario_timer_2,30.0);\nA = TRUE;\nendif;\n"
           "if (isDead(4208) and (not B)) then\nsetTimer(scenario_timer_2,60.0);\nB = TRUE;\nendif;\n"
           "if ((A or B) and (checkTimer(scenario_timer_2) == 0.0)) then\nobjectCreate(520);\nendif;",
           "no events: a timer that starts while it runs"});
    Check({"a timer that starts again as soon as something else lets it", "static boolean Firing;",
           "if (not Firing) then\nsetTimer(scenario_timer_2,12.0);\nFiring = TRUE;\nendif;\n"
           "if (checkTimer(scenario_timer_2) == 0.0) then\nobjectCreate(520);\nendif;\n"
           "if (isDead(4200)) then\nFiring = FALSE;\nendif;",
           "no events: a timer that starts while it runs"});
    // As the timer runs out something chooses how long it runs next, but two may choose in one pass.
    Check({"a timer that two start as it runs out", "static boolean Turn;",
           "if (checkTimer(scenario_timer_2) == 0.0) then\nTurn = TRUE;\nendif;\n"
           "if (Turn and isDead(4200)) then\nsetTimer(scenario_timer_2,12.0);\nobjectCreate(520);\nendif;\n"
           "if (Turn and isDead(4208)) then\nsetTimer(scenario_timer_2,20.0);\nendif;\n"
           "if (Turn) then\nTurn = FALSE;\nendif;",
           "no events: a timer that starts again and again"});
    Check(
        {"a timer that starts again once it has run out", "static boolean A;",
         "if (not A) then\nsetTimer(scenario_timer_2,30.0);\nA = TRUE;\nendif;\n"
         "if (checkTimer(scenario_timer_2) == 0.0) then\nsetTimer(scenario_timer_2,60.0);\nobjectCreate(520);\nendif;",
         "no events: a timer that starts while it runs"});
    Check({"passes counted", "static integer Passes;",
           "Passes = Passes + 1;\nif (Passes == 100) then\nobjectCreate(520);\nendif;",
           "All the while\n"
           "  when The mission begins\n"
           "  - Add 1 to the counter \"Passes\"\n"
           "Once\n"
           "  when The counter \"Passes\" is 100\n"
           "  - Bring in Unit 520\n"});
    Check({"strikes and a voice for them", "static integer A;",
           "if (isDead(4200) and (getStrikes(0,1) < 5)) then\naddStrikes(0,1,1);\nplayBetty(22);\nendif;",
           "no rules: line 4: (isdead(4200) and (getstrikes(0,1) < 5))"});
    Check({"a voice again and again", "static integer A;", "if (isDead(4200)) then\nplayBetty(23);\nendif;",
           "no events: what is said, called or given again and again"});
    Check({"strikes again and again", "static integer A;",
           "if (isDead(4200) and (getStrikes(0,1) < 5)) then\naddStrikes(0,1,1);\nendif;",
           "no events: what is said, called or given again and again"});
}

/// <summary>Two events that change or ask the same are in the script's order: an event sees what those before it did.</summary>
TEST_CASE("script events: events are in the order of what they do")
{
    Check({"a flag of two", "static boolean Come;",
           "if (isDead(4200) and (not Come)) then\nobjectCreate(520);\nCome = TRUE;\nendif;\n"
           "if (isDead(4208) and (not Come)) then\nobjectCreate(521);\nCome = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  when The switch \"Come\" is off\n"
           "  - Bring in Unit 520\n"
           "  - Turn the switch \"Come\" on\n"
           "Once\n"
           "  when #4208 is destroyed\n"
           "  when The switch \"Come\" is off\n"
           "  - Bring in Unit 521\n"
           "  - Turn the switch \"Come\" on\n"});
    Check({"asked before it is set", "static boolean A;\nstatic boolean B;",
           "if (A and (not B)) then\nobjectCreate(520);\nB = TRUE;\nendif;\n"
           "if (isDead(4200)) then\nA = TRUE;\nendif;\nif (isDead(4208)) then\nA = FALSE;\nendif;",
           "Once\n"
           "  when The switch \"A\" is on\n"
           "  - Bring in Unit 520\n"
           "All the while\n"
           "  when #4200 is destroyed\n"
           "  - Turn the switch \"A\" on\n"
           "All the while\n"
           "  when #4208 is destroyed\n"
           "  - Turn the switch \"A\" off\n"});
    Check({"won and lost at once", "eternal boolean Objective_0_Decided;",
           "if (isDead(4200) and (not Objective_0_Decided)) then\nSetObjectiveStatus(0,FAILED);\nplayBetty(3);\n"
           "Objective_0_Decided = TRUE;\nendif;\n"
           "if (isDead(4208) and (not Objective_0_Decided)) then\nSetObjectiveStatus(0,SUCCESS);\nplayBetty(4);\n"
           "playDigitalMusic(10);\nVictoryLevel = VictoryLevel + 1;\nObjective_0_Decided = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Mark objective 1 (destroy all enemies) as failed\n"
           "Once\n"
           "  when #4208 is destroyed\n"
           "  - Mark objective 1 (destroy all enemies) as done\n"});
    Check({"music only at times", "eternal boolean Objective_1_Decided;",
           "if (isDead(4200) and (not Objective_1_Decided)) then\nSetObjectiveStatus(1,SUCCESS);\nplayBetty(4);\n"
           "if (isDead(4208)) then\nplayDigitalMusic(10);\nendif;\nObjective_1_Decided = TRUE;\nendif;",
           "no rules: line 7: music that goes by a check"});
    ScriptWorld world = World();
    world.unitsWords = {"signal"};
    world.unitsSet = {"signal"};
    Check({"a flag that the units' scripts set too", "eternal boolean Signal;\nstatic boolean Done;",
           "if (isDead(4200)) then\nSignal = TRUE;\nendif;\nif (Signal and (not Done)) then\nobjectCreate(520);\n"
           "Done = TRUE;\nendif;",
           "All the while\n"
           "  when #4200 is destroyed\n"
           "  - Turn the switch \"Signal\" on\n"
           "Once\n"
           "  when The switch \"Signal\" is on\n"
           "  - Bring in Unit 520\n"},
          world);
}

/// <summary>
/// Each of these was made of events that did something else than its script: it is of others now, or stays a script and says
/// why.
/// </summary>
TEST_CASE("script events: what was read as something else is read as it is, or not at all")
{
    Check({"one way or the other by a counter that both change", "static integer K;",
           "if (K == 0) then\nK = K + 1;\nelse\nK = K - 1;\nendif;\nif (K == 1) then\nobjectCreate(520);\nendif;",
           "no rules: line 7: two parts of a check that change what the other asks: lines 5 and 7"});
    Check({"a timer that two start and one waits for", "static boolean A;\nstatic boolean B;",
           "if (isDead(4200) and (not A)) then\nsetTimer(scenario_timer_2,60.0);\nA = TRUE;\nendif;\n"
           "if (isDead(4208) and (not B)) then\nsetTimer(scenario_timer_2,10.0);\nB = TRUE;\nendif;\n"
           "if (B and (checkTimer(scenario_timer_2) == 0.0)) then\nobjectCreate(520);\nendif;",
           "no events: a timer that starts while it runs"});
    Check({"a timer that starts twice as the mission begins", "static boolean CarriedPartStarted;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nsetTimer(scenario_timer_2,60.0);\n"
           "setTimer(scenario_timer_2,10.0);\nendif;\n"
           "if (checkTimer(scenario_timer_2) == 0.0) then\nobjectCreate(520);\nendif;",
           "no events: a timer that starts while it runs"});
    Check({"a timer that a start without a time leaves alone", "static boolean CarriedPartStarted;\nstatic boolean A;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nsetTimer(scenario_timer_2,60.0);\nendif;\n"
           "if (isDead(4200) and (not A)) then\nsetTimer(scenario_timer_2,0.0);\nA = TRUE;\nendif;\n"
           "if (checkTimer(scenario_timer_2) == 0.0) then\nobjectCreate(520);\nendif;",
           "Once\n"
           "  when The mission begins\n"
           "  - Start the timer \"Timer 2\" at 60 seconds\n"
           "Once\n"
           "  when The timer \"Timer 2\" has run out\n"
           "  - Bring in Unit 520\n"});
    Check({"a timer that may never start", "static boolean Armed;",
           "if (isDead(4200) and isDead(4208) and (not Armed)) then\nArmed = TRUE;\nendif;\n"
           "if (isDead(4200) and (not Armed)) then\nsetTimer(scenario_timer_2,30.0);\nArmed = TRUE;\nendif;\n"
           "if (Armed and (checkTimer(scenario_timer_2) == 0.0)) then\nobjectCreate(520);\nendif;",
           "Once\n"
           "  when The mission begins\n"
           "  - Start the timer \"Timer 2\" at 0 seconds\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  when #4208 is destroyed\n"
           "  when The switch \"Armed\" is off\n"
           "  - Turn the switch \"Armed\" on\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  when The switch \"Armed\" is off\n"
           "  - Start the timer \"Timer 2\" at 30 seconds\n"
           "  - Turn the switch \"Armed\" on\n"
           "Once\n"
           "  when The switch \"Armed\" is on\n"
           "  when The timer \"Timer 2\" has run out\n"
           "  - Bring in Unit 520\n"});
    Check({"what was so as the mission began", "static boolean CarriedPartStarted;\nstatic boolean WasAlive;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nWasAlive = isAlive(4200);\nendif;\n"
           "if (WasAlive and isDead(4200)) then\nobjectCreate(520);\nendif;",
           "no rules: line 9: wasalive"});
    Check({"a count of what is so once a second", "boolean Pulse;\nstatic integer K;",
           "if ((NextSecond == GameTime + 1) and (GameTime > 0.0)) then\nPulse = TRUE;\nendif;\n"
           "if (Pulse) then\nK = K + 1;\nendif;\nif (K >= 30) then\nobjectCreate(520);\nendif;",
           "no rules: line 6: what it does each second"});
    Check({"one of a list that no pass keeps", "boolean[2] Seen;",
           "Seen[0] = FALSE;\nif (isDead(4200)) then\nSeen[1] = TRUE;\nendif;\n"
           "if (Seen[1] and isDead(4208)) then\nobjectCreate(520);\nendif;",
           "no rules: Seen"});
    Check(
        {"a list that gets the player's units", "static integer[12] List;\ninteger n;",
         "List[0] = 520;\nn = getUnitMates(PLAYER_FORCE,List);\nif (isDead(List[0])) then\nobjectCreate(521);\nendif;",
         "no rules: line 7: list[0]"});
    Check({"music by itself", "static boolean Played;",
           "if (isDead(4200) and (not Played)) then\nplayDigitalMusic(10);\nPlayed = TRUE;\nendif;",
           "no rules: line 6: music by itself"});
    Check({"music that goes by more than what is won", "eternal boolean Objective_1_Decided;",
           "if (isDead(4200) and (not Objective_1_Decided)) then\nSetObjectiveStatus(1,SUCCESS);\nplayBetty(4);\n"
           "if ((VictoryLevel < 1) and isDead(4208)) then\nplayDigitalMusic(10);\nendif;\n"
           "Objective_1_Decided = TRUE;\nendif;",
           "no rules: line 7: music that goes by a check"});
    Check({"a building that is given away again", "",
           "if (isCaptured(4200) == 1) then\nobjectChangeSides(4200,NEUTRAL);\nendif;\n"
           "if ((isCaptured(4200) == 1) and (objectSide(4200) == INNER_SPHERE)) then\nobjectCreate(520);\nendif;",
           "no rules: line 6: (objectside(4200) == 1)"});
    Check({"room for strikes of another kind", "static boolean Given;",
           "if (isDead(4200) and (not Given)) then\nif (getStrikes(0,0) < 5) then\naddStrikes(0,1,1);\nendif;\n"
           "Given = TRUE;\nendif;",
           "no rules: line 5: (getstrikes(0,0) < 5)"});
    Check({"how far a building that isn't there is", "",
           "if (distanceToObject(5000,4200) < 100) then\nobjectCreate(520);\nendif;",
           "Once\n"
           "  when The mission begins\n"
           "  - Bring in Unit 520\n"});
    Check({"a sum of parts", "real R;\ninteger i;",
           "R = 0.0;\nfor i = 1 to 10 do\nR = R + 0.1;\nendfor;\nif (R >= 1.0) then\nobjectCreate(520);\nendif;",
           "Once\n"
           "  when The mission begins\n"
           "  - Bring in Unit 520\n"});
    Check({"the alarm before its first second", "",
           "if (isDead(4200)) then\nGeneralAlarm = TRUE;\nendif;\n"
           "if (GeneralAlarm and (GeneralAlarmCounter < 0)) then\nobjectCreate(520);\nendif;",
           "no rules: line 6: (generalalarmcounter < 0)"});
    Check({"the damage of a unit", "", "if (getObjectDamage(900) >= 100) then\nobjectCreate(520);\nendif;", ""});
    Check({"an objective's time", "static boolean Started;",
           "if (isDead(4200) and (not Started)) then\nsetObjectiveTimer(1,30.0);\nobjectCreate(520);\nStarted = TRUE;\n"
           "endif;",
           "no rules: line 5: setobjectivetimer(1,30)"});
    Check({"won while it can't be lost", "static integer Phase;\neternal boolean Objective_0_Decided;",
           "if ((Phase == 1) and isAlive(4208) and (not Objective_0_Decided)) then\nSetObjectiveStatus(0,SUCCESS);\n"
           "playBetty(4);\nObjective_0_Decided = TRUE;\nendif;\nif (isDead(4200)) then\nPhase = 1;\nendif;\n"
           "if ((Phase == 1) and isDead(4208) and (not Objective_0_Decided)) then\nSetObjectiveStatus(0,FAILED);\n"
           "playBetty(3);\nObjective_0_Decided = TRUE;\nendif;",
           "Once\n"
           "  when The counter \"Phase\" is 1\n"
           "  when #4208 isn't destroyed\n"
           "  - Mark objective 1 (destroy all enemies) as done\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Set the counter \"Phase\" to 1\n"
           "Once\n"
           "  when The counter \"Phase\" is 1\n"
           "  when #4208 is destroyed\n"
           "  - Mark objective 1 (destroy all enemies) as failed\n"});
    Check({"a picture by a counter that changes after it", "static integer Picture;\nstatic boolean Shown;",
           "if (gametime >= 60.0) then\nsetObjectActive(4200,FALSE);\nendif;\n"
           "if ((gametime >= 60.0) and (not Shown)) then\nsetAnimation(4208,0,Picture);\nShown = TRUE;\nendif;\n"
           "if (gametime >= 60.0) then\nPicture = 1;\nendif;",
           "Once\n"
           "  when The mission has run for 1:00\n"
           "  - Turn off #4200\n"
           "  - Give #4208 the moving picture that the counter \"Picture\" has\n"
           "  - Set the counter \"Picture\" to 1\n"});
    Check({"one chance for two things", "static boolean Done;",
           "if (isDead(4200) and (not Done)) then\nif (random(100) < 50) then\nobjectCreate(520);\n"
           "if (isAlive(4208)) then\nobjectCreate(521);\nendif;\nendif;\nDone = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Set the counter \"Chance\" to a number from 0 to 99, by chance\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  only if The counter \"Chance\" is at most 49\n"
           "  - Bring in Unit 520\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  only if The counter \"Chance\" is at most 49\n"
           "  only if #4208 isn't destroyed\n"
           "  - Bring in Unit 521\n"});
    Check({"next to no chance", "static boolean Done;",
           "if (isDead(4200) and (not Done)) then\nif (random(1000) == 0) then\nobjectCreate(520);\nendif;\n"
           "Done = TRUE;\nendif;",
           "no rules: line 5: (random(1000) == 0)"});
    Check({"how far a unit that sleeps is", "", "if (distanceToObject(900,520) < 30) then\nobjectCreate(521);\nendif;",
           "Once\n"
           "  when Unit 900 is within 30 m of Unit 520, in any state\n"
           "  - Bring in Unit 521\n"});
    Check({"how far a unit that sleeps is from a place", "",
           "if (distanceToObject(900,4200) < 30) then\nobjectCreate(521);\nendif;",
           "Once\n"
           "  when Unit 900 is within 30 m of #4200, in any state\n"
           "  - Bring in Unit 521\n"});
    Check({"an objective's voice is another's", "eternal boolean Objective_1_Decided;",
           "if (isDead(4200) and (not Objective_1_Decided)) then\nSetObjectiveStatus(1,FAILED);\nplayBetty(3);\n"
           "Objective_1_Decided = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Mark objective 2 (destroy all enemies) as failed, with voice 3\n"});
    Check({"a timer that the game hasn't", "static boolean Done;",
           "if (isDead(4200) and (not Done)) then\nsetTimer(15,30.0);\nDone = TRUE;\nendif;\n"
           "if (Done and (checkTimer(15) == 0.0)) then\nobjectCreate(520);\nendif;",
           "no rules: line 5: 15"});
    ScriptWorld two = World();
    two.hasOneJoining = false;
    Check({"the player's units but one that is theirs", "static integer[12] force;\ninteger numforce;\ninteger z;",
           "numforce = getUnitMates(PLAYER_FORCE,force);\nfor z = 0 to (numforce - 2) do\n"
           "if (distanceToObject(force[z],4200) < 500) then\nobjectCreate(520);\nendif;\nendfor;",
           "no rules: line 7: for"},
          two);
    // More of these than one list of an event's holds are lists of them.
    const std::string apart =
        EventsOf("static integer A;\nstatic integer B;",
                 "if ((A > 0) and (A < B + 100)) then\nobjectCreate(520);\nendif;\nA = 120;\nB = 25;");
    CHECK(apart.contains("when Any of these: (any of these: the counter \"A\" is at most 99; "));
    CHECK(apart.contains("(all of these: the counter \"B\" is at least 21; the counter \"A\" is at most 120))"));
}

/// <summary>A script that would take the editor for ever, or more room than there is, stays a script: it says so at once.</summary>
TEST_CASE("script events: a script that comes to too much isn't read")
{
    Check({"checks that each ask what those before them did", "static integer K;\ninteger i;",
           "if (K == 0) then\nfor i = 1 to 45 do\nif (K == 0) then\nK = K + 1;\nK = K - 1;\nendif;\nendfor;\nendif;",
           "no rules: line 9: too much"});
    Check({"a place made of places", "static real[3] P;\ninteger i;",
           "getObjectPosition(4200,P);\nfor i = 1 to 35 do\ngetObjectPosition(trunc(P[0] + P[0]),P);\nendfor;",
           "no rules: line 7: too much"});
    Check({"a counter that goes past all numbers", "static integer K;\ninteger i;",
           "if (K == 0) then\nfor i = 1 to 200 do\nK = K + 999999;\nendfor;\nif (K < -2000000000) then\n"
           "objectCreate(520);\nendif;\nendif;",
           "no events: more than an event can do at once"});

    // Each case has the ones after it, and the last has another choice in it.
    std::string deep = "playBetty(23);\n";

    for (int32_t choice = 0; choice < 50; choice++)
    {
        std::string cases;

        for (int32_t place = 0; place < 50; place++)
        {
            cases += std::format("case {}:\nplayBetty(23);\nendcase;\n", place);
        }

        deep = std::format("switch (K)\n{}case 50:\n{}endcase;\nendswitch;\n", cases, deep);
    }

    Check({"choices in the last case of others", "static integer K;", deep, "unread: case 49:"});

    std::string many;

    for (int32_t check = 0; check < 1100; check++)
    {
        many += std::format("if (gametime >= {}.0) then\nplaySoundEffect(1);\nendif;\n", check + 1);
    }

    Check({"more checks than any script has", "", many, "no rules: line 3004: too much"});
}

/// <summary>What happens in a pass and leaves what it waits for not so happens once each time, though a script says no more.</summary>
TEST_CASE("script events: what ends what it waits for happens each time, not all the while")
{
    Check({"a strike each time that its number comes round", "static integer Zone;\nstatic boolean CarriedPartStarted;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nsetTimer(scenario_timer_2,60.0);\nendif;\n"
           "if (checkTimer(scenario_timer_2) == 0.0) then\n"
           "if ((Zone == 1) and inHotSpot(PLAYER_FORCE,0.0,0.0,300)) then\n"
           "callStrikeEx(507,-1,0.0,0.0,0.0,TRUE,3.0);\nendif;\nZone = Zone + 1;\n"
           "if (Zone == 16) then\nZone = 0;\nendif;\nendif;",
           "Once\n"
           "  when The mission begins\n"
           "  - Start the timer \"Timer 2\" at 60 seconds\n"
           "All the while\n"
           "  when The timer \"Timer 2\" has run out\n"
           "  when The counter \"Zone\" is 1\n"
           "  when One of the player's units is within 300 m of the place at [100, 100]\n"
           "  - Have the enemy call a large artillery strike on the place at [100, 100]\n"
           "All the while\n"
           "  when The timer \"Timer 2\" has run out\n"
           "  - Add 1 to the counter \"Zone\"\n"
           "All the while\n"
           "  when The timer \"Timer 2\" has run out\n"
           "  when The counter \"Zone\" is 16\n"
           "  - Set the counter \"Zone\" to 0\n"});
    Check({"a voice that comes round too soon", "static integer Zone;",
           "if (Zone == 0) then\nplayBetty(23);\nendif;\nZone = Zone + 1;\nif (Zone == 3) then\nZone = 0;\nendif;",
           "no events: what is said, called or given again and again"});
    Check({"a strike while its number stays", "static integer Zone;",
           "if ((Zone == 0) and inHotSpot(PLAYER_FORCE,0.0,0.0,300)) then\n"
           "callStrikeEx(507,-1,0.0,0.0,0.0,TRUE,3.0);\nendif;\nif (isDead(4200)) then\nZone = Zone + 1;\nendif;",
           "All the while\n"
           "  when The counter \"Zone\" is 0\n"
           "  when One of the player's units is within 300 m of the place at [100, 100]\n"
           "  - Have the enemy call a large artillery strike on the place at [100, 100]\n"
           "All the while\n"
           "  when #4200 is destroyed\n"
           "  - Add 1 to the counter \"Zone\"\n"});
    Check({"a timer that starts again as it runs out", "static boolean Turn;\nstatic integer Picture;",
           "if ((checkTimer(scenario_timer_2) == 0.0) and isDead(4200)) then\nTurn = TRUE;\nPicture = Picture + 1;\n"
           "if (Picture == 3) then\nPicture = 1;\nendif;\nendif;\n"
           "if (Turn) then\nsetAnimation(4208,0,Picture);\nif (Picture == 1) then\nsetTimer(scenario_timer_2,4.0);\n"
           "endif;\nif (Picture == 2) then\nsetTimer(scenario_timer_2,5.5);\nendif;\nTurn = FALSE;\nendif;",
           "Once\n"
           "  when The mission begins\n"
           "  - Start the timer \"Timer 2\" at 0 seconds\n"
           "All the while\n"
           "  when The timer \"Timer 2\" has run out\n"
           "  when #4200 is destroyed\n"
           "  - Turn the switch \"Turn\" on\n"
           "  - Add 1 to the counter \"Picture\"\n"
           "All the while\n"
           "  when The timer \"Timer 2\" has run out\n"
           "  when #4200 is destroyed\n"
           "  when The counter \"Picture\" is 3\n"
           "  - Set the counter \"Picture\" to 1\n"
           "All the while\n"
           "  when The switch \"Turn\" is on\n"
           "  - Give #4208 the moving picture that the counter \"Picture\" has\n"
           "All the while\n"
           "  when The switch \"Turn\" is on\n"
           "  when The counter \"Picture\" is 1\n"
           "  - Start the timer \"Timer 2\" at 4 seconds\n"
           "All the while\n"
           "  when The switch \"Turn\" is on\n"
           "  when The counter \"Picture\" is 2\n"
           "  - Start the timer \"Timer 2\" at 6 seconds\n"
           "All the while\n"
           "  when The switch \"Turn\" is on\n"
           "  - Turn the switch \"Turn\" off\n"});
}

/// <summary>What a script of 1998's does with a gate's control, an alarm, a place and an objective's music.</summary>
TEST_CASE("script events: the game's own ways of saying things are read")
{
    Check({"two gates and their control",
           "eternal integer Control;\nstatic integer Side;\nstatic boolean CarriedPartStarted;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nControl = 4200;\nSide = CLAN;\nendif;\n"
           "if ((isDead(Control)) and (Side <> -2)) then\n"
           "if (isGateOpen(4208)) then\nlockGateOpen(4208);\nSide = -2;\nelse\nlockGateClosed(4208);\n"
           "objectChangeSides(4208,INNER_SPHERE);\nSide = -2;\nendif;\n"
           "if (isGateOpen(4216)) then\nlockGateOpen(4216);\nSide = -2;\nelse\nlockGateClosed(4216);\n"
           "objectChangeSides(4216,INNER_SPHERE);\nSide = -2;\nendif;\n"
           "else\nif ((isCaptured(Control) == 1) and (objectSide(Control) <> Side) and (Side <> -2)) then\n"
           "objectChangeSides(4208,INNER_SPHERE);\nreleaseGateLock(4208);\nobjectChangeSides(4216,INNER_SPHERE);\n"
           "releaseGateLock(4216);\nSide = INNER_SPHERE;\nendif;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Keep #4208 and #4216 as they are\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  only if #4208 isn't open\n"
           "  - Give #4208 to the player and the allies, with the same contacts as before\n"
           "Once\n"
           "  when #4200 is destroyed\n"
           "  only if #4216 isn't open\n"
           "  - Give #4216 to the player and the allies, with the same contacts as before\n"
           "Once\n"
           "  when #4200 isn't destroyed\n"
           "  when #4200 is captured\n"
           "  - Give #4208 to the player and the allies, with the same contacts as before\n"
           "  - Let #4208 open and close by itself\n"
           "  - Give #4216 to the player and the allies, with the same contacts as before\n"
           "  - Let #4216 open and close by itself\n"});
    Check({"a place", "static Position There;\nstatic boolean CarriedPartStarted;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nThere[0] = -430.5;\nThere[1] = 430.0;\n"
           "There[2] = 0.0;\nendif;\n"
           "if (distanceToPosition(PLAYER_FORCE,There) < 75) then\nobjectCreate(520);\nendif;",
           "Once\n"
           "  when One of the player's units is within 75 m of the place at [90, 90], in any state\n"
           "  - Bring in Unit 520\n"});
    Check({"nobody is nearer than 0", "static integer A;",
           "if (distanceToObject(CLAN_FORCE,4200) < 0) then\nobjectCreate(520);\nendif;", ""});
    Check({"two reasons to wake one", "static boolean A;",
           "if (isDead(4200)) then\nsetObjectActive(900,TRUE);\nA = TRUE;\nendif;\n"
           "if (isDead(4208)) then\nsetObjectActive(900,TRUE);\nA = TRUE;\nendif;\n"
           "if (A and isDead(4216)) then\nobjectCreate(520);\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Wake Unit 900\n"
           "Once\n"
           "  when #4208 is destroyed\n"
           "  - Wake Unit 900\n"
           "Once\n"
           "  when Any of these: #4200 is destroyed; #4208 is destroyed\n"
           "  when #4216 is destroyed\n"
           "  - Bring in Unit 520\n"});
    Check({"music unless it is won", "eternal boolean Objective_0_Decided;",
           "if (isDead(4200) and (not Objective_0_Decided)) then\nSetObjectiveStatus(0,SUCCESS);\nplayBetty(4);\n"
           "VictoryLevel = VictoryLevel + 1;\nObjective_0_Decided = TRUE;\n"
           "if (VictoryLevel < 1) then\nplayDigitalMusic(3);\nendif;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Mark objective 1 (destroy all enemies) as done, with music 3\n"});
    Check({"music as it is won", "eternal boolean Objective_0_Decided;",
           "if (isDead(4200) and (not Objective_0_Decided)) then\nSetObjectiveStatus(0,SUCCESS);\nplayBetty(4);\n"
           "playDigitalMusic(3);\nVictoryLevel = VictoryLevel + 1;\nObjective_0_Decided = TRUE;\nendif;",
           "no rules: line 7: music as the mission is won"});
}

/// <summary>
/// The game knows how far away a unit is in any state, and counts one that a lance lost, or that sleeps, in its own way for
/// each question.
/// </summary>
TEST_CASE("script events: each question is of the units that the game asks it of")
{
    Check({"how far one is", "", "if (distanceToObject(900,4200) < 500) then\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when Unit 900 is within 500 m of #4200, in any state\n"
           "  - Raise a silent alarm\n"});
    Check({"how far a group is, whose units are all there", "",
           "if (distanceToObject(166,4200) < 500) then\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when Unit 908, Unit 909, Unit 910, Unit 911 or 8 more is within 500 m of #4200, in any state\n"
           "  - Raise a silent alarm\n"});
    Check({"how far a group is, of which one sleeps", "",
           "if (distanceToObject(165,4200) < 500) then\nGeneralAlarm = TRUE;\nendif;",
           "no rules: line 3: (distancetoobject(165,4200) < 500)"});
    Check({"near by the units that fight", "",
           "if (inHotSpot(900,1000.0,-1000.0,50.0)) then\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when Unit 900 is within 50 m of the place at [123, 123]\n"
           "  - Raise a silent alarm\n"});
    Check({"a lance that is all there, but for those it lost", "real[3] aPoint;",
           "aPoint[0] = 1000.0;\naPoint[1] = -1000.0;\naPoint[2] = 0.0;\n"
           "if (inArea(166,aPoint,50.0,-1)) then\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when Any of these: Unit 908 is within 50 m of the place at [123, 123]; Unit 908 is destroyed or gone\n"
           "  when Any of these: Unit 909 is within 50 m of the place at [123, 123]; Unit 909 is destroyed or gone\n"
           "  when Any of these: Unit 910 is within 50 m of the place at [123, 123]; Unit 910 is destroyed or gone\n"
           "  when Any of these: Unit 911 is within 50 m of the place at [123, 123]; Unit 911 is destroyed or gone\n"
           "  when Any of these: Unit 912 is within 50 m of the place at [123, 123]; Unit 912 is destroyed or gone\n"
           "  when Any of these: Unit 913 is within 50 m of the place at [123, 123]; Unit 913 is destroyed or gone\n"
           "  when Any of these: Unit 914 is within 50 m of the place at [123, 123]; Unit 914 is destroyed or gone\n"
           "  when Any of these: Unit 915 is within 50 m of the place at [123, 123]; Unit 915 is destroyed or gone\n"
           "  when Any of these: Unit 916 is within 50 m of the place at [123, 123]; Unit 916 is destroyed or gone\n"
           "  when Any of these: Unit 917 is within 50 m of the place at [123, 123]; Unit 917 is destroyed or gone\n"
           "  when Any of these: Unit 918 is within 50 m of the place at [123, 123]; Unit 918 is destroyed or gone\n"
           "  when Any of these: Unit 919 is within 50 m of the place at [123, 123]; Unit 919 is destroyed or gone\n"
           "  when Not all of these units are destroyed: Unit 908, Unit 909, Unit 910, Unit 911 and 8 more\n"
           "  - Raise a silent alarm\n"});
    Check({"none of them, which the game answers in its own way", "real[3] aPoint;",
           "aPoint[0] = 1000.0;\naPoint[1] = -1000.0;\naPoint[2] = 0.0;\n"
           "if (inArea(166,aPoint,50.0,0)) then\nGeneralAlarm = TRUE;\nendif;",
           "no rules: line 7: inarea(166,apoint,50,0)"});
    Check({"one by its number, never counted as gone", "",
           "if (NumWithdrawn(896) == 1) then\nGeneralAlarm = TRUE;\nendif;", ""});
    Check({"one by its number, destroyed or gone", "",
           "if (NumDeadorFled(896) == 1) then\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when Unit 896 is destroyed\n"
           "  - Raise a silent alarm\n"});
    Check({"a building among the lost", "", "if (NumDead(4200) == 1) then\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Raise a silent alarm\n"});
    Check({"one of the player's lost", "", "if (NumDead(530) == 1) then\nGeneralAlarm = TRUE;\nendif;",
           "no rules: line 3: how many are lost of a unit that the player brings"});
}

/// <summary>A gate in ruins stands open, a script can't damage one, and its damage isn't told as that of others.</summary>
TEST_CASE("script events: a gate is asked and damaged as the game does it")
{
    Check({"open, in ruins too", "", "if (isGateOpen(4400)) then\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when #4400 is open\n"
           "  - Raise a silent alarm\n"});
    Check({"damaged", "", "if (isDead(4200)) then\nsetObjectDamage(4400,100);\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Raise a silent alarm\n"});
    Check({"asked for its damage", "", "if (getObjectDamage(4400) > 50) then\nGeneralAlarm = TRUE;\nendif;",
           "no rules: line 3: (getobjectdamage(4400) > 50)"});
}

/// <summary>What the game does to a group, to a unit's side or to a stopped train isn't what it does to one unit.</summary>
TEST_CASE("script events: what the game doesn't do, no event does")
{
    Check({"a group brought in by its number", "",
           "if (isDead(4200)) then\nobjectCreate(168);\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Raise a silent alarm\n"});
    Check({"a group woken", "", "if (isDead(4200)) then\nsetObjectActive(165,TRUE);\nendif;",
           "no rules: line 4: setobjectactive(165,true)"});
    Check({"a unit's side as it is taken", "",
           "if ((isCaptured(896) == 1) and (objectSide(896) == inner_sphere)) then\nGeneralAlarm = TRUE;\nendif;",
           "no rules: line 3: (objectside(896) == 1)"});
    Check({"a contact of another kind", "", "if (isDead(4200)) then\nsetPotentialContact(4208,3);\nendif;",
           "no rules: line 4: setpotentialcontact(4208,3)"});
    Check({"a timer of next to no time", "", "if (isDead(4200)) then\nsetTimer(scenario_timer_1,0.3);\nendif;",
           "no rules: line 4: settimer(7,0.3)"});
    Check({"by its commander's number, and from 1", "",
           "if (isDead(getVehicleID(1,1,0)) and isDead(VehicleID(165,1,1))) then\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when Unit 908 is destroyed\n"
           "  when Unit 896 is destroyed\n"
           "  - Raise a silent alarm\n"});
}

/// <summary>
/// A script that goes by a counter calls its strikes as fast as the game draws, which an event does that happens all the
/// while; one that is given to the enemy each time that the player takes it happens each time.
/// </summary>
TEST_CASE("script events: what comes again as soon as it may isn't held back")
{
    Check({"strikes by a counter", "static integer Turn;",
           "Turn = Turn + 1;\nif ((inHotSpot(player_force,1000.0,-1000.0,50.0)) and (Turn == 5)) then\n"
           "callStrikeEx(508,-1,1000.0,-1000.0,0.0,TRUE,8.0);\nendif;\nif (Turn == 40) then\nTurn = 0;\nendif;",
           "All the while\n"
           "  when The mission begins\n"
           "  - Add 1 to the counter \"Turn\"\n"
           "All the while\n"
           "  when One of the player's units is within 50 m of the place at [123, 123]\n"
           "  when The counter \"Turn\" is 5\n"
           "  - Have the enemy call a small artillery strike on the place at [123, 123], in 8 seconds\n"
           "All the while\n"
           "  when The counter \"Turn\" is 40\n"
           "  - Set the counter \"Turn\" to 0\n"});
    Check({"strikes that nothing holds back", "",
           "if (inHotSpot(player_force,1000.0,-1000.0,50.0)) then\n"
           "callStrikeEx(508,-1,1000.0,-1000.0,0.0,TRUE,8.0);\nendif;",
           "no events: what is said, called or given again and again"});
}

/// <summary>
/// A building that is the player's from the start has its side in a variable, as one of the enemy's: here the enemy is who
/// takes it.
/// </summary>
TEST_CASE("script events: whose a building of the player's is, is asked as the script does")
{
    constexpr std::string_view Names =
        "eternal integer Control;\nstatic integer Side;\nstatic boolean CarriedPartStarted;";
    constexpr std::string_view Taken =
        "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nControl = 4200;\nSide = INNER_SPHERE;\nendif;\n"
        "if ((isDead(Control)) and (Side <> -2)) then\nlockGateOpen(4208);\nSide = -2;\nelse\n"
        "if ((isCaptured(Control) == 1) and (objectSide(Control) <> Side) and (Side <> -2)) then\n"
        "releaseGateLock(4208);\nSide = CLAN;\nendif;\nendif;\n";

    constexpr std::string_view Before = "Once\n"
                                        "  when #4200 is destroyed\n"
                                        "  - Keep #4208 open\n"
                                        "Each time\n"
                                        "  when #4200 isn't destroyed\n"
                                        "  when Any of these: (all of these: the switch \"side, taken\" is off; #4200 "
                                        "is captured by the enemy); (all of "
                                        "these: the switch \"side, taken\" is on; #4200 is captured by the player)\n"
                                        "  - Let #4208 open and close by itself\n"
                                        "  - Turn the switch \"side, taken\" on\n"
                                        "Once\n"
                                        "  when #4216 is destroyed\n";

    for (const auto& [asked, when] :
         {std::pair<std::string_view, std::string_view>{
              "==", "  when The switch \"side, taken\" is off\n  when #4200 isn't destroyed\n"},
          {"<>", "  when Any of these: the switch \"side, taken\" is on; #4200 is destroyed\n"}})
    {
        const std::string pass = std::format(
            "{}if ((isDead(4216)) and (Side {} INNER_SPHERE)) then\nGeneralAlarm = TRUE;\nendif;", Taken, asked);
        Check({asked, Names, pass, std::format("{}{}  - Raise a silent alarm\n", Before, when)});
    }
}

/// <summary>What an event has no name for, or would do another number of times, stays in the script.</summary>
TEST_CASE("script events: what an event can't say as the game has it stays a script")
{
    Check({"near a unit that the player brings", "",
           "if (distanceToObject(900,530) < 75) then\nGeneralAlarm = TRUE;\nendif;",
           "no rules: line 3: (distancetoobject(900,530) < 75)"});
    Check({"one, though two are asked for", "static Position There;\nstatic boolean CarriedPartStarted;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nThere[0] = 1000.0;\nThere[1] = -1000.0;\n"
           "There[2] = 0.0;\nendif;\nif (inArea(900,There,100.0,2)) then\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when Unit 900 is within 100 m of the place at [123, 123]\n"
           "  - Raise a silent alarm\n"});
    Check({"one, though none are asked for", "static Position There;",
           "if (inArea(900,There,100.0,0)) then\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when The mission begins\n"
           "  - Raise a silent alarm\n"});
    Check({"more of one building lost than of one unit", "",
           "if (NumDead(4200) > NumDead(900)) then\nGeneralAlarm = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  when Unit 900 isn't destroyed\n"
           "  - Raise a silent alarm\n"});
    Check({"strikes without a look at the room", "static boolean CarriedPartStarted;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nif (getStrikes(0,0) < 5) then\n"
           "addStrikes(0,0,1);\nendif;\naddStrikes(0,1,1);\nendif;",
           "no rules: line 9: addstrikes(0,1,1)"});
    Check({"two voices at the start", "static boolean CarriedPartStarted;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nif (isAlive(4200)) "
           "then\nplayBetty(23);\nendif;\n"
           "playBetty(22);\nendif;",
           "Once\n"
           "  when The mission begins\n"
           "  only if #4200 isn't destroyed\n"
           "  - The computer's voice: Sensor probe available\n"
           "Once\n"
           "  when The mission begins\n"
           "  - The computer's voice: Artillery available\n"});
    Check({"power by a counter that goes round", "static integer Turn;",
           "Turn = Turn + 1;\nif (Turn == 1) then\nsetObjectActive(4200,TRUE);\nendif;\nif (Turn == 2) then\n"
           "setObjectActive(4200,FALSE);\nendif;\nif (Turn == 3) then\nTurn = 0;\nendif;",
           "All the while\n"
           "  when The mission begins\n"
           "  - Add 1 to the counter \"Turn\"\n"
           "All the while\n"
           "  when The counter \"Turn\" is 1\n"
           "  - Turn on #4200\n"
           "All the while\n"
           "  when The counter \"Turn\" is 2\n"
           "  - Turn off #4200\n"
           "All the while\n"
           "  when The counter \"Turn\" is 3\n"
           "  - Set the counter \"Turn\" to 0\n"});
}

/// <summary>An event decides an objective once. A script that gives it another end later stays a script.</summary>
TEST_CASE("script events: an objective that gets another end stays in the script")
{
    constexpr std::string_view Done =
        "if (isDead(4200) and (checkObjectiveStatus(0) == 0)) then\nSetObjectiveStatus(0,SUCCESS);\nendif;\n";
    Check({"another end later", "",
           std::format("{}if (isDead(4208)) then\nSetObjectiveStatus(0,FAILED);\nendif;", Done),
           "no rules: line 7: objective 1 gets another end"});
    Check({"another end than at the start", "static boolean CarriedPartStarted;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nSetObjectiveStatus(0,SUCCESS);\nendif;\n"
           "if (isDead(4208)) then\nSetObjectiveStatus(0,FAILED);\nendif;",
           "no rules: line 9: objective 1 gets another end"});
    Check({"by a flag of its own", "static boolean Decided;",
           "if (isDead(4200) and (not Decided)) then\nSetObjectiveStatus(0,SUCCESS);\nDecided = TRUE;\nendif;\n"
           "if (isDead(4208) and (not Decided)) then\nSetObjectiveStatus(0,FAILED);\nDecided = TRUE;\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  when The switch \"Decided\" is off\n"
           "  - Mark objective 1 (destroy all enemies) as done, without a voice or music\n"
           "  - Turn the switch \"Decided\" on\n"
           "Once\n"
           "  when #4208 is destroyed\n"
           "  when The switch \"Decided\" is off\n"
           "  - Mark objective 1 (destroy all enemies) as failed, without a voice or music\n"
           "  - Turn the switch \"Decided\" on\n"});
    Check({"by a flag of its own, and as the player has nobody left", "static boolean Decided;",
           "if (isDead(4200) and (not Decided)) then\nSetObjectiveStatus(0,SUCCESS);\nDecided = TRUE;\nendif;\n"
           "if (isDead(4208) and (not Decided)) then\nSetObjectiveStatus(0,FAILED);\nDecided = TRUE;\nendif;\n"
           "if (PlayerForceDead) then\nSetObjectiveStatus(0,FAILED);\nendif;",
           "Once\n"
           "  when #4200 is destroyed\n"
           "  when The switch \"Decided\" is off\n"
           "  - Mark objective 1 (destroy all enemies) as done, without a voice or music\n"
           "  - Turn the switch \"Decided\" on\n"
           "Once\n"
           "  when #4208 is destroyed\n"
           "  when The switch \"Decided\" is off\n"
           "  - Mark objective 1 (destroy all enemies) as failed, without a voice or music\n"
           "  - Turn the switch \"Decided\" on\n"
           "All the while\n"
           "  when All of the player's units are destroyed or gone\n"
           "  - Mark objective 1 (destroy all enemies) as failed, without a voice or music\n"});
    Check({"while a building that starts as the player's stands",
           "static boolean CarriedPartStarted;\nstatic integer HQAlignment;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nHQAlignment = INNER_SPHERE;\nendif;\n"
           "if (isDead(4216)) then\nHQAlignment = -2;\nendif;\n"
           "if (isDead(4200) and (HQAlignment <> INNER_SPHERE)) then\nSetObjectiveStatus(0,SUCCESS);\nendif;",
           "no rules: line 12: (hqalignment <> 1)"});
    Check({"while a building stands that may start as the player's",
           "static boolean CarriedPartStarted;\nstatic integer HQAlignment;",
           "if (not CarriedPartStarted) then\nCarriedPartStarted = TRUE;\nHQAlignment = objectSide(4216);\nendif;\n"
           "if (isDead(4216)) then\nHQAlignment = -2;\nendif;\n"
           "if (isDead(4200) and (HQAlignment <> INNER_SPHERE)) then\nSetObjectiveStatus(0,SUCCESS);\nendif;",
           "no rules: line 12: (hqalignment <> 1)"});
    Check({"by a flag that is set back", "static boolean Decided;",
           "if (isDead(4200) and (not Decided)) then\nSetObjectiveStatus(0,SUCCESS);\nDecided = TRUE;\nendif;\n"
           "if (isDead(4208) and (not Decided)) then\nSetObjectiveStatus(0,FAILED);\nDecided = TRUE;\nendif;\n"
           "if (isDead(4216)) then\nDecided = FALSE;\nendif;",
           "no rules: line 13: objective 1 gets another end"});
    Check({"only while it has none", "",
           std::format("{}if (isDead(4208) and (checkObjectiveStatus(0) == 0)) then\n"
                       "SetObjectiveStatus(0,FAILED);\nendif;",
                       Done),
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Mark objective 1 (destroy all enemies) as done, without a voice or music\n"
           "Once\n"
           "  when #4208 is destroyed\n"
           "  - Mark objective 1 (destroy all enemies) as failed, without a voice or music\n"});
    Check({"as the player has nobody left", "",
           std::format("{}if (PlayerForceDead) then\nSetObjectiveStatus(0,FAILED);\nendif;", Done),
           "Once\n"
           "  when #4200 is destroyed\n"
           "  - Mark objective 1 (destroy all enemies) as done, without a voice or music\n"
           "All the while\n"
           "  when All of the player's units are destroyed or gone\n"
           "  - Mark objective 1 (destroy all enemies) as failed, without a voice or music\n"});
}

#endif
