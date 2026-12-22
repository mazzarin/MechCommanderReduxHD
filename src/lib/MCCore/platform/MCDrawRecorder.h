#pragma once

#include <variant>

#include "platform/MCCellGrid.h"
#include "platform/MCNeverDestroyed.h"
#include "platform/MCRenderer.h"

/// <summary>What the kept draws onto a window did since the start (the tests' and the measurements').</summary>
struct MCKeptDrawsCounts
{
    /// <summary>Pictures drawn with nothing, part, or all of the window drawn again.</summary>
    int64_t Same = 0;
    int64_t Part = 0;
    int64_t Whole = 0;
    /// <summary>
    /// Pictures where a draw couldn't wait on (the last such: <c>Why</c>): what was held back is made first, the rest as
    /// it comes.
    /// </summary>
    int64_t Settled = 0;
    std::string_view Why;
    /// <summary>Screens that took the op tables' last row (their last see-through draws may be mapped for good), unchecked.</summary>
    int64_t OutOfOps = 0;
    /// <summary>The draws held back, and those made (in whole or in part).</summary>
    int64_t Held = 0;
    int64_t Made = 0;
    /// <summary>The runs of draws made in bands, on the game's thread and its helpers, and the bands a helper drew in.</summary>
    int64_t Banded = 0;
    int64_t Helped = 0;
    /// <summary>The shapes held with where their rows start known.</summary>
    int64_t RowsKnown = 0;
    /// <summary>The Same, Part and Whole pictures' pixels, and those drawn again.</summary>
    int64_t Pixels = 0;
    int64_t Drawn = 0;
    /// <summary>
    /// Pictures checked against one drawn as it came (<see cref="MCDrawRecorder::Checking"/>), how many differed, and the
    /// first that did.
    /// </summary>
    int64_t Checked = 0;
    int64_t Different = 0;
    std::string First;
};

/// <summary>
/// The draws a recorder holds back (<see cref="MCDrawRecorder"/>): each command as made, with copies of what it reads (a
/// shape or font table is registered data, known by its stamp).
/// </summary>
namespace MCHeldDraws
{
    /// <summary>Bytes copied into the recorder's: where they start, and how many.</summary>
    struct Copied
    {
        size_t First = 0;
        size_t Count = 0;
    };

    /// <summary>A colour table's copy, and its hash (none: 0).</summary>
    struct CopiedTable
    {
        Copied Bytes;
        uint64_t Hash = 0;
    };

    // The held draws: each command as made, with copies of what it reads (a shape or font table is registered data).

    struct HeldClear
    {
        uint8_t Color = 0;
    };

    struct HeldHash
    {
        MCRect Rect;
        uint8_t Color = 0;
    };

    struct HeldTranslate
    {
        Copied Table;
    };

    /// <summary>A copied picture: the pixels of the box it's drawn in, row by row.</summary>
    struct HeldCopy
    {
        Copied Pixels;
        bool ColorKey = false;
        uint8_t Key = 0;
    };

    struct HeldRow
    {
        Copied Pixels;
    };

    struct HeldShape
    {
        MCShapeCommand Command;
        std::optional<Copied> Table;
    };

    struct HeldGlyph
    {
        MCGlyphCommand Command;
        std::optional<Copied> Table;
    };

    struct HeldLine
    {
        MCLineCommand Command;
        std::optional<Copied> Table;
    };

    struct HeldPolygon
    {
        MCPolygonCommand Command;
        /// <summary>Its vertices, of the recorder's.</summary>
        size_t FirstVertex = 0;
        size_t VertexCount = 0;
        std::optional<Copied> Table;
    };

    struct HeldSprite
    {
        MCAlphaBlitCommand Command;
        Copied Pixels;
    };

    struct HeldShapeBlit
    {
        MCShapeBlitCommand Command;
        std::optional<Copied> Table;
    };

    /// <summary>A held draw: its command, the box it writes, and the cells it's in when it can't be cut to a box.</summary>
    struct Held
    {
        std::variant<HeldClear, HeldHash, HeldTranslate, HeldCopy, HeldRow, HeldShape, HeldGlyph, HeldLine, HeldPolygon,
                     HeldSprite, HeldShapeBlit, MCEllipseCommand, MCStatusBarCommand>
            Draw;
        MCRect Box;
        /// <summary>Whether it's made only where the picture changed; else whole, with all of its cells.</summary>
        bool Cuts = true;
        size_t FirstCell = 0;
        size_t CellCount = 0;
        /// <summary>A whole one's: whether it's to be made.</summary>
        bool Taken = false;
    };
} // namespace MCHeldDraws

/// <summary>
/// Port-only (Redux HD; the software renderer): holds back the draws onto a window, with copies of what they read; each of
/// the window's cells (<see cref="MCCellGrid"/>) gets a hash of the draws over it, in order. Whoever keeps the window's
/// picture (the screen's, MCKeptScreen; the world's over its ground, MCKeptWorld) then makes them only in the cells
/// whose draws aren't the ones it holds. MCRenderer::For gives the recorder for its window while it holds.
/// </summary>
/// <remarks>
/// <para>Draws that can be cut to a box (fills, copies, shapes, letters, straight lines, rows) are made only where the
/// picture changed; one that can't is made whole, and what it covers is drawn again with it.</para>
/// <para>A draw is hashed by what it draws in a cell, places taken from the point the cells move with, so one that moved
/// with the map is the same draw.</para>
/// <para>What a held draw reads is copied, but for the shape and font tables: they're registered data, known by their
/// stamp (<see cref="MCDataBlock::Stamp"/>), and what's held is made before they change or go
/// (<see cref="BeforeChange"/>). A draw that can't be held (a texture's polygons, an unregistered table) and a read of the
/// window itself (<see cref="BeforeRead"/>) settle it: what's held is made, and the rest is drawn as it comes. The game
/// thread's alone, but for the helpers that share the making (<see cref="MakeDraws"/>), done before it returns.</para>
/// </remarks>
class MCDrawRecorder : public MCRenderer
{
public:
    // Every recorder that holds.

    /// <summary>The recorder that holds back a draw into <paramref name="window"/> (MCRenderer::For), if one does.</summary>
    static MCOptionalRef<MCRenderer> Taking(const MCWindow& window);

    /// <summary>Data a held draw may read is about to change: they're all made now.</summary>
    static void BeforeChange();

    /// <summary>
    /// The registered data in the <paramref name="size"/> bytes at <paramref name="begin"/> changes or goes: the held
    /// draws are made now if any reads it (colour tables are copied, so a table's change waits on nothing).
    /// </summary>
    static void BeforeChange(MCAddressKey begin, size_t size);

    /// <summary><paramref name="bytes"/> are about to be read: draws held onto them are made first.</summary>
    static void BeforeRead(std::span<const uint8_t> bytes);

    /// <summary>How the held draws are shared out as they're made (<see cref="MakeDraws"/>).</summary>
    struct MCBands
    {
        /// <summary>The most helpers the game's thread has for it.</summary>
        static constexpr size_t MostHelpers = 3;
        /// <summary>The helpers (none given: MCWorkers::HelpersFor's, by the machine's threads).</summary>
        std::optional<size_t> Helpers;
        /// <summary>The fewest pixels a run of draws writes for them to be woken: fewer are made sooner without.</summary>
        int64_t LeastPixels = 20'000;
    };

    /// <summary>
    /// For the tests: the held draws shared as <paramref name="bands"/> says from now on, by new helpers. Returns how they
    /// were.
    /// </summary>
    static MCBands ShareAs(const MCBands& bands);

    /// <summary>
    /// PROBE (never merge): with MC_PROBE_FLIP set, the way the frame is drawn changes every few frames: 0 its held draws
    /// made on one thread, 1 with a helper (as this branch is), 2 with a helper kept on the other core; 3 and 4 as 0 and 1
    /// but a zoom's eased frames drawn whole (3: as 0.9.3). This frame's way, and where its time went.
    /// </summary>
    struct Probe
    {
        static inline int Way = 1;
        /// <summary>Whether a helper shares the held draws, and whether a zoom keeps the picture.</summary>
        static bool Helped() { return Way != 0 && Way != 3; }
        static bool KeepsZooms() { return Way < 3; }
        /// <summary>The world surface's new sizes and the time they took, the ground's, and all of the world's draw.</summary>
        static inline int64_t Sized = 0;
        static inline int64_t SizeNs = 0;
        static inline int64_t GroundNs = 0;
        static inline int64_t DrawNs = 0;
        static inline int64_t WorldNs = 0;
        static inline int64_t Runs = 0;
        static inline int64_t RunNs = 0;
        static inline int64_t GameNs = 0;
        static inline int64_t HelperNs = 0;
        static inline int64_t StartNs = 0;
        static inline int64_t Woken = 0;
    };

    // One.

    bool Holding() const { return _Window != nullptr; }

    /// <summary>
    /// For the tests (on in all of them, MCTest.cpp): each draw is also made as it comes, on a copy of the window as it
    /// was, and each picture compared with it, pixels and ops.
    /// </summary>
    bool Checking = false;
    MCKeptDrawsCounts Counts;

    void Clear(MCWindow& target, const MCRect& rect, uint8_t color) override;
    void Hash(MCWindow& target, const MCRect& rect, uint8_t color) override;
    void Translate(MCWindow& target, const MCRect& rect, MCColorTable table) override;
    void Copy(MCWindow& target, const MCCopyCommand& command) override;
    void AlphaBlit(MCWindow& target, const MCAlphaBlitCommand& command) override;
    void ShapeBlit(MCWindow& target, const MCShapeBlitCommand& command) override;
    void Write(MCWindow& target, int32_t x, int32_t y, std::span<const uint8_t> pixels) override;
    void Pixel(MCWindow& target, int32_t x, int32_t y, uint8_t color) override;
    void Shape(MCWindow& target, const MCShapeCommand& command) override;
    void FastShape(MCWindow& target, const MCFastShapeCommand& command) override;
    void Tile(MCWindow& target, const MCTileCommand& command) override;
    void Polygon(MCWindow& target, const MCPolygonCommand& command) override;
    void MapQuad(MCWindow& target, const MCMapQuadCommand& command) override;
    void Line(MCWindow& target, const MCLineCommand& command) override;
    void Ellipse(MCWindow& target, const MCEllipseCommand& command) override;
    void StatusBar(MCWindow& target, const MCStatusBarCommand& command) override;
    void Glyph(MCWindow& target, const MCGlyphCommand& command) override;

protected:
    MCDrawRecorder() = default;

    /// <summary>
    /// Makes what's held and stops holding back, for <paramref name="why"/>: the window holds every draw so far, and the
    /// next come as they are.
    /// </summary>
    virtual void Settle(std::string_view why) = 0;

    void OnAlphaTableChanged() override {}

    /// <summary>
    /// Holds back the draws onto <paramref name="window"/> from now on, by <paramref name="grid"/>'s cells. With the checks
    /// on, each is made on a copy of <paramref name="before"/> too: the window as the draws would find it.
    /// </summary>
    void Begin(const std::shared_ptr<MCWindow>& window, const MCCellGrid& grid, const MCWindow& before);

    /// <summary>Stops holding back; what's held can still be made. Returns the window.</summary>
    std::shared_ptr<MCWindow> End();

    /// <summary>The draws made whole over a changed cell (<c>_Changed</c>), and every cell they're in, until no more are.</summary>
    void TakeWholes();

    /// <summary>The changed cells as boxes of the window (<c>_Boxes</c>), none over another.</summary>
    void GatherBoxes() { GatherBoxes(MCRect{0, 0, _Grid.Across - 1, _Grid.Down - 1}, _Boxes); }

    /// <summary>
    /// Makes the held draws in the changed cells, and those taken whole, onto <paramref name="target"/>. Those that are cut
    /// are made in bands of rows, on the game's thread and its helpers together, each band all of them in order: at every
    /// pixel the draws come as they were held.
    /// </summary>
    void MakeDraws(MCWindow& target);

    /// <summary>Makes every held draw on <paramref name="target"/>.</summary>
    void MakeAll(MCWindow& target);

    /// <summary>Counts a picture drawn (Same, Part or Whole) by <c>_Boxes</c>. Returns the pixels drawn.</summary>
    int64_t CountPicture();

    /// <summary>Compares <paramref name="window"/> with the copy its draws were made on as they came, with the checks on.</summary>
    void EndCheck(const MCWindow& window);

    static MCRenderer& Cpu();

    /// <summary>The window its draws are held back for (none: they aren't), and its cells.</summary>
    std::shared_ptr<MCWindow> _Window;
    MCCellGrid _Grid;
    /// <summary>Each cell's hash of the draws over it (0: none), and whether one filled it.</summary>
    std::vector<uint64_t> _Now;
    std::vector<uint8_t> _Filled;
    /// <summary>The cells drawn again, and their boxes.</summary>
    std::vector<uint8_t> _Changed;
    std::vector<MCRect> _Boxes;

private:
    using Copied = MCHeldDraws::Copied;
    using CopiedTable = MCHeldDraws::CopiedTable;
    using Held = MCHeldDraws::Held;

    /// <summary>The recorders that hold, first the one that began first.</summary>
    static std::vector<std::reference_wrapper<MCDrawRecorder>>& Active();

    /// <summary>Settles for <paramref name="why"/> each recorder that holds and for which <paramref name="which"/> is true.</summary>
    template <typename Which> static void SettleWhere(std::string_view why, Which&& which);

    /// <summary>
    /// The changed of <paramref name="cells"/> (columns and rows, inclusive) as boxes of the window, none over another, in
    /// <paramref name="boxes"/>.
    /// </summary>
    void GatherBoxes(const MCRect& cells, std::vector<MCRect>& boxes);

    /// <summary>Whether <paramref name="window"/> is this one's pixels, laid out as it is.</summary>
    bool IsLaidOutAs(const MCWindow& window) const
    {
        return window.Pixels == _Window->Pixels && window.XMax == _Window->XMax && window.YMax == _Window->YMax;
    }

    /// <summary>Whether <paramref name="bytes"/> lie in the pixels of the window held back for, any of them.</summary>
    bool ReadsWindow(std::span<const uint8_t> bytes) const;

    /// <summary>Whether a held draw reads any of the <paramref name="size"/> bytes at <paramref name="begin"/>.</summary>
    bool DrawsRead(MCAddressKey begin, size_t size) const
    {
        return std::ranges::any_of(_Read, [&](const MCDataBlock& block)
                                   { return block.Begin < begin + size && begin < block.End; });
    }

    /// <summary>
    /// Settles for <paramref name="why"/>, then makes a draw that can't be held (<paramref name="draw"/>, by the
    /// renderer it's given), as it comes.
    /// </summary>
    template <typename Draw> void DrawNow(MCWindow& target, std::string_view why, Draw&& draw)
    {
        if (Holding())
        {
            Settle(why);
        }

        draw(MCRenderer::For(target));
    }

    /// <summary>
    /// Whether a draw onto the window (<paramref name="draw"/>, by the renderer and on the window it's given) is to be
    /// held; with the checks on, it's made on the check's copy as it comes. A caller that kept this renderer past the
    /// holding's end (a draw or read of its own settled it, or the window held now is another) has it made on
    /// <paramref name="target"/> now.
    /// </summary>
    template <typename Draw> bool Takes(MCWindow& target, Draw&& draw)
    {
        if (!Holding() || !IsLaidOutAs(target))
        {
            draw(MCRenderer::For(target), target);
            return false;
        }

        if (_Check != nullptr)
        {
            draw(Cpu(), *_Check);
        }

        return true;
    }

    // What the held draws read, copied.

    Copied CopyBytes(std::span<const uint8_t> bytes)
    {
        const Copied copied{_Bytes.size(), bytes.size()};
        _Bytes.insert(_Bytes.end(), bytes.begin(), bytes.end());
        return copied;
    }

    CopiedTable CopyTable(MCColorTable table);

    /// <summary>A draw's colour table copied, if it has one: the copy, and its hash (0 without).</summary>
    std::pair<std::optional<Copied>, uint64_t> CopyTable(const std::optional<MCColorTable>& table)
    {
        if (!table.has_value())
        {
            return {};
        }

        const CopiedTable copied = CopyTable(*table);
        return {copied.Bytes, copied.Hash};
    }

    uint64_t HashOf(const Copied& copied) const;

    std::span<const uint8_t> BytesOf(const Copied& copied) const
    {
        return std::span<const uint8_t>(_Bytes).subspan(copied.First, copied.Count);
    }

    std::optional<MCColorTable> TableOf(const std::optional<Copied>& copied) const
    {
        return copied.has_value() ? std::optional<MCColorTable>(BytesOf(*copied).first<256>()) : std::nullopt;
    }

    /// <summary>
    /// The stamp of registered data a draw to be held reads (a shape or font table, <paramref name="bytes"/> to its
    /// block's end); none when it isn't registered.
    /// </summary>
    std::optional<uint64_t> StampOf(std::span<const uint8_t> bytes);

    // The cells.

    /// <summary>
    /// Holds a draw that can be cut to a box: <paramref name="box"/>, exactly what it writes. <paramref name="hash"/> says
    /// what it draws where, but for its box: each cell adds the part of the box in it (<see cref="HashIn"/>).
    /// </summary>
    template <typename Draw> void Hold(Draw&& draw, const MCRect& box, uint64_t hash);

    /// <summary>Holds a draw made whole, within <paramref name="box"/>.</summary>
    template <typename Draw> void HoldWhole(Draw&& draw, const MCRect& box, uint64_t hash);

    /// <summary>
    /// Holds a draw made whole that writes the pixels <paramref name="walk"/> gives (it calls back with a row, its
    /// first and last column).
    /// </summary>
    template <typename Draw, typename Walk> void HoldWalked(Draw&& draw, Walk&& walk, uint64_t hash);

    /// <summary>Adds a cell to the draw being held (once).</summary>
    void AddCell(Held& held, size_t cell, uint64_t hash);

    /// <summary>
    /// <paramref name="hash"/>, with the part of the cell <paramref name="box"/> covers when that's not all of it in the
    /// window.
    /// </summary>
    uint64_t HashIn(uint64_t hash, const MCRect& box, int32_t column, int32_t row) const;

    /// <summary>A place in the window from the point the cells move with, for a draw's hash.</summary>
    int32_t PlacedX(int32_t x) const { return x - _Grid.OriginX; }
    int32_t PlacedY(int32_t y) const { return y - _Grid.OriginY; }

    MCRect Placed(const MCRect& box) const
    {
        return MCRect{PlacedX(box.X0), PlacedY(box.Y0), PlacedX(box.X1), PlacedY(box.Y1)};
    }

    // A held draw made: one that can be cut, in <c>cut</c> (of its box) alone.

    void Make(MCWindow& target, const MCHeldDraws::HeldClear& draw, const MCRect& box, const MCRect& cut) const;
    void Make(MCWindow& target, const MCHeldDraws::HeldHash& draw, const MCRect& box, const MCRect& cut) const;
    void Make(MCWindow& target, const MCHeldDraws::HeldTranslate& draw, const MCRect& box, const MCRect& cut) const;
    void Make(MCWindow& target, const MCHeldDraws::HeldCopy& draw, const MCRect& box, const MCRect& cut);
    void Make(MCWindow& target, const MCHeldDraws::HeldRow& draw, const MCRect& box, const MCRect& cut) const;
    void Make(MCWindow& target, const MCHeldDraws::HeldShape& draw, const MCRect& box, const MCRect& cut) const;
    void Make(MCWindow& target, const MCHeldDraws::HeldGlyph& draw, const MCRect& box, const MCRect& cut) const;
    void Make(MCWindow& target, const MCHeldDraws::HeldLine& draw, const MCRect& box, const MCRect& cut) const;
    void Make(MCWindow& target, const MCHeldDraws::HeldPolygon& draw, const MCRect& box, const MCRect& cut) const;
    void Make(MCWindow& target, const MCHeldDraws::HeldSprite& draw, const MCRect& box, const MCRect& cut) const;
    void Make(MCWindow& target, const MCHeldDraws::HeldShapeBlit& draw, const MCRect& box, const MCRect& cut) const;
    void Make(MCWindow& target, const MCEllipseCommand& draw, const MCRect& box, const MCRect& cut) const;
    void Make(MCWindow& target, const MCStatusBarCommand& draw, const MCRect& box, const MCRect& cut) const;

    /// <summary>Makes <paramref name="held"/> in <paramref name="cut"/> of its box.</summary>
    void MakeHeld(MCWindow& target, const Held& held, const MCRect& cut)
    {
        std::visit([&](const auto& draw) { Make(target, draw, held.Box, cut); }, held.Draw);
    }

    /// <summary>A held draw to be made (its place in <c>_Draws</c>), and the box it's cut to.</summary>
    struct Cut
    {
        size_t Draw = 0;
        MCRect Box;
    };

    /// <summary>
    /// Makes <c>_Cuts</c> on <paramref name="target"/>, and empties it: in bands where they write enough pixels, and only
    /// pixels (what a see-through one is over the world, its op, is mapped as it's made, one at a time).
    /// </summary>
    void MakeCuts(MCWindow& target);

    /// <summary>The rows the bands of <c>_Cuts</c> start at (<c>_Starts</c>), each of about as many pixels.</summary>
    void ShareRows(int64_t pixels, size_t bands);

    /// <summary>The cuts to be made next, in the draws' order.</summary>
    std::vector<Cut> _Cuts;
    /// <summary>The pixels a row of the cuts holds more than the row above, and the bands' first rows.</summary>
    std::vector<int64_t> _RowPixels;
    std::vector<int32_t> _Starts;

    /// <summary>The picture's draws, and what they read.</summary>
    std::vector<Held> _Draws;
    std::vector<uint8_t> _Bytes;
    std::vector<MCScreenVertex> _Vertices;
    /// <summary>The registered blocks they read where they lie (a block again when another was read between).</summary>
    std::vector<MCDataBlock> _Read;
    /// <summary>The colour table copied last (most draws use the one before's).</summary>
    CopiedTable _LastTable;
    /// <summary>The draws made whole (of <c>_Draws</c>), and their cells.</summary>
    std::vector<size_t> _Wholes;
    std::vector<size_t> _Cells;
    /// <summary>Each cell's last draw made whole that was added to it (its place in <c>_Draws</c>, from 1).</summary>
    std::vector<size_t> _AddedBy;
    /// <summary>The boxes the draw being made is cut to, and, gathering boxes, those that reach the row of cells above and this one.</summary>
    std::vector<MCRect> _Pieces;
    std::vector<size_t> _Above;
    std::vector<size_t> _Here;

    /// <summary>With the checks on: the window drawn as it comes, and its ops.</summary>
    std::shared_ptr<MCWindow> _Check;
    std::shared_ptr<std::vector<uint8_t>> _CheckOps;
};
