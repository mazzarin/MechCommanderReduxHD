#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a unit's orders as a mission's text has them, its own
// (mission/MCMissionSource.h) or those an event gives it. Only the standard library: the map editor builds it
// (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/// <summary>The engage radius of each of MCMissionWords::Engages, in metres.</summary>
inline constexpr std::array<int32_t, 4> MCEngageRadii = {0, 150, 350, 650};

/// <summary>
/// A unit's orders, in the order of the map editor's brains and its Orders list; the last two are Redux HD's own, which
/// no brain of 1998's has (mission/MCOrdersScript.h).
/// </summary>
enum class MCUnitOrder : int32_t
{
    Attack = 0,
    Sentry = 1,
    Guard = 2,
    GoTo = 3,
    PatrolLoop = 4,
    PatrolLinear = 5,
    DestroyStructure = 6,
    DestroyUnit = 7,
    Ambush = 8,
    Escort = 9,
    None = 10,
    Withdraw = 11,
    /// <summary>From the first again.</summary>
    StartOver = 12,
};

/// <summary>A map cell: its column and row, from 0, three to a tile.</summary>
struct MCMapCell
{
    int32_t Col = 0;
    int32_t Row = 0;

    bool operator==(const MCMapCell&) const = default;
};

/// <summary>
/// The side of the unit it follows that an escort keeps to, as its ready-made script takes it: in degrees from the way that
/// unit faces, on by its left. EB-171 fixed: 1998's editor listed North to Northwest and wrote the place in the list, 0 to 7: whichever a
/// map maker chose, the escort kept straight ahead. The number stays what the maps have, so they play as they did.
/// </summary>
namespace MCEscortDirection
{
    /// <summary>The degrees of each side (MCMissionWords::Directions).</summary>
    inline constexpr std::array<int32_t, 8> Sides = {0, 315, 270, 225, 180, 135, 90, 45};
    inline constexpr int32_t Most = 359;

    /// <summary><paramref name="degrees"/> from 0 to <see cref="Most"/>.</summary>
    int32_t InTurn(int32_t degrees);
    /// <summary>The side (MCMissionWords::Directions) nearest <paramref name="degrees"/>.</summary>
    int32_t Of(int32_t degrees);
}

/// <summary>What ends an order before it ends by itself: the first of these that happens. Zero and empty for none.</summary>
struct MCOrderEnd
{
    /// <summary>The seconds since the order began.</summary>
    int32_t Seconds = 0;
    /// <summary>The unit is hit.</summary>
    bool Hit = false;
    /// <summary>An enemy is this near the unit, in metres.</summary>
    int32_t EnemyWithin = 0;
    /// <summary>The unit is damaged to this percentage of itself.</summary>
    int32_t DamagedTo = 0;
    /// <summary>The name of a building or unit that is destroyed, and of a building or vehicle that is captured.</summary>
    std::string Destroyed;
    std::string Captured;
    /// <summary>A wall or bridge that is destroyed, in place of a building or unit.</summary>
    std::optional<MCMapCell> WallDestroyed;

    bool operator==(const MCOrderEnd&) const = default;
};

/// <summary>What a unit is to do.</summary>
struct MCMissionOrders
{
    MCUnitOrder Do = MCUnitOrder::Attack;
    /// <summary>How near an enemy draws it, in metres, and how it goes about it (MCMissionWords::Tactics).</summary>
    int32_t Engage = MCEngageRadii[1];
    int32_t Tactic = 0;
    /// <summary>
    /// How far away the enemy it fights may be before it lets go of it, in metres; 0 for as the ready-made scripts have it.
    /// Never less than <see cref="Engage"/>.
    /// </summary>
    int32_t Chase = 0;
    /// <summary>
    /// What an enemy must be worth to it before it fights it, as 1998's scripts reckon: its battle rating (20 to 80 for most
    /// vehicles, thousands for a 'Mech; 50 for a turret), more when it is near or fires at the unit. 0 for any.
    /// </summary>
    int32_t LeastValue = 0;
    bool Run = false;
    /// <summary>
    /// For orders that move: whether it fires as it goes, and the seconds it waits first (from the mission's start, or
    /// from the end of the order before).
    /// </summary>
    bool MoveAndFire = false;
    int32_t Delay = 0;
    std::vector<MCMapCell> Path;
    /// <summary>The name of the building or unit the orders are about, or the wall or bridge.</summary>
    std::string Target;
    /// <summary>
    /// For an order to destroy a unit: whether it goes to its target but has no preference for it, as 1998's script plays
    /// the order. For one alone only: the editor's own script, which plays the others, always prefers the target.
    /// </summary>
    bool AnyEnemy = false;
    std::optional<MCMapCell> Wall;
    /// <summary>Where it keeps to the unit it escorts, in degrees (MCEscortDirection).</summary>
    int32_t Direction = 0;
    /// <summary>How many times a patrol goes round, or there and back; 0 for without end.</summary>
    int32_t Rounds = 0;
    MCOrderEnd Until;

    bool operator==(const MCMissionOrders&) const = default;

    /// <summary>Whether they end, so a unit goes on to those after them.</summary>
    bool Ends() const;
};
