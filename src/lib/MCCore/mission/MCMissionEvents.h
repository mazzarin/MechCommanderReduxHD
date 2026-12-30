#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): a mission's events as its map maker writes them: when one
// happens, only if what else is so, and what it does. Here they are plain values with the names of the mission's things;
// MCMissionSource.h's text has them, and MCEventsScript.h makes the game's script of them. Only the standard library: the
// map editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "mission/MCMissionOrders.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// <summary>What a condition of an event asks, by <see cref="MCEventWords::Asks"/>.</summary>
enum class MCEventAsk : int32_t
{
    Time = 0,
    TimeLeft = 1,
    Captured = 2,
    Destroyed = 3,
    Damaged = 4,
    Near = 5,
    UnitsLeft = 6,
    After = 7,
    Objective = 8,
    Chance = 9,
    AnyOf = 10,
    Not = 11,
    /// <summary>Units have an enemy they attack, their target.</summary>
    Fighting = 12,
};

/// <summary>What an event does, by <see cref="MCEventWords::Acts"/>.</summary>
enum class MCEventAct : int32_t
{
    Wait = 0,
    Wake = 1,
    BringIn = 2,
    Say = 3,
    Voice = 4,
    Alarm = 5,
    Destroy = 6,
    Damage = 7,
    Side = 8,
    Capture = 9,
    Gate = 10,
    Objective = 11,
    Reveal = 12,
    Marker = 13,
    Strike = 14,
    Orders = 15,
    Earthquake = 16,
    /// <summary>A solo mission's alone, as its trains are (MCMissionTrainCar).</summary>
    TrainSpeed = 17,
};

/// <summary>Whether a match map with <paramref name="act"/> needs a game that makes it (MCMatchFeature::Disasters).</summary>
constexpr bool MCIsDisaster(MCEventAct act)
{
    return act == MCEventAct::Strike || act == MCEventAct::Earthquake;
}

/// <summary>What a gate is told, by <see cref="MCEventWords::Gates"/>.</summary>
enum class MCGateState : int32_t
{
    Open = 0,
    Closed = 1,
    Free = 2,
};

/// <summary>Whose units a condition is about, by <see cref="MCEventWords::MatchForces"/> or SoloForces.</summary>
namespace MCEventForce
{
    inline constexpr int32_t First = 0;
    inline constexpr int32_t Second = 1;
    /// <summary>A match's third side, or a solo mission's allies.</summary>
    inline constexpr int32_t Third = 2;
}

/// <summary>The words an event's text says its choices in, by their values.</summary>
namespace MCEventWords
{
    inline constexpr std::array<std::string_view, 13> Asks = {
        "time",  "time left", "captured", "destroyed", "damaged", "near",    "units left",
        "after", "objective", "chance",   "any of",    "not",     "fighting"};
    inline constexpr std::array<std::string_view, 18> Acts = {
        "wait",    "wake", "bring in",  "say",    "voice",  "alarm",  "destroy", "damage",     "side",
        "capture", "gate", "objective", "reveal", "marker", "strike", "orders",  "earthquake", "train speed"};
    inline constexpr std::array<std::string_view, 3> Gates = {"open", "closed", "free"};
    inline constexpr std::array<std::string_view, 3> MatchForces = {"team 1", "team 2", "third side"};
    inline constexpr std::array<std::string_view, 3> SoloForces = {"player", "enemy", "allied"};
    /// <summary>To whom a solo mission shows a place.</summary>
    inline constexpr std::array<std::string_view, 2> SoloShown = {"player", "enemy"};
    // Two words each: what is so, and what isn't.
    inline constexpr std::array<std::string_view, 2> Done = {"done", "failed"};
    inline constexpr std::array<std::string_view, 2> OnOff = {"on", "off"};
    inline constexpr std::array<std::string_view, 2> Allowed = {"allowed", "refused"};
    inline constexpr std::array<std::string_view, 2> Strikes = {"large artillery", "small artillery"};
    /// <summary>The computer's spoken lines, and their numbers in the game (MisConst.abi's BETTY_ names).</summary>
    inline constexpr std::array<std::string_view, 7> Voices = {
        "objective complete",  "objective failed",    "secondary objective failed", "two minutes left",
        "thirty seconds left", "artillery available", "sensor probe available"};
    inline constexpr std::array<int32_t, 7> VoiceNumbers = {4, 3, 37, 8, 7, 22, 23};
}

/// <summary>The limits of an event's values.</summary>
namespace MCEventLimit
{
    /// <summary>Of a mission's events, and of what one asks and does.</summary>
    inline constexpr size_t Events = 200;
    inline constexpr size_t Conditions = 20;
    inline constexpr size_t Actions = 50;
    /// <summary>The names one condition or action has.</summary>
    inline constexpr size_t Things = 60;
    /// <summary>What the battle's chat page shows of a line.</summary>
    inline constexpr size_t Line = 100;
    /// <summary>In meters.</summary>
    inline constexpr int32_t Within = 2000;
    inline constexpr int32_t WithinStart = 100;
    inline constexpr int32_t QuakeWithinStart = 500;
    /// <summary>How far a place can be from the middle of its cell, in the map's units: anywhere in it.</summary>
    inline constexpr int32_t Shift = 30;
    /// <summary>An earthquake's strength, in percent.</summary>
    inline constexpr int32_t Strength = 100;
    /// <summary>The top speed of every train car of the game (its "TopSpeed"), in meters a second.</summary>
    inline constexpr int32_t TrainSpeed = 45;
    inline constexpr int32_t Units = 384;
}

/// <summary>
/// A building by its name, or a wall or bridge by its cell. A place is either: a building's, or a cell's, so far from its
/// middle, in the map's units.
/// </summary>
struct MCEventThing
{
    std::string Name;
    std::optional<MCMapCell> Cell;
    int32_t ShiftX = 0;
    int32_t ShiftY = 0;

    bool operator==(const MCEventThing&) const = default;
};

/// <summary>Something that is so or isn't. Which of its values count, its kind says (<see cref="MCEventAsk"/>).</summary>
struct MCEventCondition
{
    MCEventAsk Ask = MCEventAsk::Time;
    /// <summary>The seconds of the mission's clock, of the time left, or since an event.</summary>
    int32_t Seconds = 0;
    /// <summary>What is captured (one), destroyed, damaged (one) or near (one building, or any place).</summary>
    std::vector<MCEventThing> Things;
    /// <summary>Whose capture, or whose units (MCEventForce); none for anyone's, or for the units named.</summary>
    std::optional<int32_t> Force;
    std::vector<std::string> Units;
    /// <summary>How near, in meters.</summary>
    int32_t Within = MCEventLimit::WithinStart;
    /// <summary>
    /// How many at least (0 for all of what is destroyed; one unit near or fighting), or at most left; the damage or chance in
    /// percent; the objective's number in its team's list, from 1, or less for one that is gone.
    /// </summary>
    int32_t Number = 0;
    /// <summary>The team whose objective it is, from 0.</summary>
    int32_t Team = 0;
    bool IsDone = true;
    /// <summary>The event it comes after.</summary>
    std::string Event;
    /// <summary>What any of is needed, or the one that must not be so.</summary>
    std::vector<MCEventCondition> Among;

    bool operator==(const MCEventCondition& other) const;
};

/// <summary>Something an event does. Which of its values count, its kind says (<see cref="MCEventAct"/>).</summary>
struct MCEventAction
{
    MCEventAct Act = MCEventAct::Wait;
    int32_t Seconds = 0;
    /// <summary>The buildings, walls or bridges, or the place (one).</summary>
    std::vector<MCEventThing> Things;
    std::vector<std::string> Units;
    /// <summary>What the units are to do from then on, in place of the orders they have.</summary>
    std::vector<MCMissionOrders> Orders;
    std::string Line;
    /// <summary>
    /// The team it's for (none for everyone), or whose objective or strike it is. A place that a solo mission shows is for
    /// the player, or for the enemy: MCEventForce::Second.
    /// </summary>
    std::optional<int32_t> Team;
    /// <summary>
    /// The line's place among the voices, the damage or an earthquake's strength in percent, a train's speed in meters a
    /// second (0 stops it), or the objective's number, from 1, or less for one that is gone.
    /// </summary>
    int32_t Number = 0;
    /// <summary>Whether it's the first of its kind's two words: on, allowed, done, large artillery.</summary>
    bool IsFirst = true;
    /// <summary>The side a building goes to (MCMapSide).</summary>
    int32_t Side = 0;
    MCGateState Gate = MCGateState::Open;
    int32_t Within = MCEventLimit::WithinStart;
    std::optional<MCMapCell> At;
    /// <summary>The train whose speed it sets (MCMissionTrainCar::Train).</summary>
    int32_t Train = 1;

    bool operator==(const MCEventAction&) const = default;
};

/// <summary>An event: what it waits for, what else must be so then, and what it does.</summary>
struct MCMissionEvent
{
    std::string Name;
    /// <summary>All of them: "any of" is one.</summary>
    std::vector<MCEventCondition> When;
    std::vector<MCEventCondition> OnlyIf;
    std::vector<MCEventAction> Do;
    /// <summary>Whether it can happen more than once.</summary>
    bool Again = false;

    bool operator==(const MCMissionEvent&) const = default;
};

/// <summary>
/// The names of the buildings <paramref name="events"/> are about, each once, among those of the units their orders are.
/// </summary>
std::vector<std::string> MCBuildingsOfEvents(const std::vector<MCMissionEvent>& events);

/// <summary>The names of everything <paramref name="events"/> are about, buildings and units, each once.</summary>
std::vector<std::string> MCNamesInEvents(const std::vector<MCMissionEvent>& events);

/// <summary>
/// The names of the buildings <paramref name="events"/> take from a side or give one, each once: those they wait to see
/// captured, let be captured, or put on a side, and those the orders they give wait for.
/// </summary>
std::vector<std::string> MCBuildingsTaken(const std::vector<MCMissionEvent>& events);
