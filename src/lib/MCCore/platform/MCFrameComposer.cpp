#include "stdafx.h"
#include "platform/MCFrameComposer.h"
#include "lib/MCWorkers.h"
#include "platform/MCChangedBoxes.h"
#include "platform/MCFrameLog.h"
#include "platform/MCNeverDestroyed.h"
#include "platform/MCRenderer.h"
#include "platform/MCWindowShade.h"

namespace
{
    /// <summary>The fewest rows of the picture's width a thread composites (fewer: one thread does them all).</summary>
    constexpr int64_t FewestRowsEach = 64;
    /// <summary>The screen's, the underlays' and the picture's changes are kept in the same cells (MCChangedCells).</summary>
    constexpr int32_t CellShift = MCChangedCells::ShiftX;
    static_assert(MCChangedCells::ShiftX == MCChangedCells::ShiftY);
    constexpr int32_t CellSize = 1 << CellShift;
    /// <summary>Changed past this share of the picture (three quarters), it's composited and uploaded whole.</summary>
    constexpr size_t MostChangedOf = 4;
    constexpr size_t MostChanged = 3;
    /// <summary>An underlay covering at least this share of the picture (a half), all of it changed, has the picture composited whole.</summary>
    constexpr int64_t MostlyCoversOf = 2;

    constexpr std::string_view CompositedCount = "present composited pixels";
    constexpr std::string_view UploadedCount = "present uploaded pixels";

    bool CheckingEveryFrame = false;

    MCFrameComposerCounts& Made()
    {
        static MCNeverDestroyed<MCFrameComposerCounts> counts;
        return *counts;
    }

    int32_t CellsOf(int32_t pixels)
    {
        return (pixels + CellSize - 1) >> CellShift;
    }

    /// <summary>A run of the picture's columns or rows: <c>Begin</c> to <c>End</c> - 1.</summary>
    struct MCRun
    {
        int32_t Begin = 0;
        int32_t End = 0;
    };

    /// <summary>
    /// Where the picture shows each cell of what lies under it: <paramref name="shown"/> is the pixel under each of the
    /// picture's columns (or rows) from <paramref name="begin"/> on, never stepping back; cell c's are from the c-th
    /// entry up to the next one's.
    /// </summary>
    std::vector<int32_t> CellEdges(std::span<const int32_t> shown, int32_t begin, int32_t pixels)
    {
        const int32_t cells = CellsOf(pixels);
        std::vector<int32_t> edges(static_cast<size_t>(cells) + 1);

        for (int32_t cell = 0; cell <= cells; ++cell)
        {
            edges[static_cast<size_t>(cell)] =
                begin + static_cast<int32_t>(std::ranges::lower_bound(shown, cell << CellShift) - shown.begin());
        }

        return edges;
    }

    /// <summary>An underlay this frame, its picture held, and the shade it's shown through (none: as it is).</summary>
    struct MCLiveUnderlay
    {
        MCRect Shown;
        std::shared_ptr<const MCWindow> Source;
        std::shared_ptr<const MCWindowShade> Shade;
    };

    std::vector<MCLiveUnderlay> LiveUnderlays(const MCFrame& frame)
    {
        std::vector<MCLiveUnderlay> live;

        for (const MCUnderlay& underlay : frame.Underlays)
        {
            if (std::shared_ptr<const MCWindow> source = underlay.Source.lock();
                source != nullptr && source->Pixels != nullptr && source->XMax >= 0 && source->YMax >= 0)
            {
                std::shared_ptr<const MCWindowShade> shade = MCWindowShade::Of(*source);
                live.push_back(
                    MCLiveUnderlay{.Shown = underlay.Rect, .Source = std::move(source), .Shade = std::move(shade)});
            }
        }

        return live;
    }

    /// <summary>An underlay's place in the picture.</summary>
    struct MCUnderlayPlace
    {
        /// <summary>Whose place it is: known by its owner, never read through.</summary>
        std::weak_ptr<const MCWindow> Source;
        int32_t SourceWidth = 0;
        int32_t SourceHeight = 0;
        MCRect Shown;
        /// <summary>The picture's columns it lies under, the source and screen pixel under each.</summary>
        MCRenderer::UnderlayColumns Columns{0, {}, {}};
        /// <summary>The picture's first row it lies under, and the source row under each from it on.</summary>
        int32_t FirstRow = 0;
        std::vector<int32_t> Rows;
        std::vector<int32_t> CellColumns;
        std::vector<int32_t> CellRows;

        MCRun ColumnRun() const { return {Columns.Begin, Columns.Begin + static_cast<int32_t>(Columns.Source.size())}; }

        MCRun RowRun() const { return {FirstRow, FirstRow + static_cast<int32_t>(Rows.size())}; }

        bool Is(const MCLiveUnderlay& live) const
        {
            return !Source.owner_before(live.Source) && !live.Source.owner_before(Source) &&
                   SourceWidth == live.Source->XMax + 1 && SourceHeight == live.Source->YMax + 1 &&
                   Shown.X0 == live.Shown.X0 && Shown.Y0 == live.Shown.Y0 && Shown.X1 == live.Shown.X1 &&
                   Shown.Y1 == live.Shown.Y1;
        }
    };

    /// <summary>Which pixel of the screen and of each underlay lies under each pixel of the picture.</summary>
    struct MCLayout
    {
        int32_t ScreenWidth = 0;
        int32_t ScreenHeight = 0;
        SDL_Rect View{};
        bool Scaled = false;
        /// <summary>The picture's size: the output's, or the screen's.</summary>
        int32_t Width = 0;
        int32_t Height = 0;
        /// <summary>The screen's pixel under each of the picture's columns and rows.</summary>
        std::vector<int32_t> Columns;
        std::vector<int32_t> Rows;
        std::vector<int32_t> CellColumns;
        std::vector<int32_t> CellRows;
        std::vector<MCUnderlayPlace> Underlays;

        MCLayout() = default;
        MCLayout(const MCFrame& frame, std::span<const MCLiveUnderlay> live);

        /// <summary>Whether the picture is the screen as it is: nothing to composite.</summary>
        bool Plain() const { return !Scaled && Underlays.empty(); }

        /// <summary>Whether <paramref name="frame"/> is laid out so.</summary>
        bool Is(const MCFrame& frame, std::span<const MCLiveUnderlay> live) const
        {
            return ScreenWidth == frame.Width && ScreenHeight == frame.Height && Scaled == frame.ScaledOutput() &&
                   (!Scaled || (Width == frame.OutputWidth && Height == frame.OutputHeight && View.x == frame.View.x &&
                                View.y == frame.View.y && View.w == frame.View.w && View.h == frame.View.h)) &&
                   std::ranges::equal(Underlays, live, [](const MCUnderlayPlace& place, const MCLiveUnderlay& now)
                                      { return place.Is(now); });
        }

    private:
        void Place(const MCLiveUnderlay& live);
    };

    MCLayout::MCLayout(const MCFrame& frame, std::span<const MCLiveUnderlay> live)
        : ScreenWidth(frame.Width)
        , ScreenHeight(frame.Height)
        , View(frame.View)
        , Scaled(frame.ScaledOutput())
        , Width(std::max(Scaled ? frame.OutputWidth : frame.Width, 0))
        , Height(std::max(Scaled ? frame.OutputHeight : frame.Height, 0))
        , Columns(static_cast<size_t>(Width))
        , Rows(static_cast<size_t>(Height))
    {
        if (Scaled && (View.w <= 0 || View.h <= 0))
        {
            // Nothing of the screen is shown.
            Width = 0;
            Height = 0;
            Columns.clear();
            Rows.clear();
        }

        if (Scaled)
        {
            // The screen pixel under each of the picture's columns' and rows' centres.
            const auto under = [](std::vector<int32_t>& shown, int32_t first, int32_t size)
            {
                const double step = static_cast<double>(size) / static_cast<double>(shown.size());

                for (size_t at = 0; at < shown.size(); ++at)
                {
                    shown[at] =
                        first +
                        std::min(static_cast<int32_t>(std::floor((static_cast<double>(at) + 0.5) * step)), size - 1);
                }
            };

            under(Columns, View.x, View.w);
            under(Rows, View.y, View.h);
        }
        else
        {
            std::ranges::iota(Columns, 0);
            std::ranges::iota(Rows, 0);
        }

        CellColumns = CellEdges(Columns, 0, ScreenWidth);
        CellRows = CellEdges(Rows, 0, ScreenHeight);
        Underlays.reserve(live.size());

        for (const MCLiveUnderlay& underlay : live)
        {
            Place(underlay);
        }
    }

    /// <summary>
    /// The source pixel under each of the picture's columns (or rows) that show the screen's <paramref name="first"/> to
    /// <paramref name="last"/>: a run of them, as <paramref name="screen"/> never steps back. Scaled, taken as the
    /// composite in doubles takes it; else as MCRenderer::ComposeUnderlays does, in whole numbers.
    /// </summary>
    std::pair<int32_t, std::vector<int32_t>> UnderRun(std::span<const int32_t> screen, int32_t first, int32_t last,
                                                      int32_t viewFirst, int32_t viewSize, int32_t sourceSize,
                                                      bool scaled)
    {
        const auto begin = static_cast<int32_t>(std::ranges::lower_bound(screen, first) - screen.begin());
        const auto end = static_cast<int32_t>(std::ranges::upper_bound(screen, last) - screen.begin());
        std::vector<int32_t> source(static_cast<size_t>(std::max(end - begin, 0)));
        const double step = static_cast<double>(viewSize) / static_cast<double>(screen.size());
        const double start = (first - viewFirst) / step;
        const double shown = (last - first + 1) / step;

        for (int32_t at = begin; at < end; ++at)
        {
            source[static_cast<size_t>(at - begin)] =
                scaled ? std::clamp(static_cast<int32_t>(std::floor((at + 0.5 - start) * sourceSize / shown)), 0,
                                    sourceSize - 1)
                       : static_cast<int32_t>((2 * static_cast<int64_t>(at - first) + 1) * sourceSize /
                                              (2 * static_cast<int64_t>(last - first + 1)));
        }

        return {begin, std::move(source)};
    }

    void MCLayout::Place(const MCLiveUnderlay& live)
    {
        MCUnderlayPlace place;
        place.Source = live.Source;
        place.SourceWidth = live.Source->XMax + 1;
        place.SourceHeight = live.Source->YMax + 1;
        place.Shown = live.Shown;

        auto [firstColumn, sourceColumns] =
            UnderRun(Columns, live.Shown.X0, live.Shown.X1, View.x, View.w, place.SourceWidth, Scaled);
        auto [firstRow, sourceRows] =
            UnderRun(Rows, live.Shown.Y0, live.Shown.Y1, View.y, View.h, place.SourceHeight, Scaled);
        const std::span<const int32_t> screenColumns =
            std::span(Columns).subspan(static_cast<size_t>(firstColumn), sourceColumns.size());
        place.Columns = MCRenderer::UnderlayColumns(firstColumn, std::move(sourceColumns),
                                                    std::vector(screenColumns.begin(), screenColumns.end()));
        place.FirstRow = firstRow;
        place.Rows = std::move(sourceRows);
        place.CellColumns = CellEdges(place.Columns.Source, firstColumn, place.SourceWidth);
        place.CellRows = CellEdges(place.Rows, firstRow, place.SourceHeight);
        Underlays.push_back(std::move(place));
    }

    /// <summary>
    /// The picture's pixels in <paramref name="columns"/> of <paramref name="rows"/>: the screen's, then each
    /// underlay's under its key.
    /// </summary>
    void ComposeBox(const MCFrame& frame, const MCLayout& layout, std::span<const MCLiveUnderlay> live,
                    std::span<uint8_t> picture, MCRun columns, MCRun rows)
    {
        const auto screenWidth = static_cast<size_t>(frame.Width);
        const auto width = static_cast<size_t>(columns.End - columns.Begin);
        const std::span<const int32_t> screenColumns =
            std::span(layout.Columns).subspan(static_cast<size_t>(columns.Begin), width);

        for (int32_t y = rows.Begin; y < rows.End; ++y)
        {
            const std::span<uint8_t> out = picture.subspan(
                static_cast<size_t>(y) * static_cast<size_t>(layout.Width) + static_cast<size_t>(columns.Begin), width);
            const size_t screenAt = static_cast<size_t>(layout.Rows[static_cast<size_t>(y)]) * screenWidth;
            const std::span<const uint8_t> screenRow = frame.Pixels.subspan(screenAt, screenWidth);

            if (layout.Scaled)
            {
                for (size_t x = 0; x < width; ++x)
                {
                    out[x] = screenRow[static_cast<size_t>(screenColumns[x])];
                }
            }
            else
            {
                std::memcpy(out.data(), screenRow.data() + columns.Begin, width);
            }

            for (size_t i = 0; i < live.size(); ++i)
            {
                const MCUnderlayPlace& place = layout.Underlays[i];
                const MCRun placed = place.ColumnRun();
                const MCRun placedRows = place.RowRun();
                const int32_t begin = std::max(columns.Begin, placed.Begin);
                const int32_t end = std::min(columns.End, placed.End);

                if (y < placedRows.Begin || y >= placedRows.End || begin >= end)
                {
                    continue;
                }

                const int32_t sourceY = place.Rows[static_cast<size_t>(y - place.FirstRow)];
                MCRenderer::ComposeUnderlayRow(
                    out.subspan(static_cast<size_t>(begin - columns.Begin), static_cast<size_t>(end - begin)),
                    MCRenderer::UnderlayRow(*live[i].Source, MCOptionalOf(live[i].Shade.get()), sourceY), place.Columns,
                    frame.Ops.empty() ? std::span<const uint8_t>() : frame.Ops.subspan(screenAt, screenWidth),
                    static_cast<size_t>(begin - placed.Begin));
            }
        }
    }

    /// <summary>
    /// <paramref name="each"/>(cell row) for each of the picture's rows of cells, shared with <paramref name="workers"/>
    /// when they hold at least <see cref="FewestRowsEach"/> of its rows' <paramref name="pixels"/> a thread.
    /// </summary>
    void EachCellRow(const MCLayout& layout, int64_t pixels, MCOptionalRef<MCWorkers> workers,
                     const std::function<void(size_t)>& each)
    {
        const auto cellRows = static_cast<size_t>(CellsOf(layout.Height));

        if (workers.has_value() && workers->get().Helpers() > 0 && pixels >= 2 * FewestRowsEach * layout.Width)
        {
            workers->get().Run(cellRows, each);
            return;
        }

        for (size_t cellRow = 0; cellRow < cellRows; ++cellRow)
        {
            each(cellRow);
        }
    }

    /// <summary>The picture's rows of a row of cells.</summary>
    MCRun RowsOfCells(const MCLayout& layout, size_t cellRow)
    {
        const auto first = static_cast<int32_t>(cellRow) << CellShift;
        return {first, std::min(first + CellSize, layout.Height)};
    }

    /// <summary>The whole picture.</summary>
    void ComposeWhole(const MCFrame& frame, const MCLayout& layout, std::span<const MCLiveUnderlay> live,
                      std::vector<uint8_t>& picture, MCOptionalRef<MCWorkers> workers)
    {
        const int64_t pixels = static_cast<int64_t>(layout.Width) * layout.Height;
        picture.resize(static_cast<size_t>(pixels));
        EachCellRow(layout, pixels, workers, [&](size_t cellRow)
                    { ComposeBox(frame, layout, live, picture, {0, layout.Width}, RowsOfCells(layout, cellRow)); });
    }
}

void MCComposeScaled(const MCFrame& frame, std::vector<uint8_t>& pixels, MCOptionalRef<MCWorkers> workers)
{
    const std::vector<MCLiveUnderlay> live = LiveUnderlays(frame);
    ComposeWhole(frame, MCLayout(frame, live), live, pixels, workers);
}

/// <summary>What the composer keeps of the last frame: the picture, and what it was made from.</summary>
struct MCFrameComposer::MCState
{
    MCLayout Layout;
    /// <summary>The picture (a plain layout's is the frame's own pixels).</summary>
    std::vector<uint8_t> Picture;
    /// <summary>The boxes changed by the last Compose.</summary>
    std::vector<SDL_Rect> Boxes;
    /// <summary>The next picture is changed all over (<see cref="MCFrameComposer::Forget"/>).</summary>
    bool Forgotten = true;

    /// <summary>Whether what follows is the last frame's (else the next can't be compared with it).</summary>
    bool Kept = false;
    std::vector<uint8_t> Screen;
    std::vector<uint8_t> Ops;
    std::vector<uint8_t> OpTables;
    /// <summary>Which of the op tables' rows changed since (kept by <see cref="MarkScreen"/>): an op's own place.</summary>
    std::array<uint8_t, MCRenderer::OpTableLimit> RowChanged{};
    /// <summary>Per underlay, its changes composited so far, and the shade it was last composited through; and the screen's.</summary>
    std::vector<MCChangedCells::MCSeen> Seen;
    std::vector<std::shared_ptr<const MCWindowShade>> Shades;
    MCChangedCells::MCSeen SeenScreen;

    /// <summary>MarkScreenCells' cells found changed (kept to save its making).</summary>
    std::vector<uint8_t> ScreenChanged;

    /// <summary>The picture's cells: whether each is to be composited again.</summary>
    std::vector<uint8_t> Changed;
    int32_t Across = 0;
    int32_t Down = 0;

    /// <summary>Whether the screen's ops show: only an underlay's pixels are mapped by them.</summary>
    bool HasOps(const MCFrame& frame) const { return !Layout.Underlays.empty() && !frame.Ops.empty(); }

    std::span<uint8_t> CellRow(int32_t cellRow)
    {
        return std::span(Changed).subspan(static_cast<size_t>(cellRow) * static_cast<size_t>(Across),
                                          static_cast<size_t>(Across));
    }

    /// <summary>Marks the cells the picture's <paramref name="columns"/> of <paramref name="rows"/> lie in.</summary>
    void Mark(MCRun columns, MCRun rows)
    {
        if (columns.Begin >= columns.End || rows.Begin >= rows.End)
        {
            return;
        }

        for (int32_t cellRow = rows.Begin >> CellShift; cellRow <= (rows.End - 1) >> CellShift; ++cellRow)
        {
            const auto cells = CellRow(cellRow).begin();
            std::fill(cells + (columns.Begin >> CellShift), cells + ((columns.End - 1) >> CellShift) + 1, uint8_t{1});
        }
    }

    /// <summary>
    /// Each run of a row of cells to composite: <paramref name="each"/>(the picture's columns, cut to it).
    /// </summary>
    template <typename Each> void EachRun(int32_t cellRow, Each&& each)
    {
        const std::span<const uint8_t> cells = CellRow(cellRow);

        for (int32_t col = 0; col < Across;)
        {
            if (cells[static_cast<size_t>(col)] == 0)
            {
                ++col;
                continue;
            }

            const int32_t first = col;

            while (col < Across && cells[static_cast<size_t>(col)] != 0)
            {
                ++col;
            }

            each(MCRun{first << CellShift, std::min(col << CellShift, Layout.Width)});
        }
    }

    bool UnderlayChangedMost(std::span<const MCLiveUnderlay> live) const;
    void Look(const MCFrame& frame, std::span<const MCLiveUnderlay> live);
    void KeepScreen(const MCFrame& frame);
    void MarkScreen(const MCFrame& frame);
    void MarkScreenCells(const MCFrame& frame, int32_t cellRow, int32_t first, int32_t last, bool tablesChanged);
    void MarkUnderlays(std::span<const MCLiveUnderlay> live);
    void MarkShades(std::span<const MCLiveUnderlay> live);
    int64_t ComposeChanged(const MCFrame& frame, std::span<const MCLiveUnderlay> live,
                           MCOptionalRef<MCWorkers> workers);
    std::span<const uint8_t> Shown(const MCFrame& frame) const;
    void Check(const MCFrame& frame, std::span<const MCLiveUnderlay> live) const;
};

/// <summary>Whether an underlay that covers much of the picture has changed all over (a pan moved the ground).</summary>
bool MCFrameComposer::MCState::UnderlayChangedMost(std::span<const MCLiveUnderlay> live) const
{
    for (size_t i = 0; i < live.size(); ++i)
    {
        const MCUnderlayPlace& place = Layout.Underlays[i];
        const auto covered =
            static_cast<int64_t>(place.Columns.Source.size()) * static_cast<int64_t>(place.Rows.size());

        if (covered * MostlyCoversOf < static_cast<int64_t>(Layout.Width) * Layout.Height)
        {
            continue;
        }

        const MCOptionalRef<MCChangedCells> changes = MCRenderer::ChangesOf(*live[i].Source);

        if (!changes.has_value() || !changes->get().Is(place.SourceWidth, place.SourceHeight) ||
            changes->get().AllSince(Seen[i]))
        {
            return true;
        }
    }

    return false;
}

/// <summary>The screen's and the underlays' changes up to now are in the picture.</summary>
void MCFrameComposer::MCState::Look(const MCFrame& frame, std::span<const MCLiveUnderlay> live)
{
    const MCOptionalRef<MCChangedCells> screen = MCRenderer::ChangesOf(frame.Screen);
    SeenScreen = screen.has_value() ? screen->get().Look() : MCChangedCells::MCSeen{};

    for (size_t i = 0; i < live.size(); ++i)
    {
        const MCOptionalRef<MCChangedCells> changes = MCRenderer::ChangesOf(*live[i].Source);
        Seen[i] = changes.has_value() ? changes->get().Look() : MCChangedCells::MCSeen{};
        Shades[i] = live[i].Shade;
    }
}

/// <summary>The screen, its ops and their tables, for the next frame to be compared with.</summary>
void MCFrameComposer::MCState::KeepScreen(const MCFrame& frame)
{
    const size_t size = static_cast<size_t>(frame.Width) * static_cast<size_t>(frame.Height);
    Screen.assign(frame.Pixels.begin(), frame.Pixels.begin() + static_cast<ptrdiff_t>(size));

    if (HasOps(frame))
    {
        const std::span<const uint8_t> tables = MCRenderer::OpTables();
        Ops.assign(frame.Ops.begin(), frame.Ops.begin() + static_cast<ptrdiff_t>(size));
        OpTables.assign(tables.begin(), tables.end());
    }
    else
    {
        Ops.clear();
        OpTables.clear();
    }

    Kept = true;
}

/// <summary>
/// Marks where the picture shows a cell of the screen that isn't the last frame's (its pixels, its ops, or what its ops
/// map to), and keeps it for the next. Only the cells drawn on since are compared, where the screen marks them.
/// </summary>
void MCFrameComposer::MCState::MarkScreen(const MCFrame& frame)
{
    const bool hasOps = HasOps(frame);
    bool tablesChanged = false;

    // (All of them, those out of use too: a pixel nothing drew on since the tables started anew names an old row.)
    if (const std::span<const uint8_t> tables = MCRenderer::OpTables(); hasOps && !std::ranges::equal(tables, OpTables))
    {
        tablesChanged = true;
        const size_t rowSize = tables.size() / RowChanged.size();

        for (size_t row = 0; row < RowChanged.size(); ++row)
        {
            const size_t at = row * rowSize;
            RowChanged[row] = OpTables.size() != tables.size() ||
                                      !std::ranges::equal(tables.subspan(at, rowSize),
                                                          std::span<const uint8_t>(OpTables).subspan(at, rowSize))
                                  ? 1
                                  : 0;
        }

        OpTables.assign(tables.begin(), tables.end());
        ++Made().TablesChanged;
    }

    const MCOptionalRef<MCChangedCells> changes = MCRenderer::ChangesOf(frame.Screen);

    if (!tablesChanged && changes.has_value() && changes->get().Is(frame.Width, frame.Height) &&
        !changes->get().AllSince(SeenScreen))
    {
        changes->get().EachRunSince(SeenScreen, [&](int32_t cellRow, int32_t first, int32_t last)
                                    { MarkScreenCells(frame, cellRow, first, last, false); });
        return;
    }

    for (int32_t cellRow = 0; cellRow < CellsOf(frame.Height); ++cellRow)
    {
        MarkScreenCells(frame, cellRow, 0, CellsOf(frame.Width) - 1, tablesChanged);
    }
}

/// <summary>
/// <see cref="MarkScreen"/> for the cells from column <paramref name="first"/> to <paramref name="last"/> of a row of
/// them; with <paramref name="tablesChanged"/>, every one with an op whose row changed is marked too.
/// </summary>
void MCFrameComposer::MCState::MarkScreenCells(const MCFrame& frame, int32_t cellRow, int32_t first, int32_t last,
                                               bool tablesChanged)
{
    const auto stride = static_cast<size_t>(frame.Width);
    const bool hasOps = HasOps(frame);
    const MCRect box = MCChangedCells::BoxOf(cellRow, first, last);
    const auto left = static_cast<size_t>(box.X0);
    const size_t width = std::min(static_cast<size_t>(box.X1) + 1, stride) - left;
    ScreenChanged.assign(static_cast<size_t>(last - first + 1), 0);
    bool any = false;

    for (int32_t y = box.Y0; y < std::min(box.Y1 + 1, frame.Height); ++y)
    {
        const size_t at = static_cast<size_t>(y) * stride + left;
        const std::span<const uint8_t> pixels = frame.Pixels.subspan(at, width);
        const std::span<const uint8_t> ops = hasOps ? frame.Ops.subspan(at, width) : std::span<const uint8_t>();
        const bool samePixels = std::memcmp(pixels.data(), Screen.data() + at, width) == 0;
        const bool sameOps = !hasOps || std::memcmp(ops.data(), Ops.data() + at, width) == 0;

        if (samePixels && sameOps && !tablesChanged)
        {
            continue;
        }

        for (size_t x = 0, col = 0; x < width; x += CellSize, ++col)
        {
            const size_t count = std::min(static_cast<size_t>(CellSize), width - x);
            const bool cellPixels = samePixels || std::memcmp(pixels.data() + x, Screen.data() + at + x, count) == 0;
            const bool cellOps = sameOps || std::memcmp(ops.data() + x, Ops.data() + at + x, count) == 0;
            const bool mapped = tablesChanged && std::ranges::any_of(ops.subspan(x, count), [this](uint8_t op)
                                                                     { return RowChanged[op] != 0; });

            if (!cellPixels)
            {
                std::memcpy(Screen.data() + at + x, pixels.data() + x, count);
            }

            if (!cellOps)
            {
                std::memcpy(Ops.data() + at + x, ops.data() + x, count);
            }

            if (!cellPixels || !cellOps || mapped)
            {
                ScreenChanged[col] = 1;
                any = true;
            }
        }
    }

    if (!any)
    {
        return;
    }

    const MCRun rows{Layout.CellRows[static_cast<size_t>(cellRow)], Layout.CellRows[static_cast<size_t>(cellRow) + 1]};

    for (size_t col = 0; col < ScreenChanged.size(); ++col)
    {
        if (const size_t cell = static_cast<size_t>(first) + col; ScreenChanged[col] != 0)
        {
            Mark({Layout.CellColumns[cell], Layout.CellColumns[cell + 1]}, rows);
        }
    }
}

/// <summary>Marks where the picture shows what changed of the underlays since the last frame.</summary>
void MCFrameComposer::MCState::MarkUnderlays(std::span<const MCLiveUnderlay> live)
{
    for (size_t i = 0; i < live.size(); ++i)
    {
        const MCUnderlayPlace& place = Layout.Underlays[i];
        const MCOptionalRef<MCChangedCells> changes = MCRenderer::ChangesOf(*live[i].Source);

        if (!changes.has_value() || !changes->get().Is(place.SourceWidth, place.SourceHeight) ||
            changes->get().AllSince(Seen[i]))
        {
            Mark(place.ColumnRun(), place.RowRun());
            continue;
        }

        changes->get().EachRunSince(
            Seen[i],
            [&](int32_t cellRow, int32_t first, int32_t last)
            {
                Mark({place.CellColumns[static_cast<size_t>(first)], place.CellColumns[static_cast<size_t>(last) + 1]},
                     {place.CellRows[static_cast<size_t>(cellRow)], place.CellRows[static_cast<size_t>(cellRow) + 1]});
            });
    }
}

/// <summary>Marks where the picture shows an underlay's pixels through another table than the last frame did.</summary>
void MCFrameComposer::MCState::MarkShades(std::span<const MCLiveUnderlay> live)
{
    for (size_t i = 0; i < live.size(); ++i)
    {
        const MCUnderlayPlace& place = Layout.Underlays[i];
        const std::shared_ptr<const MCWindowShade>& now = live[i].Shade;

        if (now == Shades[i])
        {
            continue;
        }

        if (now == nullptr || Shades[i] == nullptr)
        {
            Mark(place.ColumnRun(), place.RowRun());
            continue;
        }

        now->EachChange(*Shades[i],
                        [&](const MCRect& box)
                        {
                            Mark({place.CellColumns[static_cast<size_t>(box.X0 >> CellShift)],
                                  place.CellColumns[static_cast<size_t>(box.X1 >> CellShift) + 1]},
                                 {place.CellRows[static_cast<size_t>(box.Y0 >> CellShift)],
                                  place.CellRows[static_cast<size_t>(box.Y1 >> CellShift) + 1]});
                        });
    }
}

/// <summary>Composites the marked cells and gathers their boxes; returns the pixels composited.</summary>
int64_t MCFrameComposer::MCState::ComposeChanged(const MCFrame& frame, std::span<const MCLiveUnderlay> live,
                                                 MCOptionalRef<MCWorkers> workers)
{
    int64_t pixels = 0;
    // The runs of the row above, each with the box it's in: one under it of the same columns lengthens the box.
    std::vector<SDL_Rect> above;
    std::vector<SDL_Rect> here;

    for (int32_t cellRow = 0; cellRow < Down; ++cellRow)
    {
        const MCRun rows = RowsOfCells(Layout, static_cast<size_t>(cellRow));
        here.clear();
        EachRun(cellRow,
                [&](MCRun columns)
                {
                    SDL_Rect box{columns.Begin, rows.Begin, columns.End - columns.Begin, rows.End - rows.Begin};
                    pixels += static_cast<int64_t>(box.w) * box.h;

                    if (const auto same = std::ranges::find_if(above, [&](const SDL_Rect& other)
                                                               { return other.x == box.x && other.w == box.w; });
                        same != above.end())
                    {
                        box.y = same->y;
                        box.h += same->h;
                        above.erase(same);
                    }

                    here.push_back(box);
                });

        for (const SDL_Rect& ended : above)
        {
            MCAddChangedBox(Boxes, ended);
        }

        std::swap(above, here);
    }

    for (const SDL_Rect& ended : above)
    {
        MCAddChangedBox(Boxes, ended);
    }

    if (Layout.Plain())
    {
        return 0;
    }

    EachCellRow(Layout, pixels, workers,
                [&](size_t cellRow)
                {
                    EachRun(static_cast<int32_t>(cellRow), [&](MCRun columns)
                            { ComposeBox(frame, Layout, live, Picture, columns, RowsOfCells(Layout, cellRow)); });
                });
    return pixels;
}

/// <summary>The picture's pixels.</summary>
std::span<const uint8_t> MCFrameComposer::MCState::Shown(const MCFrame& frame) const
{
    const auto size = static_cast<size_t>(Layout.Width) * static_cast<size_t>(Layout.Height);
    return Layout.Plain() ? frame.Pixels.first(size) : std::span<const uint8_t>(Picture);
}

/// <summary>For the tests: the picture against one composited whole, laid out anew.</summary>
void MCFrameComposer::MCState::Check(const MCFrame& frame, std::span<const MCLiveUnderlay> live) const
{
    MCFrameComposerCounts& counts = Made();
    const MCLayout layout(frame, live);
    std::vector<uint8_t> whole;
    ComposeWhole(frame, layout, live, whole, std::nullopt);
    counts.Checked++;
    const std::span<const uint8_t> shown = Shown(frame);

    if (std::ranges::equal(whole, shown))
    {
        return;
    }

    if (counts.Different++ == 0)
    {
        const size_t at = static_cast<size_t>(std::ranges::mismatch(whole, shown).in1 - whole.begin());
        const auto width = static_cast<size_t>(std::max(layout.Width, 1));
        counts.First =
            std::format("picture {} at {}, {} of {}x{}: {} kept, {} made whole", counts.Checked, at % width, at / width,
                        layout.Width, layout.Height, at < shown.size() ? static_cast<int>(shown[at]) : -1,
                        at < whole.size() ? static_cast<int>(whole[at]) : -1);
    }
}

MCFrameComposer::MCFrameComposer() : _State(std::make_unique<MCState>())
{
}

MCFrameComposer::~MCFrameComposer() = default;

auto MCFrameComposer::Compose(const MCFrame& frame, MCOptionalRef<MCWorkers> workers) -> MCPicture
{
    MCState& state = *_State;
    MCFrameComposerCounts& counts = Made();
    const std::vector<MCLiveUnderlay> live = LiveUnderlays(frame);
    const bool isNew = !state.Layout.Is(frame, live);

    if (isNew)
    {
        state.Layout = MCLayout(frame, live);
        state.Seen.assign(live.size(), {});
        state.Shades.assign(live.size(), nullptr);
        state.Across = CellsOf(state.Layout.Width);
        state.Down = CellsOf(state.Layout.Height);
        state.Kept = false;
    }
    else if (state.HasOps(frame) == state.Ops.empty())
    {
        // The screen's ops came or went: none are kept to compare with, or those kept no longer show.
        state.Kept = false;
    }

    const int64_t area = static_cast<int64_t>(state.Layout.Width) * state.Layout.Height;
    bool whole = true;
    state.Boxes.clear();

    if (state.UnderlayChangedMost(live))
    {
        // All of the world changed, as it does each frame of a pan: nothing is kept to compare, for as long as it does.
        state.Kept = false;
        (isNew ? counts.WholeNew : counts.WholeUnderlay)++;
    }
    else if (!state.Kept)
    {
        state.KeepScreen(frame);
        (isNew ? counts.WholeNew : counts.WholeUnkept)++;
    }
    else
    {
        state.Changed.assign(static_cast<size_t>(state.Across) * static_cast<size_t>(state.Down), 0);
        state.MarkScreen(frame);
        state.MarkUnderlays(live);
        state.MarkShades(live);
        const auto changed = static_cast<size_t>(std::ranges::count(state.Changed, uint8_t{1}));
        whole = changed * MostChangedOf > state.Changed.size() * MostChanged;
        counts.WholeBusy += whole ? 1 : 0;
    }

    if (whole)
    {
        const bool plain = state.Layout.Plain();

        if (!plain)
        {
            ComposeWhole(frame, state.Layout, live, state.Picture, workers);
        }

        state.Boxes.push_back(SDL_Rect{0, 0, state.Layout.Width, state.Layout.Height});
        counts.Whole++;
        MCFrameLog::Count(CompositedCount, plain ? 0 : area);
    }
    else
    {
        const int64_t pixels = state.ComposeChanged(frame, live, workers);
        counts.Part++;
        counts.PartPixels += area;
        counts.Composited += pixels;
        MCFrameLog::Count(CompositedCount, pixels);
    }

    state.Look(frame, live);

    if (state.Forgotten)
    {
        state.Forgotten = false;
        state.Boxes.assign(1, SDL_Rect{0, 0, state.Layout.Width, state.Layout.Height});
    }

    int64_t uploaded = 0;

    for (const SDL_Rect& box : state.Boxes)
    {
        uploaded += static_cast<int64_t>(box.w) * box.h;
    }

    counts.Uploaded += whole ? 0 : uploaded;
    MCFrameLog::Count(UploadedCount, uploaded);

    if (CheckingEveryFrame)
    {
        state.Check(frame, live);
    }

    return MCPicture{.Pixels = state.Shown(frame),
                     .Width = state.Layout.Width,
                     .Height = state.Layout.Height,
                     .Changed = state.Boxes};
}

void MCFrameComposer::Forget()
{
    _State->Forgotten = true;
}

const MCFrameComposerCounts& MCFrameComposer::Counts()
{
    return Made();
}

void MCFrameComposer::CheckEveryFrame(bool on)
{
    CheckingEveryFrame = on;
}
