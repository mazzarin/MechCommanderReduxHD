#include "stdafx.h"
#include "MCTest.h"
#include "MCTestDraws.h"
#include "platform/MCChangedCells.h"
#include "platform/MCKeptScreen.h"
#include "platform/MCRenderer.h"
#include "vfx/MCVfxFunctions.h"

// Port-only (Redux HD; platform/MCKeptScreen.h): the screen kept from frame to frame, only what changed on it drawn
// again, is the screen drawn whole, pixel and op alike, whatever is drawn on it and however its draws change.

using namespace MCTestDraws;

namespace
{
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

    /// <summary>What the kept screens did since <paramref name="before"/>.</summary>
    std::string Done(const MCKeptDrawsCounts& before)
    {
        const MCKeptDrawsCounts& now = MCKeptScreen::Counts();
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
    const MCKeptDrawsCounts before = MCKeptScreen::Counts();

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

    const MCKeptDrawsCounts& now = MCKeptScreen::Counts();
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
        const MCKeptDrawsCounts before = MCKeptScreen::Counts();
        draws.insert(draws.begin(), still.begin(), still.end());
        screens.Frame(draws, what);
        const MCKeptDrawsCounts& now = MCKeptScreen::Counts();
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
