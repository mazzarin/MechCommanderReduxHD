#pragma once

// Port-only (Redux HD; the workspace's SPEC-unit-ai.md, 3c): a unit's route by the shortest walk over the map's movement
// cells. 1998's goes from the middle of one area's door to the next's, the way to the first door and from the last not
// counted, so it can be well out of the way.

#include "lib/MCVector3D.h"

class MCGlobalMap;
class MCScenarioMap;
struct MCGlobalPathStep;

/// <summary>A movement cell by its row and column on the map.</summary>
using MCRouteCell = std::array<int32_t, 2>;

/// <summary>
/// The cells the routes of teammates who go first take, each with a strip either side: a way through them costs more, so
/// a faster unit takes another street where there is one nearly as short.
/// </summary>
class MCBusyCells
{
public:
    MCBusyCells(int32_t rows, int32_t cols);

    /// <summary>Adds a teammate's route.</summary>
    void Add(std::span<const MCRouteCell> route);

    /// <summary>What a step of <paramref name="cost"/> into a cell costs more, for the routes through it.</summary>
    int32_t Extra(int32_t row, int32_t col, int32_t cost) const
    {
        const int32_t routes = _Routes[static_cast<size_t>(row * _Cols + col)];
        return routes == 0 ? 0 : std::max(1, cost * PercentEach * routes / 100);
    }

    /// <summary>The most a step costs more, in percent.</summary>
    static constexpr int32_t MostPercent() { return PercentEach * MostRoutes; }

private:
    /// <summary>How much more a cell costs for each route through it, and for how many at most.</summary>
    static constexpr int32_t PercentEach = 15;
    static constexpr int32_t MostRoutes = 2;
    /// <summary>The cells either side of a route that are taken as it.</summary>
    static constexpr int32_t Strip = 2;

    int32_t _Rows = 0;
    int32_t _Cols = 0;
    std::vector<uint8_t> _Routes;
    /// <summary>The last route added that takes each cell: a route counts once.</summary>
    std::vector<uint8_t> _Last;
    uint8_t _Added = 0;
};

/// <summary>What route to look for.</summary>
struct MCRouteAsk
{
    MCVector3D Start;
    MCVector3D Goal;
    /// <summary>Whose unit walks it (a gate lets its own side through), and its overlays' costs (MCMoveMap).</summary>
    int32_t Alignment = 0;
    int32_t OverlayLevel = 0;
    /// <summary>Teammates' routes to keep off where that isn't much longer; null for none.</summary>
    std::shared_ptr<const MCBusyCells> Busy;
    /// <summary>The cells units stand on, not to go by in ground opened in the battle (ai/MCOpenedGround.h) or right by it:
    /// a gap can be as narrow as the units in it.</summary>
    std::vector<MCRouteCell> Standing;
    /// <summary>The mission's time, to take for the rest of a group that there's no way to a goal, once one of them has
    /// looked; none to look each time.</summary>
    std::optional<float> Now;
};

/// <summary>
/// The shortest walk <paramref name="ask"/> asks for, into <paramref name="path"/> as the route 1998's search gives
/// (MCGlobalMap::CalcPath): an area and its door out a step. <paramref name="cells"/> gets its cells, from the start.
/// </summary>
/// <returns>The route's steps; 0, with <paramref name="path"/> as it was, when there's no way or it's more steps than
/// that holds.</returns>
int32_t MCFindWalkRoute(MCGlobalMap& areas, const MCScenarioMap& map, const MCRouteAsk& ask,
                        std::span<MCGlobalPathStep> path, std::vector<MCRouteCell>& cells);
