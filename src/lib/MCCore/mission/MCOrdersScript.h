#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD): the script of the computer units that have more than one order, or one 1998's ready-made unit
// scripts (DredAttack01 and the others the map editor gives a unit) can't do. It is one file for a mission, beside its
// units' values (data\missions\warriors\<mission>Orders.abl), with a function for each such unit; the unit's own number is
// among its values. It is written on 1998's library of orders (data\missions\orders.abx), as the campaign's own unit
// scripts are, so each order is played as a unit with that order alone plays it. It takes the map's facts as numbers and
// has nothing of the editor in it.

enum class MCUnitOrder : int32_t;

/// <summary>A place on the map, in the game's units.</summary>
struct MCScriptPlace
{
    int32_t X = 0;
    int32_t Y = 0;
};

/// <summary>An order as the script plays it (MCMissionOrders, with the map's facts for its names).</summary>
struct MCScriptOrder
{
    MCUnitOrder Do{};
    int32_t Engage = 0;
    int32_t Tactic = 0;
    bool Run = false;
    bool MoveAndFire = false;
    int32_t Delay = 0;
    int32_t Rounds = 0;
    /// <summary>The path, or the one place of the building it destroys.</summary>
    std::vector<MCScriptPlace> Path;
    /// <summary>The part number in play of the building or unit it is about (as those below); 0 for none.</summary>
    int32_t Target = 0;
    /// <summary>By MCMissionWords::Directions.</summary>
    int32_t Direction = 0;

    // What ends it (MCOrderEnd).
    int32_t UntilSeconds = 0;
    bool UntilHit = false;
    int32_t UntilEnemyWithin = 0;
    int32_t UntilDamagedTo = 0;
    int32_t UntilDestroyed = 0;
    int32_t UntilCaptured = 0;
};

/// <summary>A unit of the script's.</summary>
struct MCScriptUnitOrders
{
    /// <summary>Its number among the mission's pilots, which its values give the script as <see cref="MCOrdersScriptUnit"/>.</summary>
    int32_t Number = 0;
    /// <summary>What a reader of the script is told it is.</summary>
    std::string Name;
    /// <summary>The forces that fight it (<see cref="MCScriptForces"/>).</summary>
    std::vector<std::string_view> Enemies;
    std::vector<MCScriptOrder> Orders;
};

/// <summary>The scripts' names for the forces (UnitConst.abi).</summary>
namespace MCScriptForces
{
    inline constexpr std::string_view Player = "PLAYER_FORCE";
    inline constexpr std::string_view Allied = "ALLIED_FORCE";
    inline constexpr std::string_view Clan = "CLAN_FORCE";
}

/// <summary>How the script's file begins, which tells it from one of the map maker's own.</summary>
inline constexpr std::string_view MCOrdersScriptMark = "//  The orders of the mission's units";
/// <summary>What the script's file adds to the mission's name.</summary>
inline constexpr std::string_view MCOrdersScriptSuffix = "Orders";
/// <summary>The script's variable with the unit's number (a static of the unit's values).</summary>
inline constexpr std::string_view MCOrdersScriptUnit = "UnitNumber";

/// <summary>The script for <paramref name="units"/>.</summary>
std::string MCOrdersScript(const std::vector<MCScriptUnitOrders>& units);
