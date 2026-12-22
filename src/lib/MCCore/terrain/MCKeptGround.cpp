#include "stdafx.h"
#include "terrain/MCKeptGround.h"
#include "camera/MCCamera.h"
#include "color/MCPalette.h"
#include "platform/MCFrameLog.h"
#include "platform/MCRenderer.h"
#include "platform/MCSavedUnder.h"
#include "platform/MCSlidingPixels.h"
#include "terrain/MCMapBlockManager.h"
#include "vfx/MCVfx.h"
#include "vfx/MCVfxFunctions.h"

namespace
{
    /// <summary>The colour of the world's pixels no quad draws (a world surface's pixels start as zeros).</summary>
    constexpr int32_t Uncovered = 0;
    static_assert(Uncovered == 0, "a cleared world surface (MCSavedUnder::Zeroed) is taken as wiped");
    /// <summary>
    /// A frame draws the whole ground when it finds more boxes than this before they are joined, most of the ground changed
    /// (or when their pixels pass a share of the pane's, MCSavedUnder::WholeShareOf).
    /// </summary>
    constexpr size_t MostBoxes = 512;

    /// <summary>The frame log's counts: a frame's kind (one of the four), and its boxes and their pixels.</summary>
    constexpr std::string_view StillCount = "ground kept";
    constexpr std::string_view ShiftedCount = "ground moved";
    constexpr std::string_view ZoomedCount = "ground zoomed";
    constexpr std::string_view WholeCount = "ground whole";
    constexpr std::string_view BoxesCount = "ground boxes";
    constexpr std::string_view BoxPixelsCount = "ground box pixels";
    /// <summary>... and the pixels of ground put back under the boxes, where something stood.</summary>
    constexpr std::string_view UnderPixelsCount = "ground under pixels";
    /// <summary>... and the moved frames that had to move the pixels themselves, out of room.</summary>
    constexpr std::string_view OutOfRoomCount = "ground out of room";

    MCKeptGroundCounts& Tally()
    {
        static MCKeptGroundCounts counts;
        return counts;
    }

    bool& Checking()
    {
        static bool on = false;
        return on;
    }

    bool Empty(const MCRect& box)
    {
        return box.X1 < box.X0 || box.Y1 < box.Y0;
    }

    int64_t Area(const MCRect& box)
    {
        return Empty(box) ? 0 : static_cast<int64_t>(box.X1 - box.X0 + 1) * static_cast<int64_t>(box.Y1 - box.Y0 + 1);
    }

    MCRect Moved(const MCRect& box, int32_t dx, int32_t dy)
    {
        return Empty(box) ? box : MCRect{box.X0 + dx, box.Y0 + dy, box.X1 + dx, box.Y1 + dy};
    }

    MCRect Within(const MCRect& box, const MCRect& bounds)
    {
        return MCRect{std::max(box.X0, bounds.X0), std::max(box.Y0, bounds.Y0), std::min(box.X1, bounds.X1),
                      std::min(box.Y1, bounds.Y1)};
    }

    /// <summary>Whether two boxes share a pixel.</summary>
    bool Meet(const MCRect& a, const MCRect& b)
    {
        return !Empty(a) && !Empty(b) && a.X0 <= b.X1 && b.X0 <= a.X1 && a.Y0 <= b.Y1 && b.Y0 <= a.Y1;
    }

    MCRect Joined(const MCRect& a, const MCRect& b)
    {
        return MCRect{std::min(a.X0, b.X0), std::min(a.Y0, b.Y0), std::max(a.X1, b.X1), std::max(a.Y1, b.Y1)};
    }

    /// <summary>
    /// Joins boxes whose joined box holds no more pixels than the two apart (one inside another, or two overlapping or
    /// side by side along an edge), until none do: a quad's box and its neighbours' overlap that much, a ring of them
    /// (the fog round a walking mech) doesn't, so the ring's middle isn't drawn.
    /// </summary>
    void JoinOverlapping(std::vector<MCRect>& boxes)
    {
        for (bool joined = true; joined;)
        {
            joined = false;

            for (size_t i = 0; i < boxes.size(); i++)
            {
                for (size_t j = i + 1; j < boxes.size();)
                {
                    const MCRect both = Joined(boxes[i], boxes[j]);

                    if (Area(both) <= Area(boxes[i]) + Area(boxes[j]))
                    {
                        boxes[i] = both;
                        boxes[j] = boxes.back();
                        boxes.pop_back();
                        joined = true;
                    }
                    else
                    {
                        j++;
                    }
                }
            }
        }
    }

    /// <summary>
    /// The quads on the pane by the parts of the pane their boxes reach: a coarse grid of cells, each listing the quads
    /// (in the order they're drawn) whose tile or overlays reach into it, to find the quads reaching into a box.
    /// </summary>
    class MCQuadCells
    {
    public:
        /// <summary>Lists the drawn quads of <paramref name="looks"/> (on the pane <paramref name="pane"/>) by cell.</summary>
        template <typename EachQuadOnPane>
        void Build(std::span<const MCQuadLook> looks, const MCRect& pane, EachQuadOnPane&& eachQuad)
        {
            _Across = (pane.X1 >> CellShiftX) + 1;
            _Down = (pane.Y1 >> CellShiftY) + 1;
            _Cells.resize(static_cast<size_t>(_Across) * static_cast<size_t>(_Down));

            for (std::vector<uint32_t>& cell : _Cells)
            {
                cell.clear();
            }

            eachQuad(
                [&](size_t i)
                {
                    const MCQuadLook& look = looks[i];

                    if (!look.Drawn)
                    {
                        return;
                    }

                    const MCRect reach = Within(Empty(look.Overlays) ? look.Tile
                                                : Empty(look.Tile)   ? look.Overlays
                                                                     : Joined(look.Tile, look.Overlays),
                                                pane);

                    if (Empty(reach))
                    {
                        return;
                    }

                    for (int32_t y = reach.Y0 >> CellShiftY; y <= reach.Y1 >> CellShiftY; y++)
                    {
                        for (int32_t x = reach.X0 >> CellShiftX; x <= reach.X1 >> CellShiftX; x++)
                        {
                            _Cells[static_cast<size_t>(y * _Across + x)].push_back(static_cast<uint32_t>(i));
                        }
                    }
                });
        }

        /// <summary>The quads listed in the cells <paramref name="box"/> (on the pane) reaches, in the order they're drawn.</summary>
        void Near(const MCRect& box, std::vector<uint32_t>& quads) const
        {
            quads.clear();

            for (int32_t y = box.Y0 >> CellShiftY; y <= box.Y1 >> CellShiftY; y++)
            {
                for (int32_t x = box.X0 >> CellShiftX; x <= box.X1 >> CellShiftX; x++)
                {
                    const std::vector<uint32_t>& cell = _Cells[static_cast<size_t>(y * _Across + x)];
                    quads.insert(quads.end(), cell.begin(), cell.end());
                }
            }

            std::ranges::sort(quads);
            const auto [first, last] = std::ranges::unique(quads);
            quads.erase(first, last);
        }

    private:
        /// <summary>A cell's width and height, as shifts (64 x 32 pixels: a quad's tile reaches about two).</summary>
        static constexpr int32_t CellShiftX = 6;
        static constexpr int32_t CellShiftY = 5;
        int32_t _Across = 0;
        int32_t _Down = 0;
        std::vector<std::vector<uint32_t>> _Cells;
    };

    /// <summary>GlobalPane, which the terrain's tiles are drawn into, made another pane while it lives.</summary>
    class MCGlobalPaneScope
    {
    public:
        explicit MCGlobalPaneScope(std::shared_ptr<MCPane> pane) : _Saved(GlobalPane) { GlobalPane = std::move(pane); }
        ~MCGlobalPaneScope() { GlobalPane = _Saved; }
        MCGlobalPaneScope(const MCGlobalPaneScope&) = delete;
        MCGlobalPaneScope& operator=(const MCGlobalPaneScope&) = delete;

    private:
        std::shared_ptr<MCPane> _Saved;
    };

    /// <summary>A picture of its own and a pane over all of it.</summary>
    struct MCPicture
    {
        std::shared_ptr<MCWindow> Window;
        std::shared_ptr<MCPane> Pane;
        /// <summary>How many pixels its pixels hold (a zoom's sizes reuse them, as the world surface does).</summary>
        size_t Capacity = 0;

        /// <summary>Whether it is <paramref name="width"/> x <paramref name="height"/>.</summary>
        bool Is(int32_t width, int32_t height) const
        {
            return Window != nullptr && Window->XMax == width - 1 && Window->YMax == height - 1;
        }

        /// <summary>Makes it <paramref name="width"/> x <paramref name="height"/> (its pixels as they were).</summary>
        void Make(int32_t width, int32_t height)
        {
            const size_t bytes = static_cast<size_t>(width) * static_cast<size_t>(height);

            if (Window == nullptr || bytes > Capacity)
            {
                Window = MCWindow::Make(width, height);
                Capacity = bytes;
            }

            Window->XMax = width - 1;
            Window->YMax = height - 1;
            Pane = std::make_shared<MCPane>(MCPane::Over(Window));
        }
    };
}

struct MCKeptGround::MCState
{
    /// <summary>The ground under what's drawn over it on the world surface (MCSavedUnder).</summary>
    std::shared_ptr<MCSavedUnder> Under = std::make_shared<MCSavedUnder>();
    /// <summary>A view onto the world surface cut to a box (its scissor), and a pane over all of it.</summary>
    std::shared_ptr<MCWindow> Cut;
    std::shared_ptr<MCPane> CutPane;
    /// <summary>The ground drawn whole, and the kept ground without what stands on it, to compare (CheckEveryFrame).</summary>
    MCPicture Checked;
    MCPicture Bare;

    /// <summary>
    /// Whether the world surface holds the last frame's ground (under what's saved in Under), drawn as the fields below
    /// say (the pointers among them only compared with the next frame's, never read through).
    /// </summary>
    bool Valid = false;
    /// <summary>The world surface the ground is kept on, and its size.</summary>
    const MCWindow* Target = nullptr;
    int32_t Width = 0;
    int32_t Height = 0;
    /// <summary>What the haze palettes came from: the camera's haze factor, the main camera's step, the palette's tables.</summary>
    int32_t HazeFactor = 0;
    int32_t HazeInc = 0;
    const uint8_t* HazeTables = nullptr;
    /// <summary>The block cache and the grid's quads a row.</summary>
    const MCMapBlockManager* Cache = nullptr;
    int32_t QuadsSide = 0;
    /// <summary>The map vertex row and column of the grid's top-left vertex.</summary>
    int32_t Row = 0;
    int32_t Col = 0;
    /// <summary>The quads with a corner on the pane.</summary>
    std::optional<MCGridQuads> OnPane;
    /// <summary>Each quad's look, by its place in the grid: the last frame's, and this frame's.</summary>
    std::vector<MCQuadLook> Then;
    std::vector<MCQuadLook> Now;
    /// <summary>This frame's boxes to draw, the quads on the pane by cell, and the quads reaching into a box.</summary>
    std::vector<MCRect> Boxes;
    MCQuadCells Cells;
    std::vector<uint32_t> Near;
    /// <summary>A column of the world surface beside a box, as it was before the box was drawn.</summary>
    std::vector<uint8_t> Column;
};

MCKeptGround::MCKeptGround() : _State(std::make_unique<MCState>())
{
}

MCKeptGround::~MCKeptGround() = default;

auto MCKeptGround::Forget() -> void
{
    _State->Valid = false;
    _State->Under->On = false;
    _State->Under->Drop();
}

auto MCKeptGround::Counts() -> const MCKeptGroundCounts&
{
    return Tally();
}

auto MCKeptGround::Rendered() -> void
{
    Tally().Renders++;
}

auto MCKeptGround::CheckEveryFrame(bool on) -> void
{
    Checking() = on;
}

namespace
{
    /// <summary>The map vertex row and column of a grid vertex (MCVertex::PosTile: 16 bits each, signed).</summary>
    std::pair<int32_t, int32_t> MapPlace(const MCVertex& vertex)
    {
        constexpr uint32_t HalfBits = 16;
        constexpr uint32_t HalfMask = 0xffff;
        return {static_cast<int16_t>(vertex.PosTile >> HalfBits), static_cast<int16_t>(vertex.PosTile & HalfMask)};
    }

    /// <summary>Calls <paramref name="each"/>(index, row, column) for each of the quads in <paramref name="quads"/>.</summary>
    template <typename Each> void EachQuad(const std::optional<MCGridQuads>& quads, int32_t quadsSide, Each&& each)
    {
        if (!quads.has_value())
        {
            return;
        }

        for (int32_t row = quads->FirstRow; row <= quads->LastRow; row++)
        {
            for (int32_t col = quads->FirstCol; col <= quads->LastCol; col++)
            {
                each(static_cast<size_t>(row * quadsSide + col), row, col);
            }
        }
    }

    /// <summary>Calls <paramref name="each"/>(pixel, i) for the pixels of column <paramref name="x"/> from row <paramref name="y0"/> to <paramref name="y1"/>.</summary>
    template <typename Each> void EachColumnPixel(MCWindow& window, int32_t x, int32_t y0, int32_t y1, Each&& each)
    {
        const std::span<uint8_t> pixels = window.Bytes();
        const auto stride = static_cast<size_t>(window.XMax + 1);

        for (int32_t y = y0; y <= y1; y++)
        {
            each(pixels[static_cast<size_t>(y) * stride + static_cast<size_t>(x)], static_cast<size_t>(y - y0));
        }
    }

    /// <summary>Whether (row, col) is one of <paramref name="quads"/>.</summary>
    bool Holds(const std::optional<MCGridQuads>& quads, int32_t row, int32_t col)
    {
        return quads.has_value() && row >= quads->FirstRow && row <= quads->LastRow && col >= quads->FirstCol &&
               col <= quads->LastCol;
    }

    /// <summary>Draws the ground's quads whole (every quad's tile, then every quad's overlay, in the grid's order) into GlobalPane.</summary>
    void DrawQuads(const MCKeptGround::MCGround& ground)
    {
        EachQuad(ground.OnPane, ground.QuadsSide, [&](size_t i, int32_t, int32_t)
                 { ground.Blocks[i].Draw(ground.Grid, ground.Cache, ground.HazeFactor); });
        EachQuad(ground.OnPane, ground.QuadsSide, [&](size_t i, int32_t, int32_t)
                 { ground.Blocks[i].DrawOverlay(ground.Grid, ground.Cache, ground.HazeFactor); });
    }

    /// <summary>The tiles and overlays <see cref="DrawQuads"/> draws (<see cref="MCKeptGroundCounts::Quads"/>).</summary>
    int64_t CountDrawn(const MCKeptGround::MCGround& ground, std::span<const MCQuadLook> looks)
    {
        int64_t drawn = 0;
        EachQuad(ground.OnPane, ground.QuadsSide, [&](size_t i, int32_t, int32_t)
                 { drawn += (Empty(looks[i].Tile) ? 0 : 1) + (Empty(looks[i].Overlays) ? 0 : 1); });
        return drawn;
    }

    /// <summary>
    /// Draws, into GlobalPane, the tiles then the overlays of the quads <paramref name="quads"/> (in the grid's order)
    /// that reach into <paramref name="box"/>.
    /// </summary>
    void DrawQuadsIn(const MCKeptGround::MCGround& ground, std::span<const MCQuadLook> looks,
                     std::span<const uint32_t> quads, const MCRect& box)
    {
        for (const uint32_t i : quads)
        {
            if (Meet(looks[i].Tile, box))
            {
                ground.Blocks[i].Draw(ground.Grid, ground.Cache, ground.HazeFactor);
                Tally().Quads++;
            }
        }

        for (const uint32_t i : quads)
        {
            if (Meet(looks[i].Overlays, box))
            {
                ground.Blocks[i].DrawOverlay(ground.Grid, ground.Cache, ground.HazeFactor);
                Tally().Quads++;
            }
        }
    }

    /// <summary>Why a frame that could lay the kept ground draws it whole.</summary>
    enum class MCWholeWhy
    {
        /// <summary>No quad drawn both frames, the quads not all moved alike, or a move that leaves none of the picture.</summary>
        Unalike,
        /// <summary>Too many boxes, or their pixels half the pane's or more.</summary>
        Busy,
    };

    /// <summary>
    /// The boxes a frame must draw into the kept ground after it moves by (<paramref name="dx"/>,
    /// <paramref name="dy"/>) from where the last frame drew it: the strips round the picture that's kept, which the move
    /// or the pane's new size uncovered (<paramref name="left"/>: what a new size has done to it already), and in it the
    /// boxes of the quads whose look changed or that came onto or left the pane. None, when the frame must draw the whole
    /// ground (why).
    /// </summary>
    std::expected<std::vector<MCRect>, MCWholeWhy> BoxesToDraw(
        const MCKeptGround::MCGround& ground, std::span<const MCQuadLook> then,
        const std::optional<MCGridQuads>& thenOnPane, std::span<const MCQuadLook> now, int32_t rowStep, int32_t colStep,
        const MCRect& pane, const MCSavedUnder::MCLeft& left, int32_t& dx, int32_t& dy)
    {
        const int32_t side = ground.QuadsSide;
        // The last frame's look of the quad at (row, col) now: the grid's quads are the map's, from its top-left vertex.
        const auto before = [&](int32_t row, int32_t col) -> const MCQuadLook*
        {
            const int32_t thenRow = row + rowStep;
            const int32_t thenCol = col + colStep;

            if (!Holds(thenOnPane, thenRow, thenCol))
            {
                return nullptr;
            }

            const MCQuadLook& look = then[static_cast<size_t>(thenRow * side + thenCol)];
            return look.Drawn ? &look : nullptr;
        };

        // How far the quads drawn both frames moved: all alike, or the ground is drawn whole.
        bool found = false;
        bool alike = true;
        EachQuad(ground.OnPane, side,
                 [&](size_t i, int32_t row, int32_t col)
                 {
                     const MCQuadLook* last = now[i].Drawn ? before(row, col) : nullptr;

                     if (last == nullptr)
                     {
                         return;
                     }

                     if (!found)
                     {
                         dx = now[i].X - last->X;
                         dy = now[i].Y - last->Y;
                         found = true;
                     }

                     alike = alike && now[i].X - last->X == dx && now[i].Y - last->Y == dy;
                 });

        // The part of the pane the kept picture fills.
        const MCRect kept = Within(Moved(left.Box, dx - left.MovedX, dy - left.MovedY), pane);

        if (!found || !alike || Empty(kept))
        {
            return std::unexpected(MCWholeWhy::Unalike);
        }

        std::vector<MCRect> boxes;
        const auto add = [&boxes](const MCRect& box, const MCRect& within)
        {
            const MCRect cut = Within(box, within);

            if (!Empty(cut))
            {
                boxes.push_back(cut);
            }
        };

        // The strips round it: above and below, then beside it.
        add(MCRect{0, 0, pane.X1, kept.Y0 - 1}, pane);
        add(MCRect{0, kept.Y1 + 1, pane.X1, pane.Y1}, pane);
        add(MCRect{0, kept.Y0, kept.X0 - 1, kept.Y1}, pane);
        add(MCRect{kept.X1 + 1, kept.Y0, pane.X1, kept.Y1}, pane);

        // The quads that came onto the pane or whose look changed: where they are now and where they were, in the kept
        // picture (the strips draw all that's in them).
        EachQuad(ground.OnPane, side,
                 [&](size_t i, int32_t row, int32_t col)
                 {
                     if (!now[i].Drawn)
                     {
                         return;
                     }

                     const MCQuadLook* last = before(row, col);

                     if (last == nullptr || last->Shows != now[i].Shows)
                     {
                         add(now[i].Tile, kept);
                         add(now[i].Overlays, kept);
                     }

                     if (last != nullptr && last->Shows != now[i].Shows)
                     {
                         add(Moved(last->Tile, dx, dy), kept);
                         add(Moved(last->Overlays, dx, dy), kept);
                     }
                 });

        // The quads that left it (or the grid), where they were.
        EachQuad(thenOnPane, side,
                 [&](size_t i, int32_t row, int32_t col)
                 {
                     const int32_t nowRow = row - rowStep;
                     const int32_t nowCol = col - colStep;

                     if (then[i].Drawn && (!Holds(ground.OnPane, nowRow, nowCol) ||
                                           !now[static_cast<size_t>(nowRow * side + nowCol)].Drawn))
                     {
                         add(Moved(then[i].Tile, dx, dy), kept);
                         add(Moved(then[i].Overlays, dx, dy), kept);
                     }
                 });

        if (boxes.size() > MostBoxes)
        {
            return std::unexpected(MCWholeWhy::Busy);
        }

        JoinOverlapping(boxes);
        int64_t pixels = 0;

        for (const MCRect& box : boxes)
        {
            pixels += Area(box);
        }

        if (pixels * MCSavedUnder::WholeShareOf > Area(pane))
        {
            return std::unexpected(MCWholeWhy::Busy);
        }

        return boxes;
    }

    /// <summary>A pixel where the kept ground and the ground drawn whole differ, and its two values.</summary>
    struct MCDifference
    {
        int32_t X = 0;
        int32_t Y = 0;
        uint8_t Kept = 0;
        uint8_t Whole = 0;
    };

    /// <summary>The first pixel where two pictures of one size differ; none when they don't.</summary>
    std::optional<MCDifference> FirstDifference(const MCWindow& kept, const MCWindow& whole)
    {
        const std::span<const uint8_t> a = kept.Bytes();
        const std::span<const uint8_t> b = whole.Bytes();
        const auto [at, other] = std::ranges::mismatch(a, b);

        if (at == a.end())
        {
            return std::nullopt;
        }

        const auto index = static_cast<int32_t>(at - a.begin());
        const int32_t stride = kept.XMax + 1;
        return MCDifference{.X = index % stride, .Y = index / stride, .Kept = *at, .Whole = *other};
    }

    std::string Text(const MCRect& box)
    {
        return Empty(box) ? std::string("none") : std::format("{}..{} x {}..{}", box.X0, box.X1, box.Y0, box.Y1);
    }

    std::string Text(const MCQuadLook& look)
    {
        if (!look.Drawn)
        {
            return "not drawn";
        }

        const MCQuadLook::MCShown& shows = look.Shows;
        return std::format("at ({}, {}), tile {} in {}, overlay {} with mines {} in {}, visible {}{}", look.X, look.Y,
                           shows.Texture, Text(look.Tile), shows.Overlay, shows.Mines, Text(look.Overlays),
                           shows.Visible, shows.PassedOver ? ", passed over" : "");
    }

    bool Holds(const MCRect& box, int32_t x, int32_t y)
    {
        return !Empty(box) && x >= box.X0 && x <= box.X1 && y >= box.Y0 && y <= box.Y1;
    }

    /// <summary>
    /// For a difference's report: the quads whose boxes hold the pixel (<paramref name="x"/>, <paramref name="y"/>) this
    /// frame or held it last frame (moved by (<paramref name="dx"/>, <paramref name="dy"/>)), both frames' looks, and
    /// the boxes drawn that hold it.
    /// </summary>
    std::string QuadsAt(const MCKeptGround::MCGround& ground, std::span<const MCQuadLook> then,
                        const std::optional<MCGridQuads>& thenOnPane, std::span<const MCQuadLook> now, int32_t rowStep,
                        int32_t colStep, int32_t dx, int32_t dy, std::span<const MCRect> boxes, int32_t x, int32_t y)
    {
        const int32_t side = ground.QuadsSide;
        std::string text;
        const auto lookThen = [&](int32_t row, int32_t col)
        {
            return Holds(thenOnPane, row + rowStep, col + colStep)
                       ? Text(then[static_cast<size_t>((row + rowStep) * side + col + colStep)])
                       : std::string("off the pane");
        };

        EachQuad(ground.OnPane, side,
                 [&](size_t i, int32_t row, int32_t col)
                 {
                     const bool nowHolds = now[i].Drawn && (Holds(now[i].Tile, x, y) || Holds(now[i].Overlays, x, y));
                     const MCQuadLook* last = Holds(thenOnPane, row + rowStep, col + colStep)
                                                  ? &then[static_cast<size_t>((row + rowStep) * side + col + colStep)]
                                                  : nullptr;
                     const bool thenHolds =
                         last != nullptr && last->Drawn &&
                         (Holds(Moved(last->Tile, dx, dy), x, y) || Holds(Moved(last->Overlays, dx, dy), x, y));

                     if (nowHolds || thenHolds)
                     {
                         text += std::format("\n    quad ({}, {}) now {}; then {}", row, col, Text(now[i]),
                                             lookThen(row, col));
                     }
                 });

        for (const MCRect& box : boxes)
        {
            if (Holds(box, x, y))
            {
                text += std::format("\n    in the box {}", Text(box));
            }
        }

        return text;
    }

    /// <summary>
    /// For a difference's report: the ground drawn whole again into <paramref name="scratch"/>, quad by quad, and each
    /// draw that changed the pixel (<paramref name="x"/>, <paramref name="y"/>).
    /// </summary>
    std::string WritersAt(const MCKeptGround::MCGround& ground, MCPicture& scratch, int32_t x, int32_t y)
    {
        const MCGlobalPaneScope drawing(scratch.Pane);
        VfxPaneWipe(*scratch.Pane, Uncovered);
        const uint8_t* pixel =
            &scratch.Window->Bytes()[static_cast<size_t>(y) * static_cast<size_t>(scratch.Window->XMax + 1) +
                                     static_cast<size_t>(x)];
        uint8_t was = *pixel;
        std::string text;
        const auto note = [&](std::string_view what, int32_t row, int32_t col)
        {
            if (*pixel != was)
            {
                text += std::format("\n    whole: the {} of quad ({}, {}) wrote {:#04x}", what, row, col, *pixel);
                was = *pixel;
            }
        };

        EachQuad(ground.OnPane, ground.QuadsSide,
                 [&](size_t i, int32_t row, int32_t col)
                 {
                     ground.Blocks[i].Draw(ground.Grid, ground.Cache, ground.HazeFactor);
                     note("tile", row, col);
                 });
        EachQuad(ground.OnPane, ground.QuadsSide,
                 [&](size_t i, int32_t row, int32_t col)
                 {
                     ground.Blocks[i].DrawOverlay(ground.Grid, ground.Cache, ground.HazeFactor);
                     note("overlay", row, col);
                 });
        return text;
    }
}

auto MCKeptGround::Draw(const MCGround& ground, const std::shared_ptr<MCPane>& pane) -> bool
{
    const std::shared_ptr<MCWindow> target = pane != nullptr ? pane->Window.lock() : nullptr;
    const auto quads = static_cast<size_t>(ground.QuadsSide) * static_cast<size_t>(std::max(ground.QuadsSide, 0));

    if (target == nullptr || target->Pixels == nullptr || target->View.has_value() || pane->X0 != 0 || pane->Y0 != 0 ||
        pane->X1 != target->XMax || pane->Y1 != target->YMax || target->XMax < 0 || target->YMax < 0 ||
        ground.Blocks.size() != quads || ground.Grid.empty())
    {
        Forget();
        return false;
    }

    MCState& state = *_State;
    MCSavedUnder& under = *state.Under;
    const int32_t width = target->XMax + 1;
    const int32_t height = target->YMax + 1;
    // The ground's own draws save nothing. Whether the surface holds only zeros (cleared since, nothing drawn): read
    // before a new size resets the saver, as a resize clears it.
    under.On = false;
    under.Keeping = true;
    const bool zeroed = MCRenderer::SavesUnder(*target, under) && under.Zeroed();

    // Another keeper's saver on the target (it drew its ground there) is replaced, and this ground drawn whole; so is it on
    // a surface made another size, but for a zoom's, which the saver followed (MCSavedUnder::Resize).
    if (state.Target != target.get() || !under.Fits(*target) || !MCRenderer::SavesUnder(*target, under))
    {
        under.Size(width, height);
        MCRenderer::SaveUnder(*target, state.Under);
        state.Cut.reset();
        state.Valid = false;
    }

    if (state.Cut == nullptr || state.Width != width || state.Height != height)
    {
        state.Cut = std::make_shared<MCWindow>();
        state.Cut->XMax = target->XMax;
        state.Cut->YMax = target->YMax;
        state.Cut->View = MCView{.Target = target};
        state.CutPane = std::make_shared<MCPane>(MCPane{state.Cut, 0, 0, target->XMax, target->YMax});
        state.Width = width;
        state.Height = height;
    }

    // Whether the surface was cleared since, or drawn into as another size.
    const bool lost = under.Lost();

    // This frame's looks, of the quads on the pane.
    state.Now.resize(quads);
    state.Then.resize(quads);
    const MCQuadScene scene = MCQuadScene::Now();
    EachQuad(ground.OnPane, ground.QuadsSide, [&](size_t i, int32_t, int32_t)
             { state.Now[i] = ground.Blocks[i].Look(ground.Grid, ground.Cache, ground.HazeFactor, scene); });

    const auto [row, col] = MapPlace(ground.Grid.front());
    const int32_t hazeInc = Eye() != nullptr ? Eye()->HazeInc : 0;
    const uint8_t* hazeTables = GamePalette().FadePalettes.data();
    const bool fresh = !state.Valid || state.Target != target.get() || under.Left.Pixels != target->Pixels.get() ||
                       state.HazeFactor != ground.HazeFactor || state.HazeInc != hazeInc ||
                       state.HazeTables != hazeTables || state.Cache != &ground.Cache ||
                       state.QuadsSide != ground.QuadsSide;
    bool whole = fresh || lost;
    int32_t dx = 0;
    int32_t dy = 0;
    const int32_t rowStep = row - state.Row;
    const int32_t colStep = col - state.Col;
    const MCRect paneBox{0, 0, target->XMax, target->YMax};
    MCKeptGroundCounts& counts = Tally();

    if (whole)
    {
        (fresh ? counts.WholeNew : counts.WholeLost)++;
        state.Boxes.clear();
    }
    else
    {
        std::expected<std::vector<MCRect>, MCWholeWhy> boxes =
            BoxesToDraw(ground, state.Then, state.OnPane, state.Now, rowStep, colStep, paneBox, under.Left, dx, dy);
        whole = !boxes.has_value();
        state.Boxes = boxes.has_value() ? std::move(*boxes) : std::vector<MCRect>();

        if (!boxes.has_value())
        {
            (boxes.error() == MCWholeWhy::Unalike ? counts.WholeUnalike : counts.WholeBusy)++;
        }
    }

    // The ground put back under this frame's boxes.
    int64_t putBack = 0;

    if (whole)
    {
        under.Drop();
        const MCGlobalPaneScope drawing(pane);

        // A cleared surface holds Uncovered (zeros) already.
        if (!zeroed)
        {
            MCSlidingPixels::Centre(*target);
            VfxPaneWipe(*pane, Uncovered);
        }

        under.Changes.MarkAll();
        DrawQuads(ground);
        counts.Quads += CountDrawn(ground, state.Now);
        counts.Whole++;
        MCFrameLog::Count(WholeCount);
    }
    else
    {
        // How far it's still to move: a zoom's new size moved it with the view's middle.
        const int32_t panX = dx - under.Left.MovedX;
        const int32_t panY = dy - under.Left.MovedY;

        if (panX != 0 || panY != 0)
        {
            under.Changes.MarkAll();

            if (!MCSlidingPixels::Move(*target, panX, panY))
            {
                counts.OutOfRoom++;
                MCFrameLog::Count(OutOfRoomCount);
            }

            // What stands on the ground moves with it.
            under.Move(panX, panY);
        }

        const MCGlobalPaneScope drawing(state.CutPane);
        int64_t pixels = 0;

        if (!state.Boxes.empty())
        {
            state.Cells.Build(
                state.Now, paneBox, [&](const auto& each)
                { EachQuad(ground.OnPane, ground.QuadsSide, [&](size_t i, int32_t, int32_t) { each(i); }); });
        }

        for (const MCRect& box : state.Boxes)
        {
            putBack += under.PutBack(*target, box);
            under.Changes.Mark(box);
            state.Cut->View->Scissor = box;
            VfxPaneWipe(*state.CutPane, Uncovered);
            state.Cells.Near(box, state.Near);
            // VfxNTileDraw passes over a tile whose last column is its clip's left edge (MCQuadLook's PassedOver),
            // which drawn whole it draws unless that edge is the pane's: a box is drawn with its clip a column further
            // left, and that column put back.
            const bool widened = box.X0 > 0;

            if (widened)
            {
                state.Column.resize(static_cast<size_t>(box.Y1 - box.Y0 + 1));
                EachColumnPixel(*target, box.X0 - 1, box.Y0, box.Y1,
                                [&](uint8_t& pixel, size_t i) { state.Column[i] = pixel; });
                state.Cut->View->Scissor = MCRect{box.X0 - 1, box.Y0, box.X1, box.Y1};
            }

            DrawQuadsIn(ground, state.Now, state.Near, box);

            if (widened)
            {
                EachColumnPixel(*target, box.X0 - 1, box.Y0, box.Y1,
                                [&](uint8_t& pixel, size_t i) { pixel = state.Column[i]; });
            }

            pixels += Area(box);
        }

        state.Cut->View->Scissor = MCRect{0, 0, -1, -1};
        const bool zoomed = under.Left.Resized;
        const bool shifted = dx != 0 || dy != 0;
        (zoomed ? counts.Zoomed : shifted ? counts.Shifted : counts.Still)++;
        counts.Boxes += static_cast<int64_t>(state.Boxes.size());
        counts.BoxPixels += pixels;
        MCFrameLog::Count(zoomed ? ZoomedCount : shifted ? ShiftedCount : StillCount);
        MCFrameLog::Count(BoxesCount, static_cast<int64_t>(state.Boxes.size()));
        MCFrameLog::Count(BoxPixelsCount, pixels);
    }

    counts.UnderPixels += putBack;
    MCFrameLog::Count(UnderPixelsCount, putBack);

    if (Checking())
    {
        if (!state.Checked.Is(width, height))
        {
            state.Checked.Make(width, height);
            state.Bare.Make(width, height);
        }

        under.CopyGround(*target, *state.Bare.Window);

        {
            const MCGlobalPaneScope drawing(state.Checked.Pane);
            VfxPaneWipe(*state.Checked.Pane, Uncovered);
            DrawQuads(ground);
        }

        counts.Checked++;

        if (const std::optional<MCDifference> difference = FirstDifference(*state.Bare.Window, *state.Checked.Window);
            difference.has_value() && counts.Different++ == 0)
        {
            counts.First = std::format(
                "frame {} ({}, {} x {}, moved {}, {}; {} boxes; {} pixels put back): pixel ({}, {}) kept {:#04x}, "
                "whole {:#04x}{}",
                counts.Checked, whole ? "whole" : "kept", width, height, dx, dy, state.Boxes.size(), putBack,
                difference->X, difference->Y, difference->Kept, difference->Whole,
                QuadsAt(ground, state.Then, state.OnPane, state.Now, rowStep, colStep, dx, dy, state.Boxes,
                        difference->X, difference->Y) +
                    WritersAt(ground, state.Checked, difference->X, difference->Y));
        }
    }

    state.Valid = true;
    state.Target = target.get();
    under.Left = MCSavedUnder::MCLeft{.Pixels = target->Pixels.get(), .Box = paneBox};
    state.HazeFactor = ground.HazeFactor;
    state.HazeInc = hazeInc;
    state.HazeTables = hazeTables;
    state.Cache = &ground.Cache;
    state.QuadsSide = ground.QuadsSide;
    state.Row = row;
    state.Col = col;
    state.OnPane = ground.OnPane;
    std::swap(state.Then, state.Now);
    // From here to the next frame's ground, what's drawn over it is saved.
    under.Keeping = false;
    under.On = true;
    under.Kept = !whole;
    return true;
}
