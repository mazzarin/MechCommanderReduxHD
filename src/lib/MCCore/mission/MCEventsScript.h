#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): a mission's events as its script plays them. An event
// happens the moment its "when" becomes true, if its "only if" is then true too, and does its things in order, with waits
// between. The map editor writes the pieces made here into the mission's script: variables, a function or three an event,
// and the checks its main code runs every time.
//
// In a match every game follows the events, and the host's says when one happens: a message to every game, which then
// does it and marks it the same way, so the game that becomes the host carries on from its own marks. What only the
// host's game may do (damage, artillery) only it does; the game sends that by itself.
//
// It takes the map's facts as numbers and has nothing of the editor in it. Only the standard library: the map editor
// builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "mission/MCMissionEvents.h"
#include "mission/MCScriptPlace.h"

#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>Everyone, where a team is asked for.</summary>
inline constexpr int32_t MCEveryTeam = -1;
/// <summary>
/// callStrikeEx's target for the map's own strike, an event's: no side's, spending none, wherever it falls. 1998's scripts
/// all give -1, a side's strike on a place it sees.
/// </summary>
inline constexpr int32_t MCMapStrikeTarget = -2;

/// <summary>callStrikeEx's strikes, for <see cref="MCMapStrikeTarget"/>.</summary>
namespace MCMapStrike
{
    // None is a side's strike's (MCTacticalInterface's StrikeTypes), so a game without the map's own does nothing: a
    // strike there would be the player's, out of those they have.
    /// <summary>An earthquake: its height is its radius in metres and its delay its strength in percent.</summary>
    inline constexpr int32_t Earthquake = 1000;
    /// <summary>Large and small artillery.</summary>
    inline constexpr int32_t Large = 1001;
    inline constexpr int32_t Small = 1002;
}

/// <summary>callStrikeEx's strikes of a side (MCTacticalInterface's).</summary>
namespace MCSideStrike
{
    inline constexpr int32_t Large = 507;
    inline constexpr int32_t Small = 508;
}

/// <summary>
/// The variable a script with an earthquake has: the game reads the rumble's sound as the mission loads, not as it starts.
/// </summary>
inline constexpr std::string_view MCMayQuakeName = "MayQuake";

/// <summary>Any side, where a condition may ask for one: the game's own numbers are 1, -1 and 3, and 0 for neutral.</summary>
inline constexpr int32_t MCAnySide = -99;
/// <summary>A solo mission's allies as the captors of a building, which is then of the player's side, 1, as they are.</summary>
inline constexpr int32_t MCAlliedCaptors = 2;

/// <summary>Units a script asks about: a force by its name (<see cref="MCScriptForces"/>), or each by its part number.</summary>
struct MCScriptUnits
{
    std::string_view Force;
    std::vector<int32_t> Parts;
};

/// <summary>A condition with the map's facts for its names. A part number of 0 is of something no longer on the map.</summary>
struct MCScriptAsk
{
    MCEventAsk Ask{};
    /// <summary>The seconds of a time, the time left, or since an event.</summary>
    int32_t Seconds = 0;
    /// <summary>What must be captured (one), destroyed, or damaged (one).</summary>
    std::vector<int32_t> Parts;
    /// <summary>Whether what must be damaged is a gate.</summary>
    bool IsGate = false;
    /// <summary>The side it is captured by, or <see cref="MCAlliedCaptors"/>; <see cref="MCAnySide"/> for any.</summary>
    int32_t Side = MCAnySide;
    /// <summary>The place units are near, and how near, in metres; or the unit whose place it is, by its part number.</summary>
    MCScriptPlace At;
    int32_t Beside = 0;
    int32_t Within = 0;
    MCScriptUnits Who;
    /// <summary>Whether who is near is a train's engine, which has no pilot.</summary>
    bool IsTrain = false;
    /// <summary>
    /// How many are destroyed or near at least (0 for all), or left at most; the damage or the chance in percent; the
    /// place, from 0, of an objective among the mission's or of an event among the events.
    /// </summary>
    int32_t Number = 0;
    MCEventCompare Compare = MCEventCompare::AtLeast;
    MCUnitLoss Loss = MCUnitLoss::Destroyed;
    /// <summary>Whether units that are asleep don't count among those left.</summary>
    bool IsAwake = false;
    /// <summary>Whether a unit is near in any state, even asleep or destroyed.</summary>
    bool IsAnyState = false;
    /// <summary>The variable of a switch, counter or timer (MCKeptNames).</summary>
    std::string Variable;
    /// <summary>Whether an objective is done, or failed; a switch is on; the alarm was raised; a gate stands open.</summary>
    bool IsDone = true;
    /// <summary>What any of is needed, or the one that must not be.</summary>
    std::vector<MCScriptAsk> Among;
};

/// <summary>A part that a building or a vehicle holds, by its number in the game, and how many.</summary>
struct MCScriptSalvage
{
    int32_t Part = 0;
    int32_t Count = 0;
};

/// <summary>A thing an event does, with the map's facts for its names.</summary>
struct MCScriptAct
{
    MCEventAct Act{};
    /// <summary>How long a wait or a timer is; or until a strike falls, 0 for the usual.</summary>
    int32_t Seconds = 0;
    /// <summary>The things' and units' part numbers; for orders, the units' numbers in the orders' script.</summary>
    std::vector<int32_t> Parts;
    /// <summary>What is said, in the game's letters.</summary>
    std::string Text;
    /// <summary>
    /// The variable of a switch, counter or timer (MCKeptNames), or of the counter that has a building's picture.
    /// </summary>
    std::string Variable;
    /// <summary>The team it is for, or whose objective it is: 0, 1 or <see cref="MCEveryTeam"/>.</summary>
    int32_t Team = MCEveryTeam;
    /// <summary>
    /// The spoken line, the damage or an earthquake's strength in percent, a train's speed in meters a second, what a
    /// counter gets, a building's picture, a sound, how many strikes, how far from its place a strike may fall, in map
    /// units, the objective's place among the mission's, or the orders' number (MCScriptGivenOrders).
    /// </summary>
    int32_t Number = 0;
    /// <summary>What is said and played for an objective, by the game's numbers; 0 for the usual.</summary>
    int32_t Spoken = 0;
    int32_t Music = 0;
    MCCounterChange Change = MCCounterChange::Add;
    MCEventEnding Ending = MCEventEnding::Won;
    std::vector<MCScriptSalvage> Salvage;
    /// <summary>The strikes the player gets (MCEventWords::Supports).</summary>
    int32_t Support = 0;
    /// <summary>
    /// Whether the alarm, a switch or a building's power is on, a building may be captured or is a contact, an objective is
    /// done, or a strike is a large one.
    /// </summary>
    bool IsOn = true;
    /// <summary>
    /// Whether the alarm makes no sound, what changes sides is no contact then, or the units brought in are asleep.
    /// </summary>
    bool IsSilent = false;
    bool OnSensors = false;
    int32_t Side = 0;
    MCGateState Gate = MCGateState::Free;
    /// <summary>The place; or the unit or the train's engine whose place it is, by its part number.</summary>
    MCScriptPlace At;
    int32_t Beside = 0;
    int32_t Within = 0;
};

/// <summary>An event with the map's facts for its names.</summary>
struct MCScriptEvent
{
    std::string Name;
    /// <summary>All of them must be true, for it to happen or at that moment.</summary>
    std::vector<MCScriptAsk> When;
    std::vector<MCScriptAsk> OnlyIf;
    std::vector<MCScriptAct> Do;
    bool Again = false;
    /// <summary>Whether it happens all the while: a solo mission's alone.</summary>
    bool Always = false;
};

/// <summary>
/// An objective as the events' script needs it: whose it is, whether the team must reach it, and whether what is done
/// counts only once the one above it is won or lost.
/// </summary>
struct MCScriptObjective
{
    int32_t Team = 0;
    bool IsPrimary = true;
    bool AfterPrevious = false;
    /// <summary>The buildings it asks to capture or hold.</summary>
    std::vector<int32_t> Captures;
};

/// <summary>A variable of the mission's script.</summary>
struct MCScriptVariable
{
    std::string_view Type;
    std::string Name;
    std::string Start;
};

/// <summary>The part numbers of the repair bays that <paramref name="events"/> close.</summary>
std::set<int32_t> MCBaysClosedBy(const std::vector<MCScriptEvent>& events);

/// <summary>The scripts' names of the numbers a test play reads for each event (<see cref="MCEventsScript::VariableOf"/>).</summary>
namespace MCEventCount
{
    /// <summary>How often it happened.</summary>
    inline constexpr std::string_view Times = "Times";
    /// <summary>How often its "only if" stopped it, and which of them, from 1, the last time.</summary>
    inline constexpr std::string_view Stops = "Stops";
    inline constexpr std::string_view Why = "Why";
    /// <summary>Which of its "when", from 1, was the first untrue one when last looked at; 0 for none.</summary>
    inline constexpr std::string_view Unmet = "Unmet";
}

/// <summary>The pieces of a mission's script that play its events.</summary>
class MCEventsScript
{
public:
    /// <summary>
    /// <paramref name="events"/> of a match's script or a solo mission's, whose objectives are
    /// <paramref name="objectives"/>, in the script's order; <paramref name="awaited"/> are the buildings whose capture its
    /// units' orders wait for.
    /// </summary>
    MCEventsScript(std::vector<MCScriptEvent> events, std::vector<MCScriptObjective> objectives,
                   const std::vector<int32_t>& awaited, bool isMatch);

    /// <summary>
    /// The acts of theirs that win the objective at <paramref name="place"/>: the first of each voice and music that they
    /// have.
    /// </summary>
    std::vector<MCScriptAct> WinsOf(size_t place) const;

    /// <summary>The variables the events need, each with the value it starts at (none for one that needs none).</summary>
    std::vector<MCScriptVariable> Variables() const;

    /// <summary>
    /// In a match, the line handleMessage runs for each message the events send, in the order <see cref="Checks"/> and
    /// <see cref="GiveWaiting"/> take their codes; none in a solo mission.
    /// </summary>
    std::vector<std::string> Messages() const;

    /// <summary>The functions, for before the script's handleMessage and its main code.</summary>
    std::string Functions() const;

    /// <summary>
    /// The checks, for every run of the main code, outside what only the host runs. <paramref name="messages"/> are the
    /// script's events (MCScriptEventSend) that run the lines of <see cref="Messages"/>.
    /// </summary>
    std::string Checks(std::span<const int32_t> messages) const;

    /// <summary>
    /// For after the checks of the perimeter alarms, which stop every alarm's sound once nobody is near: goes on with that
    /// of an event, until an event stops it. Empty in a match, and without such an event.
    /// </summary>
    std::string AfterPerimeter() const;

    /// <summary>
    /// For what decides the objectives, which only the host of a match runs, just before the one at
    /// <paramref name="place"/>: gives it the success an event had for it before the objective above was decided, once
    /// that is. Empty for an objective without one.
    /// </summary>
    std::string GiveWaiting(size_t place, std::span<const int32_t> messages) const;

    /// <summary>The script's name of a number of the event at <paramref name="place"/>, from 0: "Event3Times".</summary>
    static std::string VariableOf(size_t place, std::string_view count);

    /// <summary>
    /// The script's name of what is 1 while an event refuses the capture of the building <paramref name="part"/>, which an
    /// event allows or refuses: "Refused_49704". A unit on its way to it then goes on to its next order.
    /// </summary>
    static std::string RefusedOf(int32_t part);

private:
    /// <summary>Whether an event of a solo mission sounds the alarm.</summary>
    bool HasAlarmSound() const;

    std::vector<MCScriptEvent> _events;
    std::vector<MCScriptObjective> _objectives;
    bool _isMatch = false;
    /// <summary>
    /// In a match, the buildings whose capture an event asks about, allows or refuses, an objective asks for, or a unit's
    /// order waits for, each once.
    /// </summary>
    std::vector<int32_t> _held;
    /// <summary>
    /// The places, in order, of the objectives an event may win before the one above, which they wait for, is decided.
    /// </summary>
    std::vector<size_t> _waiting;
};
