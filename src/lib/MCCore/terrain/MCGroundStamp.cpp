// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "terrain/MCGroundStamp.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <queue>

namespace
{
    using Textures = std::array<uint8_t, MCGroundTile::Corners>;
    using Heights = std::array<uint8_t, MCGroundTile::Corners>;
    /// <summary>Something that holds or doesn't for each corner of a tile.</summary>
    using CornerFlags = std::array<bool, MCGroundTile::Corners>;

    /// <summary>The most two corners of a tile may be apart, water counted as <see cref="WaterLevel"/>.</summary>
    constexpr int32_t TileReach = 2;
    /// <summary>
    /// The level of elevation 0, whose tile's other corners are at most 1 up: with it one lower, the same reach serves
    /// every corner.
    /// </summary>
    constexpr int32_t WaterLevel = -1;
    /// <summary>The most a lake's shore is above it.</summary>
    constexpr int32_t ShoreReach = 1;
    /// <summary>What a corner changed costs a blend, against the place of its new texture among the choices.</summary>
    constexpr int32_t ChangeCost = 100;

    int32_t LevelOf(int32_t elevation)
    {
        return elevation == 0 ? WaterLevel : elevation;
    }

    /// <summary>The elevation of <paramref name="level"/>; the level between water and the lowest ground is ground.</summary>
    int32_t ElevationOf(int32_t level)
    {
        return level == WaterLevel ? 0 : (std::max)(level, 1);
    }

    bool IsFlat(const MCGroundTile& tile)
    {
        return std::ranges::all_of(tile.Elevations, [&tile](int32_t other) { return other == tile.Elevations[0]; });
    }

    /// <summary>A map's ground as it changes: its vertices' heights and what each tile is to be.</summary>
    class GroundFitter
    {
    public:
        GroundFitter(const MCGroundMap& map, std::span<const MCGroundChange> stamp, const MCGroundRules& rules)
            : _map(map)
            , _rules(rules)
            , _width(static_cast<size_t>(map.Width))
            , _height(map.Tiles.size() / _width)
            , _tiles(map.Tiles)
            , _stamped(map.Tiles.size())
            , _fixed(VertexCount())
            , _ofStamp(VertexCount())
        {
            for (const MCGroundChange& change : stamp)
            {
                _tiles[change.Tile] = change.Ground;
                _stamped[change.Tile] = true;
            }
        }

        std::vector<MCGroundChange> Fit()
        {
            Slope();
            FixStampTextures();
            Blend();
            std::vector<MCGroundChange> changes;

            for (size_t i = 0; i < _tiles.size(); i++)
            {
                if (!_stamped[i] && _tiles[i] != _map.Tiles[i])
                {
                    changes.push_back({i, _tiles[i]});
                }
            }

            return changes;
        }

    private:
        size_t VertexCount() const { return (_width + 1) * (_height + 1); }

        /// <summary>The vertex at corner <paramref name="corner"/> of tile <paramref name="tile"/>.</summary>
        size_t VertexOf(size_t tile, size_t corner) const
        {
            return (tile / _width + corner / 2) * (_width + 1) + tile % _width + corner % 2;
        }

        /// <summary>Calls <paramref name="action"/> with each tile at <paramref name="vertex"/>.</summary>
        template <typename Action> void ForTilesAt(size_t vertex, Action action) const
        {
            const size_t col = vertex % (_width + 1);
            const size_t row = vertex / (_width + 1);

            for (size_t corner = 0; corner < MCGroundTile::Corners; corner++)
            {
                const size_t left = corner % 2;
                const size_t up = corner / 2;

                if (col >= left && row >= up && col - left < _width && row - up < _height)
                {
                    action((row - up) * _width + col - left);
                }
            }
        }

        /// <summary>
        /// Spreads the bounds from the stamp's vertices over the map: each is <paramref name="step"/> from the best of the
        /// eight beside it, <paramref name="better"/> saying which of two is.
        /// </summary>
        template <typename Better> void Spread(std::vector<int32_t>& bounds, int32_t step, Better better) const
        {
            const auto width = static_cast<int32_t>(_width + 1);
            const auto height = static_cast<int32_t>(_height + 1);
            const auto take = [&](int32_t col, int32_t row, int32_t fromCol, int32_t fromRow)
            {
                if (fromCol < 0 || fromRow < 0 || fromCol >= width || fromRow >= height)
                {
                    return;
                }

                const auto from = static_cast<size_t>(fromRow * width + fromCol);
                int32_t& bound = bounds[static_cast<size_t>(row * width + col)];
                bound = better(bound, bounds[from] + step);
            };

            // Down the map, then up it: with a step the same to all eight neighbours, two passes reach every vertex by its
            // shortest way.
            for (int32_t row = 0; row < height; row++)
            {
                for (int32_t col = 0; col < width; col++)
                {
                    take(col, row, col - 1, row);
                    take(col, row, col - 1, row - 1);
                    take(col, row, col, row - 1);
                    take(col, row, col + 1, row - 1);
                }
            }

            for (int32_t row = height - 1; row >= 0; row--)
            {
                for (int32_t col = width - 1; col >= 0; col--)
                {
                    take(col, row, col + 1, row);
                    take(col, row, col + 1, row + 1);
                    take(col, row, col, row + 1);
                    take(col, row, col - 1, row + 1);
                }
            }
        }

        /// <summary>
        /// Gives the ground around the stamp its heights: each vertex as it was, but no lower and no higher than the stamp's
        /// own let it be so far from them.
        /// </summary>
        void Slope()
        {
            // Far enough past any elevation, and far enough from overflowing as the steps add up.
            constexpr int32_t Unbounded = (std::numeric_limits<int32_t>::max)() / 2;
            std::vector<int32_t> lowest(VertexCount(), -Unbounded);
            std::vector<int32_t> highest(VertexCount(), Unbounded);

            for (size_t i = 0; i < _tiles.size(); i++)
            {
                for (size_t corner = 0; _stamped[i] && corner < MCGroundTile::Corners; corner++)
                {
                    const size_t vertex = VertexOf(i, corner);
                    lowest[vertex] = highest[vertex] = LevelOf(_tiles[i].Elevations[corner]);
                }
            }

            BoundShores(lowest, highest);
            Spread(lowest, -TileReach, [](int32_t a, int32_t b) { return (std::max)(a, b); });
            Spread(highest, TileReach, [](int32_t a, int32_t b) { return (std::min)(a, b); });

            for (size_t i = 0; i < _tiles.size(); i++)
            {
                for (size_t corner = 0; !_stamped[i] && corner < MCGroundTile::Corners; corner++)
                {
                    const size_t vertex = VertexOf(i, corner);
                    int32_t& elevation = _tiles[i].Elevations[corner];
                    const int32_t level = LevelOf(elevation);

                    // A stamp steeper than a tile shows has bounds that cross; the lower one keeps to it.
                    if (level < lowest[vertex] || level > highest[vertex])
                    {
                        elevation = ElevationOf((std::max)((std::min)(level, highest[vertex]), lowest[vertex]));
                    }
                }
            }
        }

        /// <summary>
        /// Keeps the ground beside the stamp's lakes above elevation 0 level with them or 1 up, as a shore's tile is; at
        /// elevation 0 the reach does (<see cref="WaterLevel"/>).
        /// </summary>
        void BoundShores(std::vector<int32_t>& lowest, std::vector<int32_t>& highest) const
        {
            std::vector<std::optional<int32_t>> lakes(VertexCount());
            std::vector<bool> stamped(VertexCount());

            for (size_t i = 0; i < _tiles.size(); i++)
            {
                for (size_t corner = 0; _stamped[i] && corner < MCGroundTile::Corners; corner++)
                {
                    const size_t vertex = VertexOf(i, corner);
                    stamped[vertex] = true;

                    if (_tiles[i].Textures[corner] == _rules.Water && _tiles[i].Elevations[corner] != 0)
                    {
                        lakes[vertex] = _tiles[i].Elevations[corner];
                    }
                }
            }

            for (size_t i = 0; i < _tiles.size(); i++)
            {
                for (size_t from = 0; !_stamped[i] && from < MCGroundTile::Corners; from++)
                {
                    const std::optional<int32_t>& lake = lakes[VertexOf(i, from)];

                    for (size_t corner = 0; lake.has_value() && corner < MCGroundTile::Corners; corner++)
                    {
                        if (const size_t vertex = VertexOf(i, corner); !stamped[vertex])
                        {
                            lowest[vertex] = (std::max)(lowest[vertex], *lake);
                            highest[vertex] = (std::min)(highest[vertex], *lake + ShoreReach);
                        }
                    }
                }
            }
        }

        /// <summary>Fixes the texture of each vertex of the stamp, for the tiles beside it.</summary>
        void FixStampTextures()
        {
            for (size_t i = 0; i < _tiles.size(); i++)
            {
                for (size_t corner = 0; _stamped[i] && !_tiles[i].Whole && corner < MCGroundTile::Corners; corner++)
                {
                    const size_t vertex = VertexOf(i, corner);
                    _fixed[vertex] = Beside(_tiles[i].Textures[corner]);
                    _ofStamp[vertex] = true;
                }
            }
        }

        /// <summary><paramref name="texture"/> as a tile of several textures has it.</summary>
        uint8_t Beside(uint8_t texture) const { return texture == _rules.Rough ? _rules.RoughBeside : texture; }

        /// <summary><paramref name="textures"/> as a tile shows them: rough only when every corner is.</summary>
        Textures Shown(Textures textures) const
        {
            if (std::ranges::any_of(textures, [this](uint8_t texture) { return texture != _rules.Rough; }))
            {
                std::ranges::transform(textures, textures.begin(), [this](uint8_t texture) { return Beside(texture); });
            }

            return textures;
        }

        /// <summary>
        /// Blends the tiles around the stamp. A vertex takes another texture once, so the tiles at it are looked at again no
        /// more than once for each of their corners, and the walk ends.
        /// </summary>
        void Blend()
        {
            std::queue<size_t> waiting;

            for (size_t i = 0; i < _tiles.size(); i++)
            {
                if (!_stamped[i] && (_tiles[i].Elevations != _map.Tiles[i].Elevations || HasFixedCorner(i)))
                {
                    waiting.push(i);
                }
            }

            while (!waiting.empty())
            {
                const size_t tile = waiting.front();
                waiting.pop();

                for (const size_t vertex : FitTile(tile))
                {
                    ForTilesAt(vertex,
                               [&](size_t other)
                               {
                                   if (!_stamped[other] && other != tile)
                                   {
                                       waiting.push(other);
                                   }
                               });
                }
            }
        }

        bool HasFixedCorner(size_t tile) const
        {
            for (size_t corner = 0; corner < MCGroundTile::Corners; corner++)
            {
                if (_fixed[VertexOf(tile, corner)].has_value())
                {
                    return true;
                }
            }

            return false;
        }

        /// <summary>Gives tile <paramref name="index"/> textures there is a tile for at its heights.</summary>
        /// <returns>The vertices it gave another texture, which the tiles beside it take too.</returns>
        std::vector<size_t> FitTile(size_t index)
        {
            MCGroundTile& tile = _tiles[index];
            const MCGroundTile& before = _map.Tiles[index];

            // Concrete and crops lie on flat ground, whatever is beside them, but not under water.
            if (tile.Whole && IsFlat(tile) && tile.Elevations[0] != 0)
            {
                return {};
            }

            Textures wanted = tile.Textures;
            CornerFlags free{};
            CornerFlags freeOrOfStamp{};
            CornerFlags wet{};

            for (size_t corner = 0; corner < MCGroundTile::Corners; corner++)
            {
                const std::optional<uint8_t>& fixed = _fixed[VertexOf(index, corner)];
                freeOrOfStamp[corner] = _ofStamp[VertexOf(index, corner)];

                if (tile.Elevations[corner] == 0)
                {
                    wanted[corner] = _rules.Water;
                    wet[corner] = true;
                }
                else if (fixed.has_value())
                {
                    wanted[corner] = *fixed;
                    wet[corner] = *fixed == _rules.Water;
                }
                else
                {
                    free[corner] = true;
                    freeOrOfStamp[corner] = true;
                    // Ground that moved takes no water with it.
                    wet[corner] =
                        wanted[corner] == _rules.Water && tile.Elevations[corner] == before.Elevations[corner];
                }
            }

            wanted = Shown(wanted);
            const bool asBefore = wanted == Shown(before.Textures) && tile.Elevations == before.Elevations;

            if (asBefore || IsShown(wanted, wet, tile))
            {
                tile.Textures = asBefore ? before.Textures : wanted;
                tile.Whole = asBefore && before.Whole;
                return {};
            }

            std::optional<Textures> best = Nearest(wanted, free, wet, tile);

            // No tile keeps the corners it shares with the stamp: it is given the nearest there is, and the seam shows
            // there. Its other corners are passed on as any tile's; those another tile gave a texture are the last to go.
            if (!best.has_value())
            {
                best = Nearest(wanted, freeOrOfStamp, wet, tile);
            }

            if (!best.has_value())
            {
                best = Nearest(wanted, {true, true, true, true}, wet, tile);
            }

            tile.Whole = false;

            if (!best.has_value())
            {
                tile.Textures = wanted;
                return {};
            }

            tile.Textures = *best;
            std::vector<size_t> changed;

            for (size_t corner = 0; corner < MCGroundTile::Corners; corner++)
            {
                if (free[corner] && (*best)[corner] != wanted[corner])
                {
                    const size_t vertex = VertexOf(index, corner);
                    _fixed[vertex] = (*best)[corner];
                    changed.push_back(vertex);
                }
            }

            return changed;
        }

        /// <summary>
        /// Whether there is a tile for <paramref name="textures"/> at <paramref name="tile"/>'s heights, with water only on
        /// the <paramref name="wet"/> corners, and on every one at elevation 0.
        /// </summary>
        bool IsShown(const Textures& textures, const CornerFlags& wet, const MCGroundTile& tile) const
        {
            const int32_t lowest = std::ranges::min(tile.Elevations);
            Heights heights{};

            for (size_t corner = 0; corner < MCGroundTile::Corners; corner++)
            {
                const int32_t height = tile.Elevations[corner] - lowest;
                const bool isWater = textures[corner] == _rules.Water;

                if (height > TileReach || (isWater && !wet[corner]) || (!isWater && tile.Elevations[corner] == 0))
                {
                    return false;
                }

                heights[corner] = static_cast<uint8_t>(height);
            }

            return _rules.HasTile(textures, heights);
        }

        /// <summary>
        /// The textures nearest <paramref name="wanted"/> there is a tile for at <paramref name="tile"/>'s heights, only the
        /// <paramref name="free"/> corners changed: the fewest of them, to a texture of the tile rather than another land's.
        /// </summary>
        std::optional<Textures> Nearest(const Textures& wanted, const CornerFlags& free, const CornerFlags& wet,
                                        const MCGroundTile& tile) const
        {
            std::vector<uint8_t> choices;
            const auto add = [&choices](uint8_t texture)
            {
                if (!std::ranges::contains(choices, texture))
                {
                    choices.push_back(texture);
                }
            };

            std::ranges::for_each(wanted, add);
            std::ranges::for_each(_rules.Land, add);
            std::optional<Textures> best;
            int32_t bestCost = (std::numeric_limits<int32_t>::max)();
            size_t combinations = 1;

            for (size_t corner = 0; corner < MCGroundTile::Corners; corner++)
            {
                combinations *= choices.size();
            }

            for (size_t combination = 0; combination < combinations; combination++)
            {
                Textures tried{};
                int32_t cost = 0;
                size_t rest = combination;
                bool allowed = true;

                for (size_t corner = 0; corner < MCGroundTile::Corners && allowed; corner++)
                {
                    const size_t choice = rest % choices.size();
                    rest /= choices.size();
                    tried[corner] = choices[choice];

                    if (tried[corner] != wanted[corner])
                    {
                        allowed = free[corner];
                        cost += ChangeCost + static_cast<int32_t>(choice);
                    }
                }

                if (allowed && cost < bestCost && tried == Shown(tried) && IsShown(tried, wet, tile))
                {
                    best = tried;
                    bestCost = cost;
                }
            }

            return best;
        }

        const MCGroundMap& _map;
        const MCGroundRules& _rules;
        size_t _width;
        size_t _height;
        std::vector<MCGroundTile> _tiles;
        std::vector<bool> _stamped;
        /// <summary>The texture of each vertex the stamp or a blend gave one.</summary>
        std::vector<std::optional<uint8_t>> _fixed;
        /// <summary>Whether each vertex is the stamp's.</summary>
        std::vector<bool> _ofStamp;
    };
}

std::vector<MCGroundChange> MCGroundAround(const MCGroundMap& map, std::span<const MCGroundChange> stamp,
                                           const MCGroundRules& rules)
{
    if (map.Width <= 0 || stamp.empty())
    {
        return {};
    }

    return GroundFitter(map, stamp, rules).Fit();
}
