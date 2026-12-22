#include "stdafx.h"
#include "MCTest.h"
#include "MCTestShapes.h"
#include "platform/MCChangedCells.h"
#include "platform/MCKeptScreen.h"
#include "platform/MCRenderer.h"
#include "vfx/MCVfxFunctions.h"

#include <random>

// Port-only (Redux HD; platform/MCKeptScreen.h): the screen kept from frame to frame, only what changed on it drawn
// again, is the screen drawn whole, pixel and op alike, whatever is drawn on it and however its draws change.

namespace
{
    constexpr int32_t ScreenWidth = 300;
    constexpr int32_t ScreenHeight = 200;
    constexpr int32_t TableSize = 256;
    /// <summary>
    /// The bits of a colour the test's tables and blend turn: laid over each other however often, they make one of 32
    /// tables, so the op tables' rows never run out (which a test of its own sees to).
    /// </summary>
    constexpr size_t TurnedBits = 5;
    /// <summary>The colour the test's ellipses and bars are blended with.</summary>
    constexpr int32_t BlendedColor = AlphaColorCount - 1;

    /// <summary>A number from 0 to <paramref name="most"/>.</summary>
    int32_t UpTo(std::mt19937& dice, int32_t most)
    {
        return static_cast<int32_t>(dice() % static_cast<uint32_t>(most + 1));
    }

    std::vector<uint8_t> SomeBytes(size_t count, std::mt19937& dice)
    {
        std::vector<uint8_t> bytes(count);
        std::ranges::generate(bytes, [&dice] { return static_cast<uint8_t>(dice()); });
        return bytes;
    }

    /// <summary>
    /// AlphaTable a blend that turns some of the screen colour's bits, <see cref="BlendedColor"/> drawn through it; both
    /// put back as they were at the end.
    /// </summary>
    class MCBlendForTest
    {
    public:
        MCBlendForTest() : _Was(AlphaTable), _WasSpecial(SpecialColor)
        {
            MCRenderer::BeforeChange();

            for (size_t i = 0; i < AlphaTable.size(); ++i)
            {
                const size_t turned = i / TableSize % (size_t{1} << TurnedBits);
                AlphaTable[i] = static_cast<uint8_t>(i % TableSize ^ turned);
            }

            SpecialColor[BlendedColor] = 1;
            MCRenderer::AlphaTableChanged();
        }

        ~MCBlendForTest()
        {
            MCRenderer::BeforeChange();
            AlphaTable = _Was;
            SpecialColor = _WasSpecial;
            MCRenderer::AlphaTableChanged();
        }

        MCBlendForTest(const MCBlendForTest&) = delete;
        MCBlendForTest& operator=(const MCBlendForTest&) = delete;

    private:
        decltype(AlphaTable) _Was;
        decltype(SpecialColor) _WasSpecial;
    };

    /// <summary>Data registered as the game's is, while it lives.</summary>
    class MCRegistered
    {
    public:
        MCRegistered(std::vector<uint8_t> bytes, MCDataKind kind) : Bytes(std::move(bytes))
        {
            MCRenderer::RegisterData(Bytes, kind);
        }

        ~MCRegistered() { MCRenderer::UnregisterData(std::span(Bytes).first(1)); }

        MCRegistered(const MCRegistered&) = delete;
        MCRegistered& operator=(const MCRegistered&) = delete;

        std::vector<uint8_t> Bytes;
    };

    /// <summary>A shape table of one frame of random runs, literals and gaps; blended when <paramref name="blended"/>.</summary>
    std::vector<uint8_t> SomeShape(int32_t width, int32_t height, bool blended, std::mt19937& dice)
    {
        constexpr int32_t LongestRun = 9;
        std::vector<uint8_t> rows;

        for (int32_t row = 0; row < height; ++row)
        {
            int32_t x = 0;

            // A blended shape's data starts with a literal of one pixel, 0 (03 00).
            if (row == 0 && blended)
            {
                rows.insert(rows.end(), {uint8_t{3}, uint8_t{0}});
                x = 1;
            }

            while (x < width)
            {
                const int32_t count = std::min(width - x, UpTo(dice, LongestRun - 1) + 1);

                switch (dice() % 3)
                {
                    case 0:
                    {
                        rows.insert(rows.end(), {uint8_t{1}, static_cast<uint8_t>(count)});
                        break;
                    }
                    case 1:
                    {
                        const std::vector<uint8_t> pixels = SomeBytes(static_cast<size_t>(count), dice);
                        rows.push_back(static_cast<uint8_t>(count << 1 | 1));
                        rows.insert(rows.end(), pixels.begin(), pixels.end());
                        break;
                    }
                    default:
                    {
                        rows.insert(rows.end(), {static_cast<uint8_t>(count << 1), static_cast<uint8_t>(dice())});
                        break;
                    }
                }

                x += count;
            }

            rows.push_back(0);
        }

        const MCTestShapes::TableFrame frame{0, 0, width, height, rows};
        return MCTestShapes::FramesTable(std::span(&frame, 1));
    }

    /// <summary>A font of one character, 'A', <paramref name="width"/> x <paramref name="height"/> random pixels.</summary>
    std::vector<uint8_t> SomeFont(int32_t width, int32_t height, std::mt19937& dice)
    {
        constexpr int32_t Characters = 'A' + 1;
        std::vector<uint8_t> font;
        const auto put = [&font](int32_t value)
        {
            const auto bytes = std::bit_cast<std::array<uint8_t, sizeof(value)>>(value);
            font.insert(font.end(), bytes.begin(), bytes.end());
        };

        put(1);
        put(Characters);
        put(height);
        put(0);

        for (int32_t character = 0; character < Characters; ++character)
        {
            put(static_cast<int32_t>(sizeof(MCVfxFont)) + Characters * static_cast<int32_t>(sizeof(int32_t)));
        }

        put(width);
        const std::vector<uint8_t> pixels = SomeBytes(static_cast<size_t>(width) * static_cast<size_t>(height), dice);
        font.insert(font.end(), pixels.begin(), pixels.end());
        return font;
    }

    /// <summary>A draw on the screen: made alike on any window of its size.</summary>
    using MCDraw = std::function<void(const std::shared_ptr<MCWindow>&)>;

    /// <summary>
    /// Two screens drawn alike, one kept (its changes watched, as the presenter does), one drawn whole every frame.
    /// </summary>
    class MCTwoScreens
    {
    public:
        MCTwoScreens()
        {
            MCRenderer::ResetOpTables();
            _Changes->Size(ScreenWidth, ScreenHeight);
            MCRenderer::SetOpPlane(*Kept, KeptOps);
            MCRenderer::SetOpPlane(*Plain, PlainOps);
            MCRenderer::WatchChanges(*Kept, _Changes);
        }

        ~MCTwoScreens()
        {
            MCRenderer::WatchChanges(*Kept, nullptr);
            MCRenderer::SetOpPlane(*Kept, nullptr);
            MCRenderer::SetOpPlane(*Plain, nullptr);
            MCRenderer::ResetOpTables();
        }

        MCTwoScreens(const MCTwoScreens&) = delete;
        MCTwoScreens& operator=(const MCTwoScreens&) = delete;

        /// <summary><paramref name="draw"/> made on both.</summary>
        void Draw(const MCDraw& draw) const
        {
            draw(Kept);
            draw(Plain);
        }

        /// <summary>A frame's screen: <paramref name="draws"/> held back on the one, made on the other; then both the same.</summary>
        void Frame(std::span<const MCDraw> draws, std::string_view what) const
        {
            MCKeptScreen::NextFrame();

            {
                const MCKeptScreen kept(Kept);

                for (const MCDraw& draw : draws)
                {
                    Draw(draw);
                }
            }

            Same(what);
        }

        /// <summary>Whether the two screens are alike, pixels and ops (<paramref name="what"/> says which when not).</summary>
        void Same(std::string_view what) const
        {
            const std::span<const uint8_t> kept = Kept->Bytes();
            const auto pixel = static_cast<int32_t>(std::ranges::mismatch(kept, Plain->Bytes()).in1 - kept.begin());
            const auto op = static_cast<int32_t>(std::ranges::mismatch(*KeptOps, *PlainOps).in1 - KeptOps->begin());

            if (const int32_t first = std::min(pixel, op); first != ScreenWidth * ScreenHeight)
            {
                FAIL(std::format("{}: {} ({}, {}) isn't as drawn whole", what, pixel <= op ? "pixel" : "op",
                                 first % ScreenWidth, first / ScreenWidth));
            }
        }

        std::shared_ptr<MCWindow> Kept = Window();
        std::shared_ptr<MCWindow> Plain = Window();
        std::shared_ptr<std::vector<uint8_t>> KeptOps = Ops();
        std::shared_ptr<std::vector<uint8_t>> PlainOps = Ops();

    private:
        static std::shared_ptr<MCWindow> Window()
        {
            const std::shared_ptr<MCWindow> window = MCWindow::Make(ScreenWidth, ScreenHeight);
            std::ranges::fill(window->Bytes(), MCRenderer::UnderlayKey);
            return window;
        }

        static std::shared_ptr<std::vector<uint8_t>> Ops()
        {
            return std::make_shared<std::vector<uint8_t>>(static_cast<size_t>(ScreenWidth * ScreenHeight));
        }

        std::shared_ptr<MCChangedCells> _Changes = std::make_shared<MCChangedCells>();
    };

    /// <summary>What the draws below read.</summary>
    struct MCStock
    {
        explicit MCStock(std::mt19937& dice)
            : Shape(SomeShape(70, 41, false, dice), MCDataKind::Shapes)
            , Blended(SomeShape(37, 29, true, dice), MCDataKind::Shapes)
            , Font(SomeFont(11, 13, dice), MCDataKind::Shapes)
            , Picture(MCWindow::Make(80, 60))
        {
            std::ranges::generate(Picture->Bytes(), [&dice] { return static_cast<uint8_t>(dice()); });

            for (size_t table = 0; table < Tables.size(); ++table)
            {
                for (size_t color = 0; color < TableSize; ++color)
                {
                    Tables[table][color] = static_cast<uint8_t>(color ^ (size_t{1} << table));
                }
            }
        }

        MCRegistered Shape;
        MCRegistered Blended;
        MCRegistered Font;
        std::shared_ptr<MCWindow> Picture;
        std::array<std::array<uint8_t, TableSize>, TurnedBits> Tables{};
    };

    /// <summary>A box of the screen, some past its edges, on a pane that may cut it.</summary>
    MCRect SomeBox(std::mt19937& dice, int32_t width, int32_t height)
    {
        const int32_t x = UpTo(dice, ScreenWidth + 20) - 20;
        const int32_t y = UpTo(dice, ScreenHeight + 20) - 20;
        return MCRect{x, y, x + UpTo(dice, width), y + UpTo(dice, height)};
    }

    /// <summary>Four corners within a box, clockwise (a convex polygon).</summary>
    std::array<MCScreenVertex, 4> SomeCorners(std::mt19937& dice)
    {
        constexpr int32_t Shades = 200;
        constexpr int FixedShift = 16;
        const MCRect box = SomeBox(dice, 70, 60);
        const int32_t slant = UpTo(dice, 15);
        const auto shade = [&dice] { return UpTo(dice, Shades) << FixedShift; };
        return {MCScreenVertex{.X = box.X0 + slant, .Y = box.Y0, .C = shade()},
                MCScreenVertex{.X = box.X1 + slant, .Y = box.Y0 + slant, .C = shade()},
                MCScreenVertex{.X = box.X1, .Y = box.Y1 + slant, .C = shade()},
                MCScreenVertex{.X = box.X0, .Y = box.Y1, .C = shade()}};
    }

    /// <summary>One of the screen's kinds of draw, anywhere on it, on a pane of its own or all of it.</summary>
    MCDraw SomeDraw(const MCStock& stock, std::mt19937& dice)
    {
        constexpr int32_t Kinds = 20;
        // (A copy that leaves out colour 0x1f; without the high bit it fills with it.)
        constexpr int32_t KeyedCopy = 0x11f;
        const MCRect box = SomeBox(dice, 90, 70);
        const MCRect clip = dice() % 2 == 0 ? MCRect{0, 0, ScreenWidth - 1, ScreenHeight - 1} : SomeBox(dice, 200, 150);
        const auto pane = [clip](const std::shared_ptr<MCWindow>& window)
        { return MCPane{window, clip.X0, clip.Y0, clip.X1, clip.Y1}; };
        const auto color = static_cast<uint8_t>(dice() % 4 == 0 ? MCRenderer::UnderlayKey : UpTo(dice, 255));
        const MCColorTable table = stock.Tables[dice() % stock.Tables.size()];
        const std::optional<MCColorTable> maybeTable =
            dice() % 2 == 0 ? std::optional<MCColorTable>(table) : std::nullopt;
        const std::array<MCScreenVertex, 4> corners = SomeCorners(dice);
        const int32_t radiusX = UpTo(dice, 40) + 1;
        const int32_t radiusY = UpTo(dice, 40) + 1;
        const int32_t one = UpTo(dice, 1);
        const int32_t other = UpTo(dice, 1);

        switch (UpTo(dice, Kinds - 1))
        {
            case 0:
            {
                return [=](const auto& w) { VfxPaneWipe(MCPane{w, box.X0, box.Y0, box.X1, box.Y1}, color); };
            }
            case 1:
            {
                return [=](const auto& w) { VfxTranslateRect(pane(w), box, table); };
            }
            case 2:
            {
                return [=, picture = stock.Picture, key = one != 0 ? KeyedCopy : VfxNoColor](const auto& w)
                { VfxPaneCopy(MCPane::Over(picture), 3, 5, pane(w), box.X0, box.Y0, key); };
            }
            case 3:
            {
                return [=, &stock](const auto& w) { VfxShapeDraw(pane(w), stock.Shape.Bytes, 0, box.X0, box.Y0); };
            }
            case 4:
            {
                return [=, &stock](const auto& w)
                { VfxShapeTranslateDraw(pane(w), stock.Shape.Bytes, 0, box.X0, box.Y0, table); };
            }
            case 5:
            {
                return [=, &stock](const auto& w) { AGShapeDraw(pane(w), stock.Blended.Bytes, 0, box.X0, box.Y0); };
            }
            case 6:
            {
                return [=, &stock](const auto& w)
                { AGShapeTranslateDraw(pane(w), stock.Blended.Bytes, 0, box.X0, box.Y0, table); };
            }
            case 7:
            case 8:
            {
                return [=, &stock](const auto& w)
                { VfxStringDraw(pane(w), box.X0, box.Y0, stock.Font.Bytes, "AAA", maybeTable); };
            }
            case 9:
            {
                // Straight across or down, each way.
                return [=](const auto& w)
                {
                    VfxLineDraw(pane(w), box.X0, box.Y0, one != 0 ? box.X1 : box.X0, one != 0 ? box.Y0 : box.Y1, color);
                    VfxLineDraw(pane(w), box.X1, box.Y1, one != 0 ? box.X0 : box.X1, one != 0 ? box.Y1 : box.Y0, color);
                };
            }
            case 10:
            {
                return [=](const auto& w)
                {
                    VfxLineTranslate(pane(w), box.X0, box.Y0, box.X1, box.Y0, table);
                    VfxLineTranslate(pane(w), box.X1, box.Y1, box.X1, box.Y0, table);
                };
            }
            case 11:
            {
                return [=](const auto& w) { VfxLineDraw(pane(w), box.X0, box.Y1, box.X1, box.Y0, color); };
            }
            case 12:
            {
                return [=](const auto& w)
                {
                    const auto draw = one != 0 ? AGEllipseFill : AGEllipseDraw;
                    draw(pane(w), box.X0, box.Y0, radiusX, radiusY, other != 0 ? BlendedColor : color);
                };
            }
            case 13:
            {
                return [=](const auto& w) { VfxFlatPolygon(pane(w), corners); };
            }
            case 14:
            {
                return [=](const auto& w) { VfxDitheredGouraudPolygon(pane(w), 1 << 15, corners); };
            }
            case 15:
            {
                return [=](const auto& w) { VfxTranslatePolygon(pane(w), corners, table); };
            }
            case 16:
            {
                return [=](const auto& w)
                { AGStatusBar(pane(w), box.X0, box.Y0, box.X0 + 40, box.Y0 + 6, BlendedColor, radiusX); };
            }
            case 17:
            {
                return [=, &stock](const auto& w)
                { CopySprite(pane(w), stock.Picture->Bytes(), box.X0, box.Y0, 80, 60, one, other); };
            }
            case 18:
            {
                return [=, &stock](const auto& w)
                { AGShapeTransform(pane(w), stock.Shape.Bytes, 0, box.X0, box.Y0, one, other); };
            }
            default:
            {
                return [=, &stock](const auto& w)
                {
                    VfxPixelWrite(pane(w), box.X0, box.Y0, color);
                    VfxLineToPane(pane(w), box.Y1, stock.Picture->Bytes().first(static_cast<size_t>(radiusX) * 4));
                };
            }
        }
    }

    /// <summary>What the kept screens did since <paramref name="before"/>.</summary>
    std::string Done(const MCKeptScreenCounts& before)
    {
        const MCKeptScreenCounts& now = MCKeptScreen::Counts();
        return std::format("{} the same, {} in part, {} whole, {} settled ({}), {:.0f}% drawn", now.Same - before.Same,
                           now.Part - before.Part, now.Whole - before.Whole, now.Settled - before.Settled, now.Why,
                           100.0 * static_cast<double>(now.Drawn - before.Drawn) /
                               static_cast<double>(std::max<int64_t>(now.Pixels - before.Pixels, 1)));
    }
}

/// <summary>
/// Frames of random draws, a few of them changed, moved, added or taken away from one to the next, over a wiped screen or
/// a part of one, drawn on between frames as the cursor is: the kept screen is the one drawn whole, every frame.
/// </summary>
TEST_CASE("platform: the kept screen is the screen drawn whole, however its draws change")
{
    constexpr int32_t Runs = 12;
    constexpr int32_t Frames = 60;
    constexpr int32_t DrawsAtFirst = 25;
    std::mt19937 dice(21'12'2026);
    const MCBlendForTest blend;
    const MCStock stock(dice);
    const MCKeptScreenCounts before = MCKeptScreen::Counts();

    for (int32_t run = 0; run < Runs; ++run)
    {
        const MCTwoScreens screens;
        std::vector<MCDraw> draws;
        // The last runs' wipe leaves part of the screen as it lies, drawn on again every frame.
        const int32_t wipedTo = run < Runs - 3 ? ScreenHeight - 1 : ScreenHeight / 2;
        draws.push_back([wipedTo](const auto& w)
                        { VfxPaneWipe(MCPane{w, 0, 0, ScreenWidth - 1, wipedTo}, MCRenderer::UnderlayKey); });

        while (std::ssize(draws) < DrawsAtFirst)
        {
            draws.push_back(SomeDraw(stock, dice));
        }

        for (int32_t frame = 0; frame < Frames; ++frame)
        {
            const auto at = draws.begin() + 1 + UpTo(dice, static_cast<int32_t>(std::ssize(draws)) - 2);

            switch (dice() % 6)
            {
                case 0:
                {
                    *at = SomeDraw(stock, dice);
                    break;
                }
                case 1:
                {
                    draws.insert(at, SomeDraw(stock, dice));
                    break;
                }
                case 2:
                {
                    if (std::ssize(draws) > 3)
                    {
                        draws.erase(at);
                    }

                    break;
                }
                case 3:
                {
                    screens.Draw(SomeDraw(stock, dice));
                    break;
                }
                default:
                {
                    break;
                }
            }

            screens.Frame(draws, std::format("run {}, frame {}", run, frame));
        }
    }

    const MCKeptScreenCounts& now = MCKeptScreen::Counts();
    std::cout << "    " << Done(before) << "\n";
    CHECK(now.Same - before.Same > Frames);
    CHECK(now.Part - before.Part > Frames);
    CHECK_EQ(now.Settled, before.Settled);
    CHECK_EQ(now.OutOfOps, before.OutOfOps);
}

/// <summary>
/// What ends the holding back leaves the screen right: a draw that can't be held, the screen read or copied onto itself,
/// a shape's bytes changed or gone under a held draw, the blend changed; a colour table changed in place doesn't end it,
/// each draw through it as it was then. The frame after is drawn whole, and the next kept.
/// </summary>
TEST_CASE("platform: the kept screen draws what it held back before what it reads changes")
{
    std::mt19937 dice(2026);
    const MCBlendForTest blend;
    const MCStock stock(dice);
    const MCTwoScreens screens;
    const std::vector<uint8_t> first = SomeShape(50, 30, false, dice);
    std::array<uint8_t, TableSize> table = stock.Tables[0];
    const MCDraw wipe = [](const auto& w) { VfxPaneWipe(MCPane::Over(w), MCRenderer::UnderlayKey); };
    const MCDraw shape = [&](const auto& w) { VfxShapeDraw(MCPane::Over(w), stock.Shape.Bytes, 0, 40, 50); };

    const auto settles = [&](std::string_view what, std::vector<MCDraw> draws, int64_t times)
    {
        const std::array<MCDraw, 2> still = {wipe, shape};
        screens.Frame(still, std::format("before {}", what));
        screens.Frame(still, std::format("before {}, again", what));
        const MCKeptScreenCounts before = MCKeptScreen::Counts();
        draws.insert(draws.begin(), still.begin(), still.end());
        screens.Frame(draws, what);
        const MCKeptScreenCounts& now = MCKeptScreen::Counts();
        CHECK_EQ(now.Settled - before.Settled, times);
        screens.Frame(still, std::format("after {}", what));
        CHECK_EQ(now.Whole - before.Whole, times);
        const int64_t same = now.Same;
        screens.Frame(still, std::format("after {}, again", what));
        CHECK_EQ(now.Same - same, 1);
    };

    settles("a texture's polygon",
            {[&](const auto& w)
             {
                 std::mt19937 corners(3);
                 VfxMapPolygon(MCPane::Over(w), SomeCorners(corners), *stock.Picture, 0);
             }},
            1);
    settles("a lighting polygon",
            {[](const auto& w)
             {
                 std::mt19937 corners(4);
                 VfxIlluminatePolygon(MCPane::Over(w), 1 << 15, SomeCorners(corners));
             },
             shape},
            1);
    std::map<std::shared_ptr<MCWindow>, std::vector<uint32_t>> colors;
    settles("the screen's colours counted",
            {[&](const auto& w)
             {
                 colors[w].assign(TableSize, 0);
                 VfxColorScan(MCPane::Over(w), colors[w]);
             },
             shape},
            1);
    CHECK(colors[screens.Kept] == colors[screens.Plain]);
    settles("a renderer kept past what ended it",
            {[](const auto& w)
             {
                 MCRenderer& renderer = MCRenderer::For(*w);
                 renderer.Clear(*w, MCRect{10, 10, 80, 80}, 3);
                 MCRenderer::NoteCpuRead(*w, "the test");
                 renderer.Clear(*w, MCRect{40, 40, 120, 120}, 4);
                 renderer.Write(*w, 50, 60, std::array<uint8_t, 3>{7, 8, 9});
             },
             shape},
            1);
    settles("the screen's see-through pixels' plane set",
            {[&](const auto& w) { MCRenderer::SetOpPlane(*w, w == screens.Kept ? screens.KeptOps : screens.PlainOps); },
             shape},
            1);
    settles("a window on some of the screen's rows",
            {[](const auto& w)
             {
                 constexpr int32_t FirstRow = 20;
                 MCWindow rows;
                 rows.Pixels =
                     std::shared_ptr<uint8_t[]>(w->Pixels, w->Pixels.get() + ptrdiff_t{FirstRow} * ScreenWidth);
                 rows.XMax = ScreenWidth - 1;
                 rows.YMax = ScreenHeight - 1 - FirstRow;
                 MCRenderer::For(rows).Clear(rows, MCRect{5, 5, 60, 60}, 6);
             },
             shape},
            1);
    settles("a shape nobody registered",
            {[&](const auto& w) { VfxShapeDraw(MCPane::Over(w), first, 0, 20, 30); }, shape}, 1);
    settles("the screen copied onto itself",
            {[](const auto& w) { VfxPaneCopy(MCPane::Over(w), 30, 40, MCPane::Over(w), 60, 45, VfxNoColor); }, shape},
            1);
    settles("a colour table changed in place",
            {[&](const auto& w) { VfxTranslateRect(MCPane::Over(w), MCRect{0, 0, 99, 99}, table); },
             [&](const auto& w)
             {
                 // (Once for both screens: the kept one's draw comes first.)
                 if (w == screens.Plain)
                 {
                     std::ranges::reverse(table);
                     MCRenderer::DataChanged(table);
                 }
             },
             [&](const auto& w) { VfxTranslateRect(MCPane::Over(w), MCRect{50, 50, 149, 149}, table); }},
            0);
    settles("the blend changed",
            {[](const auto& w) { AGEllipseFill(MCPane::Over(w), 90, 90, 40, 30, BlendedColor); },
             [&](const auto& w)
             {
                 if (w == screens.Plain)
                 {
                     MCRenderer::BeforeChange();
                     std::ranges::reverse(AlphaTable);
                     MCRenderer::AlphaTableChanged();
                 }
             },
             [](const auto& w) { AGEllipseFill(MCPane::Over(w), 120, 90, 40, 30, BlendedColor); }},
            1);

    // A block gone, its memory holding another's shape next: what was held back is made while it's there.
    std::optional<MCRegistered> going(std::in_place, first, MCDataKind::Shapes);
    settles("a shape's block gone",
            {[&](const auto& w)
             {
                 if (going.has_value())
                 {
                     VfxShapeDraw(MCPane::Over(w), going->Bytes, 0, 100, 60);
                 }
             },
             [&](const auto& w)
             {
                 if (w == screens.Plain)
                 {
                     going.reset();
                 }
             }},
            1);
}

/// <summary>
/// The see-through pixels' plane emptied and set again between two screens: the second is drawn whole, its pixels' rows
/// with it, though its draws are the first's.
/// </summary>
TEST_CASE("platform: a kept screen given its see-through pixels' plane again is drawn whole")
{
    std::array<uint8_t, TableSize> table{};

    for (size_t i = 0; i < table.size(); ++i)
    {
        table[i] = static_cast<uint8_t>(i ^ 1);
    }

    const MCTwoScreens screens;
    const std::array<MCDraw, 2> draws = {[](const auto& w) { VfxPaneWipe(MCPane::Over(w), MCRenderer::UnderlayKey); },
                                         [&table](const auto& w)
                                         { VfxTranslateRect(MCPane::Over(w), MCRect{20, 20, 90, 70}, table); }};
    screens.Frame(draws, "the first");
    screens.Frame(draws, "the same");
    std::ranges::fill(*screens.KeptOps, uint8_t{0});
    MCRenderer::SetOpPlane(*screens.Kept, screens.KeptOps);
    screens.Frame(draws, "after its plane was set");
}

/// <summary>
/// A renderer kept from one screen's holding draws on that screen, though another is held by then: nothing of it lands on
/// the one held.
/// </summary>
TEST_CASE("platform: a renderer kept from an earlier screen draws on its own while another is held")
{
    constexpr uint8_t Under = 1;
    constexpr uint8_t Drawn = 9;
    const MCTwoScreens earlier;
    const MCTwoScreens later;
    std::ranges::fill(earlier.Kept->Bytes(), Under);
    std::ranges::fill(later.Kept->Bytes(), Under);
    MCOptionalRef<MCRenderer> renderer = std::nullopt;
    MCKeptScreen::NextFrame();

    {
        const MCKeptScreen kept(earlier.Kept);
        renderer = MCRenderer::For(*earlier.Kept);
    }

    {
        const MCKeptScreen kept(later.Kept);
        renderer->get().Clear(*earlier.Kept, MCRect{0, 0, ScreenWidth - 1, ScreenHeight - 1}, Drawn);
        CHECK(std::ranges::all_of(earlier.Kept->Bytes(), [](uint8_t pixel) { return pixel == Drawn; }));
    }

    CHECK(std::ranges::all_of(later.Kept->Bytes(), [](uint8_t pixel) { return pixel == Under; }));
}

/// <summary>
/// The see-through pixels' tables: rows live on with the kept pixels that name them and are taken again by their bytes;
/// past half their limit the next screen starts them anew, so one with room in that half has every pixel's row its draw's
/// table. A screen that takes them all has the strips left over mapped for good, and the one after it is right again.
/// </summary>
TEST_CASE("platform: the kept screen's see-through pixels keep their tables, and get them again when they run out")
{
    struct MCFrameOfStrips
    {
        /// <summary>The strips drawn, each a pixel high through a table of its own.</summary>
        size_t Strips = 0;
        /// <summary>Whether their tables are new, not the last frame's.</summary>
        bool New = false;
        /// <summary>Whether they take more rows than are left.</summary>
        bool RunsOut = false;
    };

    // (The rows in use after each, the identity's among them: 101, 101, 221; anew 121; 151; anew 31; 121, 121, all; anew
    // 171.)
    constexpr std::array<MCFrameOfStrips, 10> Frames = {{{100, true},
                                                         {100, false},
                                                         {120, true},
                                                         {120, false},
                                                         {30, true},
                                                         {30, true},
                                                         {90, true},
                                                         {90, false},
                                                         {170, true, true},
                                                         {170, false}}};
    std::mt19937 dice(256);
    const MCTwoScreens screens;
    std::vector<std::array<uint8_t, TableSize>> tables;

    for (size_t frame = 0; frame < Frames.size(); ++frame)
    {
        const auto [strips, isNew, runsOut] = Frames[frame];
        tables.resize(strips);

        for (std::array<uint8_t, TableSize>& table : tables)
        {
            if (isNew)
            {
                std::ranges::generate(table,
                                      [&dice] { return static_cast<uint8_t>(dice() % MCRenderer::UnderlayKey); });
            }
        }

        const int64_t outOfOps = MCKeptScreen::Counts().OutOfOps;
        const auto rowsLeft = static_cast<size_t>(MCRenderer::OpTableLimit - MCRenderer::OpTableCount());
        // (The check's own draws would take the rows first.)
        MCKeptScreen::CheckEveryFrame(!runsOut);
        MCKeptScreen::NextFrame();

        {
            const MCKeptScreen kept(screens.Kept);
            VfxPaneWipe(MCPane::Over(screens.Kept), MCRenderer::UnderlayKey);

            for (size_t strip = 0; strip < strips; ++strip)
            {
                const auto y = static_cast<int32_t>(strip);
                VfxTranslateRect(MCPane::Over(screens.Kept), MCRect{0, y, ScreenWidth - 1, y}, tables[strip]);
            }
        }

        CHECK_EQ(MCKeptScreen::Counts().OutOfOps - outOfOps, runsOut ? 1 : 0);

        for (size_t strip = 0; strip < strips; ++strip)
        {
            const size_t at = strip * ScreenWidth;
            const size_t row = (*screens.KeptOps)[at];

            if (runsOut && strip >= rowsLeft)
            {
                CHECK_EQ(static_cast<int>(row), 0);
                CHECK_EQ(static_cast<int>(screens.Kept->Bytes()[at]),
                         static_cast<int>(tables[strip][MCRenderer::UnderlayKey]));
                continue;
            }

            if (screens.Kept->Bytes()[at] != MCRenderer::UnderlayKey ||
                !std::ranges::equal(MCRenderer::OpTables().subspan(row * TableSize, TableSize), tables[strip]))
            {
                FAIL(std::format("frame {}: strip {}'s row {} isn't its table", frame, strip, row));
            }
        }
    }
}
