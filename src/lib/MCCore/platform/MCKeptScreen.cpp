#include "stdafx.h"
#include "platform/MCKeptScreen.h"

#include <variant>

#include "platform/MCChangedCells.h"
#include "platform/MCDrawReach.h"
#include "platform/MCFrameLog.h"
#include "platform/MCNeverDestroyed.h"
#include "platform/MCSoftwareRenderer.h"
// xxHash, header-only: its functions inline in this file alone (the screen's draws).
#define XXH_INLINE_ALL
#include "xxhash.h"

namespace
{
    /// <summary>
    /// The op tables' rows above which the next screen starts them anew, drawn whole: at least as many of the
    /// <see cref="MCRenderer::OpTableLimit"/> are left for the frame's own (a battle's take about a dozen). A frame that
    /// takes more has its last see-through draws mapped for good, as when a frame started from none, until the next.
    /// </summary>
    constexpr int32_t OpRowsKept = MCRenderer::OpTableLimit / 2;

    /// <summary>Why a shape's draw isn't held: its owner says nothing before its bytes change or go.</summary>
    constexpr std::string_view UnregisteredShape = "an unregistered shape";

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
        /// <summary>Whether it's made only where the screen changed; else whole, with all of its cells.</summary>
        bool Cuts = true;
        size_t FirstCell = 0;
        size_t CellCount = 0;
        /// <summary>A whole one's: whether it's to be made.</summary>
        bool Taken = false;
    };

    /// <summary>What a held draw is, for its hash.</summary>
    enum class DrawKind : uint8_t
    {
        Clear,
        Hash,
        Translate,
        Copy,
        Row,
        Shape,
        Glyph,
        Line,
        Polygon,
        Sprite,
        ShapeBlit,
        Ellipse,
        StatusBar
    };

    /// <summary>A held draw, field by field, and its hash.</summary>
    class DrawKey
    {
    public:
        template <typename... Fields> explicit DrawKey(Fields... fields) { (Add(fields), ...); }

        uint64_t Hash() const { return XXH3_64bits(_Fields.data(), _Count * sizeof(uint64_t)); }

    private:
        static constexpr size_t Most = 24;

        void Add(const MCRect& rect)
        {
            Add(rect.X0);
            Add(rect.Y0);
            Add(rect.X1);
            Add(rect.Y1);
        }

        template <typename Field>
            requires(std::integral<Field> || std::is_enum_v<Field>)
        void Add(Field field)
        {
            SDL_assert(_Count < Most);
            _Fields[_Count++] = static_cast<uint64_t>(field);
        }

        std::array<uint64_t, Most> _Fields{};
        size_t _Count = 0;
    };

    /// <summary><paramref name="hash"/> with <paramref name="value"/> after what it holds.</summary>
    uint64_t HashOn(uint64_t hash, uint64_t value)
    {
        return XXH3_64bits_withSeed(&value, sizeof(value), hash);
    }

    /// <summary>Whether <paramref name="line"/> runs straight across or down (it can be cut to a box).</summary>
    bool IsStraight(const MCLineCommand& line)
    {
        return line.Slope == 0 && (line.MajorX == 0) != (line.MajorY == 0);
    }

    /// <summary>The box a straight line writes.</summary>
    MCRect StraightBox(const MCLineCommand& line)
    {
        const int32_t x = line.X + (line.Count - 1) * line.MajorX;
        const int32_t y = line.Y + (line.Count - 1) * line.MajorY;
        return MCRect{std::min(line.X, x), std::min(line.Y, y), std::max(line.X, x), std::max(line.Y, y)};
    }

    /// <summary>
    /// The renderer the screen's draws go to while they're held back (MCKeptScreen::Taking), and what it keeps from
    /// frame to frame.
    /// </summary>
    class ScreenRecorder final : public MCRenderer
    {
    public:
        /// <summary>Holds back the draws onto <paramref name="screen"/> from now on.</summary>
        void Start(const std::shared_ptr<MCWindow>& screen, MCChangedCells& changes);

        /// <summary>Draws what changed since the last screen, and stops holding back.</summary>
        void Finish();

        /// <summary>Makes every draw held so far and stops holding back, for <paramref name="why"/>.</summary>
        void Settle(std::string_view why);

        bool Holding() const { return _Screen != nullptr; }

        /// <summary>Stops holding back, with the held draws not made (making them failed).</summary>
        void Drop()
        {
            _Screen.reset();
            _Known = false;
        }

        /// <summary>Whether <paramref name="window"/> lies over any of the screen's pixels.</summary>
        bool IsOver(const MCWindow& window) const { return window.Pixels != nullptr && ReadsScreen(window.Bytes()); }

        /// <summary>Whether <paramref name="window"/> is the screen's pixels, laid out as it is.</summary>
        bool IsLaidOutAs(const MCWindow& window) const
        {
            return window.Pixels == _Screen->Pixels && window.XMax == _Screen->XMax && window.YMax == _Screen->YMax;
        }

        /// <summary>Whether <paramref name="bytes"/> lie in the pixels of the screen held back for, any of them.</summary>
        bool ReadsScreen(std::span<const uint8_t> bytes) const
        {
            if (!Holding() || bytes.empty())
            {
                return false;
            }

            const MCAddressKey pixels = MCAddressKey::Of(_Screen->Pixels[0]);
            const MCAddressKey first = MCAddressKey::OfData(bytes);
            return first < pixels + _Screen->Size() && pixels < first + bytes.size();
        }

        /// <summary>Whether a held draw reads any of the <paramref name="size"/> bytes at <paramref name="begin"/>.</summary>
        bool DrawsRead(MCAddressKey begin, size_t size) const
        {
            return std::ranges::any_of(_Read, [&](const MCDataBlock& block)
                                       { return block.Begin < begin + size && begin < block.End; });
        }

        void Forget() { _Known = false; }

        /// <summary>A frame starts: whether the last one's screen was kept.</summary>
        bool NextFrame()
        {
            _Known = _Known && _KeptInFrame;
            _KeptInFrame = false;
            return _Known;
        }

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

        /// <summary>Whether each screen is checked (MCKeptScreen::CheckEveryFrame).</summary>
        bool Checking = false;
        MCKeptScreenCounts Counts;

    protected:
        void OnAlphaTableChanged() override {}

    private:
        static MCRenderer& Cpu() { return MCSoftwareRenderer::Instance(); }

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
        /// Whether a draw onto the screen (<paramref name="draw"/>, by the renderer and on the window it's given) is to be
        /// held; with the checks on, it's made on the check's copy as it comes. A caller that kept this renderer past the
        /// holding's end (a draw or read of its own settled it, or the screen held now is another) has it made on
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

        uint64_t HashOf(const Copied& copied) const
        {
            const std::span<const uint8_t> bytes = BytesOf(copied);
            return XXH3_64bits(bytes.data(), bytes.size());
        }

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
        std::optional<uint64_t> StampOf(std::span<const uint8_t> bytes)
        {
            const MCAddressKey first = MCAddressKey::OfData(bytes);
            const std::optional<MCDataBlock> block = MCRenderer::DataBlockOf(first);

            if (!block.has_value() || block->BytesFrom(first) < bytes.size())
            {
                return std::nullopt;
            }

            if (Holding() && (_Read.empty() || _Read.back().Begin != block->Begin))
            {
                _Read.push_back(*block);
            }

            return HashOn(block->Stamp, static_cast<uint64_t>(first - block->Begin));
        }

        // The cells.

        /// <summary>The cells <paramref name="box"/> reaches (columns and rows, inclusive), cut to the screen; empty for none.</summary>
        MCRect CellsOf(const MCRect& box) const
        {
            const MCRect cut = MCCommonBox(box, MCRect{0, 0, _Screen->XMax, _Screen->YMax});
            return MCIsEmpty(cut) ? MCRect{0, 0, -1, -1}
                                  : MCRect{cut.X0 >> MCChangedCells::ShiftX, cut.Y0 >> MCChangedCells::ShiftY,
                                           cut.X1 >> MCChangedCells::ShiftX, cut.Y1 >> MCChangedCells::ShiftY};
        }

        size_t CellAt(int32_t column, int32_t row) const
        {
            return static_cast<size_t>(row) * static_cast<size_t>(_Across) + static_cast<size_t>(column);
        }

        /// <summary>Holds a draw that can be cut to a box: <paramref name="box"/>, exactly what it writes.</summary>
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

        /// <summary>The cells that change, from their hashes; false when none do.</summary>
        bool FindChanged();

        /// <summary>The draws made whole over a changed cell, and every cell they're in, until no more are.</summary>
        void TakeWholes();

        /// <summary>The changed cells as boxes of the screen, none over another.</summary>
        void GatherBoxes();

        /// <summary>Makes the held draws where the screen changed (<c>_Boxes</c>), and those taken, onto <paramref name="target"/>.</summary>
        void MakeDraws(MCWindow& target);

        /// <summary>Makes every held draw on <paramref name="target"/>.</summary>
        void MakeAll(MCWindow& target);

        // A held draw made: one that can be cut, in <c>cut</c> (of its box) alone.

        void Make(MCWindow& target, const HeldClear& draw, const MCRect& box, const MCRect& cut) const;
        void Make(MCWindow& target, const HeldHash& draw, const MCRect& box, const MCRect& cut) const;
        void Make(MCWindow& target, const HeldTranslate& draw, const MCRect& box, const MCRect& cut) const;
        void Make(MCWindow& target, const HeldCopy& draw, const MCRect& box, const MCRect& cut);
        void Make(MCWindow& target, const HeldRow& draw, const MCRect& box, const MCRect& cut) const;
        void Make(MCWindow& target, const HeldShape& draw, const MCRect& box, const MCRect& cut) const;
        void Make(MCWindow& target, const HeldGlyph& draw, const MCRect& box, const MCRect& cut) const;
        void Make(MCWindow& target, const HeldLine& draw, const MCRect& box, const MCRect& cut) const;
        void Make(MCWindow& target, const HeldPolygon& draw, const MCRect& box, const MCRect& cut) const;
        void Make(MCWindow& target, const HeldSprite& draw, const MCRect& box, const MCRect& cut) const;
        void Make(MCWindow& target, const HeldShapeBlit& draw, const MCRect& box, const MCRect& cut) const;
        void Make(MCWindow& target, const MCEllipseCommand& draw, const MCRect& box, const MCRect& cut) const;
        void Make(MCWindow& target, const MCStatusBarCommand& draw, const MCRect& box, const MCRect& cut) const;

        /// <summary>Makes <paramref name="held"/> in <paramref name="cut"/> of its box.</summary>
        void MakeHeld(MCWindow& target, const Held& held, const MCRect& cut)
        {
            std::visit([&](const auto& draw) { Make(target, draw, held.Box, cut); }, held.Draw);
        }

        // The checks.

        void StartCheck();

        void EndCheck(const MCWindow& screen);

        /// <summary>
        /// The screen its draws are held back for (none: they aren't), and its changes (the watch's: it settles before
        /// another takes its place, MCRenderer::WatchChanges).
        /// </summary>
        std::shared_ptr<MCWindow> _Screen;
        MCOptionalRef<MCChangedCells> _Changes;
        /// <summary>The cells across and down.</summary>
        int32_t _Across = 0;
        int32_t _Down = 0;

        /// <summary>The frame's draws, and what they read.</summary>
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

        /// <summary>Each cell's hash of the draws over it (0: none), and whether one filled it.</summary>
        std::vector<uint64_t> _Now;
        std::vector<uint8_t> _Filled;
        std::vector<uint8_t> _Changed;
        std::vector<MCRect> _Boxes;

        /// <summary>
        /// Whether the screen's pixels are known: made by the last frame's draws (<c>_Last</c>: each cell's hash, 0 where
        /// they don't follow from them) and what <c>_Changes</c> marks since <c>_Seen</c>, their ops in the tables' rows.
        /// </summary>
        bool _Known = false;
        MCAddressKey _KeptPixels;
        std::vector<uint64_t> _Last;
        MCChangedCells::MCSeen _Seen;
        /// <summary>Whether a screen was kept since the frame started.</summary>
        bool _KeptInFrame = false;

        /// <summary>With the checks on: the screen drawn as it comes, and its ops.</summary>
        std::shared_ptr<MCWindow> _Check;
        std::shared_ptr<std::vector<uint8_t>> _CheckOps;
    };

    ScreenRecorder& Recorder()
    {
        static MCNeverDestroyed<ScreenRecorder> recorder;
        return *recorder;
    }
}

void ScreenRecorder::Start(const std::shared_ptr<MCWindow>& screen, MCChangedCells& changes)
{
    _Across = (screen->XMax >> MCChangedCells::ShiftX) + 1;
    _Down = (screen->YMax >> MCChangedCells::ShiftY) + 1;
    const auto cells = static_cast<size_t>(_Across) * static_cast<size_t>(_Down);
    const MCAddressKey pixels = MCAddressKey::Of(screen->Pixels[0]);

    if (!_Known || _KeptPixels != pixels || _Last.size() != cells || changes.AllSince(_Seen) ||
        MCRenderer::OpTableCount() > OpRowsKept)
    {
        MCRenderer::ResetOpTables();
        _Last.assign(cells, 0);
    }
    else
    {
        // What was drawn on since isn't the last frame's draws' alone.
        changes.EachRunSince(_Seen,
                             [&](int32_t cellRow, int32_t first, int32_t last)
                             {
                                 const auto row = _Last.begin() + static_cast<ptrdiff_t>(CellAt(0, cellRow));
                                 std::fill(row + first, row + last + 1, uint64_t{0});
                             });
    }

    _Known = false;
    _KeptPixels = pixels;
    _Changes = changes;
    _Screen = screen;
    _Draws.clear();
    _Bytes.clear();
    _Vertices.clear();
    _Read.clear();
    _LastTable = {};
    _Wholes.clear();
    _Cells.clear();
    _AddedBy.assign(cells, 0);
    _Now.assign(cells, 0);
    _Filled.assign(cells, 0);
    StartCheck();
}

bool ScreenRecorder::FindChanged()
{
    _Changed.assign(_Now.size(), 0);
    bool any = false;

    for (size_t cell = 0; cell < _Now.size(); ++cell)
    {
        // A cell with no draws keeps its pixels; one nothing filled is drawn on every time.
        if (_Now[cell] != 0 && (_Filled[cell] == 0 || _Now[cell] != _Last[cell]))
        {
            _Changed[cell] = 1;
            any = true;
        }
    }

    return any;
}

void ScreenRecorder::TakeWholes()
{
    for (bool more = true; more;)
    {
        more = false;

        for (const size_t index : _Wholes)
        {
            Held& held = _Draws[index];
            const std::span<const size_t> cells =
                std::span<const size_t>(_Cells).subspan(held.FirstCell, held.CellCount);

            if (held.Taken || std::ranges::none_of(cells, [this](size_t cell) { return _Changed[cell] != 0; }))
            {
                continue;
            }

            held.Taken = true;

            for (const size_t cell : cells)
            {
                more = more || _Changed[cell] == 0;
                _Changed[cell] = 1;
            }
        }
    }
}

void ScreenRecorder::GatherBoxes()
{
    _Boxes.clear();
    // The boxes that reach the row of cells above: a run of the same columns under one lengthens it.
    std::vector<size_t> above;
    std::vector<size_t> here;

    for (int32_t row = 0; row < _Down; ++row)
    {
        here.clear();

        for (int32_t column = 0; column < _Across; ++column)
        {
            if (_Changed[CellAt(column, row)] == 0)
            {
                continue;
            }

            const int32_t first = column;

            while (column + 1 < _Across && _Changed[CellAt(column + 1, row)] != 0)
            {
                ++column;
            }

            _Changes->get().MarkCells(row, first, column);
            const MCRect box =
                MCCommonBox(MCChangedCells::BoxOf(row, first, column), MCRect{0, 0, _Screen->XMax, _Screen->YMax});
            const auto same = std::ranges::find_if(
                above, [&](size_t index) { return _Boxes[index].X0 == box.X0 && _Boxes[index].X1 == box.X1; });

            if (same != above.end())
            {
                _Boxes[*same].Y1 = box.Y1;
                here.push_back(*same);
            }
            else
            {
                here.push_back(_Boxes.size());
                _Boxes.push_back(box);
            }
        }

        std::swap(above, here);
    }
}

void ScreenRecorder::MakeDraws(MCWindow& target)
{
    for (const Held& held : _Draws)
    {
        if (!held.Cuts)
        {
            if (held.Taken)
            {
                MakeHeld(target, held, held.Box);
                ++Counts.Made;
            }

            continue;
        }

        bool made = false;

        for (const MCRect& box : _Boxes)
        {
            if (const MCRect cut = MCCommonBox(held.Box, box); !MCIsEmpty(cut))
            {
                MakeHeld(target, held, cut);
                made = true;
            }
        }

        Counts.Made += made ? 1 : 0;
    }
}

void ScreenRecorder::MakeAll(MCWindow& target)
{
    for (const Held& held : _Draws)
    {
        MakeHeld(target, held, held.Box);
    }

    Counts.Made += static_cast<int64_t>(_Draws.size());
}

void ScreenRecorder::Finish()
{
    MCFrameLog::Scope part("draw.screen");
    _Boxes.clear();

    if (FindChanged())
    {
        TakeWholes();
        GatherBoxes();
        MakeDraws(*_Screen);
    }

    const auto drawn = std::accumulate(_Boxes.begin(), _Boxes.end(), int64_t{0}, [](int64_t sum, const MCRect& box)
                                       { return sum + int64_t{box.X1 - box.X0 + 1} * (box.Y1 - box.Y0 + 1); });
    const auto pixels = static_cast<int64_t>(_Screen->Size());
    ++(drawn == 0 ? Counts.Same : drawn == pixels ? Counts.Whole : Counts.Part);
    Counts.Pixels += pixels;
    Counts.Drawn += drawn;
    MCFrameLog::Count("screen.drawn", drawn);

    for (size_t cell = 0; cell < _Now.size(); ++cell)
    {
        _Last[cell] = _Filled[cell] != 0 ? _Now[cell] : 0;
    }

    _Seen = _Changes->get().Look();
    _Known = true;
    _KeptInFrame = true;
    const std::shared_ptr<MCWindow> screen = std::exchange(_Screen, nullptr);
    EndCheck(*screen);
}

void ScreenRecorder::Settle(std::string_view why)
{
    // Not held back any more: a draw made below that looks for its renderer finds the screen's own.
    const std::shared_ptr<MCWindow> screen = std::exchange(_Screen, nullptr);
    _Known = false;
    // Whatever is drawing now, none of these are a unit's sun shadow (those aren't held).
    const MCRenderer::NoSunShadowScope held;
    MakeAll(*screen);
    _Changes->get().MarkAll();
    ++Counts.Settled;
    Counts.Why = why;
    MCFrameLog::Count("screen.settled");
    EndCheck(*screen);
}

// What the held draws read -----------------------------------------------------------------------------------------------

CopiedTable ScreenRecorder::CopyTable(MCColorTable table)
{
    if (_LastTable.Bytes.Count != 0 && std::ranges::equal(BytesOf(_LastTable.Bytes), table))
    {
        return _LastTable;
    }

    _LastTable = CopiedTable{CopyBytes(table), XXH3_64bits(table.data(), table.size())};
    return _LastTable;
}

// The cells --------------------------------------------------------------------------------------------------------------

template <typename Draw> void ScreenRecorder::Hold(Draw&& draw, const MCRect& box, uint64_t hash)
{
    const MCRect cells = CellsOf(box);

    if (MCIsEmpty(cells))
    {
        return;
    }

    for (int32_t row = cells.Y0; row <= cells.Y1; ++row)
    {
        for (int32_t column = cells.X0; column <= cells.X1; ++column)
        {
            uint64_t& cell = _Now[CellAt(column, row)];
            cell = HashOn(cell, hash);
        }
    }

    _Draws.push_back(Held{.Draw = std::forward<Draw>(draw), .Box = box});
    ++Counts.Held;
}

void ScreenRecorder::AddCell(Held& held, size_t cell, uint64_t hash)
{
    // (The draw's place from 1: it's added to _Draws once its cells are.)
    if (const size_t place = _Draws.size() + 1; _AddedBy[cell] != place)
    {
        _AddedBy[cell] = place;
        _Cells.push_back(cell);
        ++held.CellCount;
        _Now[cell] = HashOn(_Now[cell], hash);
    }
}

template <typename Draw, typename Walk> void ScreenRecorder::HoldWalked(Draw&& draw, Walk&& walk, uint64_t hash)
{
    Held held{.Draw = std::forward<Draw>(draw), .Box = MCRect{0, 0, -1, -1}, .Cuts = false, .FirstCell = _Cells.size()};
    walk(
        [&](const MCRect& box)
        {
            const MCRect cells = CellsOf(box);

            for (int32_t row = cells.Y0; row <= cells.Y1; ++row)
            {
                for (int32_t column = cells.X0; column <= cells.X1; ++column)
                {
                    AddCell(held, CellAt(column, row), hash);
                }
            }
        });

    if (held.CellCount != 0)
    {
        _Wholes.push_back(_Draws.size());
        _Draws.push_back(std::move(held));
        ++Counts.Held;
    }
}

template <typename Draw> void ScreenRecorder::HoldWhole(Draw&& draw, const MCRect& box, uint64_t hash)
{
    if (!MCIsEmpty(box))
    {
        HoldWalked(std::forward<Draw>(draw), [&box](auto&& reach) { reach(MCWidened(box)); }, hash);
    }
}

// The draws, held -------------------------------------------------------------------------------------------------------

void ScreenRecorder::Clear(MCWindow& target, const MCRect& rect, uint8_t color)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Clear(on, rect, color); }))
    {
        return;
    }

    const MCRect cells = CellsOf(rect);
    // A cell it fills is this colour, whatever was drawn there before and whatever else it fills.
    const uint64_t filled = DrawKey(DrawKind::Clear, color).Hash();
    const uint64_t within = DrawKey(DrawKind::Clear, color, rect).Hash();

    for (int32_t row = cells.Y0; row <= cells.Y1; ++row)
    {
        for (int32_t column = cells.X0; column <= cells.X1; ++column)
        {
            const MCRect box = MCChangedCells::BoxOf(row, column, column);
            const size_t cell = CellAt(column, row);

            if (rect.X0 <= box.X0 && rect.Y0 <= box.Y0 && rect.X1 >= std::min(box.X1, _Screen->XMax) &&
                rect.Y1 >= std::min(box.Y1, _Screen->YMax))
            {
                _Now[cell] = filled;
                _Filled[cell] = 1;
            }
            else
            {
                _Now[cell] = HashOn(_Now[cell], within);
            }
        }
    }

    if (!MCIsEmpty(cells))
    {
        _Draws.push_back(Held{.Draw = HeldClear{color}, .Box = rect});
        ++Counts.Held;
    }
}

void ScreenRecorder::Hash(MCWindow& target, const MCRect& rect, uint8_t color)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Hash(on, rect, color); }))
    {
        return;
    }

    HoldWhole(HeldHash{rect, color}, rect, DrawKey(DrawKind::Hash, color, rect).Hash());
}

void ScreenRecorder::Translate(MCWindow& target, const MCRect& rect, MCColorTable table)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Translate(on, rect, table); }))
    {
        return;
    }

    const CopiedTable copied = CopyTable(table);
    Hold(HeldTranslate{copied.Bytes}, rect, DrawKey(DrawKind::Translate, rect, copied.Hash).Hash());
}

void ScreenRecorder::Copy(MCWindow& target, const MCCopyCommand& command)
{
    // (Of the screen itself: what's held is made first, and the copy as it comes.)
    const MCWindow& source = command.Source.get();
    NoteCpuRead(source, "Copy");

    if (!Holding() || source.Pixels == nullptr)
    {
        DrawNow(target, "a copy of nothing", [&](MCRenderer& renderer) { renderer.Copy(target, command); });
        return;
    }

    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Copy(on, command); }))
    {
        return;
    }

    const MCRect& from = command.SourceRect;

    if (MCIsEmpty(from))
    {
        return;
    }

    const auto width = static_cast<size_t>(from.X1 - from.X0 + 1);
    const auto height = static_cast<size_t>(from.Y1 - from.Y0 + 1);
    const auto stride = static_cast<size_t>(source.XMax + 1);
    const std::span<const uint8_t> pixels = source.Bytes();
    const Copied copied{_Bytes.size(), width * height};

    for (size_t row = 0; row < height; ++row)
    {
        const size_t at = (static_cast<size_t>(from.Y0) + row) * stride + static_cast<size_t>(from.X0);
        CopyBytes(pixels.subspan(at, width));
    }

    const uint8_t key = command.ColorKey ? command.Key : uint8_t{0};
    const MCRect box = MCReachOf(command);
    Hold(HeldCopy{copied, command.ColorKey, key}, box,
         DrawKey(DrawKind::Copy, box, command.ColorKey, key, HashOf(copied)).Hash());
}

void ScreenRecorder::AlphaBlit(MCWindow& target, const MCAlphaBlitCommand& command)
{
    if (ReadsScreen(command.Sprite))
    {
        DrawNow(target, "a sprite of the screen", [&](MCRenderer& renderer) { renderer.AlphaBlit(target, command); });
        return;
    }

    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.AlphaBlit(on, command); }))
    {
        return;
    }

    HeldSprite sprite{command, CopyBytes(command.Sprite)};
    sprite.Command.Texture = std::nullopt;
    sprite.Command.Sprite = {};
    HoldWhole(sprite, MCReachOf(command),
              DrawKey(DrawKind::Sprite, command.Offset, command.Pitch, command.Left, command.Top, command.Columns,
                      command.Rows, command.Mirror, command.FullSize, HashOf(sprite.Pixels))
                  .Hash());
}

void ScreenRecorder::ShapeBlit(MCWindow& target, const MCShapeBlitCommand& command)
{
    // The hardware renderer alone draws sun shadows.
    if (DrawingSunShadow())
    {
        return;
    }

    const std::optional<uint64_t> stamp = StampOf(command.ShapeTable);

    if (!stamp.has_value())
    {
        DrawNow(target, UnregisteredShape, [&](MCRenderer& renderer) { renderer.ShapeBlit(target, command); });
        return;
    }

    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.ShapeBlit(on, command); }))
    {
        return;
    }

    const auto [table, tableHash] = CopyTable(command.Table);
    const MCAlphaBlitCommand& blit = command.Blit;
    HeldShapeBlit held{command, table};
    held.Command.Table = std::nullopt;
    held.Command.Blit.Texture = std::nullopt;
    held.Command.Blit.Sprite = {};
    HoldWhole(held, MCReachOf(command),
              DrawKey(DrawKind::ShapeBlit, *stamp, command.ShapeNum, command.Width, command.Height, tableHash,
                      blit.Offset, blit.Pitch, blit.Left, blit.Top, blit.Columns, blit.Rows, blit.Mirror, blit.FullSize)
                  .Hash());
}

void ScreenRecorder::Write(MCWindow& target, int32_t x, int32_t y, std::span<const uint8_t> pixels)
{
    if (ReadsScreen(pixels))
    {
        DrawNow(target, "a row of the screen", [&](MCRenderer& renderer) { renderer.Write(target, x, y, pixels); });
        return;
    }

    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Write(on, x, y, pixels); }))
    {
        return;
    }

    if (!pixels.empty())
    {
        const MCRect box{x, y, x + static_cast<int32_t>(pixels.size()) - 1, y};
        const Copied copied = CopyBytes(pixels);
        Hold(HeldRow{copied}, box, DrawKey(DrawKind::Row, box, HashOf(copied)).Hash());
    }
}

void ScreenRecorder::Pixel(MCWindow& target, int32_t x, int32_t y, uint8_t color)
{
    // A row of one: like it, a pixel leaves its op as it is.
    Write(target, x, y, std::span<const uint8_t>(&color, 1));
}

void ScreenRecorder::Shape(MCWindow& target, const MCShapeCommand& command)
{
    // The hardware renderer alone draws sun shadows.
    if (DrawingSunShadow())
    {
        return;
    }

    const std::optional<uint64_t> stamp = StampOf(command.ShapeTable);

    if (!stamp.has_value())
    {
        DrawNow(target, UnregisteredShape, [&](MCRenderer& renderer) { renderer.Shape(target, command); });
        return;
    }

    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Shape(on, command); }))
    {
        return;
    }

    const auto [table, tableHash] = CopyTable(command.Table);
    HeldShape held{command, table};
    held.Command.Table = std::nullopt;
    Hold(held, MCReachOf(command),
         DrawKey(DrawKind::Shape, *stamp, command.ShapeNum, command.SkipRows, command.Rows, command.Top, command.Left,
                 command.Lo, command.Hi, command.Op, tableHash)
             .Hash());
}

void ScreenRecorder::FastShape(MCWindow& target, const MCFastShapeCommand& command)
{
    DrawNow(target, "a fast shape", [&](MCRenderer& renderer) { renderer.FastShape(target, command); });
}

void ScreenRecorder::Tile(MCWindow& target, const MCTileCommand& command)
{
    DrawNow(target, "a tile", [&](MCRenderer& renderer) { renderer.Tile(target, command); });
}

void ScreenRecorder::Polygon(MCWindow& target, const MCPolygonCommand& command)
{
    // (A lighting polygon adds to pairs of pixels, carrying from one to the next: into another cell at an edge.)
    if (command.Texture.has_value() || command.Kind == MCPolygonKind::Illuminate)
    {
        DrawNow(target, "a texture's or a lighting polygon",
                [&](MCRenderer& renderer) { renderer.Polygon(target, command); });
        return;
    }

    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Polygon(on, command); }))
    {
        return;
    }

    static_assert(std::has_unique_object_representations_v<MCScreenVertex>);
    const uint64_t vertices = XXH3_64bits(command.Vertices.data(), command.Vertices.size_bytes());
    const auto [table, tableHash] = CopyTable(command.Table);
    HeldPolygon held{command, _Vertices.size(), command.Vertices.size(), table};
    held.Command.Table = std::nullopt;
    held.Command.Vertices = {};
    _Vertices.insert(_Vertices.end(), command.Vertices.begin(), command.Vertices.end());
    HoldWhole(held, MCReachOf(command),
              DrawKey(DrawKind::Polygon, command.Kind, command.OriginX, command.OriginY, command.XMax, command.YMax,
                      command.DitherAmount, command.MapFlags, vertices, tableHash)
                  .Hash());
}

void ScreenRecorder::MapQuad(MCWindow& target, const MCMapQuadCommand& command)
{
    DrawNow(target, "a texture's quadrilateral", [&](MCRenderer& renderer) { renderer.MapQuad(target, command); });
}

void ScreenRecorder::Line(MCWindow& target, const MCLineCommand& command)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Line(on, command); }))
    {
        return;
    }

    if (command.Count <= 0)
    {
        return;
    }

    const auto [table, tableHash] = CopyTable(command.Table);
    HeldLine held{command, table};
    held.Command.Table = std::nullopt;
    const uint64_t hash =
        DrawKey(DrawKind::Line, command.X, command.Y, command.Count, command.MajorX, command.MajorY, command.MinorX,
                command.MinorY, command.Slope, command.Fraction, command.Color, tableHash)
            .Hash();

    if (IsStraight(command))
    {
        Hold(held, StraightBox(command), hash);
        return;
    }

    HoldWalked(
        held, [&command](auto&& reach)
        { MCLinePixels(command, [&reach](int32_t x, int32_t y) { reach(MCRect{x, y, x, y}); }); }, hash);
}

void ScreenRecorder::Ellipse(MCWindow& target, const MCEllipseCommand& command)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Ellipse(on, command); }))
    {
        return;
    }

    HoldWalked(
        command, [&command](auto&& reach)
        { MCEllipseRuns(command, [&reach](int32_t y, int32_t x0, int32_t x1) { reach(MCRect{x0, y, x1, y}); }); },
        DrawKey(DrawKind::Ellipse, command.CenterX, command.CenterY, command.Width, command.Height, command.Clip,
                command.Fill, command.Color, command.Alpha)
            .Hash());
}

void ScreenRecorder::StatusBar(MCWindow& target, const MCStatusBarCommand& command)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.StatusBar(on, command); }))
    {
        return;
    }

    HoldWhole(command, command.Box,
              DrawKey(DrawKind::StatusBar, command.Box, command.FrameTop, command.FrameBottom, command.BarLength,
                      command.AlphaColor)
                  .Hash());
}

void ScreenRecorder::Glyph(MCWindow& target, const MCGlyphCommand& command)
{
    const std::optional<uint64_t> stamp = StampOf(command.Font);

    if (!stamp.has_value())
    {
        DrawNow(target, "an unregistered font", [&](MCRenderer& renderer) { renderer.Glyph(target, command); });
        return;
    }

    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Glyph(on, command); }))
    {
        return;
    }

    const auto [table, tableHash] = CopyTable(command.Table);
    HeldGlyph held{command, table};
    held.Command.Table = std::nullopt;
    Hold(held, MCReachOf(command),
         DrawKey(DrawKind::Glyph, *stamp, command.Character, command.X, command.Y, command.SourceX, command.SourceY,
                 command.Columns, command.Rows, tableHash)
             .Hash());
}

// The draws, made ---------------------------------------------------------------------------------------------------------

void ScreenRecorder::Make(MCWindow& target, const HeldClear& draw, const MCRect& /*box*/, const MCRect& cut) const
{
    Cpu().Clear(target, cut, draw.Color);
}

void ScreenRecorder::Make(MCWindow& target, const HeldHash& draw, const MCRect& /*box*/, const MCRect& /*cut*/) const
{
    Cpu().Hash(target, draw.Rect, draw.Color);
}

void ScreenRecorder::Make(MCWindow& target, const HeldTranslate& draw, const MCRect& /*box*/, const MCRect& cut) const
{
    Cpu().Translate(target, cut, BytesOf(draw.Table).first<256>());
}

void ScreenRecorder::Make(MCWindow& target, const HeldCopy& draw, const MCRect& box, const MCRect& cut)
{
    MCWindow source;
    source.Pixels = std::shared_ptr<uint8_t[]>(std::shared_ptr<void>(), _Bytes.data() + draw.Pixels.First);
    source.XMax = box.X1 - box.X0;
    source.YMax = box.Y1 - box.Y0;
    Cpu().Copy(target,
               MCCopyCommand{.Source = source,
                             .SourceRect = MCRect{cut.X0 - box.X0, cut.Y0 - box.Y0, cut.X1 - box.X0, cut.Y1 - box.Y0},
                             .X = cut.X0,
                             .Y = cut.Y0,
                             .ColorKey = draw.ColorKey,
                             .Key = draw.Key,
                             .Downwards = true,
                             .Rightwards = true});
}

void ScreenRecorder::Make(MCWindow& target, const HeldRow& draw, const MCRect& box, const MCRect& cut) const
{
    Cpu().Write(
        target, cut.X0, cut.Y0,
        BytesOf(draw.Pixels).subspan(static_cast<size_t>(cut.X0 - box.X0), static_cast<size_t>(cut.X1 - cut.X0 + 1)));
}

void ScreenRecorder::Make(MCWindow& target, const HeldShape& draw, const MCRect& /*box*/, const MCRect& cut) const
{
    MCShapeCommand command = draw.Command;
    command.Table = TableOf(draw.Table);
    command.SkipRows += cut.Y0 - command.Top;
    command.Top = cut.Y0;
    command.Rows = cut.Y1 - cut.Y0 + 1;
    command.Lo = std::max(command.Lo, cut.X0);
    command.Hi = std::min(command.Hi, cut.X1);
    Cpu().Shape(target, command);
}

void ScreenRecorder::Make(MCWindow& target, const HeldGlyph& draw, const MCRect& /*box*/, const MCRect& cut) const
{
    MCGlyphCommand command = draw.Command;
    command.Table = TableOf(draw.Table);
    command.SourceX += cut.X0 - command.X;
    command.SourceY += cut.Y0 - command.Y;
    command.X = cut.X0;
    command.Y = cut.Y0;
    command.Columns = cut.X1 - cut.X0 + 1;
    command.Rows = cut.Y1 - cut.Y0 + 1;
    Cpu().Glyph(target, command);
}

void ScreenRecorder::Make(MCWindow& target, const HeldLine& draw, const MCRect& /*box*/, const MCRect& cut) const
{
    MCLineCommand command = draw.Command;
    command.Table = TableOf(draw.Table);

    if (IsStraight(command))
    {
        // Its pixels from the end of the cut it meets first.
        const bool across = command.MajorX != 0;
        const bool forwards = command.MajorX + command.MajorY > 0;
        command.X = across && !forwards ? cut.X1 : cut.X0;
        command.Y = !across && !forwards ? cut.Y1 : cut.Y0;
        command.Count = across ? cut.X1 - cut.X0 + 1 : cut.Y1 - cut.Y0 + 1;
    }

    Cpu().Line(target, command);
}

void ScreenRecorder::Make(MCWindow& target, const HeldPolygon& draw, const MCRect& /*box*/, const MCRect& /*cut*/) const
{
    MCPolygonCommand command = draw.Command;
    command.Table = TableOf(draw.Table);
    command.Vertices = std::span<const MCScreenVertex>(_Vertices).subspan(draw.FirstVertex, draw.VertexCount);
    Cpu().Polygon(target, command);
}

void ScreenRecorder::Make(MCWindow& target, const HeldSprite& draw, const MCRect& /*box*/, const MCRect& /*cut*/) const
{
    MCAlphaBlitCommand command = draw.Command;
    command.Sprite = BytesOf(draw.Pixels);
    Cpu().AlphaBlit(target, command);
}

void ScreenRecorder::Make(MCWindow& target, const HeldShapeBlit& draw, const MCRect& /*box*/,
                          const MCRect& /*cut*/) const
{
    MCShapeBlitCommand command = draw.Command;
    command.Table = TableOf(draw.Table);
    Cpu().ShapeBlit(target, command);
}

void ScreenRecorder::Make(MCWindow& target, const MCEllipseCommand& draw, const MCRect& /*box*/,
                          const MCRect& /*cut*/) const
{
    Cpu().Ellipse(target, draw);
}

void ScreenRecorder::Make(MCWindow& target, const MCStatusBarCommand& draw, const MCRect& /*box*/,
                          const MCRect& /*cut*/) const
{
    Cpu().StatusBar(target, draw);
}

// The checks --------------------------------------------------------------------------------------------------------------

void ScreenRecorder::StartCheck()
{
    if (_Check != nullptr)
    {
        MCRenderer::SetOpPlane(*_Check, nullptr);
        _Check.reset();
    }

    if (!Checking)
    {
        return;
    }

    const std::span<const uint8_t> ops = MCRenderer::OpPlane(*_Screen);
    _Check = MCWindow::Make(_Screen->XMax + 1, _Screen->YMax + 1);
    std::ranges::copy(_Screen->Bytes(), _Check->Bytes().begin());
    _CheckOps = std::make_shared<std::vector<uint8_t>>(ops.begin(), ops.end());

    if (!ops.empty())
    {
        MCRenderer::SetOpPlane(*_Check, _CheckOps);
    }
}

void ScreenRecorder::EndCheck(const MCWindow& screen)
{
    // (Out of op rows, which draws got one and which didn't is another matter for the check's copy.)
    if (MCRenderer::OpTableCount() == MCRenderer::OpTableLimit)
    {
        ++Counts.OutOfOps;
        return;
    }

    if (_Check == nullptr)
    {
        return;
    }

    ++Counts.Checked;
    const std::span<const uint8_t> pixels = screen.Bytes();
    const std::span<const uint8_t> made = _Check->Bytes();
    const std::span<const uint8_t> ops = MCRenderer::OpPlane(screen);
    const auto pixel = static_cast<size_t>(std::ranges::mismatch(pixels, made).in1 - pixels.begin());
    const auto op = static_cast<size_t>(std::ranges::mismatch(ops, *_CheckOps).in1 - ops.begin());

    if (pixel == pixels.size() && op == ops.size())
    {
        return;
    }

    if (Counts.Different++ == 0)
    {
        const bool inPixels = pixel != pixels.size();
        const size_t at = inPixels ? pixel : op;
        const auto stride = static_cast<size_t>(screen.XMax + 1);
        Counts.First =
            std::format("screen {}, {} {}, {}: {} kept, {} drawn as it came; {} draws, {} boxes", Counts.Checked,
                        inPixels ? "pixel" : "op", at % stride, at / stride, inPixels ? pixels[at] : ops[at],
                        inPixels ? made[at] : (*_CheckOps)[at], _Draws.size(), _Boxes.size());
    }
}

// MCKeptScreen ------------------------------------------------------------------------------------------------------------

MCKeptScreen::MCKeptScreen(const std::shared_ptr<MCWindow>& screen)
{
    ScreenRecorder& recorder = Recorder();

    if (screen == nullptr || screen->Pixels == nullptr || screen->View.has_value() || recorder.Holding())
    {
        return;
    }

    if (const MCOptionalRef<MCChangedCells> changes = MCRenderer::ChangesOf(*screen);
        changes.has_value() && changes->get().Is(screen->XMax + 1, screen->YMax + 1))
    {
        recorder.Start(screen, *changes);
        _Holding = true;
    }
}

MCKeptScreen::~MCKeptScreen()
{
    ScreenRecorder& recorder = Recorder();

    // (Settled, it already holds nothing.)
    if (!_Holding || !recorder.Holding())
    {
        return;
    }

    try
    {
        recorder.Finish();
    }
    catch (const std::exception& error)
    {
        SDL_Log("MCKeptScreen: drawing what changed on the screen failed: %s", error.what());
        recorder.Drop();
    }
}

void MCKeptScreen::NextFrame()
{
    if (!Recorder().NextFrame())
    {
        MCRenderer::ResetOpTables();
    }
}

MCOptionalRef<MCRenderer> MCKeptScreen::Taking(const MCWindow& window)
{
    ScreenRecorder& recorder = Recorder();

    if (!recorder.Holding() || !recorder.IsOver(window))
    {
        return std::nullopt;
    }

    if (!recorder.IsLaidOutAs(window))
    {
        recorder.Settle("a window laid out otherwise over the screen's pixels");
        return std::nullopt;
    }

    return recorder;
}

void MCKeptScreen::BeforeChange()
{
    if (ScreenRecorder& recorder = Recorder(); recorder.Holding())
    {
        recorder.Settle("data about to change");
    }
}

void MCKeptScreen::BeforeChange(MCAddressKey begin, size_t size)
{
    if (ScreenRecorder& recorder = Recorder(); recorder.Holding() && recorder.DrawsRead(begin, size))
    {
        recorder.Settle("a shape or font table changed or went");
    }
}

void MCKeptScreen::BeforeRead(std::span<const uint8_t> bytes)
{
    if (ScreenRecorder& recorder = Recorder(); recorder.Holding() && recorder.ReadsScreen(bytes))
    {
        recorder.Settle("the screen read");
    }
}

void MCKeptScreen::Forget()
{
    Recorder().Forget();
}

const MCKeptScreenCounts& MCKeptScreen::Counts()
{
    return Recorder().Counts;
}

void MCKeptScreen::CheckEveryFrame(bool on)
{
    Recorder().Checking = on;
}
