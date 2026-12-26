// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "network/MCTileRuns.h"

#include <algorithm>
#include <cmath>

namespace
{
    /// <summary>The tile of <paramref name="tiles"/> nearest their middle, the first of several.</summary>
    size_t MiddleOf(const std::vector<size_t>& tiles, size_t width)
    {
        double column = 0.0;
        double row = 0.0;

        for (const size_t tile : tiles)
        {
            column += static_cast<double>(tile % width);
            row += static_cast<double>(tile / width);
        }

        column /= static_cast<double>(tiles.size());
        row /= static_cast<double>(tiles.size());
        return *std::ranges::min_element(tiles, {},
                                         [&](size_t tile)
                                         {
                                             return std::hypot(static_cast<double>(tile % width) - column,
                                                               static_cast<double>(tile / width) - row);
                                         });
    }
}

std::vector<MCTileRun> MCTileRunsOf(std::span<const int32_t> kinds, int32_t width, int32_t none)
{
    std::vector<MCTileRun> runs;

    if (width <= 0)
    {
        return runs;
    }

    const auto columns = static_cast<size_t>(width);
    const size_t rows = kinds.size() / columns;
    std::vector<bool> taken(kinds.size());

    for (size_t first = 0; first < rows * columns; first++)
    {
        if (taken[first] || kinds[first] == none)
        {
            continue;
        }

        MCTileRun run{.Kind = kinds[first], .Tiles = {first}, .Middle = first};
        taken[first] = true;

        // Grows as it is read: each tile adds its neighbours.
        for (size_t next = 0; next < run.Tiles.size(); next++)
        {
            const size_t column = run.Tiles[next] % columns;
            const size_t row = run.Tiles[next] / columns;

            for (size_t y = row == 0 ? 0 : row - 1; y <= (std::min)(row + 1, rows - 1); y++)
            {
                for (size_t x = column == 0 ? 0 : column - 1; x <= (std::min)(column + 1, columns - 1); x++)
                {
                    const size_t tile = y * columns + x;

                    if (!taken[tile] && kinds[tile] == run.Kind)
                    {
                        taken[tile] = true;
                        run.Tiles.push_back(tile);
                    }
                }
            }
        }

        std::ranges::sort(run.Tiles);
        run.Middle = MiddleOf(run.Tiles, columns);
        runs.push_back(std::move(run));
    }

    return runs;
}
