#include "stdafx.h"
#include "iface/MCJumpRing.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCScenarioMap.h"
#include "terrain/MCTerrain.h"

int GJumpRing = 0;

namespace
{
    using MCJumpRing::MCLine;
    using MCJumpRing::MCTile;
    using MCJumpRing::MCWork;

    /// <summary>
    /// The grid's step on the terrain's projection (its pixels, one of the world's picture's each): the edge is a
    /// straight line within a step, a fraction of a pixel off the shortest jump's circle.
    /// </summary>
    constexpr float GridStep = 8.0f;

    /// <summary>Halvings of a grid step that find where the edge passes from one tile to the next.</summary>
    constexpr int32_t BorderHalvings = 5;

    /// <summary>A point off the map: refused, and on no tile.</summary>
    constexpr float NoSpare = -1.0f;
    constexpr int32_t NoTile = -1;

    /// <summary>Whether a point with <paramref name="spare"/> is reached, as a click on it is checked.</summary>
    bool Reached(float spare)
    {
        return !(spare < 0.0f);
    }

    /// <summary>Whether <paramref name="at"/> is on <paramref name="tile"/> as it's drawn.</summary>
    bool Holds(const MCTile& tile, const MCVector2D& at)
    {
        for (size_t corner = 0; corner < tile.Corners.size(); corner++)
        {
            const MCVector2D& from = tile.Corners[corner];
            const MCVector2D& to = tile.Corners[(corner + 1) % tile.Corners.size()];

            if ((to.X - from.X) * (at.Y - from.Y) - (to.Y - from.Y) * (at.X - from.X) < 0.0f)
            {
                return false;
            }
        }

        return true;
    }

    /// <summary>
    /// The world's point a click on <paramref name="tile"/> gives at <paramref name="at"/> on the terrain's projection
    /// (MCCamera::InverseProject's).
    /// </summary>
    MCVector3D ClickOn(const MCTile& tile, const MCVector2D& at)
    {
        const float across = (at.X - tile.Corners[0].X) / MCTerrain::ProjectionCos;
        const float down = (at.Y - tile.Corners[0].Y) / MCTerrain::ProjectionSin;
        return {tile.Top.X + (down + across) / 2.0f, tile.Top.Y - (down - across) / 2.0f, tile.Top.Z};
    }

    /// <summary>The least any of <paramref name="jumps"/> has to spare at <paramref name="position"/>.</summary>
    float LeastSpare(std::span<const MCJumpReach> jumps, const MCVector3D& position)
    {
        float least = std::numeric_limits<float>::max();

        for (const MCJumpReach& jump : jumps)
        {
            least = std::min(least, jump.Spare(position));
        }

        return least;
    }

    /// <summary>
    /// Into <paramref name="tiles"/>, the map's tiles that <paramref name="jump"/> may reach: those under its circle, and
    /// one more all round (a click on a slope gives a point off its tile).
    /// </summary>
    void TilesReached(const MCJumpReach& jump, std::vector<MCTile>& tiles)
    {
        tiles.clear();
        const MCScenarioMap& map = GameMap();
        const float side = MCTerrain::MetersPerVertex;
        const MCVector3D& topLeft = MCTerrain::MapTopLeft3d100;
        const auto tileOf = [side](float along) { return static_cast<int32_t>(std::floor(along / side)); };
        const int32_t firstCol = std::max(tileOf(jump.From.X - jump.Range - topLeft.X) - 1, 0);
        const int32_t lastCol = std::min(tileOf(jump.From.X + jump.Range - topLeft.X) + 1, map.Width - 2);
        const int32_t firstRow = std::max(tileOf(topLeft.Y - jump.From.Y - jump.Range) - 1, 0);
        const int32_t lastRow = std::min(tileOf(topLeft.Y - jump.From.Y + jump.Range) + 1, map.Height - 2);
        const auto corner = [&](int32_t row, int32_t col)
        {
            return MCVector3D(topLeft.X + static_cast<float>(col) * side, topLeft.Y - static_cast<float>(row) * side,
                              static_cast<float>(map.TileAt(row, col).Elevation() + map.BaseElevation) *
                                  MCTerrain::MetersPerElevLevel);
        };

        for (int32_t row = firstRow; row <= lastRow; row++)
        {
            for (int32_t col = firstCol; col <= lastCol; col++)
            {
                const std::array corners = {corner(row, col), corner(row, col + 1), corner(row + 1, col + 1),
                                            corner(row + 1, col)};
                MCTile& tile = tiles.emplace_back();
                tile.Top = corners.front();
                std::ranges::transform(corners, tile.Corners.begin(), MCTerrain::ProjectTerrainUnrounded);
            }
        }
    }

    /// <summary>
    /// Into <paramref name="work"/>'s Piece, the points of its grid (<paramref name="width"/> across) joined to
    /// <paramref name="start"/>, side by side, that are reached as it is, or not as it isn't.
    /// </summary>
    void FollowPiece(MCWork& work, int32_t width, size_t start)
    {
        const auto across = static_cast<size_t>(width);
        const bool reached = Reached(work.Spare[start]);
        const auto follow = [&](size_t at)
        {
            if (work.Followed[at] == 0 && Reached(work.Spare[at]) == reached)
            {
                work.Followed[at] = 1;
                work.Piece.push_back(at);
            }
        };

        work.Piece.clear();
        follow(start);

        for (size_t next = 0; next < work.Piece.size(); next++)
        {
            const size_t at = work.Piece[next];

            if (at % across > 0)
            {
                follow(at - 1);
            }

            if (at % across + 1 < across)
            {
                follow(at + 1);
            }

            if (at >= across)
            {
                follow(at - across);
            }

            if (at + across < work.Spare.size())
            {
                follow(at + across);
            }
        }
    }

    /// <summary>
    /// In <paramref name="work"/>'s grid (<paramref name="width"/> across), turns the slivers of ground that is
    /// <paramref name="reached"/>, or isn't, smaller than a tile and apart from the rest of it (joined to
    /// <paramref name="rest"/>), into what lies round them. (A slope's tiles each read flat, a strip at the edge of one is
    /// reached past ground of the last that isn't, or the other way about.) No edge is left beside a point turned.
    /// </summary>
    void TurnSlivers(MCWork& work, int32_t width, bool reached, size_t rest)
    {
        const float tile = 2.0f * MCTerrain::ProjectionCos * MCTerrain::ProjectionSin * MCTerrain::MetersPerVertex *
                           MCTerrain::MetersPerVertex;
        const auto tilePoints = static_cast<size_t>(tile / (GridStep * GridStep));
        work.Followed.assign(work.Spare.size(), 0);
        FollowPiece(work, width, rest);

        for (size_t start = 0; start < work.Spare.size(); start++)
        {
            if (work.Followed[start] != 0 || Reached(work.Spare[start]) != reached)
            {
                continue;
            }

            FollowPiece(work, width, start);

            if (work.Piece.size() < tilePoints)
            {
                for (const size_t at : work.Piece)
                {
                    work.Spare[at] = reached ? NoSpare : 0.0f;
                }
            }
        }
    }
}

auto MCJumpReach::Spare(const MCVector3D& position) const -> float
{
    // The x87 code keeps dx and dy at full precision and rounds dz to a float.
    const double dx = static_cast<double>(From.X) - position.X;
    const double dy = static_cast<double>(From.Y) - position.Y;
    const float dz = From.Z - position.Z;
    const auto distance = static_cast<float>(std::sqrt(dy * dy + static_cast<double>(dz) * dz + dx * dx));
    return Range - distance;
}

auto MCJumpRing::Outline(std::span<const MCJumpReach> jumps, MCWork& work, std::vector<MCLine>& lines) -> void
{
    lines.clear();

    if (jumps.empty())
    {
        return;
    }

    // What all reach is within what the shortest jump does: the grid covers its circle, at the heights of the tiles there.
    const MCJumpReach& shortest = *std::ranges::min_element(jumps, {}, &MCJumpReach::Range);
    TilesReached(shortest, work.Tiles);

    if (work.Tiles.empty())
    {
        return;
    }

    const auto [lowest, highest] =
        std::ranges::minmax(work.Tiles | std::views::transform([](const MCTile& tile) { return tile.Top.Z; }));
    const MCVector2D middle = MCTerrain::ProjectTerrainUnrounded({shortest.From.X, shortest.From.Y, 0.0f});
    const float across = shortest.Range * std::numbers::sqrt2_v<float> * MCTerrain::ProjectionCos;
    const float down = shortest.Range * std::numbers::sqrt2_v<float> * MCTerrain::ProjectionSin;
    const auto before = [](float at) { return static_cast<int32_t>(std::floor(at / GridStep)) - 1; };
    const auto after = [](float at) { return static_cast<int32_t>(std::ceil(at / GridStep)) + 1; };
    const int32_t left = before(middle.X - across);
    const int32_t top = before(middle.Y - down - highest);
    const int32_t right = after(middle.X + across);
    const int32_t bottom = after(middle.Y + down - lowest);
    const int32_t width = right - left + 1;
    const auto indexOf = [&](int32_t x, int32_t y) { return static_cast<size_t>((y - top) * width + (x - left)); };
    const auto pointOf = [](int32_t x, int32_t y)
    { return MCVector2D(static_cast<float>(x) * GridStep, static_cast<float>(y) * GridStep); };
    work.Spare.assign(static_cast<size_t>(width) * static_cast<size_t>(bottom - top + 1), NoSpare);
    work.TileAt.assign(work.Spare.size(), NoTile);

    for (size_t i = 0; i < work.Tiles.size(); i++)
    {
        const MCTile& tile = work.Tiles[i];
        const auto [leastX, mostX] = std::ranges::minmax(tile.Corners, {}, &MCVector2D::X);
        const auto [leastY, mostY] = std::ranges::minmax(tile.Corners, {}, &MCVector2D::Y);

        for (int32_t y = std::max(before(leastY.Y), top); y <= std::min(after(mostY.Y), bottom); y++)
        {
            for (int32_t x = std::max(before(leastX.X), left); x <= std::min(after(mostX.X), right); x++)
            {
                if (const MCVector2D at = pointOf(x, y); Holds(tile, at))
                {
                    work.Spare[indexOf(x, y)] = LeastSpare(jumps, ClickOn(tile, at));
                    work.TileAt[indexOf(x, y)] = static_cast<int32_t>(i);
                }
            }
        }
    }

    // One piece of ground, round the point with the most to spare, and what lies outside it, as the grid's first point
    // does. What isn't reached first: a sliver of reached ground in one is then the ground's.
    TurnSlivers(work, width, false, 0);
    TurnSlivers(work, width, true,
                static_cast<size_t>(std::ranges::distance(work.Spare.begin(), std::ranges::max_element(work.Spare))));

    // Where the edge crosses the grid between two points of it, one reached and one not: within a tile, by what each has
    // to spare; between two, where the one ends or the edge crosses on either.
    const auto spareAt = [&](int32_t index, const MCVector2D& at)
    { return index == NoTile ? NoSpare : LeastSpare(jumps, ClickOn(work.Tiles[static_cast<size_t>(index)], at)); };
    const auto crossing = [&](int32_t x0, int32_t y0, int32_t x1, int32_t y1)
    {
        const size_t first = indexOf(x0, y0);
        const size_t second = indexOf(x1, y1);
        const bool firstIn = Reached(work.Spare[first]);
        MCVector2D in = firstIn ? pointOf(x0, y0) : pointOf(x1, y1);
        MCVector2D out = firstIn ? pointOf(x1, y1) : pointOf(x0, y0);
        const float spare = work.Spare[firstIn ? first : second];
        const float lacking = -work.Spare[firstIn ? second : first];
        const int32_t inTile = work.TileAt[firstIn ? first : second];
        const int32_t outTile = work.TileAt[firstIn ? second : first];

        if (inTile == outTile)
        {
            const float share = spare / (spare + lacking);
            return MCVector2D(in.X + (out.X - in.X) * share, in.Y + (out.Y - in.Y) * share);
        }

        for (int32_t halving = 0; halving < BorderHalvings; halving++)
        {
            const MCVector2D between((in.X + out.X) / 2.0f, (in.Y + out.Y) / 2.0f);
            const bool onIn = Holds(work.Tiles[static_cast<size_t>(inTile)], between);
            (Reached(spareAt(onIn ? inTile : outTile, between)) ? in : out) = between;
        }

        return in;
    };

    for (int32_t y = top; y < bottom; y++)
    {
        for (int32_t x = left; x < right; x++)
        {
            // The square's corners, clockwise from its first, and the sides the edge crosses.
            const std::array<std::array<int32_t, 2>, 4> corners = {{{x, y}, {x + 1, y}, {x + 1, y + 1}, {x, y + 1}}};
            std::array<bool, 4> reached{};

            for (size_t corner = 0; corner < corners.size(); corner++)
            {
                reached[corner] = Reached(work.Spare[indexOf(corners[corner][0], corners[corner][1])]);
            }

            std::array<MCVector2D, 4> crossings;
            size_t crossed = 0;

            for (size_t side = 0; side < corners.size(); side++)
            {
                const size_t next = (side + 1) % corners.size();

                if (reached[side] != reached[next])
                {
                    crossings[crossed++] =
                        crossing(corners[side][0], corners[side][1], corners[next][0], corners[next][1]);
                }
            }

            if (crossed == 2)
            {
                lines.push_back({crossings[0], crossings[1]});
            }
            else if (crossed == crossings.size())
            {
                // Two corners across from each other reached: each cut off on its own.
                const size_t turn = reached[0] ? 3 : 0;
                lines.push_back({crossings[turn], crossings[(turn + 1) % crossings.size()]});
                lines.push_back({crossings[(turn + 2) % crossings.size()], crossings[(turn + 3) % crossings.size()]});
            }
        }
    }
}
