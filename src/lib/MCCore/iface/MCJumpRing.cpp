#include "stdafx.h"
#include "iface/MCJumpRing.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCScenarioMap.h"
#include "terrain/MCTerrain.h"

int GJumpRing = 0;

namespace
{
    using MCJumpRing::MCEdge;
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

    /// <summary>No side of the grid's squares.</summary>
    constexpr size_t NoSide = std::numeric_limits<size_t>::max();

    /// <summary>
    /// How far along the edge its easing reaches (the Gaussian's sigma, in pixels of the terrain's projection): a quarter
    /// of a tile's side (the missions' 128). A tile's notches go; a slope bends the edge over a tile and more, and stays.
    /// </summary>
    constexpr float EaseReach = 32.0f;

    /// <summary>
    /// How many times over: where a notch doubles back, the first leaves a hook, and the second, along the edge the first
    /// left, a bend.
    /// </summary>
    constexpr int32_t EasePasses = 2;

    /// <summary>The most of an edge's length its easing reaches, so that a small one keeps its shape.</summary>
    constexpr float EaseMostShare = 1.0f / 16.0f;

    /// <summary>
    /// The least of an edge that one unit's reach ends, in how far its easing reaches: less is a notch, where two units'
    /// reaches take turns from one tile to the next, no corner on either side of it.
    /// </summary>
    constexpr float LeastRun = 2.0f;

    /// <summary>About how far apart an edge's points are as it's eased.</summary>
    constexpr float EaseStep = 4.0f;

    /// <summary>How many times its reach the easing's neighbours are counted to (what is left out is under 0.3%).</summary>
    constexpr float EaseWindow = 3.0f;

    /// <summary>
    /// About how long the dashes and the gaps between them are, on the terrain's projection (the screen's pixels in a
    /// 1080-line window at its usual zoom), and the straight lines each dash is.
    /// </summary>
    constexpr float DashLength = 45.0f;
    constexpr float DashGap = 40.0f;
    constexpr int32_t DashLines = 5;

    /// <summary>
    /// How many dashes too few or too many an edge that changes keeps before it takes the number that fits, past the half
    /// where another fits it better: one whose length wavers there as its 'Mech walks would jump from one to the other.
    /// </summary>
    constexpr float DashesKept = 0.75f;

    /// <summary>The fewest dashes an edge has: a dash or two round a little ground wouldn't look like its edge.</summary>
    constexpr int32_t FewestDashes = 3;

    /// <summary>The least a dash and its gap are, half as long as usual: with no room for that, the edge is one line.</summary>
    constexpr float LeastDashAndGap = (DashLength + DashGap) / 2.0f;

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

    /// <summary>Which of <paramref name="jumps"/> has the least to spare at <paramref name="position"/>.</summary>
    size_t Shortest(std::span<const MCJumpReach> jumps, const MCVector3D& position)
    {
        const auto spare = [&position](const MCJumpReach& jump) { return jump.Spare(position); };
        return static_cast<size_t>(std::ranges::distance(jumps.begin(), std::ranges::min_element(jumps, {}, spare)));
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

    /// <summary>
    /// Into <paramref name="along"/>, how far round <paramref name="edge"/> each of its points is, then its length.
    /// </summary>
    void Measure(std::span<const MCVector2D> edge, std::vector<float>& along)
    {
        along.assign(1, 0.0f);

        for (size_t i = 0; i < edge.size(); i++)
        {
            const MCVector2D line = edge[(i + 1) % edge.size()] - edge[i];
            along.push_back(along.back() + std::hypot(line.X, line.Y));
        }
    }

    /// <summary>How far along an edge <paramref name="length"/> round its easing reaches.</summary>
    float EaseReachOf(float length)
    {
        return std::min(EaseReach, length * EaseMostShare);
    }

    /// <summary>
    /// The place <paramref name="at"/> round <paramref name="edge"/>, measured as <paramref name="along"/>, from its first
    /// point (past its length, round again).
    /// </summary>
    MCVector2D PlaceAt(std::span<const MCVector2D> edge, std::span<const float> along, float at)
    {
        const float place = std::fmod(at, along.back());
        const std::span<const float> ends = along.subspan(1, edge.size() - 1);
        const auto from =
            static_cast<size_t>(std::ranges::distance(ends.begin(), std::ranges::upper_bound(ends, place)));
        const float length = along[from + 1] - along[from];
        MCVector2D line = edge[(from + 1) % edge.size()] - edge[from];
        line *= length > 0.0f ? (place - along[from]) / length : 0.0f;
        return edge[from] + line;
    }

    /// <summary>
    /// Adds <paramref name="edge"/>'s corners to <paramref name="work"/>'s: where one unit's reach gives way to another's
    /// (its Whose) for longer than a notch, and the edge bulges out, as ground that several circles share does: where it goes
    /// in, that's a notch as well.
    /// </summary>
    void MarkCorners(const MCEdge& edge, MCWork& work)
    {
        const size_t points = edge.size();
        Measure(edge, work.Along);
        const float length = work.Along.back();
        const float reach = EaseReachOf(length);
        // The runs of points one unit's reach ends, by the first of each.
        work.Runs.clear();

        for (size_t i = 0; i < points; i++)
        {
            if (work.Whose[i] != work.Whose[(i + points - 1) % points])
            {
                work.Runs.push_back(i);
            }
        }

        const size_t runs = work.Runs.size();
        const auto isLong = [&](size_t run)
        {
            const float to = work.Along[work.Runs[(run + 1) % runs]] + (run + 1 == runs ? length : 0.0f);
            return to - work.Along[work.Runs[run]] >= LeastRun * reach;
        };

        // Followed round, an edge has the reached ground on its right as it lies on the screen: a turn that way bulges out.
        const auto bulges = [&](size_t point)
        {
            const float at = work.Along[point];
            const MCVector2D before = edge[point] - PlaceAt(edge, work.Along, at + length - reach);
            const MCVector2D after = PlaceAt(edge, work.Along, at + reach) - edge[point];
            return before.X * after.Y - before.Y * after.X > 0.0f;
        };

        size_t first = 0;

        while (first < runs && !isLong(first))
        {
            first++;
        }

        if (first == runs)
        {
            return;
        }

        // From a long one round to itself.
        size_t whose = work.Whose[work.Runs[first]];

        for (size_t next = 1; next <= runs; next++)
        {
            const size_t run = (first + next) % runs;

            if (const size_t start = work.Runs[run]; isLong(run) && work.Whose[start] != whose)
            {
                whose = work.Whose[start];

                if (bulges(start))
                {
                    work.Corners.push_back(edge[start]);
                }
            }
        }
    }

    /// <summary>
    /// <paramref name="edge"/>'s points, each the average of those near it by <paramref name="weights"/> (its own, then
    /// those one, two... away on either side), round the edge.
    /// </summary>
    MCEdge Averaged(std::span<const MCVector2D> edge, std::span<const float> weights)
    {
        MCEdge averaged(edge.size());

        for (size_t i = 0; i < edge.size(); i++)
        {
            averaged[i] = edge[i];
            averaged[i] *= weights.front();

            for (size_t away = 1; away < weights.size(); away++)
            {
                MCVector2D both = edge[(i + away) % edge.size()] + edge[(i + edge.size() - away) % edge.size()];
                both *= weights[away];
                averaged[i] += both;
            }
        }

        return averaged;
    }

    /// <summary>
    /// How much of its easing an edge's <paramref name="point"/> takes: all of it (1) at <paramref name="reach"/> or more
    /// from every one of <paramref name="corners"/>, less the nearer one is, none at it.
    /// </summary>
    float ShareEased(std::span<const MCVector2D> corners, const MCVector2D& point, float reach)
    {
        float nearest = reach;

        for (const MCVector2D& corner : corners)
        {
            nearest = std::min(nearest, std::hypot(corner.X - point.X, corner.Y - point.Y));
        }

        return nearest / reach;
    }

    /// <summary>
    /// Where round <paramref name="edge"/>, measured as <paramref name="along"/>, its dashes start: the furthest right it
    /// is level with its middle, a place that moves only as the edge does while its 'Mech walks.
    /// </summary>
    float DashesStart(std::span<const MCVector2D> edge, std::span<const float> along)
    {
        float middle = 0.0f;

        for (const MCVector2D& point : edge)
        {
            middle += point.Y / static_cast<float>(edge.size());
        }

        float start = 0.0f;
        float furthest = std::numeric_limits<float>::lowest();

        for (size_t i = 0; i < edge.size(); i++)
        {
            const MCVector2D& from = edge[i];
            const MCVector2D& to = edge[(i + 1) % edge.size()];

            if ((from.Y > middle) == (to.Y > middle))
            {
                continue;
            }

            const float share = (middle - from.Y) / (to.Y - from.Y);

            if (const float across = from.X + (to.X - from.X) * share; across > furthest)
            {
                furthest = across;
                start = along[i] + (along[i + 1] - along[i]) * share;
            }
        }

        return start;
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

auto MCJumpRing::Outline(std::span<const MCJumpReach> jumps, MCWork& work, std::vector<MCEdge>& edges) -> void
{
    edges.clear();
    work.Corners.clear();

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

    // Where the edge crosses a side of the grid's squares, between its two points, one reached and one not: within a tile,
    // by what each has to spare; between two, where the one ends or the edge crosses on either. And whose reach ends there:
    // the unit's with the least to spare, or nobody's (one past the units) where the map ends first. (Each point has two
    // sides from it, by twice its place in the grid: the one across, then the one down.)
    const auto spareAt = [&](int32_t index, const MCVector2D& at)
    { return index == NoTile ? NoSpare : LeastSpare(jumps, ClickOn(work.Tiles[static_cast<size_t>(index)], at)); };
    const auto crossing = [&](size_t side)
    {
        const size_t first = side / 2;
        const bool isDown = side % 2 != 0;
        const size_t second = first + (isDown ? static_cast<size_t>(width) : 1);
        const int32_t x = left + static_cast<int32_t>(first % static_cast<size_t>(width));
        const int32_t y = top + static_cast<int32_t>(first / static_cast<size_t>(width));
        const MCVector2D firstPoint = pointOf(x, y);
        const MCVector2D secondPoint = isDown ? pointOf(x, y + 1) : pointOf(x + 1, y);
        const bool firstIn = Reached(work.Spare[first]);
        MCVector2D in = firstIn ? firstPoint : secondPoint;
        MCVector2D out = firstIn ? secondPoint : firstPoint;
        const float spare = work.Spare[firstIn ? first : second];
        const float lacking = -work.Spare[firstIn ? second : first];
        const int32_t inTile = work.TileAt[firstIn ? first : second];
        const int32_t outTile = work.TileAt[firstIn ? second : first];
        const size_t whose =
            outTile == NoTile ? jumps.size() : Shortest(jumps, ClickOn(work.Tiles[static_cast<size_t>(inTile)], in));

        if (inTile == outTile)
        {
            const float share = spare / (spare + lacking);
            return std::pair(MCVector2D(in.X + (out.X - in.X) * share, in.Y + (out.Y - in.Y) * share), whose);
        }

        for (int32_t halving = 0; halving < BorderHalvings; halving++)
        {
            const MCVector2D between((in.X + out.X) / 2.0f, (in.Y + out.Y) / 2.0f);
            const bool onIn = Holds(work.Tiles[static_cast<size_t>(inTile)], between);
            (Reached(spareAt(onIn ? inTile : outTile, between)) ? in : out) = between;
        }

        return std::pair(in, whose);
    };

    // Across each square the edge runs from one of its sides to another, the reached ground on the same hand all the way:
    // round each reached corner, or several side by side.
    work.Next.assign(work.Spare.size() * 2, NoSide);

    for (int32_t y = top; y < bottom; y++)
    {
        for (int32_t x = left; x < right; x++)
        {
            // Its corners and its sides, clockwise from the first corner.
            const std::array corners = {indexOf(x, y), indexOf(x + 1, y), indexOf(x + 1, y + 1), indexOf(x, y + 1)};
            const std::array sides = {corners[0] * 2, corners[1] * 2 + 1, corners[3] * 2, corners[0] * 2 + 1};
            std::array<bool, corners.size()> reached{};
            std::ranges::transform(corners, reached.begin(), [&](size_t at) { return Reached(work.Spare[at]); });

            for (size_t side = 0; side < sides.size(); side++)
            {
                if (!reached[side] || reached[(side + 1) % sides.size()])
                {
                    continue;
                }

                size_t corner = side;

                while (reached[(corner + sides.size() - 1) % sides.size()])
                {
                    corner = (corner + sides.size() - 1) % sides.size();
                }

                work.Next[sides[side]] = sides[(corner + sides.size() - 1) % sides.size()];
            }
        }
    }

    for (size_t first = 0; first < work.Next.size(); first++)
    {
        if (work.Next[first] == NoSide)
        {
            continue;
        }

        MCEdge& edge = edges.emplace_back();
        work.Whose.clear();

        for (size_t side = first; work.Next[side] != NoSide; side = std::exchange(work.Next[side], NoSide))
        {
            const auto [at, whose] = crossing(side);
            edge.push_back(at);
            work.Whose.push_back(whose);
        }

        MarkCorners(edge, work);
    }
}

auto MCJumpRing::Ease(MCEdge& edge, MCWork& work) -> void
{
    for (int32_t pass = 0; pass < EasePasses; pass++)
    {
        Measure(edge, work.Along);
        const float length = work.Along.back();

        if (!(length > 0.0f))
        {
            return;
        }

        const float reach = EaseReachOf(length);
        const auto points = static_cast<size_t>(std::ceil(length / std::min(EaseStep, reach)));
        const float step = length / static_cast<float>(points);
        work.Even.resize(points);

        for (size_t i = 0; i < points; i++)
        {
            work.Even[i] = PlaceAt(edge, work.Along, step * static_cast<float>(i));
        }

        // A Gaussian along the edge: a point's own weight, then those of the ones 1, 2... away on either side.
        work.Weights.resize(static_cast<size_t>(std::ceil(EaseWindow * reach / step)) + 1);
        float sum = 0.0f;

        for (size_t away = 0; away < work.Weights.size(); away++)
        {
            const float far = static_cast<float>(away) * step / reach;
            work.Weights[away] = std::exp(-far * far / 2.0f);
            sum += away == 0 ? work.Weights[away] : 2.0f * work.Weights[away];
        }

        std::ranges::for_each(work.Weights, [sum](float& weight) { weight /= sum; });

        // Averaging pulls a closed edge in, the smaller the more: what it took off, averaged as well, is put back. A corner
        // where two units' ranges cross isn't rounded off, short of ground both reach: there's no easing there.
        edge = work.Even;
        std::ranges::transform(work.Even, Averaged(edge, work.Weights), work.Even.begin(), std::minus());
        const MCEdge putBack = Averaged(work.Even, work.Weights);

        for (size_t i = 0; i < points; i++)
        {
            MCVector2D moved = putBack[i] - work.Even[i];
            moved *= ShareEased(work.Corners, edge[i], reach);
            edge[i] += moved;
        }
    }
}

auto MCJumpRing::Dashes(std::span<const MCVector2D> edge, MCWork& work, int32_t& dashes, std::vector<MCLine>& lines)
    -> void
{
    Measure(edge, work.Along);
    const float length = work.Along.back();

    if (!(length > 0.0f))
    {
        return;
    }

    constexpr float DashAndGap = DashLength + DashGap;

    if (const float fitting = length / DashAndGap; std::abs(fitting - static_cast<float>(dashes)) > DashesKept)
    {
        dashes = static_cast<int32_t>(std::lround(fitting));
    }

    dashes = std::max(dashes, FewestDashes);
    const float apart = length / static_cast<float>(dashes);
    const float drawn = apart < LeastDashAndGap ? apart : apart * (DashLength / DashAndGap);
    const float line = drawn / static_cast<float>(DashLines);
    const float start = DashesStart(edge, work.Along);

    for (int32_t dash = 0; dash < dashes; dash++)
    {
        const float dashStart = start + apart * static_cast<float>(dash);
        MCVector2D from = PlaceAt(edge, work.Along, dashStart);

        for (int32_t i = 1; i <= DashLines; i++)
        {
            const MCVector2D to = PlaceAt(edge, work.Along, dashStart + line * static_cast<float>(i));
            lines.push_back({from, to});
            from = to;
        }
    }
}
