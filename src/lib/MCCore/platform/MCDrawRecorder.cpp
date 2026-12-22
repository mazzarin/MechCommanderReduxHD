#include "stdafx.h"
#include "platform/MCDrawRecorder.h"

#include "lib/MCWorkers.h"
#include "platform/MCFrameLog.h"
#include "platform/MCSoftwareRenderer.h"
// xxHash, header-only: its functions inline in this file alone (the held draws).
#define XXH_INLINE_ALL
#include "xxhash.h"

using namespace MCHeldDraws;

namespace
{
    /// <summary>Why a shape's draw isn't held: its owner says nothing before its bytes change or go.</summary>
    constexpr std::string_view UnregisteredShape = "an unregistered shape";

    /// <summary>The bands for each thread that makes them: one that's quick, or kept from its core, leaves more to the rest.</summary>
    constexpr size_t BandsAThread = 4;

    // PROBE (never merge): MC_PROBE_HELPERS=n helpers; MC_PROBE_PIN=1 keeps the game's thread on the first core and the
    // helper on the second.
    std::optional<size_t> ProbeHelpers()
    {
        static const char* const asked = std::getenv("MC_PROBE_HELPERS");
        return asked == nullptr ? std::nullopt : std::optional<size_t>(static_cast<size_t>(std::atoi(asked)));
    }

    void ProbePin([[maybe_unused]] bool game)
    {
#if defined(_WIN32)
        static const bool pins = std::getenv("MC_PROBE_PIN") != nullptr;
        thread_local bool pinned = false;

        if (pins && !pinned)
        {
            constexpr DWORD_PTR FirstCore = 0x3;
            constexpr DWORD_PTR SecondCore = 0xc;
            pinned = true;
            SetThreadAffinityMask(GetCurrentThread(), game ? FirstCore : SecondCore);
        }
#endif
    }

    /// <summary>The helpers that share the making of the held draws, and how; the game's thread's alone.</summary>
    struct MCSharing
    {
        MCDrawRecorder::MCBands Bands;
        /// <summary>Made with the first draws shared, gone with the game.</summary>
        std::optional<MCWorkers> Workers;

        MCWorkers& Helpers()
        {
            return Workers.has_value() ? *Workers
                                       : Workers.emplace(ProbeHelpers().value_or(Bands.Helpers.value_or(
                                             MCWorkers::HelpersFor(MCDrawRecorder::MCBands::MostHelpers))));
        }
    };

    MCSharing& Sharing()
    {
        static MCSharing sharing;
        return sharing;
    }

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
}

MCRenderer& MCDrawRecorder::Cpu()
{
    return MCSoftwareRenderer::Instance();
}

// Every recorder that holds -------------------------------------------------------------------------------------------------

std::vector<std::reference_wrapper<MCDrawRecorder>>& MCDrawRecorder::Active()
{
    static MCNeverDestroyed<std::vector<std::reference_wrapper<MCDrawRecorder>>> active;
    return *active;
}

template <typename Which> void MCDrawRecorder::SettleWhere(std::string_view why, Which&& which)
{
    // The last that began first: settled, it's off the list.
    for (size_t place = Active().size(); place > 0; --place)
    {
        if (MCDrawRecorder& recorder = Active()[place - 1]; which(recorder))
        {
            recorder.Settle(why);
        }
    }
}

MCOptionalRef<MCRenderer> MCDrawRecorder::Taking(const MCWindow& window)
{
    std::vector<std::reference_wrapper<MCDrawRecorder>>& active = Active();

    if (active.empty() || window.Pixels == nullptr)
    {
        return std::nullopt;
    }

    for (size_t place = active.size(); place > 0; --place)
    {
        if (MCDrawRecorder& recorder = active[place - 1]; recorder.IsLaidOutAs(window))
        {
            return recorder;
        }
    }

    SettleWhere("a window laid out otherwise over its pixels",
                [&window](const MCDrawRecorder& recorder) { return recorder.ReadsWindow(window.Bytes()); });
    return std::nullopt;
}

void MCDrawRecorder::BeforeChange()
{
    SettleWhere("data about to change", [](const MCDrawRecorder&) { return true; });
}

void MCDrawRecorder::BeforeChange(MCAddressKey begin, size_t size)
{
    SettleWhere("a shape or font table changed or went",
                [&](const MCDrawRecorder& recorder) { return recorder.DrawsRead(begin, size); });
}

void MCDrawRecorder::BeforeRead(std::span<const uint8_t> bytes)
{
    SettleWhere("its window read", [&](const MCDrawRecorder& recorder) { return recorder.ReadsWindow(bytes); });
}

MCDrawRecorder::MCBands MCDrawRecorder::ShareAs(const MCBands& bands)
{
    Sharing().Workers.reset();
    return std::exchange(Sharing().Bands, bands);
}

// One ------------------------------------------------------------------------------------------------------------------------

void MCDrawRecorder::Begin(const std::shared_ptr<MCWindow>& window, const MCCellGrid& grid, const MCWindow& before)
{
    SDL_assert(!Holding() && grid.Width == window->XMax + 1 && grid.Height == window->YMax + 1);
    _Grid = grid;
    _Draws.clear();
    _Bytes.clear();
    _Vertices.clear();
    _Read.clear();
    _LastTable = {};
    _Wholes.clear();
    _Cells.clear();
    _Boxes.clear();
    _AddedBy.assign(grid.Count(), 0);
    _Now.assign(grid.Count(), 0);
    _Filled.assign(grid.Count(), 0);
    _Changed.assign(grid.Count(), 0);

    if (_Check != nullptr)
    {
        MCRenderer::SetOpPlane(*_Check, nullptr);
        _Check.reset();
    }

    if (Checking)
    {
        const std::span<const uint8_t> ops = MCRenderer::OpPlane(*window);
        _Check = MCWindow::Make(grid.Width, grid.Height);
        std::ranges::copy(before.Bytes(), _Check->Bytes().begin());
        _CheckOps = std::make_shared<std::vector<uint8_t>>(ops.begin(), ops.end());

        if (!ops.empty())
        {
            MCRenderer::SetOpPlane(*_Check, _CheckOps);
        }
    }

    // (Holding once nothing can fail any more.)
    Active().push_back(*this);
    _Window = window;
}

std::shared_ptr<MCWindow> MCDrawRecorder::End()
{
    std::erase_if(Active(), [this](const MCDrawRecorder& recorder) { return &recorder == this; });
    return std::exchange(_Window, nullptr);
}

bool MCDrawRecorder::ReadsWindow(std::span<const uint8_t> bytes) const
{
    if (!Holding() || bytes.empty())
    {
        return false;
    }

    const MCAddressKey pixels = MCAddressKey::Of(_Window->Pixels[0]);
    const MCAddressKey first = MCAddressKey::OfData(bytes);
    return first < pixels + _Window->Size() && pixels < first + bytes.size();
}

void MCDrawRecorder::TakeWholes()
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

void MCDrawRecorder::GatherBoxes(const MCRect& cells, std::vector<MCRect>& boxes)
{
    boxes.clear();
    // The boxes that reach the row of cells above: a run of the same columns under one lengthens it.
    _Above.clear();

    for (int32_t row = cells.Y0; row <= cells.Y1; ++row)
    {
        _Here.clear();

        for (int32_t column = cells.X0; column <= cells.X1; ++column)
        {
            if (_Changed[_Grid.At(column, row)] == 0)
            {
                continue;
            }

            const int32_t first = column;

            while (column < cells.X1 && _Changed[_Grid.At(column + 1, row)] != 0)
            {
                ++column;
            }

            const MCRect box = _Grid.BoxOf(row, first, column);

            // (Cells a pan took out of the window have no pixels.)
            if (MCIsEmpty(box))
            {
                continue;
            }

            const auto same = std::ranges::find_if(_Above, [&](size_t index)
                                                   { return boxes[index].X0 == box.X0 && boxes[index].X1 == box.X1; });

            if (same != _Above.end())
            {
                boxes[*same].Y1 = box.Y1;
                _Here.push_back(*same);
            }
            else
            {
                _Here.push_back(boxes.size());
                boxes.push_back(box);
            }
        }

        std::swap(_Above, _Here);
    }
}

void MCDrawRecorder::MakeDraws(MCWindow& target)
{
    _Cuts.clear();

    for (size_t draw = 0; draw < _Draws.size(); ++draw)
    {
        const Held& held = _Draws[draw];

        if (!held.Cuts)
        {
            if (held.Taken)
            {
                // It can't be cut to a band: made alone, over those before it and under those after.
                MakeCuts(target);
                MakeHeld(target, held, held.Box);
                ++Counts.Made;
            }

            continue;
        }

        // Its own cells' boxes, not the picture's: one that's all in changed cells is made at once.
        GatherBoxes(_Grid.CellsOf(held.Box), _Pieces);

        for (const MCRect& piece : _Pieces)
        {
            if (const MCRect box = MCCommonBox(held.Box, piece); !MCIsEmpty(box))
            {
                _Cuts.push_back({.Draw = draw, .Box = box});
            }
        }

        Counts.Made += _Pieces.empty() ? 0 : 1;
    }

    MakeCuts(target);
}

void MCDrawRecorder::MakeCuts(MCWindow& target)
{
    const int64_t pixels =
        std::accumulate(_Cuts.begin(), _Cuts.end(), int64_t{0}, [](int64_t sum, const Cut& cut)
                        { return sum + int64_t{cut.Box.X1 - cut.Box.X0 + 1} * (cut.Box.Y1 - cut.Box.Y0 + 1); });
    _Starts.assign(1, 0);

    if (pixels >= Sharing().Bands.LeastPixels && MCRenderer::OpPlane(target).empty())
    {
        if (const size_t helpers = Sharing().Helpers().Helpers(); helpers != 0)
        {
            ShareRows(pixels, (helpers + 1) * BandsAThread);
        }
    }

    if (_Starts.size() == 1)
    {
        std::ranges::for_each(_Cuts, [&](const Cut& cut) { MakeHeld(target, _Draws[cut.Draw], cut.Box); });
        _Cuts.clear();
        return;
    }

    const std::thread::id game = std::this_thread::get_id();
    std::atomic<int64_t> helped{0};
    // PROBE: where a run's time goes: the game's thread's own bands, the helper's, when it starts, the wait at the end.
    ProbePin(true);
    const uint64_t begun = SDL_GetTicksNS();
    int64_t gameNs = 0;
    std::atomic<int64_t> helperNs{0};
    std::atomic<int64_t> helperStart{0};
    Sharing().Helpers().Run(
        _Starts.size(),
        [&](size_t band)
        {
            const bool byGame = std::this_thread::get_id() == game;
            const uint64_t bandStart = SDL_GetTicksNS();

            if (!byGame)
            {
                ProbePin(false);
                int64_t none = 0;
                helperStart.compare_exchange_strong(none, static_cast<int64_t>(bandStart - begun) + 1);
            }

            const int32_t last = band + 1 < _Starts.size() ? _Starts[band + 1] - 1 : _Grid.Height - 1;
            const MCRect rows{0, _Starts[band], _Grid.Width - 1, last};

            bool drew = false;

            for (const Cut& cut : _Cuts)
            {
                if (const MCRect box = MCCommonBox(cut.Box, rows); !MCIsEmpty(box))
                {
                    MakeHeld(target, _Draws[cut.Draw], box);
                    drew = true;
                }
            }

            const auto took = static_cast<int64_t>(SDL_GetTicksNS() - bandStart);

            if (byGame)
            {
                gameNs += took;
            }
            else
            {
                helperNs += took;
            }

            if (drew && !byGame)
            {
                ++helped;
            }
        });
    const auto ranNs = static_cast<int64_t>(SDL_GetTicksNS() - begun);
    MCFrameLog::Count("probe runs");
    MCFrameLog::Count("probe run ns", ranNs);
    MCFrameLog::Count("probe game ns", gameNs);
    MCFrameLog::Count("probe helper ns", helperNs.load());
    MCFrameLog::Count("probe helper runs", helperStart.load() != 0 ? 1 : 0);
    MCFrameLog::Count("probe helper start ns", helperStart.load());
    Counts.Helped += helped.load();
    ++Counts.Banded;
    _Cuts.clear();
}

void MCDrawRecorder::ShareRows(int64_t pixels, size_t bands)
{
    const auto height = static_cast<size_t>(_Grid.Height);
    _RowPixels.assign(height + 1, 0);

    for (const Cut& cut : _Cuts)
    {
        const int64_t width = cut.Box.X1 - cut.Box.X0 + 1;
        _RowPixels[static_cast<size_t>(cut.Box.Y0)] += width;
        _RowPixels[static_cast<size_t>(cut.Box.Y1) + 1] -= width;
    }

    int64_t row = 0;
    int64_t above = 0;

    for (size_t y = 0; y + 1 < height && _Starts.size() < bands; ++y)
    {
        row += _RowPixels[y];
        above += row;

        // The next band starts under the row that gives those so far their share.
        if (above * static_cast<int64_t>(bands) >= pixels * static_cast<int64_t>(_Starts.size()))
        {
            _Starts.push_back(static_cast<int32_t>(y) + 1);
        }
    }
}

void MCDrawRecorder::MakeAll(MCWindow& target)
{
    for (const Held& held : _Draws)
    {
        MakeHeld(target, held, held.Box);
    }

    Counts.Made += static_cast<int64_t>(_Draws.size());
}

int64_t MCDrawRecorder::CountPicture()
{
    const auto drawn = std::accumulate(_Boxes.begin(), _Boxes.end(), int64_t{0}, [](int64_t sum, const MCRect& box)
                                       { return sum + int64_t{box.X1 - box.X0 + 1} * (box.Y1 - box.Y0 + 1); });
    const int64_t pixels = int64_t{_Grid.Width} * _Grid.Height;
    ++(drawn == 0 ? Counts.Same : drawn == pixels ? Counts.Whole : Counts.Part);
    Counts.Pixels += pixels;
    Counts.Drawn += drawn;
    return drawn;
}

void MCDrawRecorder::EndCheck(const MCWindow& window)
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
    const std::span<const uint8_t> pixels = window.Bytes();
    const std::span<const uint8_t> made = _Check->Bytes();
    const std::span<const uint8_t> ops = MCRenderer::OpPlane(window);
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
        const auto stride = static_cast<size_t>(window.XMax + 1);
        Counts.First =
            std::format("picture {}, {} {}, {}: {} kept, {} drawn as it came; {} draws, {} boxes", Counts.Checked,
                        inPixels ? "pixel" : "op", at % stride, at / stride, inPixels ? pixels[at] : ops[at],
                        inPixels ? made[at] : (*_CheckOps)[at], _Draws.size(), _Boxes.size());
    }
}

// What the held draws read -----------------------------------------------------------------------------------------------

MCHeldDraws::CopiedTable MCDrawRecorder::CopyTable(MCColorTable table)
{
    if (_LastTable.Bytes.Count != 0 && std::ranges::equal(BytesOf(_LastTable.Bytes), table))
    {
        return _LastTable;
    }

    _LastTable = CopiedTable{CopyBytes(table), XXH3_64bits(table.data(), table.size())};
    return _LastTable;
}

uint64_t MCDrawRecorder::HashOf(const Copied& copied) const
{
    const std::span<const uint8_t> bytes = BytesOf(copied);
    return XXH3_64bits(bytes.data(), bytes.size());
}

std::optional<uint64_t> MCDrawRecorder::StampOf(std::span<const uint8_t> bytes)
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

// The cells --------------------------------------------------------------------------------------------------------------

uint64_t MCDrawRecorder::HashIn(uint64_t hash, const MCRect& box, int32_t column, int32_t row) const
{
    const MCRect cell = _Grid.BoxOf(row, column, column);

    if (MCHolds(box, cell))
    {
        return hash;
    }

    const MCRect part = MCCommonBox(box, cell);

    // Its place in the cell (each side fits a byte).
    constexpr int32_t SideBits = 8;
    static_assert((1 << MCCellGrid::ShiftX) <= (1 << SideBits) && (1 << MCCellGrid::ShiftY) <= (1 << SideBits));
    const int32_t left = _Grid.FirstX() + (column << MCCellGrid::ShiftX);
    const int32_t top = _Grid.FirstY() + (row << MCCellGrid::ShiftY);
    const auto side = [](int32_t from, int32_t place)
    { return static_cast<uint64_t>(static_cast<uint32_t>(from)) << (SideBits * place); };
    return HashOn(hash,
                  side(part.X0 - left, 0) | side(part.Y0 - top, 1) | side(part.X1 - left, 2) | side(part.Y1 - top, 3));
}

template <typename Draw> void MCDrawRecorder::Hold(Draw&& draw, const MCRect& box, uint64_t hash)
{
    const MCRect cells = _Grid.CellsOf(box);

    if (MCIsEmpty(cells))
    {
        return;
    }

    for (int32_t row = cells.Y0; row <= cells.Y1; ++row)
    {
        for (int32_t column = cells.X0; column <= cells.X1; ++column)
        {
            // The box fills the cells it reaches past.
            const bool atEdge = row == cells.Y0 || row == cells.Y1 || column == cells.X0 || column == cells.X1;
            uint64_t& cell = _Now[_Grid.At(column, row)];
            cell = HashOn(cell, atEdge ? HashIn(hash, box, column, row) : hash);
        }
    }

    _Draws.push_back(Held{.Draw = std::forward<Draw>(draw), .Box = box});
    ++Counts.Held;
}

void MCDrawRecorder::AddCell(Held& held, size_t cell, uint64_t hash)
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

template <typename Draw, typename Walk> void MCDrawRecorder::HoldWalked(Draw&& draw, Walk&& walk, uint64_t hash)
{
    Held held{.Draw = std::forward<Draw>(draw), .Box = MCRect{0, 0, -1, -1}, .Cuts = false, .FirstCell = _Cells.size()};
    walk(
        [&](const MCRect& box)
        {
            const MCRect cells = _Grid.CellsOf(box);

            for (int32_t row = cells.Y0; row <= cells.Y1; ++row)
            {
                for (int32_t column = cells.X0; column <= cells.X1; ++column)
                {
                    AddCell(held, _Grid.At(column, row), hash);
                }
            }
        });

    if (held.CellCount != 0)
    {
        _Draws.push_back(std::move(held));
        _Wholes.push_back(_Draws.size() - 1);
        ++Counts.Held;
    }
}

template <typename Draw> void MCDrawRecorder::HoldWhole(Draw&& draw, const MCRect& box, uint64_t hash)
{
    if (!MCIsEmpty(box))
    {
        HoldWalked(std::forward<Draw>(draw), [&box](auto&& reach) { reach(MCWidened(box)); }, hash);
    }
}

// The draws, held -------------------------------------------------------------------------------------------------------

void MCDrawRecorder::Clear(MCWindow& target, const MCRect& rect, uint8_t color)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Clear(on, rect, color); }))
    {
        return;
    }

    const MCRect cells = _Grid.CellsOf(rect);
    const uint64_t hash = DrawKey(DrawKind::Clear, color).Hash();

    for (int32_t row = cells.Y0; row <= cells.Y1; ++row)
    {
        for (int32_t column = cells.X0; column <= cells.X1; ++column)
        {
            const size_t cell = _Grid.At(column, row);

            // A cell it fills is this colour, whatever was drawn there before.
            if (MCHolds(rect, _Grid.BoxOf(row, column, column)))
            {
                _Now[cell] = hash;
                _Filled[cell] = 1;
            }
            else
            {
                _Now[cell] = HashOn(_Now[cell], HashIn(hash, rect, column, row));
            }
        }
    }

    if (!MCIsEmpty(cells))
    {
        _Draws.push_back(Held{.Draw = HeldClear{color}, .Box = rect});
        ++Counts.Held;
    }
}

void MCDrawRecorder::Hash(MCWindow& target, const MCRect& rect, uint8_t color)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Hash(on, rect, color); }))
    {
        return;
    }

    HoldWhole(HeldHash{rect, color}, rect, DrawKey(DrawKind::Hash, color, Placed(rect)).Hash());
}

void MCDrawRecorder::Translate(MCWindow& target, const MCRect& rect, MCColorTable table)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Translate(on, rect, table); }))
    {
        return;
    }

    const CopiedTable copied = CopyTable(table);
    Hold(HeldTranslate{copied.Bytes}, rect, DrawKey(DrawKind::Translate, copied.Hash).Hash());
}

void MCDrawRecorder::Copy(MCWindow& target, const MCCopyCommand& command)
{
    // (Of the window itself: what's held is made first, and the copy as it comes.)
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
         DrawKey(DrawKind::Copy, Placed(box), command.ColorKey, key, HashOf(copied)).Hash());
}

void MCDrawRecorder::AlphaBlit(MCWindow& target, const MCAlphaBlitCommand& command)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.AlphaBlit(on, command); }))
    {
        return;
    }

    HeldSprite sprite{command, CopyBytes(command.Sprite)};
    sprite.Command.Texture = std::nullopt;
    sprite.Command.Sprite = {};
    HoldWhole(sprite, MCReachOf(command),
              DrawKey(DrawKind::Sprite, command.Offset, command.Pitch, PlacedX(command.Left), PlacedY(command.Top),
                      command.Columns, command.Rows, command.Mirror, command.FullSize, HashOf(sprite.Pixels))
                  .Hash());
}

void MCDrawRecorder::ShapeBlit(MCWindow& target, const MCShapeBlitCommand& command)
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
                      blit.Offset, blit.Pitch, PlacedX(blit.Left), PlacedY(blit.Top), blit.Columns, blit.Rows,
                      blit.Mirror, blit.FullSize)
                  .Hash());
}

void MCDrawRecorder::Write(MCWindow& target, int32_t x, int32_t y, std::span<const uint8_t> pixels)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Write(on, x, y, pixels); }))
    {
        return;
    }

    if (!pixels.empty())
    {
        const MCRect box{x, y, x + static_cast<int32_t>(pixels.size()) - 1, y};
        const Copied copied = CopyBytes(pixels);
        Hold(HeldRow{copied}, box, DrawKey(DrawKind::Row, Placed(box), HashOf(copied)).Hash());
    }
}

void MCDrawRecorder::Pixel(MCWindow& target, int32_t x, int32_t y, uint8_t color)
{
    // A row of one: like it, a pixel leaves its op as it is.
    Write(target, x, y, std::span<const uint8_t>(&color, 1));
}

void MCDrawRecorder::Shape(MCWindow& target, const MCShapeCommand& command)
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
         DrawKey(DrawKind::Shape, *stamp, command.ShapeNum, PlacedX(command.Left),
                 PlacedY(command.Top - command.SkipRows), command.Op, tableHash)
             .Hash());
}

void MCDrawRecorder::FastShape(MCWindow& target, const MCFastShapeCommand& command)
{
    DrawNow(target, "a fast shape", [&](MCRenderer& renderer) { renderer.FastShape(target, command); });
}

void MCDrawRecorder::Tile(MCWindow& target, const MCTileCommand& command)
{
    DrawNow(target, "a tile", [&](MCRenderer& renderer) { renderer.Tile(target, command); });
}

void MCDrawRecorder::Polygon(MCWindow& target, const MCPolygonCommand& command)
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
    // (Its dither goes by the window's pixels, so a picture that moved is another's: its place is the window's, and so is
    // the point the cells move with.)
    HoldWhole(held, MCReachOf(command),
              DrawKey(DrawKind::Polygon, _Grid.OriginX, _Grid.OriginY, command.Kind, command.OriginX, command.OriginY,
                      command.XMax, command.YMax, command.DitherAmount, command.MapFlags, vertices, tableHash)
                  .Hash());
}

void MCDrawRecorder::MapQuad(MCWindow& target, const MCMapQuadCommand& command)
{
    DrawNow(target, "a texture's quadrilateral", [&](MCRenderer& renderer) { renderer.MapQuad(target, command); });
}

void MCDrawRecorder::Line(MCWindow& target, const MCLineCommand& command)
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
        DrawKey(DrawKind::Line, PlacedX(command.X), PlacedY(command.Y), command.Count, command.MajorX, command.MajorY,
                command.MinorX, command.MinorY, command.Slope, command.Fraction, command.Color, tableHash)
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

void MCDrawRecorder::Ellipse(MCWindow& target, const MCEllipseCommand& command)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.Ellipse(on, command); }))
    {
        return;
    }

    HoldWalked(
        command, [&command](auto&& reach)
        { MCEllipseRuns(command, [&reach](int32_t y, int32_t x0, int32_t x1) { reach(MCRect{x0, y, x1, y}); }); },
        DrawKey(DrawKind::Ellipse, PlacedX(command.CenterX), PlacedY(command.CenterY), command.Width, command.Height,
                Placed(command.Clip), command.Fill, command.Color, command.Alpha)
            .Hash());
}

void MCDrawRecorder::StatusBar(MCWindow& target, const MCStatusBarCommand& command)
{
    if (!Takes(target, [&](MCRenderer& by, MCWindow& on) { by.StatusBar(on, command); }))
    {
        return;
    }

    HoldWhole(command, command.Box,
              DrawKey(DrawKind::StatusBar, Placed(command.Box), PlacedY(command.FrameTop), PlacedY(command.FrameBottom),
                      command.BarLength, command.AlphaColor)
                  .Hash());
}

void MCDrawRecorder::Glyph(MCWindow& target, const MCGlyphCommand& command)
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
         DrawKey(DrawKind::Glyph, *stamp, command.Character, PlacedX(command.X - command.SourceX),
                 PlacedY(command.Y - command.SourceY), tableHash)
             .Hash());
}

// The draws, made ---------------------------------------------------------------------------------------------------------

void MCDrawRecorder::Make(MCWindow& target, const HeldClear& draw, const MCRect& /*box*/, const MCRect& cut) const
{
    Cpu().Clear(target, cut, draw.Color);
}

void MCDrawRecorder::Make(MCWindow& target, const HeldHash& draw, const MCRect& /*box*/, const MCRect& /*cut*/) const
{
    Cpu().Hash(target, draw.Rect, draw.Color);
}

void MCDrawRecorder::Make(MCWindow& target, const HeldTranslate& draw, const MCRect& /*box*/, const MCRect& cut) const
{
    Cpu().Translate(target, cut, BytesOf(draw.Table).first<256>());
}

void MCDrawRecorder::Make(MCWindow& target, const HeldCopy& draw, const MCRect& box, const MCRect& cut)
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

void MCDrawRecorder::Make(MCWindow& target, const HeldRow& draw, const MCRect& box, const MCRect& cut) const
{
    Cpu().Write(
        target, cut.X0, cut.Y0,
        BytesOf(draw.Pixels).subspan(static_cast<size_t>(cut.X0 - box.X0), static_cast<size_t>(cut.X1 - cut.X0 + 1)));
}

void MCDrawRecorder::Make(MCWindow& target, const HeldShape& draw, const MCRect& /*box*/, const MCRect& cut) const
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

void MCDrawRecorder::Make(MCWindow& target, const HeldGlyph& draw, const MCRect& /*box*/, const MCRect& cut) const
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

void MCDrawRecorder::Make(MCWindow& target, const HeldLine& draw, const MCRect& /*box*/, const MCRect& cut) const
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

void MCDrawRecorder::Make(MCWindow& target, const HeldPolygon& draw, const MCRect& /*box*/, const MCRect& /*cut*/) const
{
    MCPolygonCommand command = draw.Command;
    command.Table = TableOf(draw.Table);
    command.Vertices = std::span<const MCScreenVertex>(_Vertices).subspan(draw.FirstVertex, draw.VertexCount);
    Cpu().Polygon(target, command);
}

void MCDrawRecorder::Make(MCWindow& target, const HeldSprite& draw, const MCRect& /*box*/, const MCRect& /*cut*/) const
{
    MCAlphaBlitCommand command = draw.Command;
    command.Sprite = BytesOf(draw.Pixels);
    Cpu().AlphaBlit(target, command);
}

void MCDrawRecorder::Make(MCWindow& target, const HeldShapeBlit& draw, const MCRect& /*box*/,
                          const MCRect& /*cut*/) const
{
    MCShapeBlitCommand command = draw.Command;
    command.Table = TableOf(draw.Table);
    Cpu().ShapeBlit(target, command);
}

void MCDrawRecorder::Make(MCWindow& target, const MCEllipseCommand& draw, const MCRect& /*box*/,
                          const MCRect& /*cut*/) const
{
    Cpu().Ellipse(target, draw);
}

void MCDrawRecorder::Make(MCWindow& target, const MCStatusBarCommand& draw, const MCRect& /*box*/,
                          const MCRect& /*cut*/) const
{
    Cpu().StatusBar(target, draw);
}
