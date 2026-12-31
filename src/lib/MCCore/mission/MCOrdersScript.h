#pragma once

#include "mission/MCScriptPlace.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD): the script of the computer units that have more than one order, go for repairs, or have an order
// 1998's ready-made unit scripts (DredAttack01 and the others the map editor gives a unit) can't do. It is one file for a mission, beside its
// units' values (data\missions\warriors\<mission>Orders.abl), with a function for each such unit; the unit's own number is
// among its values. It is written on 1998's library of orders (data\missions\orders.abx), as the campaign's own unit
// scripts are, so each order is played as a unit with that order alone plays it. It takes the map's facts as numbers and
// has nothing of the editor in it.

enum class MCUnitOrder : int32_t;

/// <summary>An order as the script plays it (MCMissionOrders, with the map's facts for its names).</summary>
struct MCScriptOrder
{
    MCUnitOrder Do{};
    int32_t Engage = 0;
    int32_t Tactic = 0;
    /// <summary>As <see cref="MCMissionOrders"/> has them; 0 for as without.</summary>
    int32_t Chase = 0;
    int32_t LeastValue = 0;
    bool Run = false;
    /// <summary>Of an order to destroy a unit: it is no more to it than the other enemies it sees on its way.</summary>
    bool AnyEnemy = false;
    bool MoveAndFire = false;
    int32_t Delay = 0;
    int32_t Rounds = 0;
    /// <summary>The path, or the one place of the building it destroys.</summary>
    std::vector<MCScriptPlace> Path;
    /// <summary>The part number in play of the building or unit it is about (as those below); 0 for none.</summary>
    int32_t Target = 0;
    /// <summary>In degrees (MCEscortDirection).</summary>
    int32_t Direction = 0;

    // What ends it (MCOrderEnd).
    int32_t UntilSeconds = 0;
    bool UntilHit = false;
    int32_t UntilEnemyWithin = 0;
    int32_t UntilDamagedTo = 0;
    int32_t UntilDestroyed = 0;
    int32_t UntilCaptured = 0;
};

/// <summary>Orders an event of the mission gives a unit, in place of those it is on.</summary>
struct MCScriptGivenOrders
{
    /// <summary>Their number among all that the mission's events give, from 1.</summary>
    int32_t Number = 0;
    /// <summary>Whether the event may give them again.</summary>
    bool Again = false;
    std::vector<MCScriptOrder> Orders;
};

/// <summary>The units of a side, by the part numbers of the first and the last: no other side's are between them.</summary>
struct MCScriptMates
{
    int32_t First = 0;
    int32_t Last = 0;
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
    /// <summary>The percentage of itself left at which it goes for repairs; 0 for never.</summary>
    int32_t RepairsAt = 0;
    /// <summary>The part numbers of the repair bays for its kind, whoever's they are: a bay can change sides.</summary>
    std::vector<int32_t> Bays;
    /// <summary>Those of them that an event of the mission closes (<see cref="MCClosedBayOf"/>).</summary>
    std::set<int32_t> ClosedBays;
    /// <summary>The units it focuses its fire with; none when it chooses its targets by itself.</summary>
    std::optional<MCScriptMates> Mates;
    std::vector<MCScriptOrder> Orders;
    std::vector<MCScriptGivenOrders> Given;
};

/// <summary>How the script's file begins, which tells it from one of the map maker's own.</summary>
inline constexpr std::string_view MCOrdersScriptMark = "//  The orders of the mission's units";
/// <summary>What the script's file adds to the mission's name.</summary>
inline constexpr std::string_view MCOrdersScriptSuffix = "Orders";
/// <summary>The script's variable with the unit's number (a static of the unit's values).</summary>
inline constexpr std::string_view MCOrdersScriptUnit = "UnitNumber";

/// <summary>The script's variable that counts the times an event has given the unit orders.</summary>
inline constexpr std::string_view MCOrdersScriptTold = "Told";

/// <summary>Why an order of a unit's was over.</summary>
enum class MCOrderCause : int32_t
{
    /// <summary>It was done.</summary>
    Done,
    // What ends it (MCOrderEnd).
    Seconds,
    Hit,
    EnemyWithin,
    DamagedTo,
    Destroyed,
    Captured,
    /// <summary>The unit can't get to where the order has it go, or what the order is about is gone.</summary>
    Impossible,
    /// <summary>An event gave the unit others.</summary>
    NewOrders,
};

/// <summary>
/// The script's statics that tell how a unit gets on, for one that watches (main/MCMapTrial.h): the order it is on, from 1
/// through its own and then each list an event gives it, with an end after each list; and why the one before was over
/// (<see cref="MCOrderCause"/>).
/// </summary>
inline constexpr std::string_view MCOrdersScriptOrder = "Order";
inline constexpr std::string_view MCOrdersScriptCause = "LastCause";

/// <summary>
/// getFixed's parameter, beside 1998's own (1 to run): a vehicle is mended at a vehicle bay as a 'Mech is at its own. To
/// the original a vehicle never needs repairs, and for 1998's scripts it stays so.
/// </summary>
inline constexpr uint32_t MCMendsVehicles = 2;
/// <summary>
/// inArea's count, beside 1998's own (-1 for all, or the units that must be there): whether the unit has withdrawn from
/// the battle, wherever its place is. 1998's scripts are told such a unit still stands (objectStatus). An earlier game
/// answers no.
/// </summary>
inline constexpr int32_t MCHasLeft = -2;
/// <summary>
/// getUnitStatus's unit, beside 1998's own (-1 and the part numbers): the script's own, with a strength for the units
/// 1998's have none for: an Elemental, and a 'Mech without weapons. An earlier game answers 0.
/// </summary>
inline constexpr int32_t MCOwnStrength = -2;
/// <summary>
/// getWeaponShots's weapon, beside the unit's own by their numbers: how many of them still work, those reloading too. An
/// earlier game answers -1.
/// </summary>
inline constexpr int32_t MCWorkingWeapons = -2;

// What the mission's own script tells this one of the unit numbered <paramref name="unit"/>, as 1998's scripts tell their
// units of an alarm: variables both read by name, the mission's compiled first.

/// <summary>The variable with the number of the orders an event gave the unit last.</summary>
std::string MCGivenOrdersOf(int32_t unit);
/// <summary>The variable with how many times events have given the unit orders.</summary>
std::string MCTimesToldOf(int32_t unit);
/// <summary>The variable that says an event closed the repair bay numbered <paramref name="part"/>.</summary>
std::string MCClosedBayOf(int32_t part);

/// <summary>
/// How the games of a match know which order each unit of the script is on, for the one that becomes the host to go on
/// from. The units' script runs in the host's game alone: as an order begins, and as one ends for the next, it sends a
/// message, which has the mission's own script, in every other game, keep the order and the time. A unit's script begins from those where it first runs
/// in a game after the match's start.
/// </summary>
struct MCOrdersTold
{
    /// <summary>
    /// The message's code (network/MCScriptEvents.h): the first of the mission's, which is thus one with the whole of its
    /// parameter to itself.
    /// </summary>
    static constexpr int32_t Code = 1;
    // The mission's script's variables with each unit's order (0: none told) and when it began, by the unit's number.
    static constexpr std::string_view OrderName = "UnitsOrder";
    static constexpr std::string_view SinceName = "UnitsOrderSince";

    /// <summary>How many of each there are, from 0: the highest unit's number and one, and the same of an order's.</summary>
    int32_t Units = 0;
    int32_t Orders = 0;

    /// <summary>
    /// That of <paramref name="units"/>; none without units, nor where a message's one number can't tell all their orders
    /// apart (232 units, and one of more than 273 orders with its events', each list's end one more): each list then
    /// begins again with a new host.
    /// </summary>
    static std::optional<MCOrdersTold> Of(const std::vector<MCScriptUnitOrders>& units);

    /// <summary>What the mission's handleMessage does of the message.</summary>
    std::string Message() const;
};

/// <summary>Whether <paramref name="unit"/> withdraws, by its own orders or those an event gives it.</summary>
bool MCOrdersWithdraw(const MCScriptUnitOrders& unit);

/// <summary>
/// The script for <paramref name="units"/>. One that withdraws runs to the nearest of <paramref name="waysOut"/>, places
/// past the map's edge, where a withdrawing unit is gone; without any, it runs from the enemies near it, as 1998's order
/// has it. In a match, <paramref name="told"/> is theirs (<see cref="MCOrdersTold::Of"/>); without it, as in a solo
/// mission, no game is told.
/// </summary>
std::string MCOrdersScript(const std::vector<MCScriptUnitOrders>& units, const std::vector<MCScriptPlace>& waysOut,
                           const std::optional<MCOrdersTold>& told = std::nullopt);
