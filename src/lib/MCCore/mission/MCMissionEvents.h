#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): a mission's events as its map maker writes them: when one
// happens, only if what else is so, and what it does. Here they are plain values with the names of the mission's things;
// MCMissionSource.h's text has them, and MCEventsScript.h makes the game's script of them. Only the standard library: the
// map editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "mission/MCMissionForce.h"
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
    // From here on a solo mission's alone (MCIsForSolo): what 1998's scripts keep and count.
    /// <summary>A switch, which events turn on and off, is on or off.</summary>
    Switch = 13,
    /// <summary>A counter, which events set and change, has so many.</summary>
    Counter = 14,
    /// <summary>A timer that an event started has so many seconds left, or none.</summary>
    Timer = 15,
    /// <summary>The alarm was raised, so many seconds ago or more, or wasn't.</summary>
    Alarm = 16,
    /// <summary>Units were destroyed, withdrew or were captured.</summary>
    UnitsLost = 17,
    AllOf = 18,
    /// <summary>A gate stands open, or closed.</summary>
    Gate = 19,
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
    // These too (MCIsForSolo).
    Switch = 18,
    Counter = 19,
    /// <summary>Starts a timer, again if it runs.</summary>
    Timer = 20,
    /// <summary>Turns turrets, sensors and generators on or off.</summary>
    Power = 21,
    /// <summary>Shows one of a building's pictures: 1998's barracks have lights, its transmitters turn.</summary>
    Animation = 22,
    Sound = 23,
    /// <summary>Gives the player strikes to call.</summary>
    Support = 24,
    /// <summary>Has buildings be contacts, which a side sees and aims at, or not.</summary>
    Contact = 25,
    /// <summary>Closes repair bays.</summary>
    CloseBay = 26,
    /// <summary>Ends the mission, won or lost.</summary>
    End = 27,
    /// <summary>Has a building or a vehicle hold parts, which are the player's once it is captured.</summary>
    Salvage = 28,
};

/// <summary>
/// Whether only a solo mission's events may have <paramref name="ask"/> or <paramref name="act"/>: a match's games follow
/// what the host's says, which these were not made for.
/// </summary>
constexpr bool MCIsForSolo(MCEventAsk ask)
{
    return ask >= MCEventAsk::Switch;
}

constexpr bool MCIsForSolo(MCEventAct act)
{
    return act >= MCEventAct::TrainSpeed;
}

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
    /// <summary>It stays as it is then, open or closed.</summary>
    AsItIs = 3,
};

/// <summary>How a counter is compared, by <see cref="MCEventWords::Compares"/>.</summary>
enum class MCEventCompare : int32_t
{
    AtLeast = 0,
    AtMost = 1,
    Exactly = 2,
};

/// <summary>How units were lost, by <see cref="MCEventWords::Losses"/>.</summary>
enum class MCUnitLoss : int32_t
{
    Destroyed = 0,
    DestroyedOrWithdrawn = 1,
    Captured = 2,
    Withdrawn = 3,
};

/// <summary>What an event does to a counter, by <see cref="MCEventWords::Changes"/>.</summary>
enum class MCCounterChange : int32_t
{
    Add = 0,
    Set = 1,
    /// <summary>It gets a number from 0 to the one given, by chance.</summary>
    ByChance = 2,
};

/// <summary>How an event ends the mission, by <see cref="MCEventWords::Ends"/>.</summary>
enum class MCEventEnding : int32_t
{
    Won = 0,
    Lost = 1,
    /// <summary>What the player has done by then says.</summary>
    ByObjectives = 2,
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
    inline constexpr std::array<std::string_view, 20> Asks = {
        "time",    "time left", "captured", "destroyed",  "damaged", "near",     "units left",
        "after",   "objective", "chance",   "any of",     "not",     "fighting", "switch",
        "counter", "timer",     "alarm",    "units lost", "all of",  "gate"};
    inline constexpr std::array<std::string_view, 29> Acts = {"wait",        "wake",       "bring in",
                                                              "say",         "voice",      "alarm",
                                                              "destroy",     "damage",     "side",
                                                              "capture",     "gate",       "objective",
                                                              "reveal",      "marker",     "strike",
                                                              "orders",      "earthquake", "train speed",
                                                              "switch",      "counter",    "timer",
                                                              "power",       "animation",  "sound",
                                                              "support",     "contact",    "close repair bay",
                                                              "end mission", "salvage"};
    inline constexpr std::array<std::string_view, 4> Gates = {"open", "closed", "free", "as it is"};
    inline constexpr std::array<std::string_view, 3> MatchForces = {"team 1", "team 2", "third side"};
    inline constexpr std::array<std::string_view, 3> SoloForces = {"player", "enemy", "allied"};
    /// <summary>To whom a solo mission shows a place.</summary>
    inline constexpr std::array<std::string_view, 2> SoloShown = {"player", "enemy"};
    // Two words each: what is so, and what isn't.
    inline constexpr std::array<std::string_view, 2> Done = {"done", "failed"};
    inline constexpr std::array<std::string_view, 2> OnOff = {"on", "off"};
    inline constexpr std::array<std::string_view, 2> Shown = {"shown", "hidden"};
    inline constexpr std::array<std::string_view, 2> Raised = {"raised", "not raised"};
    /// <summary>What an event does to a counter.</summary>
    inline constexpr std::array<std::string_view, 3> Changes = {"add", "set", "by chance"};
    inline constexpr std::array<std::string_view, 3> Ends = {"won", "lost", "by its objectives"};
    inline constexpr std::array<std::string_view, 2> OpenOrClosed = {"open", "closed"};
    inline constexpr std::array<std::string_view, 3> Compares = {"at least", "at most", "exactly"};
    inline constexpr std::array<std::string_view, 4> Losses = {"destroyed", "destroyed or withdrawn", "captured",
                                                               "withdrawn"};
    /// <summary>Whose strike it is, in a solo mission: the enemy's falls only on a place that one of theirs sees.</summary>
    inline constexpr std::array<std::string_view, 2> Callers = {"map", "enemy"};
    /// <summary>The strikes a player calls, by their numbers in the game's scripts, and any of the first three.</summary>
    inline constexpr std::array<std::string_view, 5> Supports = {"small artillery", "large artillery", "sensor probe",
                                                                 "camera drone", "by chance"};
    /// <summary>The sounds that 1998's missions play, and their numbers in the game.</summary>
    inline constexpr std::array<std::string_view, 4> Sounds = {"alarm", "perimeter alarm", "transmitter",
                                                               "orbital gun"};
    inline constexpr std::array<int32_t, 4> SoundNumbers = {18, 20, 44, 40};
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
    inline constexpr int32_t Within = 5000;
    inline constexpr int32_t WithinStart = 100;
    inline constexpr int32_t QuakeWithinStart = 500;
    /// <summary>How far a place can be from the middle of its cell, in the map's units: anywhere in it.</summary>
    inline constexpr int32_t Shift = 30;
    /// <summary>An earthquake's strength, in percent.</summary>
    inline constexpr int32_t Strength = 100;
    /// <summary>The top speed of every train car of the game (its "TopSpeed"), in meters a second.</summary>
    inline constexpr int32_t TrainSpeed = 45;
    /// <summary>A counter's furthest value from 0, of what is added to it too.</summary>
    inline constexpr int32_t Count = 999999;
    /// <summary>The most that chance gives a counter: of many more, the game's dice come round to less than none.</summary>
    inline constexpr int32_t Chance = 9999;
    /// <summary>The last of the moving pictures that a building of the game's may have; -1 is its plain one.</summary>
    inline constexpr int32_t Animation = 20;
    /// <summary>The number of the last of the game's sounds.</summary>
    inline constexpr int32_t Sound = 255;
    /// <summary>The number of the last of the lines that the game's computer says, and of the last of its music.</summary>
    inline constexpr int32_t Spoken = 37;
    inline constexpr int32_t Music = 49;
    /// <summary>How long a strike may take to fall, in seconds: the game has none fall sooner.</summary>
    inline constexpr int32_t SoonestStrike = 3;
    inline constexpr int32_t StrikeDelay = 60;
    /// <summary>The most strikes of a kind that a player has (MAX_STRIKES).</summary>
    inline constexpr int32_t Strikes = 5;
    inline constexpr int32_t Units = 384;
    /// <summary>Of one part that a building or a vehicle holds.</summary>
    inline constexpr int32_t Salvage = 255;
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
    /// How many at least (0 for all of what is destroyed or lost; one unit near or fighting), or at most left; the damage or
    /// chance in percent; what a counter has; the objective's number in its team's list, from 1, or less for one that is gone.
    /// </summary>
    int32_t Number = 0;
    MCEventCompare Compare = MCEventCompare::AtLeast;
    MCUnitLoss Loss = MCUnitLoss::Destroyed;
    /// <summary>
    /// The train that is near, whose engine counts, in place of units; or the one whose cars are destroyed, in place of
    /// buildings. 0 for none.
    /// </summary>
    int32_t Train = 0;
    /// <summary>Which of the train's cars, from 1, its engine.</summary>
    std::vector<int32_t> Cars;
    /// <summary>The team whose objective it is, from 0.</summary>
    int32_t Team = 0;
    /// <summary>Whether it's the first of its kind's two words: done, on, open.</summary>
    bool IsDone = true;
    /// <summary>Whether only units that are awake count among those left.</summary>
    bool IsAwake = false;
    /// <summary>
    /// Whether a unit counts as near in any state: asleep, without power, destroyed or gone, where it is, as a script's
    /// distance to it does. Of a whole side, those in play that aren't asleep.
    /// </summary>
    bool IsAnyState = false;
    /// <summary>The event it comes after, or the name of the switch, counter or timer.</summary>
    std::string Event;
    /// <summary>What any of is needed, or the one that must not be so.</summary>
    std::vector<MCEventCondition> Among;

    bool operator==(const MCEventCondition& other) const;
};

/// <summary>Something an event does. Which of its values count, its kind says (<see cref="MCEventAct"/>).</summary>
struct MCEventAction
{
    MCEventAct Act = MCEventAct::Wait;
    /// <summary>How long; for a strike, until it falls, or 0 for the usual.</summary>
    int32_t Seconds = 0;
    /// <summary>The buildings, walls or bridges, or the place (one); what may be captured or holds parts, vehicles too.</summary>
    std::vector<MCEventThing> Things;
    std::vector<std::string> Units;
    /// <summary>What the units are to do from then on, in place of the orders they have.</summary>
    std::vector<MCMissionOrders> Orders;
    std::string Line;
    /// <summary>
    /// The name of the switch, counter or timer, of the counter whose number a building's picture is, or of the unit that a
    /// marker follows.
    /// </summary>
    std::string Named;
    /// <summary>
    /// The team it's for (none for everyone), or whose objective it is. A place that a solo mission shows is for the player,
    /// or for the enemy, and its strike the map's own or the enemy's: MCEventForce::Second.
    /// </summary>
    std::optional<int32_t> Team;
    /// <summary>
    /// The line's place among the voices, the damage or an earthquake's strength in percent, a train's speed in meters a
    /// second (0 stops it), what a counter gets, a building's picture, a sound's number, how many strikes, how far from its
    /// place a strike may fall, in meters, or the objective's number, from 1, or less for one that is gone.
    /// </summary>
    int32_t Number = 0;
    /// <summary>What is said and played as an objective is done or failed, by the game's numbers; 0 for the usual.</summary>
    int32_t Spoken = 0;
    int32_t Music = 0;
    /// <summary>Whether sensors find a contact too: one that they don't is only seen.</summary>
    bool OnSensors = false;
    MCCounterChange Change = MCCounterChange::Add;
    MCEventEnding Ending = MCEventEnding::Won;
    /// <summary>The parts that a building or a vehicle holds.</summary>
    std::vector<MCNamedCount> Parts;
    /// <summary>Which strikes the player gets (<see cref="MCEventWords::Supports"/>).</summary>
    int32_t Support = 0;
    /// <summary>
    /// Whether the alarm is raised without its sound: the units on guard hear of it all the same. Or whether a building goes
    /// to a side without being a contact then, or units come in asleep.
    /// </summary>
    bool IsSilent = false;
    /// <summary>Whether it's the first of its kind's two words: on, allowed, done, large artillery.</summary>
    bool IsFirst = true;
    /// <summary>The side a building goes to (MCMapSide).</summary>
    int32_t Side = 0;
    MCGateState Gate = MCGateState::Open;
    int32_t Within = MCEventLimit::WithinStart;
    std::optional<MCMapCell> At;
    /// <summary>
    /// The train whose speed it sets, or whose engine a marker follows (MCMissionTrainCar::Train); 0 for none.
    /// </summary>
    int32_t Train = 0;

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
    /// <summary>Whether it can happen more than once: each time its "when" becomes true.</summary>
    bool Again = false;
    /// <summary>
    /// Whether it happens all the while its "when" and its "only if" are true, each time the game looks, once for each
    /// picture it draws: a solo mission's alone. It has no waits.
    /// </summary>
    bool Always = false;

    bool operator==(const MCMissionEvent&) const = default;
};

/// <summary>
/// The names of the buildings <paramref name="events"/> are about, each once, among those of the units their orders are.
/// </summary>
std::vector<std::string> MCBuildingsOfEvents(const std::vector<MCMissionEvent>& events);

/// <summary>The names of everything <paramref name="events"/> are about, buildings and units, each once.</summary>
std::vector<std::string> MCNamesInEvents(const std::vector<MCMissionEvent>& events);

/// <summary>Whether one of <paramref name="events"/> brings the unit in asleep, for another to wake.</summary>
bool MCIsBroughtInAsleep(const std::vector<MCMissionEvent>& events, const std::string& unit);

/// <summary>The names of <paramref name="kind"/>, switches, counters or timers, that <paramref name="events"/> have.</summary>
std::vector<std::string> MCKeptInEvents(const std::vector<MCMissionEvent>& events, MCEventAct kind);

/// <summary>
/// The names of the buildings <paramref name="events"/> take from a side or give one, each once: those they wait to see
/// captured, let be captured, or put on a side, and those the orders they give wait for.
/// </summary>
std::vector<std::string> MCBuildingsTaken(const std::vector<MCMissionEvent>& events);
