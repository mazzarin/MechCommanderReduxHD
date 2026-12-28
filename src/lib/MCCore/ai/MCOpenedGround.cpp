#include "stdafx.h"
#include "ai/MCOpenedGround.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCScenarioMap.h"

#include <limits>
#include <numeric>
#include <tuple>

namespace
{
    using MCCell = std::array<int32_t, 2>;

    /// <summary>The overlays a wall knocked down and a forest burnt down leave (MCMiscTerrainObject::SetDamage).</summary>
    constexpr uint32_t WallRubble = 0x3d;
    constexpr uint32_t BurntForest = 0x3f;
    /// <summary>The ground the area builder leaves out whatever stands on it (MCGlobalMap::FillArea).</summary>
    constexpr std::array<uint32_t, 2> ClosedTerrain = {0x29, 0x2a};
    /// <summary>MCGlobalMapDoor::Direction's: across the map (east) and down it (south).</summary>
    constexpr int8_t East = 1;
    constexpr int8_t South = 2;
    /// <summary>MCGlobalMapArea::Type's: bridges, which are walked onto at their ends alone.</summary>
    constexpr int32_t PlainArea = 0;
    constexpr int32_t NorthSouthBridge = 1;
    constexpr int32_t EastWestBridge = 2;
    /// <summary>The doors a cell can be the first side of: to the cell east of it and the one south.</summary>
    constexpr int32_t DoorsPerCell = 2;

    /// <summary>A step over the edge between two cells: the one north or west of it, and whether it leads south.</summary>
    struct MCEdge
    {
        MCCell First{};
        bool Down = false;

        auto Second() const -> MCCell { return {First[0] + (Down ? 1 : 0), First[1] + (Down ? 0 : 1)}; }
        /// <summary>The edge beside this one, <paramref name="cells"/> further along their line.</summary>
        auto Along(int32_t cells) const -> MCEdge
        {
            return {{First[0] + (Down ? 0 : cells), First[1] + (Down ? cells : 0)}, Down};
        }
    };

    /// <summary>Whether a tile in none of the file's areas was opened in the battle.</summary>
    auto IsOpened(const MCMapTile& tile) -> bool
    {
        const uint32_t overlay = tile.OverlayType();
        return (overlay == WallRubble || overlay == BurntForest) &&
               !std::ranges::contains(ClosedTerrain, tile.TerrainType()) && tile.BlockedCells() == 0;
    }

    /// <summary>Opened ground's first area and door, past the file's, its spare area and its search's own two doors.</summary>
    auto FirstArea(const MCGlobalMap& areas) -> int32_t
    {
        return areas.NumAreas + 1;
    }

    auto FirstDoor(const MCGlobalMap& areas) -> int32_t
    {
        return areas.NumDoors + 2;
    }

    auto SectorsIn(const MCGlobalMap& areas, int32_t tiles) -> int32_t
    {
        return (tiles + areas.SectorDim - 1) / areas.SectorDim;
    }

    auto NumberOf(const MCGlobalMap& areas, const MCEdge& edge) -> int32_t
    {
        const int32_t cell = edge.First[0] * areas.Width * MapCellDim + edge.First[1];
        return FirstDoor(areas) + cell * DoorsPerCell + (edge.Down ? 1 : 0);
    }

    auto EdgeOf(const MCGlobalMap& areas, int32_t door) -> MCEdge
    {
        const int32_t number = door - FirstDoor(areas);
        const int32_t cell = number / DoorsPerCell;
        const int32_t cols = areas.Width * MapCellDim;
        return {{cell / cols, cell % cols}, number % DoorsPerCell == 1};
    }

    auto AreaOfCell(const MCGlobalMap& areas, const MCScenarioMap& map, const MCCell& cell) -> int32_t
    {
        // (Rounded down: a cell west or north of the map is on none of its tiles.)
        return cell[0] < 0 || cell[1] < 0
                   ? -1
                   : MCOpenedGround::AreaOf(areas, map, cell[0] / MapCellDim, cell[1] / MapCellDim);
    }

    /// <summary>The areas either side of an edge.</summary>
    auto SidesOf(const MCGlobalMap& areas, const MCScenarioMap& map, const MCEdge& edge) -> std::array<int32_t, 2>
    {
        return {AreaOfCell(areas, map, edge.First), AreaOfCell(areas, map, edge.Second())};
    }

    /// <summary>Whether both cells of an edge, on the map, are open, as the file's doors are found (CalcGlobalDoors).</summary>
    auto IsOpen(const MCScenarioMap& map, const MCEdge& edge) -> bool
    {
        const auto passable = [&map](const MCCell& cell)
        {
            return map.TileAt(cell[0] / MapCellDim, cell[1] / MapCellDim)
                       .GetCellPassable(cell[0] % MapCellDim, cell[1] % MapCellDim) != 0;
        };

        return passable(edge.First) && passable(edge.Second());
    }

    /// <summary>Whether units go from <paramref name="area"/> over an edge: over a bridge's, only at its ends, and not once
    /// it's blown.</summary>
    auto LeadsOver(const MCGlobalMap& areas, int32_t area, const MCEdge& edge) -> bool
    {
        const MCGlobalMapArea leaves = MCOpenedGround::LegArea(areas, area);
        return leaves.Closed == 0 &&
               (leaves.Type == PlainArea || leaves.Type == (edge.Down ? NorthSouthBridge : EastWestBridge));
    }

    /// <summary>The map's opened tiles.</summary>
    auto OpenedTiles(const MCGlobalMap& areas, const MCScenarioMap& map) -> std::vector<MCCell>
    {
        std::vector<MCCell> tiles;

        for (int32_t tileR = 0; tileR < map.Height; tileR++)
        {
            for (int32_t tileC = 0; tileC < map.Width; tileC++)
            {
                if (IsOpened(map.TileAt(tileR, tileC)) && areas.CalcArea(tileR, tileC) < 0)
                {
                    tiles.push_back({tileR, tileC});
                }
            }
        }

        return tiles;
    }

    /// <summary>The edges between a tile's cells and those of the four beside it.</summary>
    auto EdgesRound(const MCCell& tile) -> std::vector<MCEdge>
    {
        const int32_t row = tile[0] * MapCellDim;
        const int32_t col = tile[1] * MapCellDim;
        std::vector<MCEdge> edges;

        for (int32_t along = 0; along < MapCellDim; along++)
        {
            for (const int32_t side : {-1, MapCellDim - 1})
            {
                edges.push_back({.First = {row + side, col + along}, .Down = true});
                edges.push_back({.First = {row + along, col + side}});
            }
        }

        return edges;
    }

    /// <summary>The areas' groups (MCGlobalMap::OpenedGroups), worked out if they aren't yet.</summary>
    auto GroupsOf(MCGlobalMap& areas, const MCScenarioMap& map) -> const std::vector<int32_t>&
    {
        if (areas.OpenedGroups.has_value())
        {
            return *areas.OpenedGroups;
        }

        std::vector<int32_t>& groups = areas.OpenedGroups.emplace();
        const std::vector<MCCell> tiles = OpenedTiles(areas, map);

        if (tiles.empty())
        {
            return groups;
        }

        groups.resize(
            static_cast<size_t>(FirstArea(areas) + SectorsIn(areas, areas.Height) * SectorsIn(areas, areas.Width)));
        std::iota(groups.begin(), groups.end(), 0);

        // Until all are joined, an area names one of a lower number joined to it; a group goes by its lowest.
        const auto groupOf = [&groups](int32_t area) -> int32_t
        {
            while (groups[static_cast<size_t>(area)] != area)
            {
                area = groups[static_cast<size_t>(area)];
            }

            return area;
        };

        const auto join = [&](int32_t one, int32_t other)
        {
            const int32_t first = groupOf(one);
            const int32_t second = groupOf(other);
            groups[static_cast<size_t>(std::max(first, second))] = std::min(first, second);
        };

        for (const MCGlobalMapDoor& door : std::span(areas.Doors).first(static_cast<size_t>(areas.NumDoors)))
        {
            if (door.Open != 0)
            {
                join(door.Area[0], door.Area[1]);
            }
        }

        for (const MCCell& tile : tiles)
        {
            for (const MCEdge& edge : EdgesRound(tile))
            {
                const auto [one, other] = SidesOf(areas, map, edge);

                // (Whether its cells are open just now is the search's to see: a gate or a building there may give way.)
                if (one >= 0 && other >= 0 && LeadsOver(areas, one, edge) && LeadsOver(areas, other, edge))
                {
                    join(one, other);
                }
            }
        }

        for (int32_t& group : groups)
        {
            group = groupOf(group);
        }

        return groups;
    }
}

auto MCOpenedGround::AreaOf(const MCGlobalMap& areas, const MCScenarioMap& map, int32_t tileR, int32_t tileC) -> int32_t
{
    if (const int32_t area = areas.CalcArea(tileR, tileC); area >= 0)
    {
        return area;
    }

    if (tileR >= areas.Height || tileC >= areas.Width || !map.OnMap(tileR, tileC) ||
        !IsOpened(map.TileAt(tileR, tileC)))
    {
        return -1;
    }

    const int32_t area =
        FirstArea(areas) + tileR / areas.SectorDim * SectorsIn(areas, areas.Width) + tileC / areas.SectorDim;
    // (A door keeps its areas in 16 bits.)
    return area <= std::numeric_limits<int16_t>::max() ? area : -1;
}

auto MCOpenedGround::Any(MCGlobalMap& areas, const MCScenarioMap& map) -> bool
{
    return !GroupsOf(areas, map).empty();
}

auto MCOpenedGround::MayJoin(MCGlobalMap& areas, const MCScenarioMap& map, const std::array<int32_t, 2>& from,
                             const std::array<int32_t, 2>& to) -> bool
{
    const int32_t one = AreaOf(areas, map, from[0], from[1]);
    const int32_t other = AreaOf(areas, map, to[0], to[1]);

    if (one < 0 || other < 0 || !Any(areas, map))
    {
        return false;
    }

    const std::vector<int32_t>& groups = GroupsOf(areas, map);
    return groups[static_cast<size_t>(one)] == groups[static_cast<size_t>(other)];
}

auto MCOpenedGround::IsOpenedArea(const MCGlobalMap& areas, int32_t area) -> bool
{
    return area >= FirstArea(areas);
}

auto MCOpenedGround::LegArea(const MCGlobalMap& areas, int32_t area) -> MCGlobalMapArea
{
    if (!IsOpenedArea(areas, area))
    {
        return areas.Areas[static_cast<size_t>(area)];
    }

    const int32_t sector = area - FirstArea(areas);
    const int32_t across = SectorsIn(areas, areas.Width);
    return {
        .SectorR = static_cast<int16_t>(sector / across), .SectorC = static_cast<int16_t>(sector % across), .Open = 1};
}

auto MCOpenedGround::LegDoor(const MCGlobalMap& areas, const MCScenarioMap& map, int32_t door) -> MCGlobalMapDoor
{
    if (door < FirstDoor(areas))
    {
        return areas.Doors[static_cast<size_t>(door)];
    }

    // The whole run of cells it is one of, as the file's doors are: those between the same two areas, all open.
    MCEdge first = EdgeOf(areas, door);
    const std::array<int32_t, 2> sides = SidesOf(areas, map, first);
    const auto isDoor = [&](const MCEdge& edge) -> bool
    {
        return sides[0] >= 0 && sides[1] >= 0 && SidesOf(areas, map, edge) == sides && IsOpen(map, edge) &&
               LeadsOver(areas, sides[0], edge) && LeadsOver(areas, sides[1], edge);
    };

    int32_t length = 0;

    if (isDoor(first))
    {
        while (isDoor(first.Along(-1)))
        {
            first = first.Along(-1);
        }

        while (isDoor(first.Along(length)))
        {
            length++;
        }
    }

    MCGlobalMapDoor run;
    run.Row = static_cast<int16_t>(first.First[0] / MapCellDim);
    run.Col = static_cast<int16_t>(first.First[1] / MapCellDim);
    run.CellR = static_cast<uint8_t>(first.First[0] % MapCellDim);
    run.CellC = static_cast<uint8_t>(first.First[1] % MapCellDim);
    run.Length = static_cast<int8_t>(length);
    run.Open = length > 0 ? 1 : 0;
    run.Area = {static_cast<int16_t>(sides[0]), static_cast<int16_t>(sides[1])};
    run.AreaCost = {1, 1};
    const int8_t direction = first.Down ? South : East;
    run.Direction = {direction, static_cast<int8_t>((direction + 2) % 4)};
    return run;
}

auto MCOpenedGround::DoorBetween(MCGlobalMap& areas, const MCScenarioMap& map, int32_t fromArea, int32_t toArea,
                                 const std::array<int32_t, 2>& from, const std::array<int32_t, 2>& to) -> int32_t
{
    if (std::max(fromArea, toArea) < FirstArea(areas))
    {
        return areas.DoorBetween(fromArea, toArea, from, to);
    }

    if (fromArea < 0 || toArea < 0)
    {
        return -1;
    }

    const MCEdge edge{std::min(from, to), from[0] != to[0]};
    return IsOpen(map, edge) && LeadsOver(areas, fromArea, edge) && LeadsOver(areas, toArea, edge)
               ? NumberOf(areas, edge)
               : -1;
}

auto MCOpenedGround::SameDoor(const MCGlobalMap& areas, const MCScenarioMap& map, int32_t one, int32_t other) -> bool
{
    if (one == other || std::min(one, other) < FirstDoor(areas))
    {
        return one == other;
    }

    const auto place = [&](int32_t door)
    {
        const MCGlobalMapDoor run = LegDoor(areas, map, door);
        return std::tuple(run.Direction[0], run.Row, run.Col, run.CellR, run.CellC);
    };

    return place(one) == place(other);
}

auto MCOpenedGround::Known(const MCGlobalMap& areas, const MCGlobalPathStep& leg) -> bool
{
    const int32_t sectors = SectorsIn(areas, areas.Height) * SectorsIn(areas, areas.Width);
    const int32_t cells = areas.Height * areas.Width * MapCellDim * MapCellDim;
    return leg.ThruArea >= 0 && leg.ThruArea < FirstArea(areas) + sectors && leg.GoalDoor >= 0 &&
           leg.GoalDoor < FirstDoor(areas) + cells * DoorsPerCell;
}
