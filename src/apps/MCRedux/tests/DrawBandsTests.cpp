#include "stdafx.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "MCTestShapes.h"
#include "TestGame.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
#include "camera/MCViewWindow.h"
#include "lib/MCFile.h"
#include "lib/MCWorkers.h"
#include "platform/MCDrawBands.h"
#include "platform/MCSoftwareRenderer.h"
#include "vfx/MCVfxClip.h"
#include "vfx/MCVfxFunctions.h"

#include <random>

// Port-only (SPEC-draw-threads.md, the software renderer's half): the world's draws recorded and drawn in bands of rows
// on the game's helpers are the pixels one thread draws, byte for byte.

namespace
{
    using MCKind = MCDrawBands::MCKind;

    /// <summary>A picture of <paramref name="width"/> x <paramref name="height"/> pixels, each its own colour.</summary>
    std::shared_ptr<MCWindow> Picture(int32_t width, int32_t height, uint32_t seed)
    {
        auto window = std::make_shared<MCWindow>();
        window->Pixels = std::make_shared<uint8_t[]>(static_cast<size_t>(width) * static_cast<size_t>(height));
        window->XMax = width - 1;
        window->YMax = height - 1;
        std::mt19937 dice(seed);
        std::ranges::generate(window->Bytes(), [&dice] { return static_cast<uint8_t>(dice()); });
        return window;
    }

    /// <summary>AlphaTable filled with a blend whose every result differs, and put back as it was at the end.</summary>
    class MCAlphaTableForTest
    {
    public:
        MCAlphaTableForTest() : _Was(AlphaTable)
        {
            constexpr uint32_t ColorFactor = 7;
            constexpr uint32_t ScreenFactor = 13;

            for (size_t i = 0; i < AlphaTable.size(); ++i)
            {
                AlphaTable[i] = static_cast<uint8_t>((i >> 8) * ColorFactor + (i & 0xff) * ScreenFactor);
            }
        }

        ~MCAlphaTableForTest() { AlphaTable = _Was; }

        MCAlphaTableForTest(const MCAlphaTableForTest&) = delete;
        MCAlphaTableForTest& operator=(const MCAlphaTableForTest&) = delete;

    private:
        std::array<uint8_t, AlphaColorCount * 256> _Was;
    };

    /// <summary>One run-length row of <paramref name="width"/> pixels: runs of literals and of one colour.</summary>
    void EncodeRow(std::vector<uint8_t>& rows, int32_t width, std::mt19937& dice)
    {
        constexpr int32_t LongestRun = 9;
        int32_t x = 0;

        while (x < width)
        {
            const int32_t count = std::min(width - x, static_cast<int32_t>(dice() % LongestRun) + 1);

            switch (dice() % 3)
            {
                case 0:
                {
                    // Skipped pixels.
                    rows.push_back(1);
                    rows.push_back(static_cast<uint8_t>(count));
                    break;
                }
                case 1:
                {
                    rows.push_back(static_cast<uint8_t>(count << 1 | 1));

                    for (int32_t i = 0; i < count; ++i)
                    {
                        rows.push_back(static_cast<uint8_t>(dice()));
                    }

                    break;
                }
                default:
                {
                    rows.push_back(static_cast<uint8_t>(count << 1));
                    rows.push_back(static_cast<uint8_t>(dice()));
                    break;
                }
            }

            x += count;
        }

        rows.push_back(0);
    }

    /// <summary>A shape table of one frame and the frame's size.</summary>
    struct MCTestTable
    {
        std::vector<uint8_t> Bytes;
        int32_t Width = 0;
        int32_t Rows = 0;
    };

    /// <summary>A shape table of one frame, <paramref name="width"/> x <paramref name="height"/>, its rows random.</summary>
    MCTestTable ShapeTable(int32_t width, int32_t height, std::mt19937& dice)
    {
        std::vector<uint8_t> rows;

        for (int32_t row = 0; row < height; ++row)
        {
            EncodeRow(rows, width, dice);
        }

        const MCTestShapes::TableFrame frame{0, 0, width, height, rows};
        return MCTestTable{MCTestShapes::FramesTable(std::span(&frame, 1)), width, height};
    }

    /// <summary>
    /// A fast-shape table (vfx/MCFastShape.cpp's format) of one shape, hot spot (0, 0), rows of
    /// <paramref name="width"/> + 1 pixels in random literals, runs and gaps (runs of colour 255); translucent (its first
    /// row starts with the word 1) when <paramref name="translucent"/>.
    /// </summary>
    MCTestTable FastShapeTable(int32_t width, int32_t height, bool translucent, std::mt19937& dice)
    {
        constexpr size_t ShapeAt = 12;
        constexpr size_t RowTableAt = ShapeAt + 0xc;
        constexpr size_t RowsAt = ShapeAt + 8;
        constexpr size_t WidthAt = ShapeAt + 10;
        constexpr size_t ShapeOffsetAt = 8;
        constexpr uint32_t Literal = 0x80;
        constexpr uint8_t Gap = 0xff;
        constexpr int32_t LongestRun = 9;
        std::vector<uint8_t> table(RowTableAt + static_cast<size_t>(height) * 2);
        const auto put16 = [&table](size_t at, size_t value)
        {
            table[at] = static_cast<uint8_t>(value & 0xff);
            table[at + 1] = static_cast<uint8_t>(value >> 8);
        };

        std::ranges::copy(std::string_view("DNAH"), table.begin());
        put16(ShapeOffsetAt, ShapeAt);
        put16(RowsAt, static_cast<size_t>(height));
        put16(WidthAt, static_cast<size_t>(width));

        for (int32_t row = 0; row < height; ++row)
        {
            put16(RowTableAt + static_cast<size_t>(row) * 2, table.size() - ShapeAt);
            const size_t rowAt = table.size();
            int32_t x = 0;

            // The word 1 (a run of one pixel of colour 0) marks a translucent shape.
            if (row == 0 && translucent)
            {
                table.push_back(1);
                table.push_back(0);
                x = 1;
            }

            while (x <= width)
            {
                const int32_t count = std::min(width + 1 - x, static_cast<int32_t>(dice() % LongestRun) + 1);

                if (dice() % 2 == 0)
                {
                    table.push_back(static_cast<uint8_t>(Literal + static_cast<uint32_t>(count)));

                    for (int32_t i = 0; i < count; ++i)
                    {
                        table.push_back(static_cast<uint8_t>(dice()));
                    }
                }
                else
                {
                    table.push_back(static_cast<uint8_t>(count));
                    table.push_back(dice() % 3 == 0 ? Gap : static_cast<uint8_t>(dice()));
                }

                x += count;
            }

            if (row == 0 && !translucent && table[rowAt] == 1 && table[rowAt + 1] == 0)
            {
                table[rowAt + 1] = 1;
            }
        }

        return MCTestTable{std::move(table), width + 1, height};
    }

    /// <summary>Shape tables registered as the game's are while a test uses them, unregistered at its end.</summary>
    class MCRegisteredForTest
    {
    public:
        explicit MCRegisteredForTest(std::span<const MCTestTable> tables) : _Tables(tables)
        {
            for (const MCTestTable& table : _Tables)
            {
                MCRenderer::RegisterData(table.Bytes, MCDataKind::Shapes);
            }
        }

        ~MCRegisteredForTest()
        {
            for (const MCTestTable& table : _Tables)
            {
                MCRenderer::UnregisterData(table.Bytes);
            }
        }

        MCRegisteredForTest(const MCRegisteredForTest&) = delete;
        MCRegisteredForTest& operator=(const MCRegisteredForTest&) = delete;

    private:
        std::span<const MCTestTable> _Tables;
    };

    /// <summary>The draws a test makes: each as one thread makes it, on the renderer given (or through a front end).</summary>
    using MCDraws = std::vector<std::function<void(MCRenderer&, const std::shared_ptr<MCWindow>&)>>;

    /// <summary>A number from 0 to <paramref name="below"/> - 1.</summary>
    int32_t At(std::mt19937& dice, int32_t below)
    {
        return static_cast<int32_t>(dice() % static_cast<uint32_t>(below));
    }

    /// <summary>A colour table whose every entry maps to another colour.</summary>
    const std::array<uint8_t, 256>& Reversed()
    {
        static const std::array<uint8_t, 256> table = []
        {
            std::array<uint8_t, 256> reversed{};

            for (size_t i = 0; i < reversed.size(); ++i)
            {
                reversed[i] = static_cast<uint8_t>(255 - i);
            }

            return reversed;
        }();

        return table;
    }

    /// <summary>
    /// A blend of a picture <paramref name="pitch"/> x <paramref name="pictureRows"/> at random over a target of
    /// <paramref name="width"/> x <paramref name="height"/>, cut as the front end cuts it: full or half size, mirrored or
    /// not, rows stepped over at the top and columns at the left (a mirrored one's reads starting before its row), half
    /// size with an odd row count at times.
    /// </summary>
    MCAlphaBlitCommand RandomBlit(int32_t pitch, int32_t pictureRows, int32_t width, int32_t height, std::mt19937& dice)
    {
        MCAlphaBlitCommand command{};
        command.Pitch = pitch;
        command.FullSize = At(dice, 2) == 0;
        command.Mirror = At(dice, 2) == 0;
        const int32_t step = command.FullSize ? 1 : 2;
        const int32_t skipped = At(dice, std::max(pictureRows / step / 2, 1));
        const int32_t cut = At(dice, std::max(pitch / step / 2, 1)) * step;
        command.Columns = std::min(pitch - cut, width * step);
        command.Rows = (pictureRows / step - skipped) * step;

        if (!command.FullSize && command.Rows > 1 && At(dice, 2) == 0)
        {
            --command.Rows;
        }

        command.Top = At(dice, height);
        command.Rows = std::min(command.Rows, (height - command.Top) * step);
        command.Left = At(dice, width - command.Columns / step + 1);
        command.Offset = static_cast<intptr_t>(skipped) * step * pitch + (command.Mirror ? -cut : cut);
        return command;
    }

    /// <summary>
    /// <paramref name="count"/> draws of every kind that splits by rows (and some that don't), placed at random over a
    /// target of <paramref name="width"/> x <paramref name="height"/>, reading <paramref name="tables"/> (registered),
    /// <paramref name="unregistered"/>, <paramref name="fastShapes"/> and <paramref name="sprite"/>.
    /// </summary>
    MCDraws RandomDraws(int32_t width, int32_t height, int32_t count, std::span<const MCTestTable> tables,
                        const MCTestTable& unregistered, std::span<const MCTestTable> fastShapes,
                        std::span<const uint8_t> sprite, int32_t spriteSize, std::mt19937& dice)
    {
        MCDraws draws;
        constexpr int32_t Kinds = 10;
        constexpr std::array Ops{MCShapeOp::Draw,      MCShapeOp::Alpha, MCShapeOp::Xlat,
                                 MCShapeOp::XlatAlpha, MCShapeOp::Fill,  MCShapeOp::XlatFill};

        for (int32_t i = 0; i < count; ++i)
        {
            switch (At(dice, Kinds))
            {
                case 0:
                case 1:
                case 2:
                {
                    // A run-length shape cut by the pane as the front end cuts it: rows skipped above, columns lo..hi;
                    // now and then from a table that isn't registered.
                    const bool registered = At(dice, 8) != 0;
                    const MCTestTable& table =
                        registered ? tables[static_cast<size_t>(At(dice, static_cast<int32_t>(tables.size())))]
                                   : unregistered;
                    const int32_t shapeRows = table.Rows;
                    MCShapeCommand command{};
                    command.ShapeTable = table.Bytes;
                    command.ShapeNum = 0;
                    command.SkipRows = At(dice, std::max(shapeRows / 3, 1));
                    command.Top = At(dice, height);
                    command.Rows = std::min(shapeRows - command.SkipRows, height - command.Top);
                    command.Left = At(dice, width) - width / 4;
                    command.Lo = std::max(0, command.Left + At(dice, 4));
                    command.Hi = std::min(width - 1, command.Lo + At(dice, width));
                    command.Op = Ops[static_cast<size_t>(At(dice, static_cast<int32_t>(Ops.size())))];

                    if (command.Op == MCShapeOp::Xlat || command.Op == MCShapeOp::XlatAlpha ||
                        command.Op == MCShapeOp::XlatFill)
                    {
                        command.Table = Reversed();
                    }

                    draws.push_back([command](MCRenderer& renderer, const std::shared_ptr<MCWindow>& target)
                                    { renderer.Shape(*target, command); });
                    break;
                }
                case 3:
                case 4:
                {
                    MCAlphaBlitCommand command = RandomBlit(spriteSize, spriteSize, width, height, dice);
                    command.Sprite = sprite;
                    draws.push_back([command](MCRenderer& renderer, const std::shared_ptr<MCWindow>& target)
                                    { renderer.AlphaBlit(*target, command); });
                    break;
                }
                case 5:
                {
                    const MCRect rect{At(dice, width), At(dice, height), 0, 0};
                    const MCRect filled{rect.X0, rect.Y0, rect.X0 + At(dice, width - rect.X0),
                                        rect.Y0 + At(dice, height - rect.Y0)};
                    const auto color = static_cast<uint8_t>(dice());
                    draws.push_back([filled, color](MCRenderer& renderer, const std::shared_ptr<MCWindow>& target)
                                    { renderer.Clear(*target, filled, color); });
                    break;
                }
                case 6:
                {
                    const int32_t x = At(dice, width);
                    const int32_t y = At(dice, height);
                    const auto color = static_cast<uint8_t>(dice());
                    std::vector<uint8_t> row(static_cast<size_t>(At(dice, width - x) + 1));
                    std::ranges::generate(row, [&dice] { return static_cast<uint8_t>(dice()); });
                    draws.push_back(
                        [x, y, color, row](MCRenderer& renderer, const std::shared_ptr<MCWindow>& target)
                        {
                            renderer.Write(*target, x, y, row);
                            renderer.Pixel(*target, x, y, color);
                        });
                    break;
                }
                case 7:
                {
                    // A shape transform: the shape filled into a picture of its bounds, then blended, cut as a sprite.
                    const MCTestTable& table =
                        tables[static_cast<size_t>(At(dice, static_cast<int32_t>(tables.size())))];
                    MCShapeBlitCommand command{};
                    command.ShapeTable = table.Bytes;
                    command.ShapeNum = 0;
                    command.Width = table.Width;
                    command.Height = table.Rows;

                    if (At(dice, 2) == 0)
                    {
                        command.Table = Reversed();
                    }

                    command.Blit = RandomBlit(table.Width, table.Rows, width, height, dice);
                    draws.push_back([command](MCRenderer& renderer, const std::shared_ptr<MCWindow>& target)
                                    { renderer.ShapeBlit(*target, command); });
                    break;
                }
                case 8:
                {
                    // A fast shape through its front end, cut by the picture at the left and top (none is wider than
                    // half the picture: a packet crossing both edges runs on, which soft-kept-ground fixes).
                    const MCTestTable& fast =
                        fastShapes[static_cast<size_t>(At(dice, static_cast<int32_t>(fastShapes.size())))];
                    const int32_t x = At(dice, width + fast.Width / 2) - fast.Width / 2;
                    const int32_t y = At(dice, height + fast.Rows / 2) - fast.Rows / 2;
                    const bool translated = At(dice, 2) == 0;
                    draws.push_back(
                        [&fast, x, y, translated](MCRenderer&, const std::shared_ptr<MCWindow>& target)
                        {
                            const std::optional<MCColorTable> table =
                                translated ? std::optional<MCColorTable>(Reversed()) : std::nullopt;
                            FastShapeDraw(MCPane::Over(target), fast.Bytes, 0, x, y, table);
                        });
                    break;
                }
                default:
                {
                    // One that doesn't split: a translate over a rectangle, drawn as it comes.
                    const MCRect rect{At(dice, width / 2), At(dice, height / 2), width / 2 + At(dice, width / 2),
                                      height / 2 + At(dice, height / 2)};
                    draws.push_back([rect](MCRenderer& renderer, const std::shared_ptr<MCWindow>& target)
                                    { renderer.Translate(*target, rect, Reversed()); });
                    break;
                }
            }
        }

        return draws;
    }

    /// <summary>The bands every recorder takes for a test, as the helpers suit again at its end.</summary>
    class MCBandsForTest
    {
    public:
        explicit MCBandsForTest(size_t bands) { MCDrawBands::SetBands(bands); }
        ~MCBandsForTest() { MCDrawBands::SetBands(0); }
        MCBandsForTest(const MCBandsForTest&) = delete;
        MCBandsForTest& operator=(const MCBandsForTest&) = delete;
    };

    size_t Index(MCKind kind)
    {
        return static_cast<size_t>(kind);
    }
}

/// <summary>A run takes a few bands a thread, each at least sixteen rows, at least one.</summary>
TEST_CASE("draw bands: a run takes a few bands a thread, each of sixteen rows or more")
{
    CHECK_EQ(MCDrawBands::BandsFor(1080, 4), size_t{16});
    CHECK_EQ(MCDrawBands::BandsFor(900, 2), size_t{8});
    CHECK_EQ(MCDrawBands::BandsFor(97, 2), size_t{6});
    CHECK_EQ(MCDrawBands::BandsFor(10, 4), size_t{1});
}

/// <summary>
/// Run-length shapes of every op, sprites and shape transforms full and half size, mirrored and cut at the left and top,
/// fills and rows, at random over a picture, drawn in bands of every count from one to a row each: the pixels one
/// thread draws, byte for byte. Fast shapes, pixels, shapes from tables that aren't registered and a draw that doesn't
/// split (a translate) are drawn as they come, after the recorded ones before them.
/// </summary>
TEST_CASE("draw bands: shapes, sprites, fills and rows drawn in bands are the one thread's pixels")
{
    const MCAlphaTableForTest alpha;
    std::mt19937 dice(0x5eed);
    constexpr int32_t Width = 61;
    constexpr int32_t Height = 97;
    constexpr int32_t SpriteSize = 24;
    constexpr int32_t DrawCount = 300;
    std::vector<MCTestTable> tables;

    for (const auto& [width, height] : std::array<std::pair<int32_t, int32_t>, 3>{{{13, 40}, {50, 9}, {70, 120}}})
    {
        tables.push_back(ShapeTable(width, height, dice));
    }

    const MCRegisteredForTest registered(tables);
    const MCTestTable unregistered = ShapeTable(30, 30, dice);
    const std::array fastShapes{FastShapeTable(20, 33, false, dice), FastShapeTable(8, 12, true, dice)};
    std::vector<uint8_t> sprite(static_cast<size_t>(SpriteSize) * SpriteSize);
    std::ranges::generate(sprite, [&dice] { return static_cast<uint8_t>(dice()); });
    const MCDraws draws =
        RandomDraws(Width, Height, DrawCount, tables, unregistered, fastShapes, sprite, SpriteSize, dice);
    const std::shared_ptr<MCWindow> once = Picture(Width, Height, 1);

    for (const auto& draw : draws)
    {
        draw(MCSoftwareRenderer::Instance(), once);
    }

    for (const size_t bands : {size_t{1}, size_t{2}, size_t{3}, size_t{7}, size_t{16}, size_t{Height}})
    {
        const MCBandsForTest exactly(bands);
        MCDrawBands::ResetCounts();
        const std::shared_ptr<MCWindow> banded = Picture(Width, Height, 1);

        {
            const MCDrawBands recording(banded);

            for (const auto& draw : draws)
            {
                draw(MCRenderer::For(*banded), banded);
            }
        }

        const MCDrawBands::MCCounts& counts = MCDrawBands::Counts();
        CHECK(counts.Recorders == 1);

        for (const MCKind kind : {MCKind::Shape, MCKind::AlphaBlit, MCKind::ShapeBlit, MCKind::Write, MCKind::Clear})
        {
            CHECK(counts.Recorded[Index(kind)] > 0);
        }

        for (const MCKind kind : {MCKind::Shape, MCKind::FastShape, MCKind::Pixel, MCKind::Translate})
        {
            CHECK(counts.Drawn[Index(kind)] > 0);
        }

        CHECK(counts.Runs > 1);
        CHECK(counts.Failed == 0);
        CHECK(counts.Bands == counts.Runs * bands);

        if (!std::ranges::equal(banded->Bytes(), once->Bytes()))
        {
            FAIL_CHECK(std::format("{} bands drew other pixels than one thread", bands));
        }
    }
}

/// <summary>
/// A draw into another picture that reads the recorded one (a copy of it) sees what was recorded before it drawn: the
/// recorded draws are drawn first.
/// </summary>
TEST_CASE("draw bands: a copy out of the picture recorded sees the draws recorded before it")
{
    constexpr int32_t Width = 40;
    constexpr int32_t Height = 64;
    constexpr size_t Bands = 4;
    constexpr uint8_t Filled = 0x42;
    const MCBandsForTest exactly(Bands);
    const std::shared_ptr<MCWindow> world = Picture(Width, Height, 2);
    const std::shared_ptr<MCWindow> other = Picture(Width, Height, 3);
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(world);
        MCRenderer::For(*world).Clear(*world, MCRect{0, 0, Width - 1, Height - 1}, Filled);
        CHECK(MCDrawBands::Counts().Runs == 0);
        const MCCopyCommand copy{*world, MCRect{0, 0, Width - 1, Height - 1}, 0, 0, false, 0, true, true};
        MCRenderer::For(*other).Copy(*other, copy);
        CHECK(MCDrawBands::Counts().Reads == 1);
        CHECK(MCDrawBands::Counts().Runs == 1);
    }

    CHECK(std::ranges::all_of(other->Bytes(), [](uint8_t pixel) { return pixel == Filled; }));
}

/// <summary>
/// What a recorded draw reads is as it was when it was recorded: a colour table changed after is copied, data changed in
/// place (the alpha table remade) and a direct read of the picture's pixels (VfxPixelWrite's) draw what was recorded
/// first.
/// </summary>
TEST_CASE("draw bands: a recorded draw reads its tables as they were, and changes and reads draw it first")
{
    std::mt19937 dice(0x7ab1e);
    constexpr int32_t Width = 32;
    constexpr int32_t Height = 48;
    constexpr size_t Bands = 3;
    constexpr uint8_t Filled = 0x24;
    constexpr uint8_t Cleared = 0x25;
    const MCBandsForTest exactly(Bands);
    const std::array tables{ShapeTable(Width, Height, dice)};
    const MCRegisteredForTest registered(tables);
    std::array<uint8_t, 256> table = Reversed();
    MCShapeCommand command{};
    command.ShapeTable = tables[0].Bytes;
    command.Rows = Height;
    command.Hi = Width - 1;
    command.Op = MCShapeOp::Xlat;
    command.Table = table;

    const std::shared_ptr<MCWindow> once = Picture(Width, Height, 4);
    MCSoftwareRenderer::Instance().Shape(*once, command);
    const std::shared_ptr<MCWindow> banded = Picture(Width, Height, 4);
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(banded);
        MCRenderer::For(*banded).Shape(*banded, command);
        // The table the shape was recorded with changes: the recorded draw reads its copy.
        std::ranges::fill(table, uint8_t{0});
        CHECK(MCDrawBands::Counts().Recorded[Index(MCKind::Shape)] == 1);
        CHECK(MCDrawBands::Counts().Runs == 0);
    }

    CHECK(std::ranges::equal(banded->Bytes(), once->Bytes()));

    const std::shared_ptr<MCWindow> world = Picture(Width, Height, 5);
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(world);
        MCRenderer::For(*world).Clear(*world, MCRect{0, 0, Width - 1, Height - 1}, Filled);
        MCDrawBands::BeforeChange();
        CHECK(MCDrawBands::Counts().Runs == 1);
        CHECK(MCDrawBands::Counts().Changed == 1);
        CHECK(world->Bytes()[0] == Filled);

        MCRenderer::For(*world).Clear(*world, MCRect{0, 0, Width - 1, Height - 1}, Cleared);
        CHECK(VfxPixelWrite(MCPane::Over(world), 0, 0, Filled) == Cleared);
        CHECK(MCDrawBands::Counts().Reads == 1);
        CHECK(MCDrawBands::Counts().Runs == 2);
    }

    CHECK(world->Bytes()[0] == Filled);
    CHECK(world->Bytes()[1] == Cleared);
}

/// <summary>
/// A shape's colours remapped in place (VfxShapeRemapColors, through the lookaside table) after a draw of it was
/// recorded: the draw shows the colours it was recorded with, drawn before the remap.
/// </summary>
TEST_CASE("draw bands: a shape remapped in place after its draw was recorded is drawn as it was")
{
    std::mt19937 dice(0x4e3a9);
    constexpr int32_t Width = 24;
    constexpr int32_t Height = 30;
    constexpr size_t Bands = 2;
    const MCBandsForTest exactly(Bands);
    std::array tables{ShapeTable(Width, Height, dice)};
    const MCRegisteredForTest registered(tables);
    const std::array<uint8_t, 256> lookaside = VfxShapeLookasideTable;
    VfxShapeLookaside(Reversed());
    MCShapeCommand command{};
    command.ShapeTable = tables[0].Bytes;
    command.Rows = Height;
    command.Hi = Width - 1;
    command.Op = MCShapeOp::Draw;

    const std::shared_ptr<MCWindow> once = Picture(Width, Height, 7);
    MCSoftwareRenderer::Instance().Shape(*once, command);
    const std::shared_ptr<MCWindow> banded = Picture(Width, Height, 7);
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(banded);
        MCRenderer::For(*banded).Shape(*banded, command);
        VfxShapeRemapColors(tables[0].Bytes, 0);
        CHECK(MCDrawBands::Counts().Runs == 1);
    }

    CHECK(std::ranges::equal(banded->Bytes(), once->Bytes()));
    // The remap changed the shape: drawn now, it's another picture.
    const std::shared_ptr<MCWindow> remapped = Picture(Width, Height, 7);
    MCSoftwareRenderer::Instance().Shape(*remapped, command);
    CHECK(!std::ranges::equal(remapped->Bytes(), once->Bytes()));
    VfxShapeLookaside(lookaside);
}

/// <summary>
/// A shape encoded (VfxShapeScan) over a registered one a recorded draw reads: the draw is drawn first, as recorded.
/// </summary>
TEST_CASE("draw bands: a shape encoded over one a recorded draw reads is drawn as it was")
{
    std::mt19937 dice(0x5ca7);
    constexpr int32_t Width = 24;
    constexpr int32_t Height = 30;
    constexpr int32_t SourceSize = 8;
    constexpr uint8_t Transparent = 0xff;
    constexpr size_t Bands = 2;
    const MCBandsForTest exactly(Bands);
    std::array tables{ShapeTable(Width, Height, dice)};
    const MCRegisteredForTest registered(tables);
    const std::vector<uint8_t> wasTable = tables[0].Bytes;
    MCShapeCommand command{};
    command.ShapeTable = tables[0].Bytes;
    command.Rows = Height;
    command.Hi = Width - 1;
    command.Op = MCShapeOp::Draw;

    const std::shared_ptr<MCWindow> once = Picture(Width, Height, 11);
    MCSoftwareRenderer::Instance().Shape(*once, command);
    const std::shared_ptr<MCWindow> banded = Picture(Width, Height, 11);
    const std::shared_ptr<MCWindow> source = Picture(SourceSize, SourceSize, 12);
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(banded);
        MCRenderer::For(*banded).Shape(*banded, command);
        VfxShapeScan(MCPane::Over(source), Transparent, 0, 0, tables[0].Bytes);
        CHECK(MCDrawBands::Counts().Runs == 1);
    }

    CHECK(tables[0].Bytes != wasTable);
    CHECK(std::ranges::equal(banded->Bytes(), once->Bytes()));
}

/// <summary>
/// A window faded (VfxWindowFade) with a fill recorded on it: the fade sees the fill's colour, not the one under it.
/// Isolated: the fade keeps its steps' remainders between fades, and the test changes the DAC palette.
/// </summary>
TEST_CASE_ISOLATED("draw bands: a window faded with a fill recorded on it fades the fill's colour")
{
    constexpr int32_t Width = 16;
    constexpr int32_t Height = 32;
    constexpr uint8_t Under = 0x10;
    constexpr uint8_t Filled = 0x20;
    constexpr MCVfxRgb Faded{63, 0, 0};
    constexpr int32_t Intervals = 1;
    const MCBandsForTest exactly(2);
    const std::shared_ptr<MCWindow> world = Picture(Width, Height, 13);
    std::ranges::fill(world->Bytes(), Under);
    VfxDacPalette = {};
    std::array<MCVfxRgb, 256> palette{};
    palette[Under] = Faded;
    palette[Filled] = Faded;
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(world);
        MCRenderer::For(*world).Clear(*world, MCRect{0, 0, Width - 1, Height - 1}, Filled);
        VfxWindowFade(*world, palette, Intervals);
        CHECK(MCDrawBands::Counts().Reads == 1);
        CHECK(MCDrawBands::Counts().Runs == 1);
    }

    CHECK(VfxDacPalette[Filled].R == Faded.R);
    CHECK(VfxDacPalette[Under].R == 0);
}

/// <summary>
/// The alpha table remade (InitAlphaLookup, another palette) after a translucent shape's draw was recorded: the draw
/// reads the table it was recorded with. Isolated: it remakes the game's alpha table.
/// </summary>
TEST_CASE_ISOLATED("draw bands: the alpha table remade after a translucent draw was recorded is read as it was")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Width = 24;
    constexpr int32_t Height = 30;
    constexpr size_t PaletteAt = 4;
    constexpr size_t PaletteBytes = 768;
    constexpr size_t Shift = 37;
    constexpr size_t Bands = 3;
    MCTestGame::OpenFastFiles();
    MCFile paletteFile;
    REQUIRE_EQ(paletteFile.Open("data\\palette\\HB.PAL"), 0);
    std::vector<uint8_t> bytes(paletteFile.GetLength());
    paletteFile.Read(bytes);
    REQUIRE(bytes.size() >= PaletteAt + PaletteBytes);
    std::array<MCVfxRgb, 256> palette{};
    std::memcpy(palette.data(), bytes.data() + PaletteAt, PaletteBytes);
    InitAlphaLookup(palette);

    // A shape whose rows are each one run of a translucent colour.
    std::vector<uint8_t> translucent;

    for (size_t color = 1; color < 256; ++color)
    {
        if (SpecialColor[color] != 0)
        {
            translucent.push_back(static_cast<uint8_t>(color));
        }
    }

    REQUIRE(!translucent.empty());
    std::vector<uint8_t> rows;

    for (int32_t row = 0; row < Height; ++row)
    {
        rows.push_back(static_cast<uint8_t>(Width << 1));
        rows.push_back(translucent[static_cast<size_t>(row) % translucent.size()]);
        rows.push_back(0);
    }

    const MCTestShapes::TableFrame frame{0, 0, Width, Height, rows};
    const std::array tables{MCTestTable{MCTestShapes::FramesTable(std::span(&frame, 1)), Width, Height}};
    const MCRegisteredForTest registered(tables);
    MCShapeCommand command{};
    command.ShapeTable = tables[0].Bytes;
    command.Rows = Height;
    command.Hi = Width - 1;
    command.Op = MCShapeOp::Alpha;

    const MCBandsForTest exactly(Bands);
    const std::shared_ptr<MCWindow> once = Picture(Width, Height, 14);
    MCSoftwareRenderer::Instance().Shape(*once, command);
    const std::shared_ptr<MCWindow> banded = Picture(Width, Height, 14);
    const auto wasTable = AlphaTable;
    std::array<MCVfxRgb, 256> other{};

    for (size_t color = 0; color < other.size(); ++color)
    {
        other[color] = palette[(color + Shift) % other.size()];
    }

    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(banded);
        MCRenderer::For(*banded).Shape(*banded, command);
        InitAlphaLookup(other);
        CHECK(MCDrawBands::Counts().Runs == 1);
    }

    CHECK(AlphaTable != wasTable);
    CHECK(std::ranges::equal(banded->Bytes(), once->Bytes()));
    const std::shared_ptr<MCWindow> remade = Picture(Width, Height, 14);
    MCSoftwareRenderer::Instance().Shape(*remade, command);
    CHECK(!std::ranges::equal(remade->Bytes(), once->Bytes()));
}

/// <summary>
/// A shape table let go (UnregisterData) while a draw of it is recorded: the draw is drawn then, before the memory can be
/// used again, as it was.
/// </summary>
TEST_CASE("draw bands: a shape table let go while a draw of it is recorded is drawn first")
{
    std::mt19937 dice(0x90e5);
    constexpr int32_t Width = 24;
    constexpr int32_t Height = 30;
    constexpr size_t Bands = 2;
    const MCBandsForTest exactly(Bands);
    MCTestTable table = ShapeTable(Width, Height, dice);
    MCRenderer::RegisterData(table.Bytes, MCDataKind::Shapes);
    MCShapeCommand command{};
    command.ShapeTable = table.Bytes;
    command.Rows = Height;
    command.Hi = Width - 1;
    command.Op = MCShapeOp::Draw;

    const std::shared_ptr<MCWindow> once = Picture(Width, Height, 16);
    MCSoftwareRenderer::Instance().Shape(*once, command);
    const std::shared_ptr<MCWindow> banded = Picture(Width, Height, 16);
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(banded);
        MCRenderer::For(*banded).Shape(*banded, command);
        MCRenderer::UnregisterData(table.Bytes);
        CHECK(MCDrawBands::Counts().Runs == 1);
        // The memory used again.
        std::ranges::fill(table.Bytes, uint8_t{0});
    }

    CHECK(std::ranges::equal(banded->Bytes(), once->Bytes()));
}

/// <summary>
/// A picture's pixels read straight from it while fills of it are recorded (VfxShapeScan's size, VfxColorScan, a
/// key-transparent view's write from them): what was recorded is drawn first, so the reads see the fills.
/// </summary>
TEST_CASE("draw bands: a picture's pixels read straight from it see the fills recorded on it")
{
    constexpr int32_t Width = 16;
    constexpr int32_t Height = 32;
    constexpr uint8_t Key = 0xff;
    constexpr uint8_t Filled = 0x33;
    constexpr uint8_t Under = 0x44;
    const MCBandsForTest exactly(2);
    const MCRect whole{0, 0, Width - 1, Height - 1};
    const auto fill = [&](const std::shared_ptr<MCWindow>& picture, uint8_t color)
    { MCRenderer::For(*picture).Clear(*picture, whole, color); };

    // The size of the shape VfxShapeScan would make: of an all-transparent picture, filled.
    const std::shared_ptr<MCWindow> filledOnce = Picture(Width, Height, 17);
    std::ranges::fill(filledOnce->Bytes(), Filled);
    const int sizeFilled = VfxShapeScan(MCPane::Over(filledOnce), Key, 0, 0, {});
    const std::shared_ptr<MCWindow> scanned = Picture(Width, Height, 17);
    std::ranges::fill(scanned->Bytes(), Key);
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(scanned);
        fill(scanned, Filled);
        CHECK(VfxShapeScan(MCPane::Over(scanned), Key, 0, 0, {}) == sizeFilled);
        CHECK(MCDrawBands::Counts().Reads == 1);
    }

    // The colours VfxColorScan finds: the fill's alone.
    const std::shared_ptr<MCWindow> colored = Picture(Width, Height, 18);
    std::ranges::fill(colored->Bytes(), Under);
    std::array<uint32_t, 256> colors{};
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(colored);
        fill(colored, Filled);
        CHECK(VfxColorScan(MCPane::Over(colored), colors) == 1);
        CHECK(colors[0] == Filled);
        CHECK(MCDrawBands::Counts().Reads == 1);
    }

    // A key-transparent view's write from the picture's pixels, filled with the key: nothing written.
    const std::shared_ptr<MCWindow> source = Picture(Width, Height, 19);
    std::ranges::fill(source->Bytes(), Under);
    const std::shared_ptr<MCWindow> shown = Picture(Width, Height, 20);
    const std::vector<uint8_t> wasShown(shown->Bytes().begin(), shown->Bytes().end());
    const auto view = std::make_shared<MCWindow>();
    view->XMax = Width - 1;
    view->YMax = Height - 1;
    view->View = MCView{.Target = shown, .Scissor = whole, .KeyTransparent = true};
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(source);
        fill(source, Key);
        MCRenderer::For(*view).Write(*view, 0, 0, source->Bytes().first(static_cast<size_t>(Width)));
        CHECK(MCDrawBands::Counts().Reads >= 1);
    }

    CHECK(std::ranges::equal(shown->Bytes(), wasShown));
}

/// <summary>
/// A run whose draw throws is counted and its draws forgotten (never drawn twice); the recording goes on, and the next run
/// draws.
/// </summary>
TEST_CASE("draw bands: a run that fails is counted and forgotten, and the next draws")
{
    constexpr int32_t Width = 16;
    constexpr int32_t Height = 32;
    constexpr uint8_t First = 0x51;
    constexpr uint8_t Then = 0x52;
    const MCBandsForTest exactly(2);
    const MCRect whole{0, 0, Width - 1, Height - 1};
    const std::shared_ptr<MCWindow> picture = Picture(Width, Height, 21);
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(picture);
        MCRenderer::For(*picture).Clear(*picture, whole, First);
        MCDrawBands::FailNextRun();
        MCDrawBands::BeforeChange();
        CHECK(MCDrawBands::Counts().Failed == 1);
        CHECK(MCDrawBands::Counts().Runs == 0);
        MCRenderer::For(*picture).Clear(*picture, whole, Then);
    }

    CHECK(MCDrawBands::Counts().Failed == 1);
    CHECK(MCDrawBands::Counts().Runs == 1);
    CHECK(std::ranges::all_of(picture->Bytes(), [](uint8_t pixel) { return pixel == Then; }));
}

/// <summary>A short picture's run, as the helpers suit, takes no band under sixteen rows.</summary>
TEST_CASE("draw bands: a short picture's run takes no band under sixteen rows")
{
    constexpr int32_t Width = 32;
    constexpr int32_t Height = 40;
    const std::shared_ptr<MCWindow> picture = Picture(Width, Height, 15);
    // Whether it records, as the recorder starts (a helper that can't be made leaves fewer later).
    const bool records = MCWorkers::Shared().Helpers() != 0 && std::getenv("MC_DRAW_ONE_THREAD") == nullptr;
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(picture);
        MCRenderer::For(*picture).Clear(*picture, MCRect{0, 0, Width - 1, Height - 1}, 1);
    }

    const MCDrawBands::MCCounts& counts = MCDrawBands::Counts();

    if (!records)
    {
        CHECK(counts.Recorders == 0);
        return;
    }

    CHECK(counts.Runs == 1);
    CHECK(counts.Bands == static_cast<uint64_t>(Height / MCDrawBands::LeastBandRows));
}

/// <summary>
/// Nothing is recorded where the draw doesn't split: a picture with an op plane (the screen's, read through
/// MCSeeThrough's op tables), a view, a window without pixels. Their draws land as they come.
/// </summary>
TEST_CASE("draw bands: a picture with an op plane, a view and no pixels draw as they come")
{
    constexpr int32_t Width = 16;
    constexpr int32_t Height = 32;
    constexpr uint8_t Filled = 0x31;
    const MCBandsForTest exactly(2);
    const std::shared_ptr<MCWindow> screen = Picture(Width, Height, 6);
    // Its owner keeps the plane (the renderer holds it weakly).
    const auto ops = std::make_shared<std::vector<uint8_t>>(screen->Bytes().size());
    MCRenderer::SetOpPlane(*screen, ops);
    REQUIRE(!MCRenderer::OpPlane(*screen).empty());
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(screen);
        MCRenderer::For(*screen).Clear(*screen, MCRect{0, 0, Width - 1, Height - 1}, Filled);
        CHECK(screen->Bytes()[0] == Filled);
    }

    MCRenderer::SetOpPlane(*screen, nullptr);
    // A view of pixels of its own, so only its being a view stops it.
    const std::shared_ptr<MCWindow> view = Picture(Width, Height, 8);
    view->View = MCView{.Target = screen};

    {
        const MCDrawBands overView(view);
        const MCDrawBands noWindow(nullptr);
        const MCDrawBands noPixels(std::make_shared<MCWindow>());
    }

    CHECK(MCDrawBands::Counts().Recorders == 0);
    CHECK(MCDrawBands::Counts().Recorded[Index(MCKind::Clear)] == 0);
}

namespace
{
    /// <summary>The world's lines in the battle tests: the tests' own, and more in a large window (more rows to split).</summary>
    constexpr float DefaultZoom = 480.0f;
    constexpr float LargeZoom = 900.0f;

    /// <summary>
    /// The bands a battle test forces: none (as the helpers suit), or a few a thread's worth on the game's thread alone
    /// where there are no helpers or the one-thread switch is set.
    /// </summary>
    size_t ForcedBands()
    {
        constexpr size_t BandsWithoutHelpers = MCDrawBands::BandsAThread * 2;
        const bool oneThreadAsked = std::getenv("MC_DRAW_ONE_THREAD") != nullptr;
        return MCWorkers::Shared().Helpers() == 0 || oneThreadAsked ? BandsWithoutHelpers : 0;
    }

    /// <summary>
    /// Plays the busy battle (burning tanks, explosions, jumps) with the camera on it, with every run of bands checked
    /// against the one thread's draw (MCDrawBands::CheckBands): none differ, and the battle's sprites were drawn in bands.
    /// </summary>
    int32_t BattleDrawnInBands(int width, int height, float zoom)
    {
        using namespace MCBusyBattle;

        if (!MCTestGame::Available())
        {
            return 0;
        }

        // With no helpers here (or the one-thread switch set) the bands are drawn on the game's thread alone, a few a
        // thread's worth.
        const size_t forced = ForcedBands();
        const MCBandsForTest bands(forced);

        // The software renderer draws the world, as where there's no GPU renderer.
        MCRenderer::RequestGpuDrawing(MCGpuDrawing::Off);
        MCTestGame::BootOptions.WindowWidth = width;
        MCTestGame::BootOptions.WindowHeight = height;
        MCTestGame::BootOptions.FixedZoomHeight = zoom;
        REQUIRE(MCTestGame::StartMission(StageSegment));
        REQUIRE(MCRenderer::GpuDrawing() == MCGpuDrawing::Off);
        const std::shared_ptr<MCViewWindow> view = MCMainView();
        REQUIRE(view != nullptr);
        // The mission's start drew in bands too (no check yet): none failed.
        CHECK(MCDrawBands::Counts().Failed == 0);
        MCDrawBands::CheckBands(true);
        MCDrawBands::ResetCounts();

        for (int32_t turn = 0; turn < StageTurns; turn++)
        {
            Stage(turn);
            ActiveMainCamera()->SetPosition(InView(turn));
            MCTestGame::RunFrame(TurnSeconds);
        }

        MCDrawBands::CheckBands(false);
        const MCDrawBands::MCCounts& counts = MCDrawBands::Counts();
        std::cout << std::format("  world {}x{}: {} recorders, {} runs ({} bands), {} checked, {} differed, {} failed, "
                                 "{} reads, {} changes\n",
                                 view->WorldWidth(), view->WorldHeight(), counts.Recorders, counts.Runs, counts.Bands,
                                 counts.Checked, counts.Differed, counts.Failed, counts.Reads, counts.Changed);

        for (size_t kind = 0; kind < static_cast<size_t>(MCKind::Count); ++kind)
        {
            if (counts.Recorded[kind] != 0 || counts.Drawn[kind] != 0 || counts.Elsewhere[kind] != 0)
            {
                std::cout << std::format("  {}: {} recorded, {} drawn as they came, {} drawn elsewhere\n",
                                         MCDrawBands::KindName(static_cast<MCKind>(kind)), counts.Recorded[kind],
                                         counts.Drawn[kind], counts.Elsewhere[kind]);
            }
        }

        CHECK(counts.Recorders >= static_cast<uint64_t>(StageTurns));
        CHECK(counts.Recorded[Index(MCKind::Shape)] > 0);
        CHECK(counts.Recorded[Index(MCKind::ShapeBlit)] > 0);
        CHECK(counts.Runs >= counts.Recorders);
        CHECK(counts.Checked == counts.Runs);

        if (forced == 0)
        {
            CHECK(counts.Bands ==
                  counts.Runs * MCDrawBands::BandsFor(view->WorldHeight(), MCWorkers::Shared().Helpers() + 1));
        }

        CHECK(counts.Differed == 0);
        CHECK(counts.Failed == 0);
        CHECK(counts.Changed == 0);
        return view->WorldHeight();
    }
}

TEST_CASE_ISOLATED("draw bands: the busy battle's world drawn in bands is the one thread's, every run")
{
    BattleDrawnInBands(0, 0, DefaultZoom);
}

TEST_CASE_ISOLATED("draw bands: the busy battle in a large window drawn in bands is the one thread's, every run")
{
    const int32_t rows = BattleDrawnInBands(MCTestGame::LargeWindowWidth, MCTestGame::LargeWindowHeight, LargeZoom);
    CHECK(rows == 0 || rows > static_cast<int32_t>(DefaultZoom));
}
