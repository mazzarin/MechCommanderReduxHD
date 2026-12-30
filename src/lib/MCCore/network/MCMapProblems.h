#pragma once

// Port-only (Redux HD; the workspace's SPEC-editor.md): what is wrong with a map in the editor, for its list of problems
// and for its save, which refuses or asks by the same findings: what a mission needs to be saved, 1998's budgets, and
// what the game would play other than the map maker meant. Only the standard library and network/MCMapNeeds.h: the map
// editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "network/MCMapNeeds.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/// <summary>
/// A placed piece a problem is about, by what finds it again (its cell and its object id, never a pointer): the map may
/// have changed since.
/// </summary>
struct MCMapPiece
{
    /// <summary>Its type's name ("Mad Cat").</summary>
    std::string Name;
    int32_t Col = 0;
    int32_t Row = 0;
    uint32_t Id = 0;

    bool operator==(const MCMapPiece&) const = default;
};

/// <summary>The orders that have a target.</summary>
enum class MCMapOrderKind
{
    Destroy,
    Kill,
    Guard,
    Escort,
    /// <summary>To go on until something happens to it.</summary>
    WaitFor,
};

/// <summary>A unit's order whose target isn't on the map.</summary>
struct MCBrokenOrder
{
    MCMapPiece Unit;
    MCMapOrderKind Kind = MCMapOrderKind::Destroy;
    /// <summary>The name of the target it had; empty when it never had one.</summary>
    std::string Target;
    /// <summary>The target was a wall or bridge, which the save asks about.</summary>
    bool IsWall = false;
};

/// <summary>A control building with nothing linked to it.</summary>
struct MCUnlinkedControl
{
    MCMapPiece Control;
    /// <summary>What it would control ("gate", "turret").</summary>
    std::string Controls;
};

/// <summary>A unit that goes for repairs, on a side without a bay that mends its kind.</summary>
struct MCUnmendedUnit
{
    MCMapPiece Unit;
    /// <summary>The building it needs ("Vehicle Repair Bay").</summary>
    std::string Bay;
};

/// <summary>A unit with a script of the map maker's own that isn't there: the game stops as the mission loads.</summary>
struct MCUnscriptedUnit
{
    MCMapPiece Unit;
    std::string Script;
    /// <summary>Its name has a letter that no script's can, there or not.</summary>
    bool IsMisnamed = false;
};

/// <summary>
/// A unit that joins the player and was given something to do: the game gives it a pilot of the player's, who waits for the
/// player's orders.
/// </summary>
struct MCIdleUnit
{
    MCMapPiece Unit;
    /// <summary>The script of its own that doesn't run; empty for orders.</summary>
    std::string Script;
};

/// <summary>A drop zone with a unit of its four on ground that units can't go to, or off the map.</summary>
struct MCBlockedDropZone
{
    MCMapPiece Zone;
    /// <summary>Whose it is on a match map, 1 or 2; 0 on a single-player map.</summary>
    int32_t Team = 0;
};

/// <summary>A point of a unit's path where no unit can go: in water, on a cliff or a building, or past the map's edge.</summary>
struct MCBlockedPoint
{
    /// <summary>The unit; the first of those the event orders along it.</summary>
    MCMapPiece Unit;
    int32_t Col = 0;
    int32_t Row = 0;
    /// <summary>The name of the event that gives the path; empty for one of the unit's own orders.</summary>
    std::string Event;
};

/// <summary>An objective about more units than its side of the map has: it can't be won, or is lost at once.</summary>
struct MCShortObjective
{
    /// <summary>Its description.</summary>
    std::string Name;
    int32_t Wanted = 0;
    int32_t There = 0;
};

/// <summary>What a map's problems are worked out from (<see cref="MCMapProblemsOf"/>).</summary>
struct MCMapFacts
{
    /// <summary>It is a match map; else a single-player mission.</summary>
    bool IsMatch = false;
    /// <summary>Its objectives and drop zones, each team's on a match map (Team 1's first).</summary>
    std::array<int32_t, 2> Objectives{};
    std::array<int32_t, 2> DropZones{};
    /// <summary>
    /// Whose objectives have no primary one among them, each team's on a match map, the player's (the first) in a solo
    /// mission: the script asks for all of none, so that side wins whatever happens.
    /// </summary>
    std::array<bool, 2> LacksPrimary{};
    int32_t Units = 0;
    /// <summary>
    /// The map maker set an objective or added an event. The objectives count for nothing in this: a new map has some.
    /// </summary>
    bool IsBegun = false;
    /// <summary>What a match map's needs and limits are worked out from.</summary>
    MCMapContents Contents;
    /// <summary>What 1998's budgets count, for a match map any game can play.</summary>
    MCMapWeight Weight;
    /// <summary>An objective is to guard something.</summary>
    bool HasGuardObjective = false;
    /// <summary>The mission's time limit in seconds; none for 0 or less.</summary>
    int32_t TimeLimit = 0;
    /// <summary>A solo mission's objectives about more units than there are.</summary>
    std::vector<MCShortObjective> ShortObjectives;
    /// <summary>The descriptions of a solo mission's objectives to guard several units that watch the first alone.</summary>
    std::vector<std::string> FirstUnitObjectives;
    /// <summary>The descriptions of the objectives with a time limit of their own that is past the mission's.</summary>
    std::vector<std::string> LateObjectives;
    std::vector<MCBrokenOrder> BrokenOrders;
    std::vector<MCUnlinkedControl> UnlinkedControls;
    /// <summary>A control building is linked to something.</summary>
    bool HasLinks = false;
    /// <summary>The units and drop zones on cells the movement map blocks.</summary>
    std::vector<MCMapPiece> StuckUnits;
    std::vector<MCUnmendedUnit> UnmendedUnits;
    /// <summary>A match map's units that only a solo mission can have.</summary>
    std::vector<MCMapPiece> SoloUnits;
    std::vector<MCUnscriptedUnit> UnscriptedUnits;
    std::vector<MCIdleUnit> IdleUnits;
    std::vector<MCBlockedDropZone> BlockedDropZones;
    std::vector<MCBlockedPoint> BlockedPoints;
    /// <summary>What stops its events from being played, a sentence each.</summary>
    std::vector<std::string> EventMistakes;
    /// <summary>What of its events will never come to anything, a sentence each.</summary>
    std::vector<std::string> EventWarnings;
    /// <summary>The movement map couldn't be made, so nothing is known of those.</summary>
    bool MovementMissing = false;
};

/// <summary>What a problem is.</summary>
enum class MCMapProblemKind
{
    // The mission's text file says something the map can't have, so the map isn't what it says.
    TextMistake,
    // A single-player mission has none of these.
    NoObjectives,
    NoDropZones,
    NoUnits,
    // A match map's teams lack an objective or a drop zone, or the map holds more than its mission can.
    TeamObjectives,
    TeamDropZones,
    PastLimit,
    // A unit of a match map's that only a solo mission can have.
    SoloUnit,
    // An order's target is gone, or it never had one.
    WallGone,
    TargetGone,
    NoTarget,
    // Past 1998's budgets.
    TooManyObjects,
    TooManyPlayObjects,
    // An event is about something that isn't there.
    EventMistake,
    UnscriptedUnit,
    // A script of the map maker's own ends the game as the mission loads (mission/MCMissionScripts.h).
    ScriptMistake,
    // What a save says of the mission's units, their places, pilots and files, and of the files it would write.
    MissionRefused,
    // Nothing here tells whether they do: a file they need isn't there.
    ScriptNotChecked,
    // An event can't happen, or none decides an objective that waits for one.
    EventWarning,
    // A side has objectives, and none is primary.
    NoPrimary,
    // The time limit.
    NeverEnds,
    ShortTimeLimit,
    LateObjective,
    // An objective about more units than there are, or fewer than it names.
    ShortObjective,
    FirstUnitObjective,
    // Pieces that do nothing where they are.
    StuckUnit,
    UnmendedUnit,
    IdleUnit,
    BlockedDropZone,
    BlockedPoint,
    MovementNotChecked,
    UnlinkedControl,
    // What a save changes of a mission read from a finished map's files.
    ReadBack,
};

/// <summary>One problem of a map.</summary>
struct MCMapProblem
{
    MCMapProblemKind Kind = MCMapProblemKind::NoObjectives;
    /// <summary>What is wrong, in a sentence.</summary>
    std::string Sentence;
    /// <summary>The piece it is about, if there is one.</summary>
    std::optional<MCMapPiece> Piece;

    bool operator==(const MCMapProblem&) const = default;
};

/// <summary>
/// Whether a mission with a guard objective may never end: with no time limit (<paramref name="timeLimit"/> 0, 1998's
/// test) nothing stops the guarding.
/// </summary>
bool MCMayNeverEnd(bool hasGuardObjective, int32_t timeLimit);

/// <summary>
/// Whether a problem of <paramref name="kind"/> stops the save. The rest are warnings; a save asks about a wall that's
/// gone and goes on.
/// </summary>
bool MCStopsSave(MCMapProblemKind kind);

/// <summary>
/// The problems of a map holding <paramref name="map"/>, in the order a save comes to them: it stops at the first that
/// <see cref="MCStopsSave"/>.
/// </summary>
std::vector<MCMapProblem> MCMapProblemsOf(const MCMapFacts& map);

/// <summary>
/// Whether <paramref name="map"/> has anything of a mission yet: a unit, a drop zone, a link, or what the map maker set
/// of its objectives and events. A new map has none, nor does one opened without its mission, as the game's own are:
/// their missions ship compiled.
/// </summary>
bool MCHasMission(const MCMapFacts& map);

/// <summary>
/// <paramref name="problems"/> as the list shows them: those that stop the save first, else as they are. While there is
/// no mission (<see cref="MCHasMission"/>), what only a mission needs is left out.
/// </summary>
std::vector<MCMapProblem> MCProblemsToShow(std::vector<MCMapProblem> problems, bool hasMission);

/// <summary>The status bar's count of them: "3 problems", "1 problem", or nothing for none.</summary>
std::string MCProblemCount(size_t problems);
