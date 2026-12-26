#include "stdafx.h"
#include "WaysOut.h"
#include "EditorMap.h"
#include "MapProblems.h"
#include "MissionEvents.h"
#include "MoverObject.h"
#include "UnitBrain.h"
#include "ai/move.h"
#include "mission/MCMissionOrders.h"

#include <algorithm>
#include <cstdlib>

namespace
{
    /// <summary>A map cell's side in the game's units.</summary>
    constexpr double CELL_UNITS = 128.0 / 3.0;
    /// <summary>
    /// How far inside its corners the map ends for a unit, in the game's units: along its columns and its rows together,
    /// from its middle (MCMover::SetPosition).
    /// </summary>
    constexpr double EDGE_UNITS = 1300.0;
    /// <summary>How far past the edge a way out is, in cells: past where a unit stops short of a place it goes to.</summary>
    constexpr int32_t CELLS_PAST_EDGE = 4;
    /// <summary>The cells between one way out and the next, along the map's columns.</summary>
    constexpr int32_t CELLS_APART = 12;

    /// <summary>
    /// The cells from the middle of <paramref name="map"/> to its edge, along its columns and its rows together.
    /// </summary>
    int32_t cellsToEdge(const EditorMap& map)
    {
        return map.maxCol * MAP_CELLS_PER_TILE / 2 - static_cast<int32_t>(EDGE_UNITS / CELL_UNITS);
    }

    /// <summary>A map's cells, by whether a unit can get to them from others.</summary>
    class Ground
    {
    public:
        Ground(const EditorMap& map, const ScenarioMap& movement)
            : _movement(movement)
            , _cols(map.maxCol * MAP_CELLS_PER_TILE)
            , _rows(map.maxRow * MAP_CELLS_PER_TILE)
            , _isReached(static_cast<size_t>(_cols) * static_cast<size_t>(_rows))
        {
        }

        bool isOpen(int32_t col, int32_t row) const
        {
            return col >= 0 && row >= 0 && col < _cols && row < _rows && !isCellBlocked(_movement, col, row);
        }

        bool isReached(int32_t col, int32_t row) const { return isOpen(col, row) && _isReached[placeOf(col, row)]; }

        /// <summary>Reaches every cell a unit at (<paramref name="col"/>, <paramref name="row"/>) can walk to.</summary>
        void reachFrom(int32_t col, int32_t row)
        {
            std::vector<MCMapCell> toLook;
            const auto look = [&](int32_t nextCol, int32_t nextRow)
            {
                if (isOpen(nextCol, nextRow) && !_isReached[placeOf(nextCol, nextRow)])
                {
                    _isReached[placeOf(nextCol, nextRow)] = true;
                    toLook.push_back({.Col = nextCol, .Row = nextRow});
                }
            };

            look(col, row);

            while (!toLook.empty())
            {
                const MCMapCell at = toLook.back();
                toLook.pop_back();

                for (int32_t nextRow = at.Row - 1; nextRow <= at.Row + 1; nextRow++)
                {
                    for (int32_t nextCol = at.Col - 1; nextCol <= at.Col + 1; nextCol++)
                    {
                        look(nextCol, nextRow);
                    }
                }
            }
        }

        int32_t cols() const { return _cols; }
        int32_t rows() const { return _rows; }

    private:
        size_t placeOf(int32_t col, int32_t row) const
        {
            return static_cast<size_t>(row) * static_cast<size_t>(_cols) + static_cast<size_t>(col);
        }

        const ScenarioMap& _movement;
        int32_t _cols = 0;
        int32_t _rows = 0;
        std::vector<bool> _isReached;
    };

    /// <summary>Whether <paramref name="unit"/> withdraws, by its own orders or those an event gives it.</summary>
    bool withdraws(const EditorMap& map, const MoverObject& unit)
    {
        if (unit.brain == nullptr || !unit.script.empty())
        {
            return false;
        }

        if (unit.brain->type == BRAIN_WITHDRAW ||
            std::ranges::any_of(unit.brain->then, [](const auto& next) { return next->type == BRAIN_WITHDRAW; }))
        {
            return true;
        }

        const auto isTold = [&unit](const MCEventAction& act)
        {
            return act.Act == MCEventAct::Orders && !unit.name.empty() && std::ranges::contains(act.Units, unit.name) &&
                   std::ranges::contains(act.Orders, MCUnitOrder::Withdraw, &MCMissionOrders::Do);
        };

        return std::ranges::any_of(map.events, [&isTold](const MCMissionEvent& event)
                                   { return std::ranges::any_of(event.Do, isTold); });
    }
}

bool isPastEdge(const EditorMap& map, int32_t col, int32_t row)
{
    const int32_t middle = map.maxCol * MAP_CELLS_PER_TILE / 2;
    return std::abs(col - middle) + std::abs(row - middle) > cellsToEdge(map);
}

std::vector<MCScriptPlace> waysOutOf(const EditorMap& map, const ScenarioMap& movement)
{
    Ground ground(map, movement);
    bool anyWithdraws = false;

    for (const EditorObject* object : map.movers)
    {
        const auto& unit = static_cast<const MoverObject&>(*object);

        if (withdraws(map, unit))
        {
            anyWithdraws = true;
            ground.reachFrom(unit.cellCol, unit.cellRow);
        }
    }

    if (!anyWithdraws)
    {
        return {};
    }

    const int32_t middle = ground.cols() / 2;
    const int32_t toEdge = cellsToEdge(map) + CELLS_PAST_EDGE;
    std::vector<MCScriptPlace> ways;

    // The map is a diamond on its cells: for each column a way out up its rows and one down them.
    for (int32_t across = -toEdge; across <= toEdge; across += CELLS_APART)
    {
        const int32_t along = toEdge - std::abs(across);

        for (const int32_t down : {-along, along})
        {
            const int32_t col = middle + across;
            const int32_t row = middle + down;

            if (ground.isReached(col, row))
            {
                MCScriptPlace& way = ways.emplace_back();
                map.cellToWorld(col, row, &way.X, &way.Y);
            }
        }
    }

    return ways;
}
