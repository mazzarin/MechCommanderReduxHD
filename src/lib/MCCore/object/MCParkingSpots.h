#pragma once

// Port-only (Redux HD; the workspace's SPEC-unit-ai.md, 3c): where the units of a group stand round the place they were
// sent to. Each picks its spot as it comes in: the nearest are left to those still on their way, so nobody has to get
// round one that is there already.

namespace MCParkingSpots
{
    /// <summary>A movement cell by its row and column on the map.</summary>
    using MCCell = std::array<int32_t, 2>;

    /// <summary>The ground round the goal: whether a unit can walk a cell, and whether one may stop in it.</summary>
    struct MCGround
    {
        std::function<bool(const MCCell&)> Walkable;
        std::function<bool(const MCCell&)> Stops;
    };

    /// <summary>No spot is more cells than this from the goal, either way.</summary>
    inline constexpr int32_t Reach = 7;

    /// <summary>
    /// The spot of a unit at <paramref name="here"/>, coming in to <paramref name="goal"/> with others on their way:
    /// <paramref name="before"/> of them there before it, the rest after, coming in at <paramref name="after"/>'s cells,
    /// the last to get there first. As many spots as there are units, the nearest to the goal on foot and none of
    /// <paramref name="taken"/>; the last to get there has the one nearest to where it comes in, the one before it the
    /// nearest left, and so on: the first has the last left, the furthest in. One it would have to walk well round those
    /// standing there for, it leaves for the next nearest to the goal.
    /// </summary>
    /// <returns>None when there aren't spots for all of them.</returns>
    std::optional<MCCell> Pick(const MCCell& goal, const MCCell& here, std::span<const MCCell> after, size_t before,
                               std::span<const MCCell> taken, const MCGround& ground);
}
