#include "stdafx.h"
#include "object/MCParkingSpots.h"
#include "lib/MCSameMaths.h"

#include <queue>

namespace
{
    using MCParkingSpots::MCCell;
    using MCParkingSpots::Reach;

    /// <summary>The square of cells round the goal, and a cell's place in it.</summary>
    constexpr int32_t Side = 2 * Reach + 1;
    /// <summary>What a step to the side and a step across cost.</summary>
    constexpr int32_t SideCost = 10;
    constexpr int32_t AcrossCost = 14;

    /// <summary>The most a unit walks round others for its spot: two cells.</summary>
    constexpr int32_t MostRound = 2 * SideCost;

    using MCWalks = std::array<int32_t, static_cast<size_t>(Side* Side)>;
    constexpr int32_t NoWalk = std::numeric_limits<int32_t>::max();

    auto InReach(const MCCell& goal, const MCCell& cell) -> bool
    {
        return std::abs(cell[0] - goal[0]) <= Reach && std::abs(cell[1] - goal[1]) <= Reach;
    }

    auto IndexOf(const MCCell& goal, const MCCell& cell) -> size_t
    {
        return static_cast<size_t>((cell[0] - goal[0] + Reach) * Side + cell[1] - goal[1] + Reach);
    }

    using MCCells = std::array<bool, static_cast<size_t>(Side* Side)>;

    /// <summary>The walk from <paramref name="from"/>, a cell of the square, to every other of it.</summary>
    auto WalksFrom(const MCCell& goal, const MCCell& from, const MCCells& walkable) -> MCWalks
    {
        using MCNext = std::pair<int32_t, MCCell>;
        MCWalks walks;
        walks.fill(NoWalk);
        walks[IndexOf(goal, from)] = 0;
        std::priority_queue<MCNext, std::vector<MCNext>, std::greater<>> next;
        next.emplace(0, from);

        while (!next.empty())
        {
            const auto [cost, cell] = next.top();
            next.pop();

            if (cost > walks[IndexOf(goal, cell)])
            {
                continue;
            }

            for (int32_t rows = -1; rows <= 1; rows++)
            {
                for (int32_t cols = -1; cols <= 1; cols++)
                {
                    const MCCell to = {cell[0] + rows, cell[1] + cols};
                    const bool across = rows != 0 && cols != 0;

                    if ((rows == 0 && cols == 0) || !InReach(goal, to) || !walkable[IndexOf(goal, to)] ||
                        (across &&
                         (!walkable[IndexOf(goal, {to[0], cell[1]})] || !walkable[IndexOf(goal, {cell[0], to[1]})])))
                    {
                        continue;
                    }

                    const int32_t walk = cost + (across ? AcrossCost : SideCost);

                    if (walk < walks[IndexOf(goal, to)])
                    {
                        walks[IndexOf(goal, to)] = walk;
                        next.emplace(walk, to);
                    }
                }
            }
        }

        return walks;
    }
}

auto MCParkingSpots::Pick(const MCCell& goal, const MCCell& here, std::span<const MCCell> after, size_t before,
                          std::span<const MCCell> taken, const MCGround& ground) -> std::optional<MCCell>
{
    MCCells walkable{};

    for (int32_t row = goal[0] - Reach; row <= goal[0] + Reach; row++)
    {
        for (int32_t col = goal[1] - Reach; col <= goal[1] + Reach; col++)
        {
            walkable[IndexOf(goal, {row, col})] = ground.Walkable({row, col});
        }
    }

    const MCWalks fromGoal = WalksFrom(goal, goal, walkable);
    std::vector<MCCell> spots;

    for (int32_t row = goal[0] - Reach; row <= goal[0] + Reach; row++)
    {
        for (int32_t col = goal[1] - Reach; col <= goal[1] + Reach; col++)
        {
            const MCCell cell = {row, col};
            const size_t at = IndexOf(goal, cell);

            if (walkable[at] && fromGoal[at] != NoWalk && !std::ranges::contains(taken, cell) &&
                (cell == goal || ground.Stops(cell)))
            {
                spots.push_back(cell);
            }
        }
    }

    if (spots.size() <= after.size() + before)
    {
        return std::nullopt;
    }

    // Round those standing there, and as if nobody was.
    MCCells open = walkable;

    for (const MCCell& cell : taken)
    {
        if (InReach(goal, cell))
        {
            open[IndexOf(goal, cell)] = false;
        }
    }

    // The nearest to the goal first; of two as near, the same one every time.
    std::ranges::stable_sort(spots, {}, [&](const MCCell& spot) { return fromGoal[IndexOf(goal, spot)]; });
    // The one of the first <count> spots nearest to a cell.
    const auto nearestTo = [&](const MCCell& entry, size_t count)
    {
        // It comes in past the square's edge, or over ground this square doesn't join up: as the crow flies.
        const std::optional<MCWalks> walks =
            InReach(goal, entry) ? std::optional(WalksFrom(goal, entry, open)) : std::nullopt;
        const auto walk = [&](const MCCell& spot) -> int32_t
        {
            const int32_t walked = walks.has_value() ? (*walks)[IndexOf(goal, spot)] : NoWalk;
            return walked != NoWalk
                       ? walked
                       : static_cast<int32_t>(SideCost * MCLengthOf(static_cast<double>(spot[0] - entry[0]),
                                                                    static_cast<double>(spot[1] - entry[1])));
        };

        const auto nearest = std::span(spots).first(count);
        return spots.begin() + (std::ranges::min_element(nearest, {}, walk) - nearest.begin());
    };

    size_t left = before + after.size() + 1;

    for (const MCCell& entry : after)
    {
        spots.erase(nearestTo(entry, left));
        left--;
    }

    // Its own, then the rest, the nearest to the goal first.
    const auto own = nearestTo(here, left);
    std::rotate(spots.begin(), own, std::next(own));

    if (!InReach(goal, here))
    {
        return spots.front();
    }

    const MCWalks straight = WalksFrom(goal, here, walkable);
    const MCWalks round = WalksFrom(goal, here, open);
    const auto direct = std::ranges::find_if(spots,
                                             [&](const MCCell& spot)
                                             {
                                                 const size_t at = IndexOf(goal, spot);
                                                 return round[at] != NoWalk && round[at] <= straight[at] + MostRound;
                                             });
    return direct != spots.end() ? std::optional(*direct) : std::nullopt;
}
