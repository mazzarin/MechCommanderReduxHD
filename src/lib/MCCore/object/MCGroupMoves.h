#pragma once

// Port-only (Redux HD; the workspace's SPEC-unit-ai.md, 3c): a player's units sent somewhere at a run find their way as
// a group would. Each takes the shortest walk (1998's route can go well round), a faster one keeps off the streets
// slower ones take where another is nearly as short, goes round one that would hold it up (object/MCPassing.h), and the
// first there stand furthest in, so the last have room. 1998 plans each as if it were alone.
// On a walk they go as in 1998, but for ground opened in the battle (ai/MCOpenedGround.h), which 1998's routes go round.

#include "lib/MCVector3D.h"

class MCBusyCells;
class MCMechWarrior;
class MCMover;
struct MCMoveOrders;
struct MCPathSearch;

/// <summary>PREFS "BetterPathfinding" (gameplay): 1 has the player's running units move so; 0 as the original.</summary>
extern int GBetterPathfinding;

namespace MCGroupMoves
{
    /// <summary>Whether units move so in this mission: BetterPathfinding's, or in a match its host's (MCMatchRule).</summary>
    [[nodiscard]] bool InForce();

    /// <summary>Whether <paramref name="mover"/> is a player's, on a run: whom all this is for.</summary>
    [[nodiscard]] bool Runs(MCMover& mover);

    /// <summary>Whether <paramref name="mover"/> moves so now: both of the above.</summary>
    [[nodiscard]] bool Plans(MCMover& mover);

    /// <summary>Whether <paramref name="mover"/>'s routes are looked for over the whole map: one that moves so, and a
    /// player's on a walk once the battle has opened ground.</summary>
    [[nodiscard]] bool Searches(MCMover& mover);

    /// <summary>Whether a request of <paramref name="pilot"/>'s with <paramref name="moveParams"/> may have the whole map
    /// searched: its unit's are (<see cref="Searches"/>), and it has no way yet or is to start over.</summary>
    [[nodiscard]] bool MayPlanRoute(const MCMechWarrior& pilot, uint32_t moveParams);

    /// <summary>Whether <paramref name="pilot"/>'s order has its route still to come, the request queued.</summary>
    [[nodiscard]] bool WaitsForRoute(const MCMechWarrior& pilot);

    /// <summary>The metres a second <paramref name="unit"/> goes at under its orders.</summary>
    [[nodiscard]] float TravelSpeed(MCMover& unit);

    /// <summary>
    /// The cells the routes of <paramref name="mover"/>'s slower teammates on their way to the same place take; null for
    /// none, or when its own orders aren't these.
    /// </summary>
    [[nodiscard]] std::shared_ptr<const MCBusyCells> Busy(MCMover& mover);

    /// <summary>
    /// Plans <paramref name="mover"/>'s route to <paramref name="goal"/> by the shortest walk, keeping off
    /// <see cref="Busy"/>'s cells where that isn't much longer, into its move orders (GlobalPath and Route). A unit's on a
    /// walk only where that walk goes by opened ground: its others stay 1998's.
    /// </summary>
    /// <returns>The route's steps; 0 when it has none (1998's search then gives it), its GlobalPath left alone.</returns>
    int32_t PlanRoute(MCMover& mover, MCVector3D start, MCVector3D goal);

    /// <summary>
    /// The cell (row and column on the map) a route planned so goes out of its <paramref name="leg"/>th area by; none for
    /// 1998's route, which goes by the middle of the door.
    /// </summary>
    [[nodiscard]] std::optional<std::array<int32_t, 2>> DoorCellOf(const MCMoveOrders& orders, int32_t leg);

    /// <summary>Has <paramref name="search"/> make for <see cref="DoorCellOf"/>'s cell at the end of the leg.</summary>
    void AimAtDoor(MCPathSearch& search, const MCMoveOrders& orders, int32_t leg);
}
