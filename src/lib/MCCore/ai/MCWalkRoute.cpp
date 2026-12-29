#include "stdafx.h"
#include "ai/MCWalkRoute.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCMoveMap.h"
#include "ai/MCOpenedGround.h"
#include "ai/MCScenarioMap.h"
#include "terrain/MCTerrain.h"

namespace
{
    /// <summary>What a step to the side and a step across cost.</summary>
    constexpr int32_t SideCost = 20;
    constexpr int32_t AcrossCost = 28;
    /// <summary>
    /// The open cells are kept by their estimate, a list for each, round a ring of them: no estimate is further past the
    /// least than a step and what it leaves further from the goal.
    /// </summary>
    constexpr int32_t Ring = 128;
    static_assert(AcrossCost + AcrossCost * MCBusyCells::MostPercent() / 100 + AcrossCost < Ring);

    constexpr int32_t TileCells = MapCellDim * MapCellDim;
    constexpr int32_t NoCell = -1;
    /// <summary>How long a goal found to have no way to it is taken to have none (a gate may open).</summary>
    constexpr float NoWaySeconds = 1.0f;
    /// <summary>A unit this many cells from ground opened in the battle is still in the way into it.</summary>
    constexpr int32_t StandingReach = 2;

    /// <summary>A cell's best way so far, in the search it was last reached in.</summary>
    struct MCReached
    {
        uint32_t Search = 0;
        int32_t Cost = 0;
        int32_t From = NoCell;
        /// <summary>The door gone through to come into it, if one was.</summary>
        int32_t Door = NoCell;
    };

    /// <summary>A tile's area and which of its cells can be walked, as the search it was last looked at in found them.</summary>
    struct MCTileSeen
    {
        uint32_t Search = 0;
        int32_t Area = NoCell;
        uint32_t Walkable = 0;
        /// <summary>Its cells that units stand on, in or by ground opened in the battle.</summary>
        uint32_t Stood = 0;
    };

    /// <summary>A search, over memory kept from one to the next: an entry is stale unless it has the search's number.</summary>
    class MCWalkSearch
    {
    public:
        MCWalkSearch(MCGlobalMap& areas, const MCScenarioMap& map, const MCRouteAsk& ask)
            : _Areas(areas)
            , _Map(map)
            , _Ask(ask)
            , _Cols(areas.Width * MapCellDim)
            , _Rows(areas.Height * MapCellDim)
            , _Memory(TheMemory())
        {
        }

        /// <summary>The last cell of the shortest walk: the goal's, or one beside it when that can't be walked to; none when
        /// there's no way.</summary>
        auto Run() -> std::optional<int32_t>
        {
            const MCRouteCell start = MCScenarioMap::MapCellAt(_Ask.Start);
            _Goal = MCScenarioMap::MapCellAt(_Ask.Goal);

            if (!OnMap(start[0], start[1]) || !OnMap(_Goal[0], _Goal[1]))
            {
                return std::nullopt;
            }

            const int32_t first = start[0] * _Cols + start[1];

            if (FoundNoWay(first) || FoundNoWayRound(first))
            {
                return std::nullopt;
            }

            Begin();
            MarkStanding();
            const int32_t goalArea = TileOf(_Goal[0], _Goal[1]).Area;
            Reach(first, {.Search = _Memory.Search, .Cost = 0});
            int32_t estimate = Left(start[0], start[1]);
            int32_t empty = 0;
            const bool goalOpen = Walkable(_Goal[0], _Goal[1]) && !StoodOn(_Goal[0], _Goal[1]);
            std::optional<int32_t> beside;

            for (; empty < Ring; estimate++)
            {
                std::vector<int32_t>& open = _Memory.Open[static_cast<size_t>(estimate % Ring)];
                empty = open.empty() ? empty + 1 : 0;

                while (!open.empty())
                {
                    const int32_t cell = open.back();
                    open.pop_back();
                    const int32_t row = cell / _Cols;
                    const int32_t col = cell % _Cols;

                    // Reached again for less since it was put here.
                    if (_Memory.Cells[static_cast<size_t>(cell)].Cost + Left(row, col) != estimate)
                    {
                        continue;
                    }

                    if (std::max(std::abs(row - _Goal[0]), std::abs(col - _Goal[1])) <= 1 &&
                        TileOf(row, col).Area == goalArea)
                    {
                        if (!goalOpen || MCRouteCell{row, col} == _Goal)
                        {
                            return cell;
                        }

                        beside = beside.value_or(cell);
                    }

                    StepOn(row, col);
                }
            }

            if (beside.has_value())
            {
                return beside;
            }

            // (Kept from it by units that stand there, there may be a way through them.)
            if (_Ask.Now.has_value())
            {
                if (_KeptOff)
                {
                    KeepReached();
                }

                (_KeptOff ? _Areas.NoWayRound : _Areas.NoWay) = MCGlobalMap::MCNoWay{.Goal = _Goal,
                                                                                     .Alignment = _Ask.Alignment,
                                                                                     .OverlayLevel = _Ask.OverlayLevel,
                                                                                     .At = *_Ask.Now,
                                                                                     .Search = _Memory.Search};
            }

            return std::nullopt;
        }

        auto At(int32_t cell) const -> const MCReached& { return _Memory.Cells[static_cast<size_t>(cell)]; }
        auto CellOf(int32_t cell) const -> MCRouteCell { return {cell / _Cols, cell % _Cols}; }
        auto AreaOf(int32_t cell) -> int32_t { return TileOf(cell / _Cols, cell % _Cols).Area; }

    private:
        struct MCMemory
        {
            uint32_t Search = 0;
            std::vector<MCReached> Cells;
            std::vector<MCTileSeen> Tiles;
            std::array<std::vector<int32_t>, Ring> Open;
            /// <summary>What the last search that found no way round units standing in its way (MCGlobalMap::NoWayRound)
            /// went round, and the cells it came to: the next search, through them, writes over its own.</summary>
            std::vector<MCRouteCell> RoundStanding;
            std::vector<bool> RoundReached;
        };

        static auto TheMemory() -> MCMemory&
        {
            static MCMemory memory;
            return memory;
        }

        /// <summary>Whether <paramref name="none"/> was found just before, for one like this that goes there too.</summary>
        auto Tells(const std::optional<MCGlobalMap::MCNoWay>& none) const -> bool
        {
            return none.has_value() && _Ask.Now.has_value() && *_Ask.Now >= none->At &&
                   *_Ask.Now < none->At + NoWaySeconds && none->Goal == _Goal && none->Alignment == _Ask.Alignment &&
                   none->OverlayLevel == _Ask.OverlayLevel;
        }

        /// <summary>Whether the last search, just before, found no way there for one like this: from a cell it came to, as
        /// the rest of a group's are, there's none either.</summary>
        auto FoundNoWay(int32_t first) const -> bool
        {
            return Tells(_Areas.NoWay) && _Areas.NoWay->Search == _Memory.Search &&
                   _Memory.Cells.size() == static_cast<size_t>(_Rows * _Cols) &&
                   _Memory.Cells[static_cast<size_t>(first)].Search == _Memory.Search;
        }

        /// <summary>The same, for the last that went round the units that stand in its way now.</summary>
        auto FoundNoWayRound(int32_t first) const -> bool
        {
            return !_Ask.Standing.empty() && Tells(_Areas.NoWayRound) && _Memory.RoundStanding == _Ask.Standing &&
                   _Memory.RoundReached.size() == static_cast<size_t>(_Rows * _Cols) &&
                   _Memory.RoundReached[static_cast<size_t>(first)];
        }

        void KeepReached()
        {
            _Memory.RoundStanding = _Ask.Standing;
            _Memory.RoundReached.resize(_Memory.Cells.size());

            for (size_t cell = 0; cell < _Memory.Cells.size(); cell++)
            {
                _Memory.RoundReached[cell] = _Memory.Cells[cell].Search == _Memory.Search;
            }
        }

        /// <summary>Makes what the last search left stale.</summary>
        void Begin()
        {
            const auto cells = static_cast<size_t>(_Rows * _Cols);

            if (_Memory.Cells.size() != cells || _Memory.Search == std::numeric_limits<uint32_t>::max())
            {
                _Memory.Cells.assign(cells, {});
                _Memory.Tiles.assign(cells / TileCells, {});
                _Memory.Search = 0;
            }

            _Memory.Search++;
            _Areas.NoWay.reset();

            for (std::vector<int32_t>& open : _Memory.Open)
            {
                open.clear();
            }
        }

        /// <summary>Marks the cells units stand on (MCRouteAsk::Standing) that are in the way.</summary>
        void MarkStanding()
        {
            for (const auto& [row, col] : _Ask.Standing)
            {
                if (OnMap(row, col) && ByOpenedGround(row, col))
                {
                    TileOf(row, col).Stood |= CellBit(row, col);
                }
            }
        }

        auto ByOpenedGround(int32_t row, int32_t col) -> bool
        {
            for (int32_t r = std::max(row - StandingReach, 0); r <= std::min(row + StandingReach, _Rows - 1); r++)
            {
                for (int32_t c = std::max(col - StandingReach, 0); c <= std::min(col + StandingReach, _Cols - 1); c++)
                {
                    if (MCOpenedGround::IsOpenedArea(_Areas, TileOf(r, c).Area))
                    {
                        return true;
                    }
                }
            }

            return false;
        }

        auto OnMap(int32_t row, int32_t col) const -> bool
        {
            return row >= 0 && col >= 0 && row < _Rows && col < _Cols;
        }

        /// <summary>The cell's bit in its tile's.</summary>
        static auto CellBit(int32_t row, int32_t col) -> uint32_t
        {
            return 1u << (row % MapCellDim * MapCellDim + col % MapCellDim);
        }

        auto TileOf(int32_t row, int32_t col) -> MCTileSeen&
        {
            const int32_t tileR = row / MapCellDim;
            const int32_t tileC = col / MapCellDim;
            MCTileSeen& seen = _Memory.Tiles[static_cast<size_t>(tileR * _Areas.Width + tileC)];

            if (seen.Search != _Memory.Search)
            {
                seen = {.Search = _Memory.Search, .Area = MCOpenedGround::AreaOf(_Areas, _Map, tileR, tileC)};

                if (seen.Area >= 0 && _Map.OnMap(tileR, tileC))
                {
                    const std::array<int32_t, TileCells> costs =
                        MCMoveMap::TileCosts(_Map.TileAt(tileR, tileC), 1, _Ask.OverlayLevel, _Ask.Alignment);

                    for (size_t cell = 0; cell < costs.size(); cell++)
                    {
                        seen.Walkable |= costs[cell] < MCMoveMap::BlockedCost ? 1u << cell : 0u;
                    }
                }
            }

            return seen;
        }

        auto Walkable(int32_t row, int32_t col) -> bool
        {
            return OnMap(row, col) && (TileOf(row, col).Walkable & CellBit(row, col)) != 0;
        }

        auto StoodOn(int32_t row, int32_t col) -> bool { return (TileOf(row, col).Stood & CellBit(row, col)) != 0; }

        /// <summary>The least a walk from the cell to the goal costs.</summary>
        auto Left(int32_t row, int32_t col) const -> int32_t
        {
            const int32_t rows = std::abs(row - _Goal[0]);
            const int32_t cols = std::abs(col - _Goal[1]);
            return SideCost * std::max(rows, cols) + (AcrossCost - SideCost) * std::min(rows, cols);
        }

        void Reach(int32_t cell, const MCReached& reached)
        {
            _Memory.Cells[static_cast<size_t>(cell)] = reached;
            _Memory.Open[static_cast<size_t>((reached.Cost + Left(cell / _Cols, cell % _Cols)) % Ring)].push_back(cell);
        }

        /// <summary>Reaches the cells beside this one that can be walked to from it.</summary>
        void StepOn(int32_t row, int32_t col)
        {
            const int32_t here = row * _Cols + col;
            const int32_t soFar = _Memory.Cells[static_cast<size_t>(here)].Cost;
            const int32_t area = TileOf(row, col).Area;

            for (int32_t rows = -1; rows <= 1; rows++)
            {
                for (int32_t cols = -1; cols <= 1; cols++)
                {
                    const int32_t toR = row + rows;
                    const int32_t toC = col + cols;
                    const bool across = rows != 0 && cols != 0;

                    if ((rows == 0 && cols == 0) || !Walkable(toR, toC) ||
                        (across && (!Walkable(toR, col) || !Walkable(row, toC))))
                    {
                        continue;
                    }

                    const int32_t cost = across ? AcrossCost : SideCost;
                    const int32_t whole = soFar + cost + (_Ask.Busy != nullptr ? _Ask.Busy->Extra(toR, toC, cost) : 0);
                    const int32_t to = toR * _Cols + toC;
                    const MCReached& been = _Memory.Cells[static_cast<size_t>(to)];

                    if (been.Search == _Memory.Search && been.Cost <= whole)
                    {
                        continue;
                    }

                    int32_t door = NoCell;
                    const int32_t toArea = TileOf(toR, toC).Area;

                    // (Nor across between two of them, as a leg's path can't.)
                    if (StoodOn(toR, toC) || (across && StoodOn(toR, col) && StoodOn(row, toC)))
                    {
                        _KeptOff = true;
                        continue;
                    }

                    // Into another area only through a door of theirs, straight.
                    if (toArea != area)
                    {
                        door = across ? NoCell
                                      : MCOpenedGround::DoorBetween(_Areas, _Map, area, toArea, {row, col}, {toR, toC});

                        if (door == NoCell)
                        {
                            continue;
                        }
                    }

                    Reach(to, {.Search = _Memory.Search, .Cost = whole, .From = here, .Door = door});
                }
            }
        }

        MCGlobalMap& _Areas;
        const MCScenarioMap& _Map;
        const MCRouteAsk& _Ask;
        int32_t _Cols;
        int32_t _Rows;
        MCMemory& _Memory;
        MCRouteCell _Goal{};
        /// <summary>Whether a unit that stands there (MCRouteAsk::Standing) kept the search from a step.</summary>
        bool _KeptOff = false;
    };

    /// <summary>The metres of a walk of <paramref name="cost"/>.</summary>
    auto MetresOf(int32_t cost) -> int32_t
    {
        return static_cast<int32_t>(static_cast<float>(cost) / SideCost * MCTerrain::MetersPerVertexDivMapcellDim *
                                    MetersPerWorldUnit);
    }
}

MCBusyCells::MCBusyCells(int32_t rows, int32_t cols)
    : _Rows(rows), _Cols(cols), _Routes(static_cast<size_t>(rows * cols)), _Last(static_cast<size_t>(rows * cols))
{
}

auto MCBusyCells::Add(std::span<const MCRouteCell> route) -> void
{
    // Past the most that count, each cell has its number already.
    if (_Added == std::numeric_limits<uint8_t>::max())
    {
        return;
    }

    _Added++;

    for (const auto& [row, col] : route)
    {
        for (int32_t r = std::max(row - Strip, 0); r <= std::min(row + Strip, _Rows - 1); r++)
        {
            for (int32_t c = std::max(col - Strip, 0); c <= std::min(col + Strip, _Cols - 1); c++)
            {
                const auto cell = static_cast<size_t>(r * _Cols + c);

                if (_Last[cell] != _Added)
                {
                    _Last[cell] = _Added;
                    _Routes[cell] = static_cast<uint8_t>(std::min(_Routes[cell] + 1, MostRoutes));
                }
            }
        }
    }
}

auto MCFindWalkRoute(MCGlobalMap& areas, const MCScenarioMap& map, const MCRouteAsk& ask,
                     std::span<MCGlobalPathStep> path, std::vector<MCRouteCell>& cells) -> int32_t
{
    cells.clear();
    MCWalkSearch search(areas, map, ask);
    const std::optional<int32_t> last = search.Run();

    if (!last.has_value())
    {
        return 0;
    }

    std::vector<int32_t> walk;

    for (int32_t cell = *last; cell != NoCell; cell = search.At(cell).From)
    {
        walk.push_back(cell);
    }

    std::ranges::reverse(walk);
    const int32_t whole = search.At(*last).Cost;
    const auto doors = std::ranges::count_if(walk, [&search](int32_t cell) { return search.At(cell).Door != NoCell; });

    // Room for each door's step and the goal's.
    if (static_cast<size_t>(doors) >= path.size())
    {
        return 0;
    }

    size_t steps = 0;

    for (size_t at = 0; at < walk.size(); at++)
    {
        const MCReached& reached = search.At(walk[at]);

        if (reached.Door != NoCell)
        {
            path[steps++] = {.ThruArea = search.AreaOf(walk[at - 1]),
                             .GoalDoor = reached.Door,
                             .CostToGoal = MetresOf(whole - reached.Cost)};
        }
    }

    // The goal, as 1998's search writes it: past the last door there is.
    path[steps++] = {.ThruArea = search.AreaOf(*last), .GoalDoor = areas.NumDoors + 1};
    cells.reserve(walk.size());
    std::ranges::transform(walk, std::back_inserter(cells), [&search](int32_t cell) { return search.CellOf(cell); });
    return static_cast<int32_t>(steps);
}
