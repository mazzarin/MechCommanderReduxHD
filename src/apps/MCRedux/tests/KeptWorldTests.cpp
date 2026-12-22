#include "stdafx.h"
#include "MCTest.h"
#include "MCTestDraws.h"
#include "lib/MCWorkers.h"
#include "platform/MCDrawRecorder.h"
#include "platform/MCKeptWorld.h"
#include "platform/MCSavedUnder.h"
#include "platform/MCSlidingPixels.h"

// Port-only (Redux HD; platform/MCKeptWorld.h): what stands on the world's kept ground, kept from frame to frame as the
// view pans and zooms, only what changed drawn again, is the world drawn whole, pixel for pixel, whatever stands on it.

using namespace MCTestDraws;

namespace
{
    /// <summary>The part of the map (<see cref="ScreenWidth"/> x <see cref="ScreenHeight"/>) the world shows at first.</summary>
    constexpr int32_t ViewWidth = 171;
    constexpr int32_t ViewHeight = 118;

    /// <summary>
    /// Two worlds showing the same part of a map of random ground, the same draws made on both: one kept, its ground moved,
    /// put back and drawn where it changed as MCKeptGround does; one drawn whole every frame.
    /// </summary>
    class MCTwoWorlds
    {
    public:
        explicit MCTwoWorlds(std::mt19937& dice)
        {
            std::ranges::generate(_Map->Bytes(), [&dice] { return static_cast<uint8_t>(dice()); });
            MCSlidingPixels::Make(*Kept, ViewWidth, ViewHeight, true);
            Under->Size(ViewWidth, ViewHeight);
            Under->Left = MCSavedUnder::MCLeft{.Pixels = Kept->Pixels.get(), .Box = View()};
            MCRenderer::SaveUnder(*Kept, Under);
            _Seen = Under->Changes.Look();
        }

        ~MCTwoWorlds() { MCRenderer::SaveUnder(*Kept, nullptr); }

        MCTwoWorlds(const MCTwoWorlds&) = delete;
        MCTwoWorlds& operator=(const MCTwoWorlds&) = delete;

        /// <summary>The view pans to (<paramref name="x"/>, <paramref name="y"/>) of the map, as far as it goes.</summary>
        void Look(int32_t x, int32_t y)
        {
            const int32_t nextX = std::clamp(x, 0, ScreenWidth - Width);
            const int32_t nextY = std::clamp(y, 0, ScreenHeight - Height);
            _MovedX += X - nextX;
            _MovedY += Y - nextY;
            X = nextX;
            Y = nextY;
        }

        /// <summary>
        /// The view zooms to <paramref name="width"/> x <paramref name="height"/> of the map, its middle where it was as far
        /// as the map goes: the kept world made that size as MCViewWindow makes it, with its picture or, where that would
        /// be less than half of it, without (the next frame is drawn whole).
        /// </summary>
        void Zoom(int32_t width, int32_t height)
        {
            const auto middle = [](int32_t size) { return (size - 1) / 2; };
            const int32_t across = middle(width) - middle(Width);
            const int32_t down = middle(height) - middle(Height);

            if (Under->Resize(*Kept, width, height, across, down))
            {
                ++Zoomed;
            }
            else
            {
                MCSlidingPixels::Make(*Kept, width, height, true);
                MCRenderer::Cleared(*Kept);
                ++Remade;
            }

            Plain = MCWindow::Make(width, height);
            Width = width;
            Height = height;
            Look(X - across, Y - down);
        }

        /// <summary>The map's ground turns another colour in <paramref name="box"/> of it.</summary>
        void Change(const MCRect& box, uint8_t color)
        {
            VfxPaneWipe(MCPane{_Map, box.X0, box.Y0, box.X1, box.Y1}, color);
            _Boxes.push_back(box);
        }

        /// <summary><paramref name="draw"/> made on both, at its place on the map.</summary>
        void Draw(const MCDraw& draw) const
        {
            for (const std::shared_ptr<MCWindow>& world : {Kept, Plain})
            {
                const auto view = std::make_shared<MCWindow>();
                view->XMax = ScreenWidth - 1;
                view->YMax = ScreenHeight - 1;
                view->View = MCView{.Target = world, .OriginX = -X, .OriginY = -Y, .Scissor = View()};
                draw(view);
            }
        }

        /// <summary>The frame's ground: kept, or drawn whole when <paramref name="whole"/> (or when what's kept was lost).</summary>
        void Ground(bool whole)
        {
            Copy(*Plain, View());
            const bool kept = !whole && !Under->Lost();

            if (!kept)
            {
                if (!Under->Fits(*Kept))
                {
                    Under->Size(Width, Height);
                }

                Under->Drop();
                Under->Changes.MarkAll();
                Copy(*Kept, View());
            }
            else
            {
                // The strips a pan or a zoom uncovered round what's kept, and what changed of the ground.
                const MCSavedUnder::MCLeft& left = Under->Left;
                const int32_t panX = _MovedX - left.MovedX;
                const int32_t panY = _MovedY - left.MovedY;
                const MCRect box = MCCommonBox(
                    MCRect{left.Box.X0 + panX, left.Box.Y0 + panY, left.Box.X1 + panX, left.Box.Y1 + panY}, View());

                if (panX != 0 || panY != 0)
                {
                    MCSlidingPixels::Move(*Kept, panX, panY);
                    Under->Move(panX, panY);
                    Under->Changes.MarkAll();
                }

                Lay(MCRect{0, 0, Width - 1, box.Y0 - 1});
                Lay(MCRect{0, box.Y1 + 1, Width - 1, Height - 1});
                Lay(MCRect{0, box.Y0, box.X0 - 1, box.Y1});
                Lay(MCRect{box.X1 + 1, box.Y0, Width - 1, box.Y1});

                for (const MCRect& changed : _Boxes)
                {
                    Lay(MCRect{changed.X0 - X, changed.Y0 - Y, changed.X1 - X, changed.Y1 - Y});
                }
            }

            _Boxes.clear();
            _MovedX = 0;
            _MovedY = 0;
            Under->Left = MCSavedUnder::MCLeft{.Pixels = Kept->Pixels.get(), .Box = View()};
            Under->On = true;
            Under->Kept = kept;
        }

        /// <summary>A frame: the ground, then <paramref name="draws"/> held back on the one, made on the other; then both the same.</summary>
        void Frame(std::span<const MCDraw> draws, bool whole, std::string_view what)
        {
            Ground(whole);

            {
                const MCKeptWorld kept(Kept);

                for (const MCDraw& draw : draws)
                {
                    Draw(draw);
                }
            }

            Same(what);
        }

        /// <summary>
        /// Whether the two worlds are alike (<paramref name="what"/> says which when not), the kept one's ground the map's,
        /// and every pixel changed since the last look marked.
        /// </summary>
        void Same(std::string_view what)
        {
            Alike(*Kept, *Plain, what, "as drawn whole");
            const std::shared_ptr<MCWindow> ground = MCWindow::Make(Width, Height);
            const std::shared_ptr<MCWindow> bare = MCWindow::Make(Width, Height);
            Copy(*ground, View());
            Under->CopyGround(*Kept, *bare);
            Alike(*bare, *ground, what, "over the map's ground");

            if (!Under->Changes.AllSince(_Seen))
            {
                Under->Changes.EachRunSince(
                    _Seen,
                    [this](int32_t row, int32_t first, int32_t last)
                    {
                        const MCRect run = MCCommonBox(MCChangedCells::BoxOf(row, first, last), Under->Grid().Window());

                        for (int32_t y = run.Y0; y <= run.Y1; ++y)
                        {
                            const auto from = Plain->Bytes().subspan(static_cast<size_t>(y * Width + run.X0),
                                                                     static_cast<size_t>(run.X1 - run.X0 + 1));
                            std::ranges::copy(from, _Then.begin() + y * Width + run.X0);
                        }
                    });
                const auto at = std::ranges::mismatch(_Then, Plain->Bytes()).in1 - _Then.begin();

                if (at != std::ssize(_Then))
                {
                    FAIL(std::format("{}: pixel ({}, {}) changed, unmarked", what, at % Width, at / Width));
                }
            }

            _Then.assign(Plain->Bytes().begin(), Plain->Bytes().end());
            _Seen = Under->Changes.Look();
        }

        std::shared_ptr<MCWindow> Kept = std::make_shared<MCWindow>();
        std::shared_ptr<MCWindow> Plain = MCWindow::Make(ViewWidth, ViewHeight);
        std::shared_ptr<MCSavedUnder> Under = std::make_shared<MCSavedUnder>();
        /// <summary>The map's pixel at the worlds' corner, and the worlds' size.</summary>
        int32_t X = 0;
        int32_t Y = 0;
        int32_t Width = ViewWidth;
        int32_t Height = ViewHeight;
        /// <summary>The zooms that kept the picture, and those that didn't.</summary>
        int64_t Zoomed = 0;
        int64_t Remade = 0;

    private:
        /// <summary>All of a world.</summary>
        MCRect View() const { return MCRect{0, 0, Width - 1, Height - 1}; }

        /// <summary>The map's ground copied into <paramref name="box"/> of <paramref name="world"/>.</summary>
        void Copy(MCWindow& world, const MCRect& box) const
        {
            for (int32_t y = box.Y0; y <= box.Y1; ++y)
            {
                const auto row = _Map->Bytes().subspan(static_cast<size_t>((Y + y) * ScreenWidth + X + box.X0),
                                                       static_cast<size_t>(std::max(box.X1 - box.X0 + 1, 0)));
                std::ranges::copy(row, world.Bytes().begin() + y * Width + box.X0);
            }
        }

        /// <summary>The kept world's ground drawn in <paramref name="box"/> of it, as MCKeptGround draws one.</summary>
        void Lay(const MCRect& box)
        {
            const MCRect cut = MCCommonBox(box, Under->Grid().Window());

            if (!MCIsEmpty(cut))
            {
                Under->PutBack(*Kept, cut);
                Under->Changes.Mark(cut);
                Copy(*Kept, cut);
            }
        }

        static void Alike(const MCWindow& one, const MCWindow& other, std::string_view what, std::string_view as)
        {
            const std::span<const uint8_t> bytes = one.Bytes();
            const auto at = std::ranges::mismatch(bytes, other.Bytes()).in1 - bytes.begin();

            if (at != std::ssize(bytes))
            {
                const int32_t width = one.XMax + 1;
                FAIL(std::format("{}: pixel ({}, {}) isn't {}", what, at % width, at / width, as));
            }
        }

        std::shared_ptr<MCWindow> _Map = MCWindow::Make(ScreenWidth, ScreenHeight);
        std::vector<MCRect> _Boxes;
        int32_t _MovedX = 0;
        int32_t _MovedY = 0;
        std::vector<uint8_t> _Then = std::vector<uint8_t>(static_cast<size_t>(ViewWidth) * ViewHeight);
        MCChangedCells::MCSeen _Seen;
    };

    /// <summary>A shape table of one box of <paramref name="color"/> (each colour's as many bytes).</summary>
    std::vector<uint8_t> PlainShape(uint8_t color)
    {
        constexpr int32_t Width = 50;
        constexpr int32_t Height = 30;
        std::vector<uint8_t> rows;

        for (int32_t row = 0; row < Height; ++row)
        {
            rows.insert(rows.end(), {uint8_t{Width << 1}, color, uint8_t{0}});
        }

        const MCTestShapes::TableFrame frame{0, 0, Width, Height, rows};
        return MCTestShapes::FramesTable(std::span(&frame, 1));
    }

    /// <summary>
    /// The held draws made with <paramref name="helpers"/> helpers for a while, however few pixels they write; then as they
    /// were before.
    /// </summary>
    class MCSharedAs
    {
    public:
        explicit MCSharedAs(size_t helpers) : _Before(MCDrawRecorder::ShareAs({.Helpers = helpers, .LeastPixels = 1}))
        {
        }

        ~MCSharedAs() { MCDrawRecorder::ShareAs(_Before); }
        MCSharedAs(const MCSharedAs&) = delete;
        MCSharedAs& operator=(const MCSharedAs&) = delete;

    private:
        MCDrawRecorder::MCBands _Before;
    };

    /// <summary>No helper can start while this lives.</summary>
    class MCThreadsRefused
    {
    public:
        MCThreadsRefused() { MCWorkers::RefuseThreads(true); }
        ~MCThreadsRefused() { MCWorkers::RefuseThreads(false); }
        MCThreadsRefused(const MCThreadsRefused&) = delete;
        MCThreadsRefused& operator=(const MCThreadsRefused&) = delete;
    };

    /// <summary>
    /// Frames of random draws standing on a map, a few of them changed, added or taken away from one to the next, the view
    /// still, panning a little or far, zooming in and out by a few pixels or many, the ground changing in places or drawn
    /// whole, something drawn on the world outside the frame's holding: the kept world is the one drawn whole, every frame,
    /// its saved ground the map's, with <paramref name="helpers"/> helpers sharing the draws.
    /// </summary>
    void KeptAsDrawnWhole(size_t helpers)
    {
        constexpr int32_t Runs = 12;
        constexpr int32_t Frames = 80;
        constexpr size_t DrawsAtFirst = 30;
        constexpr auto HelperWait = std::chrono::seconds(30);
        const MCSharedAs shared(helpers);
        std::mt19937 dice(22'12'2026);
        const MCBlendForTest blend;
        const MCStock stock(dice);
        const MCKeptDrawsCounts before = MCKeptWorld::Counts();
        int64_t zoomed = 0;
        int64_t remade = 0;

        for (int32_t run = 0; run < Runs; ++run)
        {
            MCTwoWorlds worlds(dice);
            std::vector<MCDraw> draws;

            while (draws.size() < DrawsAtFirst)
            {
                draws.push_back(SomeDraw(stock, dice));
            }

            for (int32_t frame = 0; frame < Frames; ++frame)
            {
                const auto at = draws.begin() + UpTo(dice, static_cast<int32_t>(std::ssize(draws)) - 1);

                switch (dice() % 8)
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
                        if (draws.size() > 3)
                        {
                            draws.erase(at);
                        }

                        break;
                    }
                    case 3:
                    {
                        // Before the frame: gone under the ground's boxes or drawn again as it was.
                        if (frame > 0)
                        {
                            worlds.Draw(SomeDraw(stock, dice));
                        }

                        break;
                    }
                    case 4:
                    {
                        const MCRect box = SomeBox(dice, 40, 40);
                        worlds.Change(MCCommonBox(box, MCRect{0, 0, ScreenWidth - 1, ScreenHeight - 1}),
                                      static_cast<uint8_t>(dice()));
                        break;
                    }
                    default:
                    {
                        break;
                    }
                }

                // Every other few frames the view pans, now and then far.
                if (frame / 10 % 2 == 1)
                {
                    const int32_t most = dice() % 8 == 0 ? 90 : 7;
                    worlds.Look(worlds.X + UpTo(dice, 2 * most) - most, worlds.Y + UpTo(dice, 2 * most) - most);
                }

                // ... and in others it zooms, now and then far; panning too, some of the time.
                if (frame / 10 % 4 >= 2)
                {
                    const int32_t most = dice() % 8 == 0 ? 80 : 9;
                    const auto next = [&dice, most](int32_t size, int32_t least, int32_t largest)
                    { return std::clamp(size + UpTo(dice, 2 * most) - most, least, largest); };

                    for (int32_t sizes = 1 + UpTo(dice, 1); sizes > 0; --sizes)
                    {
                        worlds.Zoom(next(worlds.Width, 60, ScreenWidth), next(worlds.Height, 40, ScreenHeight));
                    }
                }

                const bool whole = frame == 0 || dice() % 25 == 0;
                worlds.Frame(draws, whole, std::format("run {}, frame {}{}", run, frame, whole ? ", whole" : ""));
            }

            zoomed += worlds.Zoomed;
            remade += worlds.Remade;
        }

        const MCKeptDrawsCounts& now = MCKeptWorld::Counts();
        std::cout << std::format("    {} the same, {} in part, {} whole, {:.0f}% drawn; {} zooms kept, {} not\n",
                                 now.Same - before.Same, now.Part - before.Part, now.Whole - before.Whole,
                                 100.0 * static_cast<double>(now.Drawn - before.Drawn) /
                                     static_cast<double>(std::max<int64_t>(now.Pixels - before.Pixels, 1)),
                                 zoomed, remade);
        CHECK(zoomed > Frames);
        CHECK(remade > 0);
        CHECK(now.Same - before.Same > Frames);
        CHECK(now.Part - before.Part > Frames);
        CHECK_EQ(now.Settled, before.Settled);
        CHECK_EQ(now.Different, before.Different);

        if (helpers == 0)
        {
            CHECK_EQ(now.Banded, before.Banded);
            CHECK_EQ(now.Helped, before.Helped);
        }
        else
        {
            CHECK(now.Banded - before.Banded > Frames);
            CHECK(now.RowsKnown > before.RowsKnown);
            // Which thread takes a band is chance, and a busy machine may keep the helpers waiting: until one has drawn.
            MCTwoWorlds worlds(dice);
            std::vector<MCDraw> draws;

            while (draws.size() < DrawsAtFirst)
            {
                draws.push_back(SomeDraw(stock, dice));
            }

            worlds.Frame(draws, true, "for a helper, the first");

            for (const auto end = std::chrono::steady_clock::now() + HelperWait;
                 now.Helped == before.Helped && std::chrono::steady_clock::now() < end;)
            {
                std::ranges::reverse(draws);
                worlds.Frame(draws, false, "for a helper");
            }

            CHECK(now.Helped > before.Helped);
        }
    }
}

TEST_CASE("platform: the kept world is the world drawn whole, however its draws change and the view pans and zooms")
{
    KeptAsDrawnWhole(0);
}

TEST_CASE("platform: the kept world is the world drawn whole with a helper sharing the draws")
{
    KeptAsDrawnWhole(1);
}

TEST_CASE("platform: the kept world is the world drawn whole with two helpers sharing the draws")
{
    KeptAsDrawnWhole(2);
}

/// <summary>
/// A shape's bytes changed, or its block gone and its memory used again, in the middle of a frame that holds draws of it: they
/// are made first, by the helpers too, as it was; the draws after it are of the new bytes.
/// </summary>
TEST_CASE("platform: a shape changed or gone while the kept world holds it is drawn as it was")
{
    constexpr uint8_t First = 3;
    constexpr uint8_t Second = 4;
    std::mt19937 dice(94);
    const MCSharedAs shared(2);
    MCTwoWorlds worlds(dice);
    MCRegistered shape(PlainShape(First), MCDataKind::Shapes);
    const auto at = [&shape](int32_t x, int32_t y)
    { return [&shape, x, y](const auto& w) { VfxShapeDraw(MCPane::Over(w), shape.Bytes, 0, x, y); }; };
    // (Each draw is made on the kept world, then on the plain one: what it changes the first time stays the second.)
    const MCDraw changes = [&shape](const auto& /*w*/)
    {
        MCRenderer::BeforeChange();
        std::ranges::copy(PlainShape(Second), shape.Bytes.begin());
        MCRenderer::DataChanged(shape.Bytes);
    };

    const MCDraw goes = [&shape](const auto& /*w*/)
    {
        MCRenderer::UnregisterData(std::span(shape.Bytes).first(1));
        std::ranges::copy(PlainShape(First), shape.Bytes.begin());
        MCRenderer::RegisterData(shape.Bytes, MCDataKind::Shapes);
    };

    const MCKeptDrawsCounts& now = MCKeptWorld::Counts();
    worlds.Frame(std::vector<MCDraw>{at(10, 10), at(40, 30)}, true, "the first");

    const std::array<std::pair<std::string_view, MCDraw>, 2> cases = {
        {{"its bytes changed", changes}, {"its block gone", goes}}};

    for (const auto& [what, change] : cases)
    {
        const int64_t settled = now.Settled;
        const int64_t known = now.RowsKnown;
        worlds.Frame(std::vector<MCDraw>{at(12, 14), at(44, 33), change, at(70, 60)}, false, what);
        CHECK_EQ(now.Settled - settled, 1);
        CHECK(now.RowsKnown > known);
        worlds.Frame(std::vector<MCDraw>{at(12, 14), at(44, 33)}, false, std::format("after {}", what));
    }
}

/// <summary>
/// The system refuses a thread: the held draws are made on the game's thread alone, the same picture, and no helper is
/// asked for again.
/// </summary>
TEST_CASE("platform: the kept world is drawn on one thread where no helper can start")
{
    std::mt19937 dice(7);
    const MCBlendForTest blend;
    const MCStock stock(dice);
    const MCSharedAs shared(2);
    MCTwoWorlds worlds(dice);
    std::vector<MCDraw> draws;

    for (int32_t draw = 0; draw < 40; ++draw)
    {
        draws.push_back(SomeDraw(stock, dice));
    }

    const int64_t helped = MCKeptWorld::Counts().Helped;

    {
        const MCThreadsRefused refused;
        worlds.Frame(draws, true, "refused");
        worlds.Frame(draws, false, "refused, drawn again");
    }

    const int64_t banded = MCKeptWorld::Counts().Banded;
    std::ranges::reverse(draws);
    worlds.Frame(draws, false, "after");
    CHECK_EQ(MCKeptWorld::Counts().Banded, banded);
    CHECK_EQ(MCKeptWorld::Counts().Helped, helped);
}

/// <summary>
/// A pan over a map where nothing changes draws again only what stands along the edges it uncovers.
/// </summary>
TEST_CASE("platform: what stands on the kept world moves with it as the view pans")
{
    std::mt19937 dice(3);
    const MCBlendForTest blend;
    const MCStock stock(dice);
    MCTwoWorlds worlds(dice);
    // Trees in rows across the map (shapes, cut to what's drawn again).
    const auto tree = [&stock](int32_t x, int32_t y)
    { return [&stock, x, y](const auto& w) { VfxShapeDraw(MCPane::Over(w), stock.Shape.Bytes, 0, x, y); }; };
    std::vector<MCDraw> draws;

    for (int32_t y = -10; y < ScreenHeight; y += 45)
    {
        for (int32_t x = -20; x < ScreenWidth; x += 55)
        {
            draws.emplace_back(tree(x, y));
        }
    }

    worlds.Frame(draws, true, "the first");
    worlds.Frame(draws, false, "the second, all of it drawn again");
    const MCKeptDrawsCounts& now = MCKeptWorld::Counts();
    const int64_t same = now.Same;
    worlds.Frame(draws, false, "the same");
    CHECK_EQ(now.Same - same, 1);

    constexpr int32_t Pans = 40;
    const int64_t drawn = now.Drawn;
    const int64_t pixels = now.Pixels;

    for (int32_t pan = 1; pan <= Pans; ++pan)
    {
        worlds.Look(pan * 2, pan);
        worlds.Frame(draws, false, std::format("pan {}", pan));
    }

    // (The edges uncovered lie in a column or two of 32 x 32 cells, and a row or two, of the window's six by four.)
    CHECK((now.Drawn - drawn) * 2 < now.Pixels - pixels);
    CHECK_EQ(now.Pixels - pixels, int64_t{Pans} * ViewWidth * ViewHeight);
}

/// <summary>
/// A zoom over a map where nothing changes, in or out by odd and even sizes, draws again only what stands along the edges
/// it uncovers or cuts.
/// </summary>
TEST_CASE("platform: what stands on the kept world stays as the view zooms")
{
    std::mt19937 dice(5);
    const MCBlendForTest blend;
    const MCStock stock(dice);
    MCTwoWorlds worlds(dice);
    std::vector<MCDraw> draws;

    for (int32_t y = -10; y < ScreenHeight; y += 45)
    {
        for (int32_t x = -20; x < ScreenWidth; x += 55)
        {
            draws.emplace_back([&stock, x, y](const auto& w)
                               { VfxShapeDraw(MCPane::Over(w), stock.Shape.Bytes, 0, x, y); });
        }
    }

    worlds.Look((ScreenWidth - ViewWidth) / 2, (ScreenHeight - ViewHeight) / 2);
    worlds.Frame(draws, true, "the first");
    worlds.Frame(draws, false, "the second, all of it drawn again");
    const MCKeptDrawsCounts& now = MCKeptWorld::Counts();
    const int64_t drawn = now.Drawn;
    const int64_t pixels = now.Pixels;
    constexpr std::array<std::pair<int32_t, int32_t>, 4> Steps = {{{1, 1}, {2, 2}, {3, 1}, {2, 3}}};
    constexpr int32_t Zooms = 40;

    for (int32_t zoom = 0; zoom < Zooms; ++zoom)
    {
        const auto [across, down] = Steps[static_cast<size_t>(zoom) % Steps.size()];
        const int32_t way = zoom < Zooms / 2 ? 1 : -1;
        worlds.Zoom(worlds.Width + way * across, worlds.Height + way * down);
        worlds.Frame(draws, false, std::format("zoom {}", zoom));
    }

    CHECK_EQ(worlds.Zoomed, Zooms);
    CHECK((now.Drawn - drawn) * 2 < now.Pixels - pixels);
}

/// <summary>
/// A draw that can't be held, or the world read, in the middle of a frame: what was held back is made, the rest comes
/// over it, and the next frames are right and kept again. A shape's bytes changed between frames, or the blend, draws
/// what reads them again.
/// </summary>
TEST_CASE("platform: the kept world draws what it held back before what it reads changes")
{
    std::mt19937 dice(2026);
    const MCBlendForTest blend;
    const MCStock stock(dice);
    MCTwoWorlds worlds(dice);
    MCRegistered changing(PlainShape(3), MCDataKind::Shapes);
    const std::vector<uint8_t> unregistered = SomeShape(60, 30, false, dice);
    const MCDraw shape = [&](const auto& w) { VfxShapeDraw(MCPane::Over(w), stock.Shape.Bytes, 0, 40, 50); };
    const MCDraw other = [&](const auto& w) { VfxShapeDraw(MCPane::Over(w), changing.Bytes, 0, 60, 20); };
    const MCDraw blended = [](const auto& w) { AGEllipseFill(MCPane::Over(w), 90, 70, 40, 30, BlendedColor); };
    const std::array<MCDraw, 3> still = {shape, other, blended};
    const MCKeptDrawsCounts& now = MCKeptWorld::Counts();

    const auto settles = [&](std::string_view what, const MCDraw& draw)
    {
        const int64_t settled = now.Settled;
        const std::array<MCDraw, 5> draws = {shape, blended, draw, other, shape};
        worlds.Frame(draws, false, what);
        CHECK_EQ(now.Settled - settled, 1);
        worlds.Frame(still, false, std::format("after {}", what));
        const int64_t same = now.Same;
        worlds.Frame(still, false, std::format("after {}, again", what));
        CHECK_EQ(now.Same - same, 1);
    };

    worlds.Frame(still, true, "the first");
    settles("a shape nobody registered",
            [&](const auto& w) { VfxShapeDraw(MCPane::Over(w), unregistered, 0, 20, 30); });
    settles("the world read", [](const auto& w) { MCRenderer::BeforeRead(w->View->Target->Bytes()); });

    const auto drawsAgain = [&](std::string_view what)
    {
        const int64_t part = now.Part;
        const int64_t same = now.Same;
        worlds.Frame(still, false, what);
        CHECK_EQ(now.Part - part, 1);
        worlds.Frame(still, false, std::format("{}, again", what));
        CHECK_EQ(now.Same - same, 1);
    };

    std::ranges::copy(PlainShape(4), changing.Bytes.begin());
    MCRenderer::DataChanged(changing.Bytes);
    drawsAgain("a shape's bytes changed");
    MCRenderer::BeforeChange();
    std::ranges::reverse(AlphaTable);
    MCRenderer::AlphaTableChanged();
    // (The ground may have been blended through it too.)
    CHECK(worlds.Under->Lost());
    worlds.Frame(still, true, "the blend changed");
}
