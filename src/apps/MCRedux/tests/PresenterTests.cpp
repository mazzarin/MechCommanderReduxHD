#include "stdafx.h"
#include "MCTest.h"
#include "RemadeScreens.h"
#include "TestGame.h"
#include "ScreenInput.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
#include "camera/MCViewWindow.h"
#include "platform/MCManualClock.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiInput.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCUpdateDisplay.h"
#include "iface/MCBattleModel.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCWorkers.h"
#include "logistics/MCPrefsScreen.h"
#include "logistics/MCSettingsModel.h"
#include "main/MCGameContext.h"
#include "main/MCLogistics.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "network/MCMultiPlayer.h"
#include "lib/MCFatal.h"
#include "platform/MCChangedBoxes.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCFrameComposer.h"
#include "platform/MCFrameLog.h"
#include "platform/MCInput.h"
#include "platform/MCPresenter.h"
#include "platform/MCRegisteredBlock.h"
#include "platform/MCRenderer.h"
#include "platform/MCSavedUnder.h"
#include "platform/MCSdlDirect3D.h"
#include "platform/MCUiGpu.h"
#include "platform/MCVulkanPresenter.h"
#include "platform/MCWin32Defs.h"
#include "platform/MCWindowShade.h"
#include "sprite/MCSceneLights.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"

#include <algorithm>
#include <atomic>
#include <random>
#include <thread>
#include <vector>

namespace
{
    bool SameViewport(const MCViewport& actual, const MCViewport& expected)
    {
        return actual.X == expected.X && actual.Y == expected.Y && actual.W == expected.W && actual.H == expected.H;
    }

    /// <summary>
    /// Points of the shown view mapped to the window and back land on the same logical pixel (the mouse goes where
    /// the cursor is drawn).
    /// </summary>
    void CheckMouseRoundTrip(const MCDisplay& display)
    {
        const SDL_Rect view = display.View();

        for (const auto& [x, y] :
             {std::pair{0, 0}, std::pair{view.w / 2, view.h / 3}, std::pair{view.w - 1, view.h - 1}})
        {
            MCTest::Scope scope(std::format("({}, {})", x, y));
            float windowX = 0.0f;
            float windowY = 0.0f;
            display.LogicalToWindow(static_cast<float>(view.x + x) + 0.5f, static_cast<float>(view.y + y) + 0.5f,
                                    windowX, windowY);
            float logicalX = 0.0f;
            float logicalY = 0.0f;
            CHECK(display.WindowToLogical(windowX, windowY, logicalX, logicalY));
            CHECK_EQ(static_cast<int>(std::floor(logicalX)), view.x + x);
            CHECK_EQ(static_cast<int>(std::floor(logicalY)), view.y + y);
            // As the mouse reads it: at the middle of the window pixel it's in.
            CHECK(display.PixelToLogical(windowX, windowY, logicalX, logicalY));
            CHECK_EQ(static_cast<int>(std::floor(logicalX)), view.x + x);
            CHECK_EQ(static_cast<int>(std::floor(logicalY)), view.y + y);
        }
    }

    /// <summary>
    /// The mouse moved to each window pixel across the window's middle row and down its middle column (but a few at the
    /// edges, where the edge guard may keep it off): the cursor is on the screen pixel shown at that window pixel's
    /// middle (<see cref="MCDisplay::PixelToLogical"/>).
    /// </summary>
    /// <returns>How many of them aren't the screen pixel under the window pixel's left or top edge.</returns>
    int CheckMousePicksPixelMiddles(const MCDisplay& display)
    {
        constexpr int EdgeKept = 8;
        int pixelWidth = 0;
        int pixelHeight = 0;
        REQUIRE(SDL_GetWindowSizeInPixels(&display.Window(), &pixelWidth, &pixelHeight));
        const float density = SDL_GetWindowPixelDensity(&display.Window());
        REQUIRE(density > 0.0f);
        const SDL_Rect view = display.View();
        int edgePicksOther = 0;

        for (const bool across : {true, false})
        {
            const int most = across ? pixelWidth : pixelHeight;

            for (int at = EdgeKept; at < most - EdgeKept; ++at)
            {
                const float windowX = static_cast<float>(across ? at : pixelWidth / 2) / density;
                const float windowY = static_cast<float>(across ? pixelHeight / 2 : at) / density;
                SDL_Event motion{};
                motion.type = SDL_EVENT_MOUSE_MOTION;
                motion.motion.windowID = SDL_GetWindowID(&display.Window());
                motion.motion.x = windowX;
                motion.motion.y = windowY;
                MCInput::HandleEvent(motion);
                const MCPoint cursor = MCInput::GetCursorPos();
                float middleX = 0.0f;
                float middleY = 0.0f;
                display.PixelToLogical(windowX, windowY, middleX, middleY);
                float edgeX = 0.0f;
                float edgeY = 0.0f;
                display.WindowToLogical(windowX, windowY, edgeX, edgeY);
                const auto pick = [](float logical, int first, int size)
                { return std::clamp(static_cast<int>(std::floor(logical)), first, first + size - 1); };
                MCTest::Scope scope(
                    std::format("window pixel {},{}", across ? at : pixelWidth / 2, across ? pixelHeight / 2 : at));
                CHECK_EQ(cursor.x, pick(middleX, view.x, view.w));
                CHECK_EQ(cursor.y, pick(middleY, view.y, view.h));
                edgePicksOther +=
                    pick(edgeX, view.x, view.w) != cursor.x || pick(edgeY, view.y, view.h) != cursor.y ? 1 : 0;
            }
        }

        return edgePicksOther;
    }

    /// <summary>The frame read back from the presenter is the CPU's composite through the shown palette.</summary>
    void CheckReadFrame(MCDisplay& display)
    {
        const auto read = display.ReadFrame();
        REQUIRE(read.has_value());
        const std::vector<uint8_t> composed = display.ComposeScreen();
        REQUIRE_EQ(read->size(), composed.size());
        SDL_Color colors[256];
        display.GetShownColors(colors);
        int32_t different = 0;

        for (size_t i = 0; i < composed.size(); i++)
        {
            const SDL_Color& expected = colors[composed[i]];
            const SDL_Color& actual = (*read)[i];

            if (expected.r != actual.r || expected.g != actual.g || expected.b != actual.b)
            {
                different++;
            }
        }

        CHECK_EQ(different, 0);
    }

    /// <summary>
    /// Port-only (Redux HD): with no frame log open, the frames' wait to be shown is timed for the reports' freezes
    /// (MCFrameLog::ShowScope), on the game's thread alone: by a clock that moves on each time it's read.
    /// </summary>
    void CheckShowWait(MCDisplay& display)
    {
        constexpr int32_t Frames = 3;
        const std::thread::id game = std::this_thread::get_id();
        std::atomic<uint64_t> ticks = 0;
        std::atomic<bool> readElsewhere = false;
        CHECK(!MCFrameLog::Enabled());
        MCFrameLog::SetClockForTests(
            [game, &ticks, &readElsewhere]
            {
                if (std::this_thread::get_id() != game)
                {
                    readElsewhere = true;
                }

                return ++ticks;
            });

        // Timed while it's asked, and no clock read while it isn't.
        for (const bool timed : {true, false})
        {
            MCFrameLog::TimeWaits(timed);

            for (int32_t frame = 0; frame < Frames; frame++)
            {
                MCTestGame::RunFrame(1.0f / 15.0f);
                MCFrameLog::TakeWaits();
                const uint64_t before = ticks;
                CHECK(display.Present().has_value());
                display.ShowPresented();
                CHECK_EQ(ticks > before, timed);
                CHECK_EQ(MCFrameLog::TakeWaits().ShowMilliseconds > 0.0, timed);
            }
        }

        MCFrameLog::SetClockForTests(nullptr);
        CHECK(!readElsewhere);
    }

    /// <summary>
    /// The screen fade (the scene fades between screens) darkens the frame as shown, whatever was drawn: each component
    /// loses the fade's levels, down to black, and the frame comes back when the fade is lifted.
    /// </summary>
    void CheckFade(MCDisplay& display)
    {
        const auto unfaded = display.ReadFrame();
        REQUIRE(unfaded.has_value());

        for (const int levels : {100, 255})
        {
            MCTest::Scope scope(std::format("fade {}", levels));
            display.SetFade(levels);
            const auto faded = display.ReadFrame();
            REQUIRE(faded.has_value());
            REQUIRE_EQ(faded->size(), unfaded->size());
            int32_t different = 0;

            for (size_t i = 0; i < unfaded->size(); i++)
            {
                const SDL_Color& before = (*unfaded)[i];
                const SDL_Color& after = (*faded)[i];

                if (after.r != std::max(before.r - levels, 0) || after.g != std::max(before.g - levels, 0) ||
                    after.b != std::max(before.b - levels, 0))
                {
                    different++;
                }
            }

            CHECK_EQ(different, 0);
        }

        display.SetFade(0);
        const auto lifted = display.ReadFrame();
        REQUIRE(lifted.has_value());
        REQUIRE_EQ(lifted->size(), unfaded->size());
        CHECK(std::memcmp(lifted->data(), unfaded->data(), unfaded->size() * sizeof(SDL_Color)) == 0);
    }
}

/// <summary>
/// The shown view is fitted into the window as SDL's logical presentation fits it: letterboxed and centred, by whole
/// multiples when asked, or stretched over the whole window.
/// </summary>
TEST_CASE("presenter: the view is letterboxed, integer-scaled or stretched into the window")
{
    CHECK(SameViewport(MCPresentViewport(1920, 1080, 640, 480, {}), MCViewport{240.0f, 0.0f, 1440.0f, 1080.0f}));
    CHECK(SameViewport(MCPresentViewport(1280, 1024, 640, 480, {}), MCViewport{0.0f, 32.0f, 1280.0f, 960.0f}));
    CHECK(SameViewport(MCPresentViewport(1280, 960, 640, 480, {}), MCViewport{0.0f, 0.0f, 1280.0f, 960.0f}));

    MCPresentation integer;
    integer.IntegerScale = true;
    CHECK(SameViewport(MCPresentViewport(1920, 1080, 640, 480, integer), MCViewport{320.0f, 60.0f, 1280.0f, 960.0f}));
    // Smaller than the view: shown at 1x, centred (cut off at the edges).
    CHECK(SameViewport(MCPresentViewport(600, 400, 640, 480, integer), MCViewport{-20.0f, -40.0f, 640.0f, 480.0f}));

    MCPresentation stretch;
    stretch.Stretch = true;
    stretch.IntegerScale = true;
    CHECK(SameViewport(MCPresentViewport(1920, 1080, 640, 480, stretch), MCViewport{0.0f, 0.0f, 1920.0f, 1080.0f}));

    // Nothing to show into, or nothing to show.
    CHECK(SameViewport(MCPresentViewport(0, 1080, 640, 480, {}), MCViewport{}));
    CHECK(SameViewport(MCPresentViewport(1920, 1080, 0, 480, {}), MCViewport{}));
}

/// <summary>
/// A screen shown scaled up keeps its underlay at the output's resolution (GUiResolution under the window's
/// height): each output pixel shows the screen pixel under its centre, and where that is the key over the underlay,
/// the world pixel under the output pixel's own centre. A 4x2 screen at 8x4 with a 6x4 world under its right three
/// columns: the UI's pixels are doubled, the world's shown one for one, and a key outside the underlay stays the key.
/// </summary>
TEST_CASE("presenter: a scaled-up screen composites its underlay at the output's resolution")
{
    constexpr uint8_t Key = MCRenderer::UnderlayKey;
    const std::array<uint8_t, 8> screenPixels = {7, Key, Key, 9, Key, Key, 8, Key};
    auto world = std::make_shared<MCWindow>();
    world->Pixels = std::make_shared<uint8_t[]>(6 * 4);
    world->XMax = 5;
    world->YMax = 3;

    for (size_t i = 0; i < 6 * 4; i++)
    {
        world->Pixels[i] = static_cast<uint8_t>(100 + i);
    }

    MCWindow screen;
    MCUnderlay underlay;
    underlay.Rect = MCRect{1, 0, 3, 1};
    underlay.Source = world;
    const std::array<MCUnderlay, 1> underlays = {underlay};
    MCFrame frame{.Screen = screen};
    frame.Pixels = screenPixels;
    frame.Width = 4;
    frame.Height = 2;
    frame.View = SDL_Rect{0, 0, 4, 2};
    frame.Underlays = underlays;
    frame.OutputWidth = 8;
    frame.OutputHeight = 4;
    REQUIRE(frame.ScaledOutput());

    std::vector<uint8_t> composed;
    MCComposeScaled(frame, composed);
    const std::vector<uint8_t> expected = {
        7,   7,   100, 101, 102, 103, 9,   9,   //
        7,   7,   106, 107, 108, 109, 9,   9,   //
        Key, Key, 112, 113, 8,   8,   116, 117, //
        Key, Key, 118, 119, 8,   8,   122, 123,
    };

    CHECK(composed == expected);
}

namespace
{
    /// <summary>
    /// MCComposeScaled's rule taken pixel by pixel, as it was written before its rows were split between threads: the
    /// screen pixel under each output pixel's centre; where that's the key over an underlay, the underlay's pixel under
    /// it, mapped through the screen pixel's op.
    /// </summary>
    std::vector<uint8_t> ComposedPixelByPixel(const MCFrame& frame)
    {
        const int outputWidth = frame.OutputWidth;
        const int outputHeight = frame.OutputHeight;
        const SDL_Rect& view = frame.View;
        std::vector<uint8_t> pixels(static_cast<size_t>(outputWidth) * static_cast<size_t>(outputHeight));
        const double stepX = static_cast<double>(view.w) / outputWidth;
        const double stepY = static_cast<double>(view.h) / outputHeight;
        const auto screenX = [&](int x)
        { return view.x + std::min(static_cast<int>(std::floor((x + 0.5) * stepX)), view.w - 1); };
        const auto screenY = [&](int y)
        { return view.y + std::min(static_cast<int>(std::floor((y + 0.5) * stepY)), view.h - 1); };

        for (int y = 0; y < outputHeight; ++y)
        {
            for (int x = 0; x < outputWidth; ++x)
            {
                pixels[static_cast<size_t>(y * outputWidth + x)] =
                    frame.Pixels[static_cast<size_t>(screenY(y) * frame.Width + screenX(x))];
            }
        }

        for (const MCUnderlay& underlay : frame.Underlays)
        {
            const std::shared_ptr<const MCWindow> source = underlay.Source.lock();
            const MCRect& shown = underlay.Rect;
            const double left = (shown.X0 - view.x) / stepX;
            const double top = (shown.Y0 - view.y) / stepY;
            const double shownWidth = (shown.X1 - shown.X0 + 1) / stepX;
            const double shownHeight = (shown.Y1 - shown.Y0 + 1) / stepY;
            const int sourceWidth = source->XMax + 1;
            const int sourceHeight = source->YMax + 1;

            for (int y = 0; y < outputHeight; ++y)
            {
                for (int x = 0; x < outputWidth; ++x)
                {
                    uint8_t& pixel = pixels[static_cast<size_t>(y * outputWidth + x)];
                    const int sx = screenX(x);
                    const int sy = screenY(y);

                    if (sx < shown.X0 || sx > shown.X1 || sy < shown.Y0 || sy > shown.Y1 ||
                        pixel != MCRenderer::UnderlayKey)
                    {
                        continue;
                    }

                    const int u = std::clamp(static_cast<int>(std::floor((x + 0.5 - left) * sourceWidth / shownWidth)),
                                             0, sourceWidth - 1);
                    const int v = std::clamp(static_cast<int>(std::floor((y + 0.5 - top) * sourceHeight / shownHeight)),
                                             0, sourceHeight - 1);
                    uint8_t world = source->Pixels[static_cast<size_t>(v * sourceWidth + u)];

                    // (One of another size, kept as the window is sized again, isn't shown.)
                    if (source->Shade != nullptr && source->Shade->Width == sourceWidth &&
                        source->Shade->Height == sourceHeight)
                    {
                        const MCWindowShade& shade = *source->Shade;
                        const uint8_t table =
                            shade.TableOf(shade.Rows[static_cast<size_t>(v >> shade.CellShift)], u >> shade.CellShift);
                        world = shade.Tables[static_cast<size_t>(table) * shade.TableSize + world];
                    }

                    const uint8_t op = frame.Ops.empty() ? 0 : frame.Ops[static_cast<size_t>(sy * frame.Width + sx)];
                    pixel = MCRenderer::OpTables()[static_cast<size_t>(op) * 256 + world];
                }
            }
        }

        return pixels;
    }

    /// <summary>
    /// A shade for a window <paramref name="width"/> x <paramref name="height"/>: one of a few random tables everywhere, but
    /// for a patch of cells that name their own (as a headlight's ground does).
    /// </summary>
    std::shared_ptr<const MCWindowShade> RandomShade(int width, int height, std::mt19937& random)
    {
        constexpr int TableCount = 4;
        constexpr int PatchCells = 24;
        const auto up = [&random](int most) { return std::uniform_int_distribution<int>(0, most)(random); };
        MCWindowShade shade = MCWindowShade::Even(width, height, static_cast<uint8_t>(up(TableCount - 1)));
        // The same tables each time, so a shade differs from another in its cells alone at times.
        // (One set or another: the palette's change, the cells' numbers the same.)
        std::mt19937 tables(static_cast<unsigned>(up(4) == 0 ? 1 : 0));
        shade.Tables.resize(static_cast<size_t>(TableCount) * MCWindowShade::TableSize);
        std::ranges::generate(shade.Tables, [&] { return static_cast<uint8_t>(tables()); });
        const int across = (width + MCWindowShade::CellSize - 1) >> MCWindowShade::CellShift;
        const int firstRow = up(static_cast<int>(shade.Rows.size()) - 1);

        for (size_t row = static_cast<size_t>(firstRow);
             row < std::min(shade.Rows.size(), static_cast<size_t>(firstRow + PatchCells)); ++row)
        {
            const int first = up(across - 1);
            const int count = std::min(up(PatchCells), across - first);
            shade.Rows[row] = MCWindowShade::MCRow{.First = first, .Count = count, .At = shade.Own.size()};

            for (int cell = 0; cell < count; ++cell)
            {
                shade.Own.push_back(static_cast<uint8_t>(up(TableCount - 1)));
            }
        }

        return std::make_shared<const MCWindowShade>(std::move(shade));
    }

    /// <summary>A window of random pixels, <paramref name="width"/> x <paramref name="height"/>.</summary>
    std::shared_ptr<MCWindow> RandomWindow(int width, int height, std::mt19937& random)
    {
        auto window = std::make_shared<MCWindow>();
        window->Pixels = std::make_shared<uint8_t[]>(static_cast<size_t>(width) * static_cast<size_t>(height));
        window->XMax = width - 1;
        window->YMax = height - 1;
        std::uniform_int_distribution<int> byte(0, 255);

        for (size_t i = 0; i < static_cast<size_t>(width) * static_cast<size_t>(height); ++i)
        {
            window->Pixels[i] = static_cast<uint8_t>(byte(random));
        }

        return window;
    }
}

/// <summary>
/// Port-only (20 Dec, the HP laptop's software renderer): the composite's rows are taken a run at a time where the
/// screen's ops are none and an underlay shows at the output's resolution, and shared between threads; every pixel
/// comes out as the rule taken pixel by pixel gives it, at a whole and an uneven scale, the key and the ops anywhere
/// (a world pixel of the key's colour included), two underlays overlapping.
/// </summary>
TEST_CASE("presenter: a scaled-up composite in runs and threads is the composite taken pixel by pixel")
{
    constexpr uint8_t Key = MCRenderer::UnderlayKey;
    constexpr int ScreenWidth = 320;
    constexpr int ScreenHeight = 200;
    std::mt19937 random(20'12'2026);
    std::vector<uint8_t> screen(static_cast<size_t>(ScreenWidth) * ScreenHeight);
    std::vector<uint8_t> ops(screen.size(), 0);
    // (Registered as draw data, as a colour table's owner registers it: one that isn't is a fault, asserted.)
    const MCRegisteredBlock inverse(MCColorTable::extent, MCDataKind::Tables);

    for (size_t i = 0; i < inverse.Size(); ++i)
    {
        inverse.Bytes()[i] = static_cast<uint8_t>(255 - i);
    }

    const int64_t unregistered = MCRenderer::UnregisteredDraws();
    MCRenderer::ResetOpTables();
    const uint8_t inverted = MCRenderer::OpFor(MCColorTable(inverse.Bytes().first<MCColorTable::extent>()));
    REQUIRE(inverted != 0);
    CHECK_EQ(MCRenderer::UnregisteredDraws(), unregistered);
    std::uniform_int_distribution<int> percent(0, 99);

    for (size_t i = 0; i < screen.size(); ++i)
    {
        // Mostly the key (the world showing), the rest the interface; a band of rows and a corner have ops.
        screen[i] = percent(random) < 70 ? Key : static_cast<uint8_t>(percent(random));
        const auto x = static_cast<int>(i % ScreenWidth);
        const auto y = static_cast<int>(i / ScreenWidth);

        if ((y >= 150 && y < 170 && percent(random) < 50) || (x < 10 && y < 10))
        {
            ops[i] = inverted;
        }
    }

    MCWindow screenWindow;
    MCUnderlay world;
    MCUnderlay map;
    world.Rect = MCRect{0, 0, ScreenWidth - 1, 179};
    map.Rect = MCRect{200, 100, 299, 189};

    for (const auto& [outputWidth, outputHeight] : {std::pair{640, 400}, std::pair{800, 500}})
    {
        // The world at the output's resolution, as the camera draws it; the map smaller than it's shown.
        const auto worldWindow =
            RandomWindow(outputWidth, static_cast<int>(std::lround(180.0 * outputHeight / ScreenHeight)), random);
        const auto mapWindow = RandomWindow(64, 48, random);
        // The map shown through a shade, and the world at one of the sizes.
        mapWindow->Shade = RandomShade(64, 48, random);
        worldWindow->Shade =
            outputWidth == 800 ? RandomShade(worldWindow->XMax + 1, worldWindow->YMax + 1, random) : nullptr;
        world.Source = worldWindow;
        map.Source = mapWindow;
        const std::array<MCUnderlay, 2> underlays = {world, map};
        MCFrame frame{.Screen = screenWindow};
        frame.Pixels = screen;
        frame.Width = ScreenWidth;
        frame.Height = ScreenHeight;
        frame.View = SDL_Rect{0, 0, ScreenWidth, ScreenHeight};
        frame.Ops = ops;
        frame.Underlays = underlays;
        frame.OutputWidth = outputWidth;
        frame.OutputHeight = outputHeight;
        const std::vector<uint8_t> expected = ComposedPixelByPixel(frame);
        std::vector<uint8_t> alone;
        MCComposeScaled(frame, alone);
        CHECK(alone == expected);
        MCWorkers workers(1);
        std::vector<uint8_t> shared;
        MCComposeScaled(frame, shared, workers);
        CHECK(shared == expected);
    }

    MCRenderer::ResetOpTables();
}

/// <summary>
/// Port-only (21 Dec): the picture kept between frames, composited and uploaded only where it changed, is the picture
/// composited whole: over random changes of the screen, its ops and their tables, draws into a world that marks what it
/// is drawn on and into a map that doesn't, the world moved, resized, put elsewhere and shown through a shade (the night)
/// that changes, frames that weren't uploaded;
/// scaled up unevenly and at the screen's own size. What the boxes copy into is the texture, as the presenter uploads.
/// </summary>
TEST_CASE("presenter: a picture composited where it changed is the picture composited whole")
{
    constexpr uint8_t Key = MCRenderer::UnderlayKey;
    constexpr int ScreenWidth = 330;
    constexpr int ScreenHeight = 210;
    constexpr int FrameCount = 400;
    constexpr size_t ScreenSize = static_cast<size_t>(ScreenWidth) * ScreenHeight;
    const std::array<MCRegisteredBlock, 2> tables = {MCRegisteredBlock(MCColorTable::extent, MCDataKind::Tables),
                                                     MCRegisteredBlock(MCColorTable::extent, MCDataKind::Tables)};

    for (size_t i = 0; i < MCColorTable::extent; ++i)
    {
        tables[0].Bytes()[i] = static_cast<uint8_t>(255 - i);
        tables[1].Bytes()[i] = static_cast<uint8_t>(i / 2);
    }

    for (const auto& [outputWidth, outputHeight] : {std::pair{495, 315}, std::pair{500, 333}, std::pair{0, 0}})
    {
        std::mt19937 random(21'12'2026);
        const auto up = [&random](int most) { return std::uniform_int_distribution<int>(0, most)(random); };
        // The screen, its draws marked, drawn into through itself and through another window over its pixels (as the
        // game's GUI is).
        MCWindow screenWindow;
        screenWindow.Pixels = std::make_shared<uint8_t[]>(ScreenSize);
        screenWindow.XMax = ScreenWidth - 1;
        screenWindow.YMax = ScreenHeight - 1;
        std::fill_n(screenWindow.Pixels.get(), ScreenSize, Key);
        MCWindow guiWindow = screenWindow;
        const std::array<std::reference_wrapper<MCWindow>, 2> screens = {screenWindow, guiWindow};
        const auto ops = std::make_shared<std::vector<uint8_t>>(ScreenSize, uint8_t{0});
        MCRenderer::SetOpPlane(screenWindow, ops);
        const auto screenChanges = std::make_shared<MCChangedCells>();
        screenChanges->Size(ScreenWidth, ScreenHeight);
        MCRenderer::WatchChanges(screenWindow, screenChanges);
        constexpr int WorldWidth = 700;
        // The world's height, sized again in place at times, in the pixels it has.
        constexpr int MostWorldHeight = 400;
        constexpr int LeastWorldHeight = 361;
        int worldHeight = MostWorldHeight;
        auto worldWindow = RandomWindow(WorldWidth, MostWorldHeight, random);
        const auto mapWindow = RandomWindow(64, 48, random);
        const auto under = std::make_shared<MCSavedUnder>();
        under->Size(WorldWidth, worldHeight);
        under->On = true;
        MCRenderer::SaveUnder(*worldWindow, under);
        std::array<MCUnderlay, 2> underlays;
        underlays[0] = {.Owner = MCAddressKey::Of(underlays[0]),
                        .TargetPixels = MCAddressKey::Of(screenWindow.Pixels[0]),
                        .Rect = MCRect{10, 5, 319, 179},
                        .Source = worldWindow};
        underlays[1] = {.Owner = MCAddressKey::Of(underlays[1]),
                        .TargetPixels = underlays[0].TargetPixels,
                        .Rect = MCRect{200, 100, 299, 189},
                        .Source = mapWindow};
        MCFrameComposer composer;
        const MCFrameComposerCounts before = MCFrameComposer::Counts();
        std::vector<uint8_t> texture;

        const auto someBox = [&]
        {
            const int x0 = up(ScreenWidth - 1);
            const int y0 = up(ScreenHeight - 1);
            return MCRect{x0, y0, std::min(x0 + up(40), ScreenWidth - 1), std::min(y0 + up(20), ScreenHeight - 1)};
        };

        for (int number = 0; number < FrameCount; ++number)
        {
            // The ops' tables are gathered anew each frame, at times in the other order.
            MCRenderer::ResetOpTables();
            const size_t firstTable = up(19) == 0 ? 1 : 0;
            const std::array<MCColorTable, 2> mapped = {
                MCColorTable(tables[firstTable].Bytes().first<MCColorTable::extent>()),
                MCColorTable(tables[1 - firstTable].Bytes().first<MCColorTable::extent>())};
            REQUIRE(MCRenderer::OpFor(mapped[0]) != MCRenderer::OpFor(mapped[1]));
            MCWindow& drawnOn = screens[static_cast<size_t>(up(1))];

            if (up(2) == 0)
            {
                MCRenderer::For(drawnOn).Clear(drawnOn, someBox(), up(1) == 0 ? Key : static_cast<uint8_t>(up(255)));
            }

            if (up(3) == 0)
            {
                // See-through: the world's pixels under it are mapped as the picture is composited.
                MCRenderer::For(drawnOn).Translate(drawnOn, someBox(), mapped[static_cast<size_t>(up(1))]);
            }

            // The world: as a frame does, what was drawn on it is put back, then units are drawn.
            if (up(1) == 0)
            {
                under->PutBack(*worldWindow);

                for (int draw = up(3); draw > 0; --draw)
                {
                    const MCRect box{up(WorldWidth - 10), up(worldHeight - 10), 0, 0};
                    MCRenderer::For(*worldWindow)
                        .Clear(*worldWindow,
                               MCRect{box.X0, box.Y0, std::min(box.X0 + up(60), WorldWidth - 1),
                                      std::min(box.Y0 + up(60), worldHeight - 1)},
                               static_cast<uint8_t>(up(255)));
                }
            }

            if (up(29) == 0)
            {
                // The map has no saver: drawn whenever.
                mapWindow->Pixels[static_cast<size_t>(up(64 * 48 - 1))] = static_cast<uint8_t>(up(255));
            }

            if (up(9) == 0)
            {
                // The night falls, lifts or changes where it's lit.
                worldWindow->Shade = up(3) == 0 ? nullptr : RandomShade(WorldWidth, worldHeight, random);
            }

            if (up(39) == 0)
            {
                // The ground moved: every pixel.
                under->PutBack(*worldWindow);
                std::rotate(worldWindow->Pixels.get(), worldWindow->Pixels.get() + WorldWidth + 1,
                            worldWindow->Pixels.get() + static_cast<ptrdiff_t>(WorldWidth) * worldHeight);
                under->Changes.MarkAll();
            }

            if (up(59) == 0)
            {
                // Another world, the same sized again in place (its shade the last size's), or elsewhere.
                if (const int what = up(2); what == 0)
                {
                    under->PutBack(*worldWindow);
                    worldHeight = worldHeight == MostWorldHeight ? LeastWorldHeight : MostWorldHeight;
                    worldWindow->YMax = worldHeight - 1;
                    under->Size(WorldWidth, worldHeight);
                    under->On = true;
                    MCRenderer::SaveUnder(*worldWindow, under);
                }
                else if (what == 1)
                {
                    worldHeight = MostWorldHeight;
                    worldWindow = RandomWindow(WorldWidth, worldHeight, random);
                    under->Size(WorldWidth, worldHeight);
                    under->On = true;
                    MCRenderer::SaveUnder(*worldWindow, under);
                    underlays[0].Source = worldWindow;
                }
                else
                {
                    underlays[0].Rect = MCRect{up(20), up(10), 300 + up(29), 170 + up(30)};
                }
            }

            if (up(59) == 0)
            {
                // The GPU drew for a while, marking nothing: a row of the world and one of the screen.
                under->PutBack(*worldWindow);
                std::fill_n(worldWindow->Pixels.get() + static_cast<ptrdiff_t>(up(worldHeight - 1)) * WorldWidth,
                            WorldWidth, static_cast<uint8_t>(up(255)));
                std::fill_n(screenWindow.Pixels.get() + static_cast<ptrdiff_t>(up(ScreenHeight - 1)) * ScreenWidth,
                            ScreenWidth, static_cast<uint8_t>(up(255)));
                MCRenderer::SetHardware(nullptr, MCGpuDrawing::Off);
            }

            const size_t shownUnderlays = up(49) == 0 ? 0 : underlays.size();
            const bool shownOps = up(29) != 0;
            MCFrame frame{.Screen = screenWindow};
            frame.Pixels = screenWindow.Bytes();
            frame.Width = ScreenWidth;
            frame.Height = ScreenHeight;
            frame.View = SDL_Rect{0, 0, ScreenWidth, ScreenHeight};
            frame.Ops = shownOps ? std::span<const uint8_t>(*ops) : std::span<const uint8_t>();
            frame.Underlays = std::span(underlays).first(shownUnderlays);
            frame.OutputWidth = outputWidth;
            frame.OutputHeight = outputHeight;
            std::vector<uint8_t> expected;

            if (frame.ScaledOutput())
            {
                expected = ComposedPixelByPixel(frame);
            }
            else
            {
                for (const MCUnderlay& underlay : frame.Underlays)
                {
                    MCRenderer::SetUnderlay(underlay);
                }

                MCRenderer::SetOpPlane(screenWindow, shownOps ? ops : nullptr);
                expected.assign(frame.Pixels.begin(), frame.Pixels.end());
                MCRenderer::ComposeUnderlays(screenWindow, expected, MCRect{0, 0, ScreenWidth - 1, ScreenHeight - 1});

                for (const MCUnderlay& underlay : frame.Underlays)
                {
                    MCRenderer::RemoveUnderlay(underlay.Owner);
                }

                MCRenderer::SetOpPlane(screenWindow, ops);
            }

            const MCFrameComposer::MCPicture picture = composer.Compose(frame);
            REQUIRE_EQ(picture.Pixels.size(), expected.size());
            REQUIRE(picture.Changed.size() <= MCMostChangedBoxes);
            texture.resize(expected.size());

            if (up(24) == 0)
            {
                // The upload failed: the next is of all of it.
                composer.Forget();
                continue;
            }

            for (const SDL_Rect& box : picture.Changed)
            {
                for (int y = box.y; y < box.y + box.h; ++y)
                {
                    const size_t at =
                        static_cast<size_t>(y) * static_cast<size_t>(picture.Width) + static_cast<size_t>(box.x);
                    std::ranges::copy(picture.Pixels.subspan(at, static_cast<size_t>(box.w)),
                                      texture.begin() + static_cast<ptrdiff_t>(at));
                }
            }

            const bool composited = std::ranges::equal(picture.Pixels, expected);
            const bool uploaded = texture == expected;

            if (!composited || !uploaded)
            {
                std::cout << std::format("  frame {} at {} x {}: composited {}, uploaded {}\n", number, outputWidth,
                                         outputHeight, composited, uploaded);
            }

            REQUIRE(composited);
            REQUIRE(uploaded);
        }

        // Most frames were composited in part, and little of each.
        const MCFrameComposerCounts& after = MCFrameComposer::Counts();
        const int64_t part = after.Part - before.Part;
        std::cout << std::format(
            "  {} x {}: {} of {} frames composited in part, {:.0f}% of their pixels, {:.0f}% uploaded\n", outputWidth,
            outputHeight, part, FrameCount,
            100.0 * static_cast<double>(after.Composited - before.Composited) /
                static_cast<double>(std::max<int64_t>(after.PartPixels - before.PartPixels, 1)),
            100.0 * static_cast<double>(after.Uploaded - before.Uploaded) /
                static_cast<double>(std::max<int64_t>(after.PartPixels - before.PartPixels, 1)));
        CHECK(part * 2 > FrameCount);
        CHECK((after.Uploaded - before.Uploaded) * 2 < after.PartPixels - before.PartPixels);
        MCRenderer::SaveUnder(*worldWindow, nullptr);
        MCRenderer::WatchChanges(screenWindow, nullptr);
        MCRenderer::SetOpPlane(screenWindow, nullptr);
    }

    MCRenderer::ResetOpTables();
}

/// <summary>
/// Port-only (21 Dec): one of the see-through pixels' tables changed: only the picture's cells whose pixels go through it
/// are composited and uploaded again, not those through another.
/// </summary>
TEST_CASE("presenter: a see-through table changed composites again only the pixels that go through it")
{
    constexpr int ScreenWidth = 320;
    constexpr int ScreenHeight = 192;
    constexpr size_t ScreenSize = static_cast<size_t>(ScreenWidth) * ScreenHeight;
    constexpr MCRect First{4, 4, 20, 20};
    constexpr MCRect Second{200, 100, 215, 110};
    std::mt19937 random(5);
    const std::shared_ptr<MCWindow> screen = MCWindow::Make(ScreenWidth, ScreenHeight);
    std::ranges::fill(screen->Bytes(), MCRenderer::UnderlayKey);
    const auto ops = std::make_shared<std::vector<uint8_t>>(ScreenSize, uint8_t{0});
    MCRenderer::SetOpPlane(*screen, ops);
    const auto changes = std::make_shared<MCChangedCells>();
    changes->Size(ScreenWidth, ScreenHeight);
    MCRenderer::WatchChanges(*screen, changes);
    const std::shared_ptr<MCWindow> world = RandomWindow(ScreenWidth, ScreenHeight, random);
    const auto worldChanges = std::make_shared<MCChangedCells>();
    worldChanges->Size(ScreenWidth, ScreenHeight);
    MCRenderer::WatchChanges(*world, worldChanges);
    const std::array<MCUnderlay, 1> underlays = {MCUnderlay{.Owner = MCAddressKey::Of(*world),
                                                            .TargetPixels = MCAddressKey::Of(screen->Pixels[0]),
                                                            .Rect = MCRect{0, 0, ScreenWidth - 1, ScreenHeight - 1},
                                                            .Source = world}};
    std::array<std::array<uint8_t, MCColorTable::extent>, 3> tables{};

    for (size_t i = 0; i < MCColorTable::extent; ++i)
    {
        tables[0][i] = static_cast<uint8_t>(i ^ 1);
        tables[1][i] = static_cast<uint8_t>(i ^ 2);
        tables[2][i] = static_cast<uint8_t>(i ^ 4);
    }

    MCRenderer::ResetOpTables();
    MCRenderer::For(*screen).Translate(*screen, First, tables[0]);
    MCRenderer::For(*screen).Translate(*screen, Second, tables[1]);
    MCFrame frame{.Screen = *screen};
    frame.Pixels = screen->Bytes();
    frame.Width = ScreenWidth;
    frame.Height = ScreenHeight;
    frame.View = SDL_Rect{0, 0, ScreenWidth, ScreenHeight};
    frame.Ops = *ops;
    frame.Underlays = underlays;
    frame.OutputWidth = ScreenWidth * 2;
    frame.OutputHeight = ScreenHeight * 2;
    MCFrameComposer composer;
    // Composited whole while all of the world is new to it, then with the screen kept to compare.
    static_cast<void>(composer.Compose(frame));
    static_cast<void>(composer.Compose(frame));
    CHECK(composer.Compose(frame).Changed.empty());

    // The second's row holds another table; the first's is as it was.
    MCRenderer::ResetOpTables();
    CHECK_EQ(MCRenderer::OpFor(tables[0]), 1);
    CHECK_EQ(MCRenderer::OpFor(tables[2]), 2);
    const MCFrameComposer::MCPicture picture = composer.Compose(frame);
    CHECK(std::ranges::equal(picture.Pixels, ComposedPixelByPixel(frame)));
    REQUIRE_EQ(picture.Changed.size(), 1);
    const SDL_Rect box = picture.Changed.front();
    CHECK(box.x <= Second.X0 * 2);
    CHECK(box.y <= Second.Y0 * 2);
    CHECK(box.x + box.w > Second.X1 * 2);
    CHECK(box.y + box.h > Second.Y1 * 2);
    CHECK(box.w <= 2 * MCChangedCells::BoxOf(0, 0, 0).X1 + 2);
    CHECK(box.x > First.X1 * 2);
    MCRenderer::WatchChanges(*world, nullptr);
    MCRenderer::WatchChanges(*screen, nullptr);
    MCRenderer::SetOpPlane(*screen, nullptr);
    MCRenderer::ResetOpTables();
}

/// <summary>
/// Port-only (20 Dec): the keep-awake gives the graphics chip work only once no frame has been shown for a while: never
/// between frames at 60 or 30 a second, from 35 ms into a long frame (a load) and every 20 ms after, and not at all
/// before the first frame or after 10 s without one (a game stopped, its window gone).
/// </summary>
TEST_CASE("presenter: the graphics chip is given work only while no frame has been shown for a while")
{
    using namespace std::chrono_literals;
    const auto ns = [](std::chrono::nanoseconds time) { return static_cast<uint64_t>(time.count()); };
    constexpr uint64_t Start = 1'000'000'000;
    const uint64_t after = ns(MCSdlDirect3D::KeepAwakeAfter);
    const uint64_t every = ns(MCSdlDirect3D::KeepAwakeEvery);

    // Nothing shown yet: nothing to keep awake.
    CHECK(!MCSdlDirect3D::KeepAwakeDue(0, 0, Start).has_value());

    // Frames at 60 and 30 a second: each comes before work is due.
    for (const std::chrono::nanoseconds frame : {16'666'667ns, 33'333'333ns})
    {
        uint64_t shown = Start;

        for (int i = 0; i < 100; ++i)
        {
            const uint64_t next = shown + ns(frame);
            const std::optional<uint64_t> due = MCSdlDirect3D::KeepAwakeDue(shown, 0, next);
            REQUIRE(due.has_value());
            CHECK(*due > next);
            shown = next;
        }
    }

    // A load: work from 35 ms after the last frame, then every 20 ms.
    CHECK_EQ(MCSdlDirect3D::KeepAwakeDue(Start, 0, Start + 1).value_or(0), Start + after);
    CHECK_EQ(MCSdlDirect3D::KeepAwakeDue(Start, 0, Start + after / 2).value_or(0), Start + after);
    uint64_t woke = Start + after;

    for (int i = 0; i < 10; ++i)
    {
        // Due from the last work, wherever in the wait it's asked (Astra: asked only at the work, a rule counting from
        // now would pass too).
        CHECK_EQ(MCSdlDirect3D::KeepAwakeDue(Start, woke, woke).value_or(0), woke + every);
        CHECK_EQ(MCSdlDirect3D::KeepAwakeDue(Start, woke, woke + every / 2).value_or(0), woke + every);
        woke += every;
    }

    // A frame shown after the work: due again from that frame, not the work.
    const uint64_t shownAgain = woke + 5'000'000;
    CHECK_EQ(MCSdlDirect3D::KeepAwakeDue(shownAgain, woke, shownAgain).value_or(0), shownAgain + after);

    // A frame shown after now was read is a frame just shown.
    CHECK_EQ(MCSdlDirect3D::KeepAwakeDue(Start, 0, Start - 1).value_or(0), Start + after);

    // 10 s without a frame: the window gone or the game stopped, nothing kept awake.
    const uint64_t longest = ns(MCSdlDirect3D::KeepAwakeLongest);
    CHECK(MCSdlDirect3D::KeepAwakeDue(Start, woke, Start + longest - 1).has_value());
    CHECK(!MCSdlDirect3D::KeepAwakeDue(Start, woke, Start + longest).has_value());
}

/// <summary>
/// Port-only (20 Dec): the screen queues one frame while the frames are made in good time, two once a few frames' work
/// came near a refresh (or, 21 Dec, the screen took a few a refresh late), and one again after a long run of frames
/// well within it; a load's long frame isn't near.
/// </summary>
TEST_CASE("presenter: the screen queues a second frame while the frames' work comes near a refresh")
{
    MCFrameQueuePacing pacing;
    constexpr double RefreshHz = 60.0;
    constexpr double RefreshMs = 1000.0 / RefreshHz;
    const auto work = [&](double share, uint64_t frames)
    {
        for (uint64_t i = 0; i < frames; ++i)
        {
            pacing.Worked(RefreshMs * share, RefreshHz);
        }

        return pacing.Frames();
    };

    CHECK_EQ(work(0.6, 1000), MCFrameQueuePacing::Fewest);
    // Loads: several refreshes a frame.
    CHECK_EQ(work(30.0, MCFrameQueuePacing::NearToQueue * 2), MCFrameQueuePacing::Fewest);

    // Near frames too far apart.
    for (size_t i = 0; i < MCFrameQueuePacing::NearToQueue * 2; ++i)
    {
        CHECK_EQ(work(0.9, 1), MCFrameQueuePacing::Fewest);
        CHECK_EQ(work(0.6, MCFrameQueuePacing::NearWithin), MCFrameQueuePacing::Fewest);
    }

    CHECK_EQ(work(0.9, MCFrameQueuePacing::NearToQueue - 1), MCFrameQueuePacing::Fewest);
    CHECK_EQ(work(0.9, 1), MCFrameQueuePacing::Most);
    // Frames between the clear share and near keep it.
    CHECK_EQ(work(0.75, MCFrameQueuePacing::ClearFor * 2), MCFrameQueuePacing::Most);
    CHECK_EQ(work(0.6, MCFrameQueuePacing::ClearFor - 1), MCFrameQueuePacing::Most);
    CHECK_EQ(work(0.6, 1), MCFrameQueuePacing::Fewest);

    // 21 Dec: frames made in good time that the screen takes a refresh after the one before queue two as well; with
    // two queued, a frame taken late is the queue's, not lateness.
    const auto shown = [&](double workShare, double takenShare, uint64_t frames)
    {
        for (uint64_t i = 0; i < frames; ++i)
        {
            pacing.Worked(RefreshMs * workShare, RefreshHz, RefreshMs * takenShare);
        }

        return pacing.Frames();
    };

    CHECK_EQ(shown(0.1, 1.0, 1000), MCFrameQueuePacing::Fewest);

    // Short and longer frames by turns, each taken a refresh after the last (Astra: not by the wait and work together).
    for (int i = 0; i < 100; ++i)
    {
        CHECK_EQ(shown(0.06, 1.0, 1), MCFrameQueuePacing::Fewest);
        CHECK_EQ(shown(0.66, 1.0, 1), MCFrameQueuePacing::Fewest);
    }

    // A stall (a time-out) or a load's frame isn't a refresh late, nor a frame on a screen of unknown refresh.
    CHECK_EQ(shown(0.1, 6.0, MCFrameQueuePacing::NearToQueue * 2), MCFrameQueuePacing::Fewest);
    CHECK_EQ(shown(30.0, 31.0, MCFrameQueuePacing::NearToQueue * 2), MCFrameQueuePacing::Fewest);

    for (size_t i = 0; i < MCFrameQueuePacing::NearToQueue * 2; ++i)
    {
        CHECK_EQ(pacing.Worked(RefreshMs * 0.1, 0.0, RefreshMs * 1.8), MCFrameQueuePacing::Fewest);
    }

    // The fewest lasted before this (MCFrameQueuePacing::LastedFor), so they're tried again as soon as ever.
    CHECK_EQ(shown(0.1, 1.0, MCFrameQueuePacing::LastedFor), MCFrameQueuePacing::Fewest);
    CHECK_EQ(shown(0.1, 1.8, MCFrameQueuePacing::NearToQueue - 1), MCFrameQueuePacing::Fewest);
    CHECK_EQ(shown(0.1, 1.8, 1), MCFrameQueuePacing::Most);
    CHECK_EQ(shown(0.1, 1.8, MCFrameQueuePacing::ClearFor - 1), MCFrameQueuePacing::Most);
    CHECK_EQ(shown(0.1, 1.8, 1), MCFrameQueuePacing::Fewest);
}

/// <summary>
/// Port-only (22 Dec): one frame queued that had to be given up before a minute was out is tried again only after a
/// minute of clear frames, not ten seconds (each time costs a few late frames); once it lasts a minute, or after a load,
/// after ten seconds again. The start's own one frame isn't a try.
/// </summary>
TEST_CASE("presenter: one frame queued that didn't last waits a minute before it's tried again")
{
    MCFrameQueuePacing pacing;
    constexpr double RefreshHz = 60.0;
    constexpr double RefreshMs = 1000.0 / RefreshHz;
    constexpr double Clear = 0.6;
    constexpr double Unclear = 0.75;
    constexpr double Near = 0.9;
    constexpr double TakenLate = 1.8;
    const auto work = [&](double share, uint64_t frames, double takenShare = 1.0)
    {
        for (uint64_t i = 0; i < frames; ++i)
        {
            pacing.Worked(RefreshMs * share, RefreshHz, RefreshMs * takenShare);
        }

        return pacing.Frames();
    };

    // One frame queued for this many frames, the near ones that end it the last of them.
    const auto lasts = [&](uint64_t frames)
    {
        CHECK_EQ(work(Clear, frames - MCFrameQueuePacing::NearToQueue), MCFrameQueuePacing::Fewest);
        CHECK_EQ(work(Near, MCFrameQueuePacing::NearToQueue), MCFrameQueuePacing::Most);
    };

    // Clear frames until one is queued again: exactly this many.
    const auto waits = [&](uint64_t frames)
    {
        CHECK_EQ(work(Clear, frames - 1), MCFrameQueuePacing::Most);
        CHECK_EQ(work(Clear, 1), MCFrameQueuePacing::Fewest);
    };

    // The start's: given up at once, tried after ten seconds.
    CHECK_EQ(work(Near, MCFrameQueuePacing::NearToQueue), MCFrameQueuePacing::Most);
    waits(MCFrameQueuePacing::ClearFor);

    // Given up a frame short of the minute, each time: a minute, and it doesn't grow.
    for (int i = 0; i < 2; ++i)
    {
        lasts(MCFrameQueuePacing::LastedFor - 1);
        waits(MCFrameQueuePacing::ClearForAfterShort);
    }

    // It lasts the minute: ten seconds again.
    lasts(MCFrameQueuePacing::LastedFor);
    waits(MCFrameQueuePacing::ClearFor);

    // Given up for frames taken late, in time as they were: a minute too, begun again by a frame that isn't clear.
    CHECK_EQ(work(Clear, MCFrameQueuePacing::NearToQueue, TakenLate), MCFrameQueuePacing::Most);
    CHECK_EQ(work(Clear, MCFrameQueuePacing::ClearForAfterShort - 1), MCFrameQueuePacing::Most);
    CHECK_EQ(work(Unclear, 1), MCFrameQueuePacing::Most);
    waits(MCFrameQueuePacing::ClearForAfterShort);

    // A load forgets it, before the next try or during one: a load's own frames, then ten seconds.
    const double load = MCFrameQueuePacing::LoadMs / RefreshMs;
    lasts(MCFrameQueuePacing::NearToQueue * 2);
    CHECK_EQ(work(load, 1), MCFrameQueuePacing::Most);
    waits(MCFrameQueuePacing::ClearFor);
    CHECK_EQ(work(load, 1), MCFrameQueuePacing::Fewest);
    lasts(MCFrameQueuePacing::NearToQueue * 2);
    waits(MCFrameQueuePacing::ClearFor);
}

namespace
{
    using Ms = std::chrono::milliseconds;

    /// <summary>
    /// A waitable for MCScreenWaits' counting test: <see cref="Counts"/> waits come, then each times out, or ends as
    /// <see cref="After"/> says; every wait's longest kept.
    /// </summary>
    struct ScriptedWaitable
    {
        uint32_t Counts = 0;
        MCScreenWaits::MCEnd After = MCScreenWaits::MCEnd::TimedOut;
        std::vector<Ms> Asked;

        MCScreenWaits::Wait Wait()
        {
            return [this](Ms longest)
            {
                Asked.push_back(longest);

                if (Counts == 0)
                {
                    return After;
                }

                --Counts;
                return MCScreenWaits::MCEnd::Came;
            };
        }
    };
}

/// <summary>
/// Port-only (Redux HD): a wait the system failed pauses the waits as one that timed out does, and the reports don't take
/// it for one: it didn't last <see cref="MCScreenWaits::WaitLongest"/>.
/// </summary>
TEST_CASE("presenter: a wait for the screen that fails pauses the waits, and isn't counted as timed out")
{
    constexpr uint64_t Now = MCScreenWaits::RetryEvery;

    for (const MCScreenWaits::MCEnd end : {MCScreenWaits::MCEnd::Failed, MCScreenWaits::MCEnd::TimedOut})
    {
        MCScreenWaits waits;
        ScriptedWaitable waitable{.After = end};
        waits.Begin();
        CHECK_EQ(waits.WaitForScreen(waitable.Wait(), 1, Now), 0u);
        CHECK(waits.Paused());
        CHECK_EQ(waits.TakeTimeouts(), end == MCScreenWaits::MCEnd::TimedOut ? 1u : 0u);
    }
}

/// <summary>
/// Port-only (20 Dec): the waits on the screen's frame latency waitable: one before a new swap chain's first frame and
/// one after each frame shown; one more a frame the latency is lowered by; a wait that times out pauses them until the
/// counts due are waited for once more, going on if they come and otherwise starting again, after which the next
/// latency - 1 frames go unwaited, as after the drain that follows frames shown with vsync off; after a
/// drain that finds nothing and a time-out (a screen that takes no frames), drains look without waiting, a second
/// apart, until they find counts.
/// </summary>
TEST_CASE("presenter: the screen is waited for once a frame shown, paused by a time-out, resumed by a drain")
{
    MCScreenWaits waits;
    ScriptedWaitable waitable;
    constexpr uint64_t Second = MCScreenWaits::RetryEvery;
    uint64_t now = 5 * Second;
    const auto waitFor = [&](uint32_t counts, uint32_t frames)
    {
        waitable.Counts = counts;
        waitable.Asked.clear();
        return waits.WaitForScreen(waitable.Wait(), frames, now);
    };

    CHECK(!waits.WaitDue(now));
    CHECK_EQ(waitFor(1, 1), 0u);
    CHECK(waitable.Asked.empty());

    // A new swap chain: a wait before its first frame, then one after each.
    waits.Begin();
    CHECK(waits.WaitDue(now));
    CHECK_EQ(waitFor(1, 1), 1u);
    CHECK(waitable.Asked == std::vector<Ms>{MCScreenWaits::WaitLongest});
    CHECK(!waits.WaitDue(now));
    waits.Presented();
    CHECK_EQ(waitFor(5, 1), 1u);

    // A latency lowered from 2 to 1: DXGI's count keeps the frame, so it's waited for too.
    waits.Presented();
    waits.Lowered(1);
    CHECK_EQ(waitFor(5, 1), 2u);
    CHECK_EQ(waits.Due(), 0);
    CHECK_EQ(waits.TakeTimeouts(), 0u);

    // A time-out pauses the waits: none run, those due waited for once more at once.
    waits.Presented();
    waits.Presented();
    CHECK_EQ(waitFor(0, 2), 0u);
    CHECK_EQ(waits.TakeTimeouts(), 1u);
    CHECK_EQ(waits.TakeTimeouts(), 0u);
    CHECK_EQ(waitable.Asked.size(), 1u);
    CHECK(waits.Paused());
    CHECK_EQ(waits.Due(), 2);
    waits.Presented();
    CHECK(waits.DrainDue(now));

    // The counts due come late, the frame shown since its own too: the waits go on, no count more waited for.
    CHECK_EQ(waitFor(3, 2), 3u);
    CHECK(waitable.Asked == std::vector<Ms>(3, MCScreenWaits::DrainWait));
    CHECK(!waits.Paused());
    CHECK_EQ(waits.Due(), 0);
    CHECK_EQ(waits.TakeTimeouts(), 0u);

    // One of two never comes: the waits start again. At a latency of 2 the next frame goes unwaited, the one after is.
    waits.Presented();
    waits.Presented();
    CHECK_EQ(waitFor(0, 2), 0u);
    CHECK_EQ(waits.TakeTimeouts(), 1u);
    CHECK_EQ(waitFor(1, 2), 1u);
    CHECK(waitable.Asked == std::vector<Ms>(2, MCScreenWaits::DrainWait));
    CHECK(!waits.Paused());
    CHECK_EQ(waits.Due(), -1);
    // The second wait for it isn't counted: the reports count a frame's once.
    CHECK_EQ(waits.TakeTimeouts(), 0u);
    waits.Presented();
    CHECK(!waits.WaitDue(now));
    waits.Presented();
    CHECK_EQ(waitFor(5, 2), 1u);

    // The latency raised before the count due is waited for again: its own count doesn't pass for that one.
    waits.Presented();
    CHECK_EQ(waitFor(0, 1), 0u);
    waits.Raised(1);
    CHECK_EQ(waitFor(1, 2), 1u);
    CHECK(waitable.Asked == std::vector<Ms>(2, MCScreenWaits::DrainWait));
    CHECK(!waits.Paused());
    CHECK_EQ(waits.Due(), -1);
    CHECK_EQ(waits.TakeTimeouts(), 1u);

    // Frames shown with vsync off: drained at once, at a latency of 1 the next frame waited for after it's shown.
    waits.Unsynced();
    CHECK(waits.DrainDue(now));
    CHECK_EQ(waitFor(40, 1), 40u);
    CHECK_EQ(waits.Due(), 0);
    waits.Presented();
    CHECK_EQ(waitFor(5, 1), 1u);

    // A drain that never ends (a waitable that always comes) is tried again a second later.
    waits.Unsynced();
    CHECK_EQ(waitFor(MCScreenWaits::DrainMost + 1, 1), MCScreenWaits::DrainMost);
    CHECK(waits.Paused());
    CHECK(!waits.DrainDue(now + Second - 1));
    now += Second;

    // An extra count (a frame counted that never reached a new swap chain): a time-out, a drain finding nothing, and
    // the waits in step again.
    waits.Begin();
    waits.Presented();
    CHECK_EQ(waitFor(1, 1), 1u);
    CHECK(waits.Paused());
    CHECK_EQ(waitFor(0, 1), 0u);
    CHECK(!waits.Paused());
    waits.Presented();
    CHECK_EQ(waitFor(1, 1), 1u);
    CHECK(!waits.Paused());

    // A screen that takes no frames: after a drain finding nothing and a time-out, the next drain looks without waiting
    // and, finding nothing, stays paused, looking again a second later.
    waits.Presented();
    CHECK_EQ(waitFor(0, 1), 0u);
    CHECK_EQ(waitFor(0, 1), 0u);
    CHECK(!waits.Paused());
    waits.Presented();
    CHECK_EQ(waitFor(0, 1), 0u);
    CHECK(waits.Paused());

    for (int look = 0; look < 2; ++look)
    {
        CHECK(waits.DrainDue(now));
        CHECK_EQ(waitFor(0, 1), 0u);
        CHECK(waitable.Asked == std::vector<Ms>{Ms{0}});
        CHECK(waits.Paused());
        CHECK(!waits.DrainDue(now + Second - 1));
        now += Second;
    }

    // The latency raised meanwhile: its count isn't the screen taking a frame.
    waits.Raised(1);
    CHECK_EQ(waitFor(1, 2), 1u);
    CHECK(waitable.Asked == std::vector<Ms>({Ms{0}, MCScreenWaits::DrainWait}));
    CHECK(waits.Paused());
    now += Second;

    // Once it takes frames again, the drain finds their counts and the waits start again.
    CHECK_EQ(waitFor(2, 1), 2u);
    const std::vector<Ms> lookThenDrain{Ms{0}, MCScreenWaits::DrainWait, MCScreenWaits::DrainWait};
    CHECK(waitable.Asked == lookThenDrain);
    CHECK(!waits.Paused());

    // A new swap chain starts afresh, paused or not.
    waits.Unsynced();
    waits.Begin();
    CHECK(!waits.Paused());
    CHECK_EQ(waits.Due(), 1);
}

namespace
{
    /// <summary>
    /// DXGI's frame latency waitable, as DXVK copies Windows', and a screen that takes one queued frame a refresh
    /// (<see cref="RefreshMs"/>; none while <see cref="Stalled"/>, or for the next <see cref="StillFor"/> refreshes):
    /// the count starts at the latency and gains one as a frame leaves the queue (at most <see cref="Most"/>); raising
    /// the latency adds to it, lowering it doesn't take away. A wait takes a count, letting refreshes pass for one up to
    /// its longest.
    /// </summary>
    struct ScreenModel
    {
        static constexpr uint32_t Most = 16;
        static constexpr int64_t RefreshMs = 16;

        uint32_t Count = 1;
        uint32_t Latency = 1;
        uint32_t Queued = 0;
        uint32_t DeepestQueue = 0;
        bool Stalled = false;
        uint32_t StillFor = 0;
        /// <summary>The refreshes the waits let pass.</summary>
        uint32_t Waited = 0;
        /// <summary>Time-outs that waited (not looks without waiting).</summary>
        uint32_t TimeOuts = 0;

        void Refresh()
        {
            if (StillFor > 0)
            {
                --StillFor;
            }
            else if (Queued > 0 && !Stalled)
            {
                --Queued;
                Count = std::min(Count + 1, Most);
            }
        }

        bool Wait(Ms longest)
        {
            for (int64_t refresh = 0; Count == 0 && refresh < longest.count() / RefreshMs; ++refresh)
            {
                ++Waited;
                Refresh();
            }

            if (Count == 0)
            {
                TimeOuts += longest.count() > 0 ? 1 : 0;
                return false;
            }

            --Count;
            return true;
        }

        void Present()
        {
            ++Queued;
            DeepestQueue = std::max(DeepestQueue, Queued);
        }

        void SetLatency(uint32_t frames)
        {
            Count += frames > Latency ? frames - Latency : 0;
            Latency = frames;
        }
    };
}

/// <summary>
/// Port-only (20 Dec): the waits against a model of DXGI's waitable and the screen, at both of the game's waits (before
/// the input, before a frame shown with no input read since): frames made at once never queue past the latency, and
/// waits time out only where the count is out of step, through a load's pictures, the latency raised and lowered,
/// frames shown with vsync off, a frame counted that never reached a new swap chain (a time-out and a drain, then in
/// step again), a screen Windows holds still for as long as players' reports have it, and for longer than one wait but
/// not than the counts due are given (waited out, nothing added), and
/// one that stops taking frames (a few time-outs, then none while it takes none, then in step).
/// </summary>
TEST_CASE("presenter: the screen's waits keep a modelled waitable's queue to its latency without timing out")
{
    MCScreenWaits waits;
    ScreenModel screen;
    uint64_t now = 0;
    constexpr uint64_t RefreshNs = 16'666'667;
    const auto waitForScreen = [&]
    {
        if (waits.WaitDue(now))
        {
            waits.WaitForScreen(
                [&screen](Ms longest)
                { return screen.Wait(longest) ? MCScreenWaits::MCEnd::Came : MCScreenWaits::MCEnd::TimedOut; },
                screen.Latency, now);
        }
    };

    const auto frame = [&](bool inputRead)
    {
        if (inputRead)
        {
            waitForScreen();
        }

        waitForScreen();
        // Frames take no time: only the waits hold them back for the screen.
        screen.Present();
        waits.Presented();
        now += RefreshNs;
    };

    const auto frames = [&](int count, bool inputRead)
    {
        for (int i = 0; i < count; ++i)
        {
            frame(inputRead);
        }
    };

    waits.Begin();
    frames(100, true);
    CHECK_EQ(screen.DeepestQueue, 1u);

    // A load's pictures: no input read between them.
    frames(30, false);
    CHECK_EQ(screen.DeepestQueue, 1u);

    // The latency raised to 2, then lowered to 1.
    screen.SetLatency(2);
    waits.Raised(1);
    frames(50, true);
    CHECK_EQ(screen.DeepestQueue, 2u);
    screen.SetLatency(1);
    waits.Lowered(1);
    screen.DeepestQueue = 0;
    frames(50, true);
    CHECK_EQ(screen.DeepestQueue, 1u);
    CHECK_EQ(screen.TimeOuts, 0u);

    // Frames shown with vsync off (not waited for, the count building up), then vsync on.
    for (int i = 0; i < 40; ++i)
    {
        screen.Present();
        screen.Refresh();
    }

    waits.Unsynced();
    screen.DeepestQueue = 0;
    frames(50, true);
    CHECK_EQ(screen.DeepestQueue, 1u);
    CHECK_EQ(screen.TimeOuts, 1u);

    // A device reset: a new swap chain, and the frame that failed on the old one still counted.
    screen = ScreenModel{};
    waits.Begin();
    waits.Presented();
    frames(100, true);
    CHECK_EQ(screen.TimeOuts, 2u);
    CHECK_EQ(screen.DeepestQueue, 1u);
    CHECK(!waits.Paused());

    // A screen held still for some 160 ms and some 290 (27 Dec's reports have both): the frame comes at the first
    // refresh after it, and no frame more is queued for the rest of the battle. Only the longer times a wait out.
    struct Hold
    {
        uint32_t Refreshes;
        uint32_t TimeOuts;
    };

    for (const Hold hold : {Hold{10, 0}, Hold{18, 1}})
    {
        screen = ScreenModel{};
        waits.Begin();
        frames(10, true);
        screen.StillFor = hold.Refreshes;
        screen.Waited = 0;
        frame(true);
        CHECK_EQ(screen.Waited, hold.Refreshes + 1);
        CHECK(!waits.Paused());
        frames(100, true);
        CHECK_EQ(screen.TimeOuts, hold.TimeOuts);
        CHECK_EQ(screen.DeepestQueue, 1u);
    }

    // A screen that stops taking frames for ten seconds, then takes them again: three time-outs, then none.
    screen = ScreenModel{};
    waits.Begin();
    frames(10, true);
    screen.Stalled = true;
    constexpr int StalledFrames = 600;

    for (int i = 0; i < StalledFrames; ++i)
    {
        frame(true);
        screen.Refresh();
    }

    CHECK_EQ(screen.TimeOuts, 3u);
    CHECK(waits.Paused());
    screen.Stalled = false;

    for (int i = 0; i < 120; ++i)
    {
        frame(true);
        screen.Refresh();
    }

    CHECK(!waits.Paused());
    screen.DeepestQueue = 0;
    screen.TimeOuts = 0;
    frames(100, true);
    CHECK_EQ(screen.DeepestQueue, 1u);
    CHECK_EQ(screen.TimeOuts, 0u);
}

namespace
{
    /// <summary>A surface's window size and the size it's drawn at, on one axis.</summary>
    struct GridSizes
    {
        uint32_t Window = 0;
        uint32_t Drawn = 0;
    };
}

/// <summary>
/// Port-only (MCDrawnGrid): a world drawn at a size a window pixel isn't a whole number of drawn pixels of (764 window
/// pixels at 3599, full screen on this Mac; 640 at 1600; 1000 at 640) lies on a grid whose offset puts the map's corner
/// on a whole drawn pixel. At every place of the corner a pan reaches, the offset is within half a window's width,
/// the window's first and last drawn pixels show its own pixels, a pan of any length moves what each drawn pixel shows
/// by whole drawn pixels (the grid's whole places' difference: the same map pixel shown there), and the drawn pixel
/// holding a window pixel shows it. Where a window pixel is a whole number of drawn pixels (2x, 1x), it is 0 throughout.
/// </summary>
TEST_CASE("presenter: a world's drawn grid moves its picture by whole drawn pixels as the view pans")
{
    constexpr std::array<int32_t, 7> Moves = {1, 2, 3, 7, -1, -4, 25};
    constexpr int64_t DrawnSamples = 101;

    for (const GridSizes sizes :
         {GridSizes{764, 3599}, GridSizes{640, 1600}, GridSizes{1000, 640}, GridSizes{800, 1600}, GridSizes{480, 480}})
    {
        MCTest::Scope scope(std::format("{} window pixels drawn at {}", sizes.Window, sizes.Drawn));
        const int64_t window = sizes.Window;
        const int64_t drawn = sizes.Drawn;
        const bool wholeScale = drawn % window == 0;
        const int64_t step = std::max<int64_t>(drawn / DrawnSamples, 1);
        int64_t badOffsets = 0;
        int64_t outside = 0;
        int64_t slid = 0;
        int64_t unheld = 0;
        std::set<int32_t> offsets;

        for (auto origin = static_cast<int32_t>(-2 * window); origin <= 2 * window; ++origin)
        {
            const int32_t offset = MCDrawnGrid::Offset(origin, sizes.Window, sizes.Drawn);
            const int64_t whole = MCDrawnGrid::Whole(origin, sizes.Window, sizes.Drawn);
            offsets.insert(offset);
            badOffsets += 2 * offset <= -window || 2 * offset > window || (wholeScale && offset != 0) ||
                                  whole * window - origin * drawn != offset
                              ? 1
                              : 0;

            for (const int64_t edge : {int64_t{0}, drawn - 1})
            {
                const int32_t shown = MCDrawnGrid::WindowPixel(edge, sizes.Window, sizes.Drawn, offset);
                outside += shown < 0 || shown >= window ? 1 : 0;
            }

            for (const int32_t move : Moves)
            {
                const int32_t to = origin + move;
                const int32_t toOffset = MCDrawnGrid::Offset(to, sizes.Window, sizes.Drawn);
                const int64_t shift = MCDrawnGrid::Whole(to, sizes.Window, sizes.Drawn) - whole;

                for (int64_t p = std::max<int64_t>(-shift, 0); p < drawn && p + shift < drawn; p += step)
                {
                    const int32_t before = MCDrawnGrid::WindowPixel(p, sizes.Window, sizes.Drawn, offset) - origin;
                    const int32_t after = MCDrawnGrid::WindowPixel(p + shift, sizes.Window, sizes.Drawn, toOffset) - to;
                    slid += before != after ? 1 : 0;
                }
            }

            for (int64_t t = 0; drawn >= window && t < window; ++t)
            {
                const int32_t holding = MCDrawnGrid::DrawnPixel(t, sizes.Window, sizes.Drawn, offset);
                unheld += MCDrawnGrid::WindowPixel(holding, sizes.Window, sizes.Drawn, offset) != t ? 1 : 0;
            }
        }

        CHECK_EQ(badOffsets, 0);
        CHECK_EQ(outside, 0);
        CHECK_EQ(slid, 0);
        CHECK_EQ(unheld, 0);
        CHECK_EQ(offsets.size() == 1, wholeScale);
    }
}

/// <summary>
/// Port-only (HDSmoothCamera): with the camera's fraction of a window pixel, the drawn grid puts the map's
/// corner on the whole drawn pixel nearest where the camera puts it unrounded (within half a drawn pixel), the offset
/// still the whole place's less the drawn one, and a pan between any two places and fractions moves what each drawn
/// pixel shows by whole drawn pixels (the kept ground slides, never redrawn for the camera's place). A fraction of 0 is
/// the grid without one.
/// </summary>
TEST_CASE("presenter: a world's drawn grid moves its picture by the camera's fraction in whole drawn pixels")
{
    constexpr int32_t FractionStep = 37;
    constexpr int64_t DrawnSamples = 61;
    constexpr int32_t Steps = MCDrawnGrid::FractionSteps;

    for (const GridSizes sizes : {GridSizes{764, 3599}, GridSizes{640, 1600}, GridSizes{1000, 640}})
    {
        MCTest::Scope scope(std::format("{} window pixels drawn at {}", sizes.Window, sizes.Drawn));
        const int64_t window = sizes.Window;
        const int64_t drawn = sizes.Drawn;
        const int64_t step = std::max<int64_t>(drawn / DrawnSamples, 1);
        int64_t unlike = 0;
        int64_t badOffsets = 0;
        int64_t farOff = 0;
        int64_t slid = 0;

        for (auto origin = static_cast<int32_t>(-window); origin <= window; origin += 7)
        {
            unlike += MCDrawnGrid::Offset(origin, sizes.Window, sizes.Drawn, 0) !=
                              MCDrawnGrid::Offset(origin, sizes.Window, sizes.Drawn)
                          ? 1
                          : 0;

            for (int32_t fraction = 1 - Steps; fraction < Steps; fraction += FractionStep)
            {
                const int64_t whole = MCDrawnGrid::Whole(origin, sizes.Window, sizes.Drawn, fraction);
                const int32_t offset = MCDrawnGrid::Offset(origin, sizes.Window, sizes.Drawn, fraction);
                badOffsets += whole * window - origin * drawn != offset ? 1 : 0;
                // |whole - (origin - fraction / F) D / W| <= 1/2, in whole numbers.
                const int64_t apart = 2 * (whole * window * Steps - (int64_t{origin} * Steps - fraction) * drawn);
                farOff += apart > window * Steps || apart < -window * Steps ? 1 : 0;

                for (const auto [move, toFraction] : {std::pair{0, Steps - 1 - fraction}, std::pair{1, -fraction},
                                                      std::pair{-3, fraction / 2}, std::pair{11, 0}})
                {
                    const int32_t to = origin + move;
                    const int32_t toOffset = MCDrawnGrid::Offset(to, sizes.Window, sizes.Drawn, toFraction);
                    const int64_t shift = MCDrawnGrid::Whole(to, sizes.Window, sizes.Drawn, toFraction) - whole;

                    for (int64_t p = std::max<int64_t>(-shift, 0); p < drawn && p + shift < drawn; p += step)
                    {
                        const int32_t before = MCDrawnGrid::WindowPixel(p, sizes.Window, sizes.Drawn, offset) - origin;
                        const int32_t after =
                            MCDrawnGrid::WindowPixel(p + shift, sizes.Window, sizes.Drawn, toOffset) - to;
                        slid += before != after ? 1 : 0;
                    }
                }
            }
        }

        CHECK_EQ(unlike, 0);
        CHECK_EQ(badOffsets, 0);
        CHECK_EQ(farOff, 0);
        CHECK_EQ(slid, 0);
    }
}

/// <summary>
/// Port-only (PREFS "BattleResolution"): what the enlarging undoes. The drawn place MCDrawnGrid::Whole puts a point on,
/// moved back by MCDrawnGrid::Moved, is the camera's own, unrounded; and with
/// MCDrawnGrid::UnmovedOffset a shown place reads the window place the camera has there, its own plus the fraction.
/// </summary>
TEST_CASE("presenter: an enlarged world is put back where the camera has it")
{
    constexpr int32_t FractionStep = 23;
    constexpr int32_t OriginStep = 13;
    constexpr int32_t Steps = MCDrawnGrid::FractionSteps;
    constexpr double Near = 1e-3;

    for (const GridSizes sizes : {GridSizes{960, 1280}, GridSizes{764, 720}, GridSizes{640, 1600}, GridSizes{640, 640}})
    {
        MCTest::Scope scope(std::format("{} window pixels drawn at {}", sizes.Window, sizes.Drawn));
        const double scale = static_cast<double>(sizes.Drawn) / static_cast<double>(sizes.Window);
        const auto window = static_cast<int32_t>(sizes.Window);
        double mostMoved = 0.0;
        double mostApart = 0.0;
        double mostMisread = 0.0;

        for (int32_t origin = -window; origin <= window; origin += OriginStep)
        {
            for (int32_t fraction = 1 - Steps; fraction < Steps; fraction += FractionStep)
            {
                const int32_t offset = MCDrawnGrid::Offset(origin, sizes.Window, sizes.Drawn, fraction);
                const auto whole = static_cast<double>(MCDrawnGrid::Whole(origin, sizes.Window, sizes.Drawn, fraction));
                const double moved = MCDrawnGrid::Moved(offset, sizes.Window, sizes.Drawn, fraction);
                const double camera = origin - static_cast<double>(fraction) / Steps;
                mostMoved = std::max(mostMoved, std::fabs(moved));
                mostApart = std::max(mostApart, std::fabs(whole - moved - camera * scale));
                const double read = MCDrawnGrid::WindowPlace(camera * scale, sizes.Window, sizes.Drawn,
                                                             MCDrawnGrid::UnmovedOffset(sizes.Drawn, fraction));
                mostMisread = std::max(mostMisread, std::fabs(read - origin));
            }
        }

        // Drawn at the window's own size the grid leaves the camera's whole fraction out, up to a pixel.
        CHECK(mostMoved <= (sizes.Window == sizes.Drawn ? 1.0 : 0.5) + Near);
        CHECK(mostApart < Near);
        // A whole number of the grid's steps: under one drawn pixel's.
        CHECK(mostMisread < 1.0 / static_cast<double>(sizes.Drawn) + Near);
    }
}

/// <summary>
/// Port-only (HDSmoothCamera): the drawn pixels that show a window pixel (MCDrawnGrid::Showing, which the composite
/// shows the world within, its edge past them) are exactly those whose window pixel is in [0, W): all of them without a
/// fraction; with one, every drawn pixel but a strip past the edge the picture moved off, under one window pixel wide
/// (D / W drawn pixels), on one side only.
/// </summary>
TEST_CASE("presenter: a world's drawn pixels that show its window, past which it is shown as its edge")
{
    constexpr int32_t FractionStep = 29;
    constexpr int32_t Steps = MCDrawnGrid::FractionSteps;

    for (const GridSizes sizes :
         {GridSizes{764, 3599}, GridSizes{640, 1600}, GridSizes{1000, 640}, GridSizes{640, 640}})
    {
        MCTest::Scope scope(std::format("{} window pixels drawn at {}", sizes.Window, sizes.Drawn));
        const int64_t window = sizes.Window;
        const int64_t drawn = sizes.Drawn;
        // The widest strip: a whole window pixel's drawn pixels, rounded up.
        const int64_t widest = (drawn + window - 1) / window;
        int64_t wrong = 0;
        int64_t wideStrips = 0;
        int64_t bothSides = 0;
        int64_t cutWithout = 0;

        for (auto origin = static_cast<int32_t>(-window); origin <= window; origin += 13)
        {
            for (int32_t fraction = 1 - Steps; fraction < Steps; fraction += FractionStep)
            {
                const int32_t offset = MCDrawnGrid::Offset(origin, sizes.Window, sizes.Drawn, fraction);
                const auto [first, last] = MCDrawnGrid::Showing(sizes.Window, sizes.Drawn, offset);

                for (int64_t p = 0; p < drawn; ++p)
                {
                    const int32_t shown = MCDrawnGrid::WindowPixel(p, sizes.Window, sizes.Drawn, offset);
                    const bool showing = shown >= 0 && shown < window;
                    wrong += showing != (p >= first && p <= last) ? 1 : 0;
                }

                wideStrips += first > widest || drawn - 1 - last > widest ? 1 : 0;
                bothSides += first > 0 && last < drawn - 1 ? 1 : 0;
            }

            const int32_t whole = MCDrawnGrid::Offset(origin, sizes.Window, sizes.Drawn);
            const auto [first, last] = MCDrawnGrid::Showing(sizes.Window, sizes.Drawn, whole);
            cutWithout += first != 0 || last != drawn - 1 ? 1 : 0;
        }

        CHECK_EQ(wrong, 0);
        CHECK_EQ(wideStrips, 0);
        CHECK_EQ(bothSides, 0);
        CHECK_EQ(cutWithout, 0);
    }
}

/// <summary>
/// Port-only (MCDrawnGrid): over a world on a grid of its own, the mouse picks the window pixel the picture shows where
/// it points (MCDisplay::OnShownGrids). A 764-pixel world drawn at 3599 (full screen on this Mac) at its corner's every
/// offset across a window pixel: at each drawn pixel's centre (but those exactly on a window pixel's edge), the point
/// lands in the window pixel the drawn pixel shows, on both sides of every edge, where the plain mapping misses some;
/// a point over a world on no offset, or past its rectangle, stays where it was.
/// </summary>
TEST_CASE("presenter: over a world on its drawn grid, the mouse picks the pixel the picture shows there")
{
    constexpr uint32_t Window = 764;
    constexpr uint32_t Drawn = 3599;
    constexpr uint32_t WindowRows = 430;
    constexpr uint32_t DrawnRows = 2022;
    constexpr int32_t Left = 18;
    constexpr int32_t Top = 7;
    MCShownGrid grid;
    grid.Rect = MCRect{Left, Top, Left + static_cast<int32_t>(Window) - 1, Top + static_cast<int32_t>(WindowRows) - 1};
    grid.Window = {Window, WindowRows};
    grid.Drawn = {Drawn, DrawnRows};
    const std::array<MCShownGrid, 1> grids = {grid};
    int64_t points = 0;
    int64_t missed = 0;
    int64_t plainMissed = 0;
    int64_t edges = 0;
    int64_t movedDown = 0;
    std::set<int32_t> offsets;
    constexpr float Middle = static_cast<float>(Top) + 0.5f * static_cast<float>(WindowRows);

    // The corner's places across a window pixel's worth of the drawn grid's offsets.
    for (int32_t origin = 0; origin < 2 * static_cast<int32_t>(Window); origin += 3)
    {
        grid.Offset = {MCDrawnGrid::Offset(origin, Window, Drawn), 0};
        offsets.insert(grid.Offset[0]);
        const std::array<MCShownGrid, 1> shown = {grid};
        int32_t last = -1;

        for (int64_t m = 0; m < Drawn; ++m)
        {
            const int32_t expected = MCDrawnGrid::WindowPixel(m, Window, Drawn, grid.Offset[0]);
            const bool edge = expected != last;
            last = expected;

            // A centre exactly on a window pixel's edge belongs to the one after it, which a float can't promise.
            if (((2 * m + 1) * Window - 2 * static_cast<int64_t>(grid.Offset[0])) % (2 * Drawn) == 0)
            {
                continue;
            }

            float x = static_cast<float>(Left) +
                      (static_cast<float>(m) + 0.5f) * static_cast<float>(Window) / static_cast<float>(Drawn);
            float y = Middle;
            const int32_t plain = static_cast<int32_t>(std::floor(x)) - Left;
            MCDisplay::OnShownGrids(shown, x, y);
            const int32_t picked = static_cast<int32_t>(std::floor(x)) - Left;
            ++points;
            edges += edge ? 1 : 0;
            missed += picked != expected ? 1 : 0;
            plainMissed += plain != expected ? 1 : 0;
            movedDown += y != Middle ? 1 : 0;
        }
    }

    std::cout << std::format("  {} points, {} at a window pixel's first drawn pixel; {} the plain mapping misses\n",
                             points, edges, plainMissed);
    CHECK(offsets.size() > 2);
    CHECK(edges > 0);
    CHECK_EQ(missed, 0);
    CHECK(plainMissed > 0);
    CHECK_EQ(movedDown, 0);

    // No offset: unchanged; past the rectangle: unchanged.
    float x = 123.456f;
    float y = 45.5f;
    MCDisplay::OnShownGrids(grids, x, y);
    CHECK_EQ(x, 123.456f);
    CHECK_EQ(y, 45.5f);
    grid.Offset = {MCDrawnGrid::Offset(1, Window, Drawn), MCDrawnGrid::Offset(1, WindowRows, DrawnRows)};
    REQUIRE(grid.Offset[0] != 0);
    const std::array<MCShownGrid, 1> offset = {grid};
    x = static_cast<float>(Left) - 0.25f;
    y = static_cast<float>(Top) + 3.5f;
    MCDisplay::OnShownGrids(offset, x, y);
    CHECK_EQ(x, static_cast<float>(Left) - 0.25f);
    CHECK_EQ(y, static_cast<float>(Top) + 3.5f);
}

/// <summary>
/// Port-only: where a world's drawn grid moves a point (MCDisplay::OnShownGrids), the screen's first and last pixels on
/// each axis keep the place the screen gives them (MCDisplay::KeptOnScreenEdge), so the mouse still scrolls the view
/// there; everywhere else the move holds.
/// </summary>
TEST_CASE("presenter: over a world's drawn grid, a point on the screen's edge pixels stays on them")
{
    constexpr int32_t Lines = 540;
    constexpr int32_t Lower = 10;

    // The top line moved a line and a quarter down (the smooth camera between pixels at the closest zoom), and the
    // bottom line a little up: each stays where it was.
    CHECK_EQ(MCDisplay::KeptOnScreenEdge(0.0f, 1.25f, 0, Lines), 0.0f);
    CHECK_EQ(MCDisplay::KeptOnScreenEdge(0.75f, 2.0f, 0, Lines), 0.75f);
    CHECK_EQ(MCDisplay::KeptOnScreenEdge(539.0f, 538.25f, 0, Lines), 539.0f);

    // The lines next to them move.
    CHECK_EQ(MCDisplay::KeptOnScreenEdge(1.0f, 2.25f, 0, Lines), 2.25f);
    CHECK_EQ(MCDisplay::KeptOnScreenEdge(538.75f, 537.5f, 0, Lines), 537.5f);

    // A screen that starts lower in the view's space.
    CHECK_EQ(MCDisplay::KeptOnScreenEdge(10.5f, 11.75f, Lower, Lines), 10.5f);
    CHECK_EQ(MCDisplay::KeptOnScreenEdge(11.5f, 12.75f, Lower, Lines), 12.75f);
}

namespace
{
    /// <summary>
    /// Boots mission 1, picks <paramref name="uiResolution"/> (GUiResolution) and makes the window 1600x1200:
    /// the screen is then <paramref name="lines"/> tall at the window's aspect, and the world view is composited at
    /// the window's pixels (the display's underlay scale is the window's lines per screen line).
    /// </summary>
    void CheckUiResolution(int uiResolution, int lines)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        REQUIRE(MCTestGame::StartMission(1));
        const std::shared_ptr<MCDisplay> display = GuiSystem().Display();
        REQUIRE(display != nullptr);
        GUiResolution = uiResolution;
        REQUIRE(SDL_SetWindowSize(&display->Window(), 1600, 1200));
        SDL_SyncWindow(&display->Window());
        MCTestGame::RunFrame(1.0f / 15.0f);

        int pixelWidth = 0;
        int pixelHeight = 0;
        REQUIRE(SDL_GetWindowSizeInPixels(&display->Window(), &pixelWidth, &pixelHeight));
        REQUIRE(pixelHeight > lines);
        CHECK_EQ(GuiSystem().Height(), lines);
        CHECK_EQ(GuiSystem().Width(), static_cast<int32_t>(std::lround(static_cast<double>(pixelWidth) * lines /
                                                                       static_cast<double>(pixelHeight))));
        CHECK_EQ(display->Height(), lines);
        CHECK(std::fabs(display->UnderlayScale() - static_cast<float>(pixelHeight) / static_cast<float>(lines)) <
              0.01f);
    }
}

TEST_CASE_ISOLATED("game: UI RESOLUTION 480P draws the mission's UI 480 lines tall in a taller window")
{
    CheckUiResolution(480, 480);
}

TEST_CASE_ISOLATED("game: UI RESOLUTION NATIVE stops at 1080 lines")
{
    CheckUiResolution(0, MaxUiResolution);
}

/// <summary>
/// A window-following screen's size: the window's pixels up to the most lines (UI RESOLUTION, or the window's points
/// for NATIVE on a Retina screen), at the window's aspect; a bigger interface takes that many times fewer lines, never
/// fewer than the smallest screen's 480; a window shorter than the most is the line count it divides.
/// </summary>
TEST_CASE("presenter: a bigger interface gives the screen that many times fewer lines")
{
    /// <summary>A window (pixels, pixels a point), the screen's limits at 1080P or NATIVE, and the screen it gets.</summary>
    struct MCFitCase
    {
        int WindowWidth = 0;
        int WindowHeight = 0;
        float DisplayScale = 1.0f;
        bool Native = false;
        float InterfaceScale = 1.0f;
        int ScreenWidth = 0;
        int ScreenHeight = 0;
    };

    const MCFitCase cases[] = {
        // 1600x1200 at 1080P: 1080 lines, then 864 at 125%, 720 at 150% and 540 at 200%.
        {1600, 1200, 1.0f, false, 1.0f, 1440, 1080},
        {1600, 1200, 1.0f, false, 1.25f, 1152, 864},
        {1600, 1200, 1.0f, false, 1.5f, 960, 720},
        {1600, 1200, 1.0f, false, 2.0f, 720, 540},
        // A Retina MacBook's 3024x1890 at NATIVE: its 945 points, 630 lines at 150%, and 480 (not 473) at 200%.
        {3024, 1890, 2.0f, true, 1.0f, 1512, 945},
        {3024, 1890, 2.0f, true, 1.5f, 1008, 630},
        {3024, 1890, 2.0f, true, 2.0f, 768, 480},
        // A window shorter than the most: its own lines are divided.
        {1280, 800, 1.0f, false, 1.0f, 1280, 800},
        {1280, 800, 1.0f, false, 1.25f, 1024, 640},
        // The smallest window keeps the smallest screen.
        {640, 480, 1.0f, false, 2.0f, 640, 480},
        // AUTO: the user's 14-inch Retina MacBook at 1080P and at NATIVE (945 lines) both take 200%, the original's
        // proportions (NATIVE's 473 lines held to the smallest screen's 480).
        {3024, 1890, 2.0f, false, MCDisplay::AutoInterface, 864, 540},
        {3024, 1890, 2.0f, true, MCDisplay::AutoInterface, 768, 480},
    };

    for (const MCFitCase& fitCase : cases)
    {
        MCTest::Scope scope(std::format("{}x{} at {}x, interface {}", fitCase.WindowWidth, fitCase.WindowHeight,
                                        fitCase.DisplayScale, fitCase.InterfaceScale));
        const MCScreenFit fit{.MaxHeight = MaxUiResolution,
                              .FollowDisplayScale = fitCase.Native,
                              .InterfaceScale = fitCase.InterfaceScale};
        const SDL_Point screen =
            MCDisplay::FollowingScreenSize(fitCase.WindowWidth, fitCase.WindowHeight, fitCase.DisplayScale, fit);
        CHECK_EQ(screen.x, fitCase.ScreenWidth);
        CHECK_EQ(screen.y, fitCase.ScreenHeight);
    }
}

/// <summary>
/// Port fix: AUTO's screen takes a whole number of the window's pixels each, the nearest to its stretch (1440 lines: 480,
/// three each, not 540 at 2.67); a screen drawn at the size it is shown (HD art) only where that makes its interface
/// bigger. A size chosen, or a window the nearest whole number can't fit, keeps its lines. The view is then shown at that
/// whole number, centred, rather than stretched over the pixel or two it falls short.
/// </summary>
TEST_CASE("presenter: AUTO's screen takes a whole number of the window's pixels each")
{
    /// <summary>A window, its interface size, whether it shows the screen in its own pixels, and the screen it gets.</summary>
    struct MCWholeCase
    {
        int WindowWidth = 0;
        int WindowHeight = 0;
        float InterfaceScale = MCDisplay::AutoInterface;
        bool OwnPixels = true;
        int ScreenWidth = 0;
        int ScreenHeight = 0;
        int LeastStretch = 1;
        bool FillsWindow = false;
    };

    const MCWholeCase cases[] = {
        // 1440 lines, and as wide again: three each.
        {2560, 1440, MCDisplay::AutoInterface, true, 853, 480},
        {3440, 1440, MCDisplay::AutoInterface, true, 1146, 480},
        // 1200 and 1600 lines: two and three each.
        {1920, 1200, MCDisplay::AutoInterface, true, 960, 600},
        {2560, 1600, MCDisplay::AutoInterface, true, 853, 533},
        // 1080P and 4K: two and four each already.
        {1920, 1080, MCDisplay::AutoInterface, true, 960, 540},
        {3840, 2160, MCDisplay::AutoInterface, true, 960, 540},
        // 900 lines: two each would leave 450, under the smallest screen's 480; AUTO's 480 kept. 1440 in a window's
        // frame (1369): three each would leave 456; AUTO's 540 kept.
        {1600, 900, MCDisplay::AutoInterface, true, 853, 480},
        {2560, 1369, MCDisplay::AutoInterface, true, 1010, 540},
        // Half a 1440-line screen: three each would leave 426 columns, under the smallest screen's 640; AUTO's 540 kept.
        {1280, 1440, MCDisplay::AutoInterface, true, 640, 540},
        // Drawn at the size it's shown: the same where it's bigger for it (1440, 1600, and 1949 lines of a 4K screen).
        {2560, 1440, MCDisplay::AutoInterface, false, 853, 480},
        {3440, 1440, MCDisplay::AutoInterface, false, 1146, 480},
        {2560, 1600, MCDisplay::AutoInterface, false, 853, 533},
        {3840, 1949, MCDisplay::AutoInterface, false, 960, 487},
        {1920, 1080, MCDisplay::AutoInterface, false, 960, 540},
        {3840, 2160, MCDisplay::AutoInterface, false, 960, 540},
        // Where it would be smaller (1200 lines: 600; 2260: 565; a 1346-line window: 673), or can't fit: AUTO's 540 kept.
        {1920, 1200, MCDisplay::AutoInterface, false, 864, 540},
        {3600, 2260, MCDisplay::AutoInterface, false, 860, 540},
        {2160, 1346, MCDisplay::AutoInterface, false, 867, 540},
        {2560, 1369, MCDisplay::AutoInterface, false, 1010, 540},
        {1280, 1440, MCDisplay::AutoInterface, false, 640, 540},
        {1440, 900, MCDisplay::AutoInterface, false, 768, 480},
        // Just under 720 lines the nearest is one each: the window's own lines; HD art with SMOOTH FONT off keeps AUTO's 480,
        // as at 720, and its two each and more.
        {1280, 719, MCDisplay::AutoInterface, true, 1280, 719},
        {1280, 719, MCDisplay::AutoInterface, true, 855, 480, 2},
        {1280, 720, MCDisplay::AutoInterface, true, 853, 480, 2},
        {1920, 1200, MCDisplay::AutoInterface, true, 960, 600, 2},
        // Shorter windows: AUTO's quarter steps, as with SMOOTH FONT on (125 percent from 601 to 659 lines).
        {1280, 600, MCDisplay::AutoInterface, true, 1024, 480, 2},
        {1280, 601, MCDisplay::AutoInterface, true, 1024, 481, 2},
        {1280, 659, MCDisplay::AutoInterface, true, 1024, 527, 2},
        {1280, 659, MCDisplay::AutoInterface, false, 1024, 527, 2},
        {1280, 660, MCDisplay::AutoInterface, true, 931, 480, 2},
        // Too narrow for AUTO's lines (under 640 columns): the window's own, not a smaller view with nothing larger.
        {640, 600, MCDisplay::AutoInterface, true, 640, 600, 2},
        {640, 719, MCDisplay::AutoInterface, true, 640, 719, 2},
        {640, 719, MCDisplay::AutoInterface, true, 640, 719, 2, true},
        {720, 640, MCDisplay::AutoInterface, true, 720, 640, 2},
        {720, 640, MCDisplay::AutoInterface, true, 720, 640, 2, true},
        {799, 640, MCDisplay::AutoInterface, true, 799, 640, 2},
        {800, 640, MCDisplay::AutoInterface, true, 640, 512, 2},
        {1281, 1200, MCDisplay::AutoInterface, true, 640, 600, 2, true},
        {1280, 1101, MCDisplay::AutoInterface, true, 640, 550, 2, true},
        // Shown over the whole window (StretchToFit): smaller only where the window is a whole number of it both ways.
        {1920, 1200, MCDisplay::AutoInterface, true, 960, 600, 2, true},
        {1921, 1200, MCDisplay::AutoInterface, true, 864, 540, 2, true},
        {1920, 1201, MCDisplay::AutoInterface, true, 863, 540, 2, true},
        {1921, 1200, MCDisplay::AutoInterface, true, 960, 600, 2, false},
        // A bigger one as ever.
        {2560, 1440, MCDisplay::AutoInterface, true, 853, 480, 2, true},
        // A size chosen: as before, either way.
        {2560, 1440, 1.5f, true, 1280, 720},
        {2560, 1440, 1.5f, false, 1280, 720},
    };

    for (const MCWholeCase& wholeCase : cases)
    {
        MCTest::Scope scope(std::format("{}x{}, interface {}, own pixels {}, least {}, fills {}", wholeCase.WindowWidth,
                                        wholeCase.WindowHeight, wholeCase.InterfaceScale, wholeCase.OwnPixels,
                                        wholeCase.LeastStretch, wholeCase.FillsWindow));
        const MCScreenFit fit{.MaxHeight = MaxUiResolution,
                              .InterfaceScale = wholeCase.InterfaceScale,
                              .OwnPixels = wholeCase.OwnPixels,
                              .LeastStretch = wholeCase.LeastStretch,
                              .FillsWindow = wholeCase.FillsWindow};
        const SDL_Point screen =
            MCDisplay::FollowingScreenSize(wholeCase.WindowWidth, wholeCase.WindowHeight, 1.0f, fit);
        CHECK_EQ(screen.x, wholeCase.ScreenWidth);
        CHECK_EQ(screen.y, wholeCase.ScreenHeight);
    }

    // Shown three times its size, centred from a whole window pixel: a column (and a row) of the window to spare, after it.
    CHECK(SameViewport(MCPresentViewport(2560, 1440, 853, 480, {}), MCViewport{0.0f, 0.0f, 2559.0f, 1440.0f}));
    CHECK(SameViewport(MCPresentViewport(2561, 1201, 1280, 600, {}), MCViewport{0.0f, 0.0f, 2560.0f, 1200.0f}));
    // A screen that doesn't fit a whole number of times is letterboxed as before.
    CHECK(SameViewport(MCPresentViewport(2560, 1440, 960, 540, {}), MCViewport{0.0f, 0.0f, 2560.0f, 1440.0f}));
}

namespace
{
    /// <summary>The colour SDL clears the window to around the view: no view pixel's (their green is under 256's).</summary>
    constexpr SDL_Color OutsideView{255, 255, 255, 255};

    /// <summary>
    /// The view pixel (<paramref name="x"/>, <paramref name="y"/>)'s colour in the coded picture: its column in red
    /// and green, its row in blue and alpha.
    /// </summary>
    SDL_Color CodedPixel(int x, int y)
    {
        constexpr int Byte = 256;
        return SDL_Color{static_cast<uint8_t>(x % Byte), static_cast<uint8_t>(x / Byte), static_cast<uint8_t>(y % Byte),
                         static_cast<uint8_t>(y / Byte)};
    }

    /// <summary>The view pixel a window pixel of the coded picture shows, or none outside the view.</summary>
    std::optional<SDL_Point> CodedPoint(SDL_Color color)
    {
        if (color.r == OutsideView.r && color.g == OutsideView.g && color.b == OutsideView.b &&
            color.a == OutsideView.a)
        {
            return std::nullopt;
        }

        constexpr int Byte = 256;
        return SDL_Point{color.r + (color.g * Byte), color.b + (color.a * Byte)};
    }
}

/// <summary>
/// Port fix (Astra's review of 0.9.2's soft-frame, #6): a view with an odd window pixel to spare (AUTO's 853 lines across
/// 2560, three each; at 1600x900, 1.875 each) is shown, pointed at and read from one whole window pixel. SDL's logical
/// presentation (the software renderer's) draws a coded picture; at the view's first and last pixels and just outside
/// them, each window pixel, at its left edge, middle and right, picks the view pixel SDL shows there (none outside), and
/// the viewport the GPU blits to and a screenshot reads (rounded) starts on that pixel. The view's origin was .5: SDL
/// drew from 0, the GPU and a screenshot from 1, and the mouse took a pixel's left third as the view pixel before; and
/// at 1.875 each the mouse's point, not the pixel's middle, picked the view pixel before at some.
/// </summary>
TEST_CASE("presenter: a view with an odd pixel to spare is shown, pointed at and read from one whole window pixel")
{
    /// <summary>A window's pixels, the view shown in it, and how MCSdlPresenter presents it.</summary>
    struct MCOddCase
    {
        int OutputWidth = 0;
        int OutputHeight = 0;
        int ViewWidth = 0;
        int ViewHeight = 0;
        SDL_RendererLogicalPresentation Presentation = SDL_LOGICAL_PRESENTATION_INTEGER_SCALE;
    };

    // A column to spare (AUTO at 1440 lines), three (four each), a column and a row: composited at the window's pixels,
    // whole (SDL's integer scale). A column at 1.875 each (AUTO at 900 lines), letterboxed.
    for (const MCOddCase& odd :
         {MCOddCase{2560, 1440, 853, 480}, MCOddCase{2563, 1920, 640, 480}, MCOddCase{2561, 1201, 1280, 600},
          MCOddCase{1600, 900, 853, 480, SDL_LOGICAL_PRESENTATION_LETTERBOX}})
    {
        const MCViewport viewport =
            MCPresentViewport(odd.OutputWidth, odd.OutputHeight, odd.ViewWidth, odd.ViewHeight, {});
        MCTest::Scope scope(std::format("{}x{} in {}x{}, from {},{}", odd.ViewWidth, odd.ViewHeight, odd.OutputWidth,
                                        odd.OutputHeight, viewport.X, viewport.Y));
        CHECK_EQ(viewport.X, std::floor(viewport.X));
        CHECK_EQ(viewport.Y, std::floor(viewport.Y));

        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> output(
            SDL_CreateSurface(odd.OutputWidth, odd.OutputHeight, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
        REQUIRE(output != nullptr);
        std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(SDL_CreateSoftwareRenderer(output.get()),
                                                                               SDL_DestroyRenderer);
        REQUIRE(renderer != nullptr);
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> picture(
            SDL_CreateTexture(renderer.get(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, odd.ViewWidth,
                              odd.ViewHeight),
            SDL_DestroyTexture);
        REQUIRE(picture != nullptr);
        std::vector<SDL_Color> coded(static_cast<size_t>(odd.ViewWidth) * static_cast<size_t>(odd.ViewHeight));

        for (int y = 0; y < odd.ViewHeight; y++)
        {
            for (int x = 0; x < odd.ViewWidth; x++)
            {
                coded[(static_cast<size_t>(y) * static_cast<size_t>(odd.ViewWidth)) + static_cast<size_t>(x)] =
                    CodedPixel(x, y);
            }
        }

        REQUIRE(SDL_UpdateTexture(picture.get(), nullptr, coded.data(),
                                  odd.ViewWidth * static_cast<int>(sizeof(SDL_Color))));
        REQUIRE(SDL_SetTextureBlendMode(picture.get(), SDL_BLENDMODE_NONE));
        REQUIRE(SDL_SetTextureScaleMode(picture.get(), SDL_SCALEMODE_NEAREST));

        REQUIRE(SDL_SetRenderLogicalPresentation(renderer.get(), odd.ViewWidth, odd.ViewHeight, odd.Presentation));
        REQUIRE(SDL_SetRenderDrawColor(renderer.get(), OutsideView.r, OutsideView.g, OutsideView.b, OutsideView.a));
        REQUIRE(SDL_RenderClear(renderer.get()));
        REQUIRE(SDL_RenderTexture(renderer.get(), picture.get(), nullptr, nullptr));
        REQUIRE(SDL_FlushRenderer(renderer.get()));

        const auto shownAt = [&output](int x, int y)
        {
            const auto* const row = static_cast<const SDL_Color*>(output->pixels) +
                                    (static_cast<ptrdiff_t>(y) * output->pitch / static_cast<int>(sizeof(SDL_Color)));
            return CodedPoint(row[x]);
        };

        const auto first = static_cast<int>(viewport.X);
        const auto top = static_cast<int>(viewport.Y);
        const auto last = static_cast<int>(viewport.X + viewport.W) - 1;
        const auto bottom = static_cast<int>(viewport.Y + viewport.H) - 1;
        CHECK(shownAt(first, top).has_value());
        CHECK(shownAt(last, bottom).has_value());

        // Across a middle row, and down a middle column: the first and last pixels, the ones beside them, and those
        // just outside, where the window has them.
        const int middleY = (top + bottom) / 2;
        const int middleX = (first + last) / 2;

        for (const bool across : {true, false})
        {
            const int from = across ? first : top;
            const int to = across ? last : bottom;
            const int most = across ? odd.OutputWidth : odd.OutputHeight;

            for (const int at : {from - 1, from, from + 1, from + 2, from + 3, to - 3, to - 2, to - 1, to, to + 1})
            {
                if (at < 0 || at >= most)
                {
                    continue;
                }

                const int windowX = across ? at : middleX;
                const int windowY = across ? middleY : at;
                const std::optional<SDL_Point> shown = shownAt(windowX, windowY);

                for (const float within : {0.0f, 0.5f, 0.99f})
                {
                    MCTest::Scope pixelScope(std::format("window {},{} +{}", windowX, windowY, within));
                    const float pointX = static_cast<float>(windowX) + (across ? within : 0.5f);
                    const float pointY = static_cast<float>(windowY) + (across ? 0.5f : within);
                    float logicalX = 0.0f;
                    float logicalY = 0.0f;
                    const bool inside =
                        MCDisplay::MapToLogical(viewport, odd.ViewWidth, odd.ViewHeight, MCDisplay::PixelMiddle(pointX),
                                                MCDisplay::PixelMiddle(pointY), logicalX, logicalY);
                    REQUIRE_EQ(inside, shown.has_value());

                    if (shown.has_value())
                    {
                        CHECK_EQ(static_cast<int>(std::floor(logicalX)), shown->x);
                        CHECK_EQ(static_cast<int>(std::floor(logicalY)), shown->y);
                    }
                }
            }
        }

        // The GPU blits to, and a screenshot reads from, the viewport rounded: the same pixel.
        CHECK_EQ(static_cast<int>(std::lround(viewport.X)), first);
        CHECK_EQ(static_cast<int>(std::lround(viewport.Y)), top);
    }
}

/// <summary>
/// Port fix (Astra's reviews of softframe-review-092): the mouse at a window pixel's middle picks exactly the screen
/// pixel it falls on, the one the sharp screen (HD's: pixels.hlsli's WindowPixel, in whole numbers) shows there, at every
/// pixel of big and odd windows, across and down; the CPU's composite (MCComposeScaled, in doubles) shows the same one but
/// at an exact tie, where it rounds down. In floats, the mouse took 2740 where 2739 shows in a 3200-wide window (a
/// product past 2^23 lost the middle's .5); times the screen's pixels per window pixel, as the plain GPU composite takes
/// them, 2248 where 2247 shows at 2626, and 5 where 6 shows at row 18 of 1480 lines (a tie).
/// </summary>
TEST_CASE("presenter: the mouse picks exactly the screen pixel a window pixel's middle falls on")
{
    /// <summary>The screen pixel the sharp screen shows at output pixel <paramref name="pixel"/> (WindowPixel).</summary>
    const auto sharpShown = [](int pixel, int screen, int output)
    {
        return static_cast<int>((((2 * static_cast<int64_t>(pixel)) + 1) * screen) /
                                (2 * static_cast<int64_t>(output)));
    };

    /// <summary>Whether output pixel <paramref name="pixel"/>'s middle falls exactly on a screen pixel's edge.</summary>
    const auto onEdge = [](int pixel, int screen, int output)
    { return ((((2 * static_cast<int64_t>(pixel)) + 1) * screen) % (2 * static_cast<int64_t>(output))) == 0; };
    /// <summary>The screen pixel the CPU's composite (MCComposeScaled) shows at output pixel <paramref name="pixel"/>.</summary>
    const auto cpuShown = [](int pixel, int screen, int output)
    {
        const double step = static_cast<double>(screen) / output;
        return std::min(static_cast<int>(std::floor((pixel + 0.5) * step)), screen - 1);
    };

    /// <summary>
    /// The screen pixels the mouse picks at output pixel <paramref name="pixel"/>, across and down, on a screen
    /// <paramref name="screen"/> pixels square shown over <paramref name="output"/>.
    /// </summary>
    const auto picked = [](int pixel, int screen, int output)
    {
        const MCViewport viewport{0.0f, 0.0f, static_cast<float>(output), static_cast<float>(output)};
        float logicalX = 0.0f;
        float logicalY = 0.0f;
        const float middle = MCDisplay::PixelMiddle(static_cast<float>(pixel));
        MCDisplay::MapToLogical(viewport, screen, screen, middle, middle, logicalX, logicalY);
        return std::pair{static_cast<int>(std::floor(logicalX)), static_cast<int>(std::floor(logicalY))};
    };

    // Astra's: a big window's product, a quotient just under a whole number, a tie the plain composite rounds down.
    struct MCFoundPick
    {
        int Output = 0;
        int Screen = 0;
        int Pixel = 0;
        int Shown = 0;
    };

    for (const MCFoundPick& found :
         {MCFoundPick{3200, 2743, 3196, 2739}, MCFoundPick{2626, 2251, 2622, 2247}, MCFoundPick{1480, 480, 18, 6}})
    {
        MCTest::Scope scope(std::format("pixel {} of {} over {}", found.Pixel, found.Screen, found.Output));
        CHECK_EQ(sharpShown(found.Pixel, found.Screen, found.Output), found.Shown);
        CHECK_EQ(cpuShown(found.Pixel, found.Screen, found.Output), found.Shown);
        CHECK((picked(found.Pixel, found.Screen, found.Output) == std::pair{found.Shown, found.Shown}));
    }

    for (const auto& [output, screen] :
         {std::pair{3200, 2743}, std::pair{2626, 2251}, std::pair{1480, 480}, std::pair{1036, 600}, std::pair{880, 480},
          std::pair{848, 480}, std::pair{1600, 853}, std::pair{5120, 2743}, std::pair{1281, 641},
          std::pair{4725, 4719}})
    {
        MCTest::Scope scope(std::format("{} screen pixels over {}", screen, output));
        int missed = 0;
        int cpuMissed = 0;

        for (int pixel = 0; pixel < output; ++pixel)
        {
            const int sharp = sharpShown(pixel, screen, output);
            missed += picked(pixel, screen, output) != std::pair{sharp, sharp} ? 1 : 0;
            cpuMissed += !onEdge(pixel, screen, output) && cpuShown(pixel, screen, output) != sharp ? 1 : 0;
        }

        CHECK_EQ(missed, 0);
        CHECK_EQ(cpuMissed, 0);
    }
}

/// <summary>
/// AUTO's interface scale keeps the original's proportions: the screen's lines over 480, in quarter steps from 1 to 2.
/// </summary>
TEST_CASE("presenter: AUTO's interface scale keeps the original's proportions")
{
    // 1080P, and NATIVE on a 14-inch Retina laptop (945 lines): 2, the most.
    CHECK_EQ(MCDisplay::AutoInterfaceScale(1080), 2.0f);
    CHECK_EQ(MCDisplay::AutoInterfaceScale(945), 2.0f);
    // 900P and 720P; the original's 480 lines and fewer take none.
    CHECK_EQ(MCDisplay::AutoInterfaceScale(900), 2.0f);
    CHECK_EQ(MCDisplay::AutoInterfaceScale(720), 1.5f);
    CHECK_EQ(MCDisplay::AutoInterfaceScale(600), 1.25f);
    CHECK_EQ(MCDisplay::AutoInterfaceScale(MCDisplay::OriginalLines), 1.0f);
    CHECK_EQ(MCDisplay::AutoInterfaceScale(400), 1.0f);
}

/// <summary>The interface size keys step through INTERFACE SIZE's choices and stop at either end.</summary>
TEST_CASE("presenter: the interface size steps through its choices")
{
    CHECK_EQ(SteppedInterfaceSize(OriginalInterfaceSize, 1), 125);
    CHECK_EQ(SteppedInterfaceSize(150, -1), 125);
    CHECK_EQ(SteppedInterfaceSize(175, 1), 200);
    CHECK_EQ(SteppedInterfaceSize(200, 1), 200);
    CHECK_EQ(SteppedInterfaceSize(OriginalInterfaceSize, -1), OriginalInterfaceSize);
    // A size that isn't a choice counts as the original's.
    CHECK_EQ(SteppedInterfaceSize(137, 1), 125);
}

namespace
{
    /// <summary>The UI RESOLUTION the interface size tests boot at: 1080 lines in the 1600x1200 window.</summary>
    constexpr int LargeWindowLines = 1080;

    /// <summary>
    /// Boots mission 1 in the 1600x1200 window at 1080P with the zoom free, the interface at the original's size.
    /// </summary>
    bool StartInLargeWindow()
    {
        MCTestGame::BootInLargeWindow(LargeWindowLines, OriginalInterfaceSize);
        return MCTestGame::StartMission(1);
    }

    /// <summary>Sends an SDL mouse event at window point (<paramref name="x"/>, <paramref name="y"/>) as play does, then a frame.</summary>
    void WindowMouse(SDL_EventType type, float x, float y)
    {
        SDL_Event event{};
        event.type = type;

        if (type == SDL_EVENT_MOUSE_MOTION)
        {
            event.motion.windowID = SDL_GetWindowID(&MCInput::Display()->Window());
            event.motion.x = x;
            event.motion.y = y;
        }
        else
        {
            event.button.windowID = SDL_GetWindowID(&MCInput::Display()->Window());
            event.button.button = SDL_BUTTON_LEFT;
            event.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            event.button.clicks = 1;
            event.button.x = x;
            event.button.y = y;
        }

        MCInput::HandleEvent(event);
        MCTestGame::RunFrame(1.0f / 15.0f);
    }

    /// <summary>The test's PREFS, which the game reads over the install's.</summary>
    std::filesystem::path UserPrefsPath()
    {
        return MCTestGame::PrefsPath();
    }

    /// <summary>The interface size saved in PREFS.</summary>
    MCFitResult<int32_t> SavedInterfaceSize()
    {
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Open(UserPrefsPath().string()), 0);
        REQUIRE_EQ(prefs.SeekBlock("MechCommander"), 0);
        return prefs.Read<int32_t>("InterfaceSize");
    }

    /// <summary>
    /// The tests' user folder's PREFS as it was when made, put back when it goes (later tests read it): a PREFS
    /// written meanwhile is removed if there was none.
    /// </summary>
    class MCKeptPrefs
    {
    public:
        MCKeptPrefs()
        {
            if (std::ifstream file(UserPrefsPath(), std::ios::binary); file)
            {
                _Kept = std::string(std::istreambuf_iterator<char>(file), {});
            }
        }

        ~MCKeptPrefs()
        {
            if (_Kept)
            {
                std::ofstream(UserPrefsPath(), std::ios::binary) << *_Kept;
            }
            else
            {
                std::filesystem::remove(UserPrefsPath());
            }
        }

        MCKeptPrefs(const MCKeptPrefs&) = delete;
        MCKeptPrefs& operator=(const MCKeptPrefs&) = delete;

    private:
        std::optional<std::string> _Kept;
    };
}

/// <summary>
/// INTERFACE SIZE 150% in a 1600x1200 window at 1080P: the screen goes from 1080 lines to 720 (960x720) at once, the
/// main view still shows the same lines of the world (one world pixel per window pixel still 1200 of them), and a
/// click where the window shows the tactical map's map moves the camera to that point of it.
/// </summary>
TEST_CASE_ISOLATED("game: INTERFACE SIZE 150% draws a 1080P mission's interface 720 lines tall over the same world")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(StartInLargeWindow());
    const std::shared_ptr<MCDisplay> display = GuiSystem().Display();
    const std::shared_ptr<MCViewWindow> view = MCMainView();
    REQUIRE(display != nullptr);
    REQUIRE(view != nullptr);
    REQUIRE_EQ(display->Height(), LargeWindowLines);
    const float zoom = view->ZoomHeight;
    const int32_t worldHeight = view->WorldHeight();
    CHECK(std::fabs(view->ZoomInHeight() - static_cast<float>(MCTestGame::LargeWindowHeight)) < 0.5f);

    GInterfaceSize = 150;
    MCTestGame::RunFrame(1.0f / 15.0f);
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK_EQ(display->Width(), 960);
    CHECK_EQ(display->Height(), 720);
    CHECK_EQ(GuiSystem().Height(), 720);
    CHECK_EQ(view->Height(), 720);
    CHECK_EQ(view->ZoomHeight, zoom);
    CHECK_EQ(view->WorldHeight(), worldHeight);
    CHECK(std::fabs(view->ZoomInHeight() - static_cast<float>(MCTestGame::LargeWindowHeight)) < 0.5f);

    // The middle of the map page, where the window shows it: the screen point times the window's pixels a line.
    const std::shared_ptr<MCTacticalMap> map = TacticalMap();
    REQUIRE(map != nullptr);
    REQUIRE(map->IsHidden() == 0);
    REQUIRE(TacticalInterface()->Battle().Page == MCTacmapPage::Map);
    const int32_t localX = (map->MapRect.left + map->MapRect.right) / 2;
    const int32_t localY = (map->MapRect.top + map->MapRect.bottom) / 2;
    const float scale = static_cast<float>(MCTestGame::LargeWindowHeight) / static_cast<float>(display->Height());
    const float windowX = (static_cast<float>(map->GlobalX() + localX) + 0.5f) * scale;
    const float windowY = (static_cast<float>(map->GlobalY() + localY) + 0.5f) * scale;
    MCVector3D target(static_cast<float>(localX), static_cast<float>(localY), 0.0f);
    map->TacMapToWorld(target, true);
    const MCVector3D before = view->GetCamera()->GetPosition();
    REQUIRE(std::fabs(before.X - target.X) + std::fabs(before.Y - target.Y) > 1.0f);

    WindowMouse(SDL_EVENT_MOUSE_MOTION, windowX, windowY);
    WindowMouse(SDL_EVENT_MOUSE_MOTION, windowX, windowY);
    WindowMouse(SDL_EVENT_MOUSE_BUTTON_DOWN, windowX, windowY);
    WindowMouse(SDL_EVENT_MOUSE_BUTTON_UP, windowX, windowY);
    const MCVector3D position = view->GetCamera()->GetPosition();
    CHECK(std::fabs(position.X - target.X) < 1.0f);
    CHECK(std::fabs(position.Y - target.Y) < 1.0f);
}

/// <summary>
/// In a mission, alt+= makes the interface a size bigger and alt+- a size smaller, at once, and PREFS keeps it; alt
/// let go after them doesn't toggle the tactical map, as alt alone does. Alt with the keypad's + and - does the same.
/// </summary>
TEST_CASE_ISOLATED("game: alt+= and alt+- step the interface size in a mission and PREFS keeps it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(StartInLargeWindow());
    const MCKeptPrefs keptPrefs;
    const std::filesystem::path prefsPath = UserPrefsPath();
    const std::shared_ptr<MCDisplay> display = GuiSystem().Display();
    const std::shared_ptr<MCTacticalMap> map = TacticalMap();
    REQUIRE(map != nullptr);
    const int32_t mapHidden = map->IsHidden();

    // A size the keys land on is kept as AUTO when it is AUTO's pick for this window: 200% of 1080 lines, or in the
    // screen's own pixels (no HD art) 600 lines, two of this 1200-line window's each, so 180%.
    constexpr int SharpAutoSize = 200;
    constexpr int WholeAutoSize = 180;
    constexpr int BelowAutoSize = 175;
    constexpr int AboveWholeAutoSize = 200;
    const int autoSize = display->SharpScreen() ? SharpAutoSize : WholeAutoSize;
    const auto kept = [autoSize](int size) { return size == autoSize ? AutoInterfaceSize : size; };

    MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_EQUALS);
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK_EQ(GInterfaceSize, kept(125));
    CHECK_EQ(display->Height(), 864);
    CHECK_EQ(map->IsHidden(), mapHidden);
    CHECK_EQ(SavedInterfaceSize(), MCFitResult<int32_t>(kept(125)));

    MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_MINUS);
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK_EQ(GInterfaceSize, kept(OriginalInterfaceSize));
    CHECK_EQ(display->Height(), LargeWindowLines);
    CHECK_EQ(map->IsHidden(), mapHidden);

    MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_KP_PLUS);
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK_EQ(GInterfaceSize, kept(125));
    MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_KP_MINUS);
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK_EQ(GInterfaceSize, kept(OriginalInterfaceSize));
    CHECK_EQ(map->IsHidden(), mapHidden);

    // AUTO: the screen takes AUTO's pick's lines.
    GInterfaceSize = AutoInterfaceSize;
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK_EQ(display->Height(), std::max(static_cast<int>(std::lround(static_cast<double>(LargeWindowLines) *
                                                                      OriginalInterfaceSize / autoSize)),
                                         MCDisplay::OriginalLines));

    // From AUTO the keys step on from its pick, and a step back onto the pick is AUTO again.
    REQUIRE(autoSize > OriginalInterfaceSize);
    MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_MINUS);
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK_EQ(GInterfaceSize, BelowAutoSize);
    CHECK_EQ(SavedInterfaceSize(), MCFitResult<int32_t>(BelowAutoSize));
    MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_EQUALS);
    MCTestGame::RunFrame(1.0f / 15.0f);
    CHECK_EQ(GInterfaceSize, AutoInterfaceSize);

    // AUTO's 180%, between two choices, is a stop of its own: up from it to 200%, and back down to it.
    if (autoSize == WholeAutoSize)
    {
        MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_EQUALS);
        MCTestGame::RunFrame(1.0f / 15.0f);
        CHECK_EQ(GInterfaceSize, AboveWholeAutoSize);
        MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_MINUS);
        MCTestGame::RunFrame(1.0f / 15.0f);
        CHECK_EQ(GInterfaceSize, AutoInterfaceSize);
    }

    // AUTO, the default, isn't written: PREFS without the key reads as AUTO.
    CHECK(!SavedInterfaceSize().has_value());
    GInterfaceSize = OriginalInterfaceSize;
    MCTestGame::RunFrame(1.0f / 15.0f);

    // PREFS read back: a size that isn't a choice is AUTO.
    {
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Create(prefsPath.string()), 0);
        prefs.WriteBlock("MechCommander");
        prefs.WriteIdLong("InterfaceSize", 175);
    }

    {
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Open(prefsPath.string()), 0);
        ReadPreferences(prefs);
        CHECK_EQ(GInterfaceSize, 175);
        prefs.Close();
        REQUIRE_EQ(prefs.Create(prefsPath.string()), 0);
        prefs.WriteBlock("MechCommander");
        prefs.WriteIdLong("InterfaceSize", 137);
    }

    {
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Open(prefsPath.string()), 0);
        ReadPreferences(prefs);
        CHECK_EQ(GInterfaceSize, AutoInterfaceSize);
    }
}

/// <summary>
/// Preferences' INTERFACE SIZE offers AUTO, labelled with the size it picks, and 100% to
/// 200%: a choice sets the interface size, CANCEL puts it back, and ACCEPT saves it in PREFS. The next mission draws its
/// interface at it: 150% of 1080P is 720 lines.
/// </summary>
TEST_CASE_ISOLATED("game: INTERFACE SIZE on the preferences screen is saved in PREFS and sizes the next mission")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootInLargeWindow(LargeWindowLines, OriginalInterfaceSize);
    REQUIRE(MCTestGame::StartLogistics());
    const MCKeptPrefs keptPrefs;
    constexpr int ChosenSize = 150;
    const std::string sizeId = "interface-size";
    const auto sizeSteps = static_cast<int32_t>(InterfaceSizes.size());

    // AUTO says the size it shows: at 1080 lines 200%, or in the screen's own pixels (no HD art) 180% (600 lines, two of
    // this 1200-line window's each).
    constexpr int SharpAutoSize = 200;
    constexpr int WholeAutoSize = 180;
    const int largeAutoSize = GuiSystem().Display()->SharpScreen() ? SharpAutoSize : WholeAutoSize;
    const auto autoLabel = [](int size) { return std::format("Auto ({}%)", size); };

    // The stepper shows the size as it is; AUTO comes first, then each size; Left and Right step through them.
    std::shared_ptr<MCPrefsScreen> prefs = MCRemadeTest::OpenPreferences(MCSettingsModel::MCSection::Display);
    REQUIRE(prefs != nullptr);
    CHECK_EQ(MCRemadeTest::StepWords(*prefs, sizeId), std::format("{}%", OriginalInterfaceSize));
    REQUIRE(MCRemadeTest::KeyOn(*prefs, sizeId, SDL_SCANCODE_LEFT));
    CHECK_EQ(GInterfaceSize, AutoInterfaceSize);
    CHECK_EQ(MCRemadeTest::StepWords(*prefs, sizeId), autoLabel(largeAutoSize));

    for (const int size : InterfaceSizes)
    {
        REQUIRE(MCRemadeTest::KeyOn(*prefs, sizeId, SDL_SCANCODE_RIGHT));
        CHECK_EQ(GInterfaceSize, size);
        CHECK_EQ(MCRemadeTest::StepWords(*prefs, sizeId), std::format("{}%", size));
    }

    // The size chosen, then CANCEL: as it was.
    REQUIRE(MCRemadeTest::KeyOn(*prefs, sizeId, SDL_SCANCODE_LEFT, sizeSteps));
    CHECK_EQ(MCRemadeTest::StepWords(*prefs, sizeId), autoLabel(largeAutoSize));
    const auto chosenSteps = static_cast<int32_t>(
        std::ranges::distance(InterfaceSizes.begin(), std::ranges::find(InterfaceSizes, ChosenSize)) + 1);
    REQUIRE(MCRemadeTest::KeyOn(*prefs, sizeId, SDL_SCANCODE_RIGHT, chosenSteps));
    CHECK_EQ(GInterfaceSize, ChosenSize);
    CHECK_EQ(MCRemadeTest::StepWords(*prefs, sizeId), std::format("{}%", ChosenSize));
    REQUIRE(MCRemadeTest::LeavePreferences(*prefs, "cancel"));
    CHECK_EQ(GInterfaceSize, OriginalInterfaceSize);

    // Opened again: as it is; chosen and ACCEPTed, saved.
    prefs = MCRemadeTest::OpenPreferences(MCSettingsModel::MCSection::Display);
    REQUIRE(prefs != nullptr);
    CHECK_EQ(MCRemadeTest::StepWords(*prefs, sizeId), std::format("{}%", OriginalInterfaceSize));
    REQUIRE(MCRemadeTest::KeyOn(*prefs, sizeId, SDL_SCANCODE_LEFT));
    CHECK_EQ(MCRemadeTest::StepWords(*prefs, sizeId), autoLabel(largeAutoSize));
    REQUIRE(MCRemadeTest::KeyOn(*prefs, sizeId, SDL_SCANCODE_RIGHT, chosenSteps));
    REQUIRE(MCRemadeTest::LeavePreferences(*prefs, "accept"));
    CHECK_EQ(SavedInterfaceSize(), MCFitResult<int32_t>(ChosenSize));

    // The next mission: the screen has that many times fewer lines, at the window's aspect.
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::shared_ptr<MCDisplay> display = GuiSystem().Display();
    REQUIRE(display != nullptr);
    const int lines = LargeWindowLines * OriginalInterfaceSize / ChosenSize;
    CHECK_EQ(display->Height(), lines);
    CHECK_EQ(display->Width(), lines * MCTestGame::LargeWindowWidth / MCTestGame::LargeWindowHeight);
    CHECK_EQ(GuiSystem().Height(), lines);
}

/// <summary>
/// BATTLE RESOLUTION on the preferences screen offers the window's own size and the sizes of the same shape with fewer
/// lines (none the window hasn't more of); CANCEL puts it back, ACCEPT saves it, and lines a smaller window hasn't are
/// native there while PREFS keeps them.
/// </summary>
TEST_CASE_ISOLATED("game: BATTLE RESOLUTION offers the sizes below the window's and is saved in PREFS")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootInLargeWindow(LargeWindowLines, OriginalInterfaceSize);
    REQUIRE(MCTestGame::StartLogistics());
    const MCKeptPrefs keptPrefs;
    const std::string id = "battle-resolution";
    constexpr std::string_view Native = "Native (1600x1200)";
    constexpr std::array<std::pair<int, std::string_view>, 3> Offered = {
        {{1080, "1440x1080"}, {900, "1200x900"}, {720, "960x720"}}};

    std::shared_ptr<MCPrefsScreen> prefs = MCRemadeTest::OpenPreferences(MCSettingsModel::MCSection::Display);
    REQUIRE(prefs != nullptr);
    CHECK_EQ(MCRemadeTest::StepWords(*prefs, id), Native);

    for (const auto& [lines, words] : Offered)
    {
        REQUIRE(MCRemadeTest::KeyOn(*prefs, id, SDL_SCANCODE_RIGHT));
        CHECK_EQ(GBattleResolution, lines);
        CHECK_EQ(MCRemadeTest::StepWords(*prefs, id), words);
    }

    MCScreenInput::SaveWindowShot("battle_resolution");

    REQUIRE(MCRemadeTest::LeavePreferences(*prefs, "cancel"));
    CHECK_EQ(GBattleResolution, 0);

    prefs = MCRemadeTest::OpenPreferences(MCSettingsModel::MCSection::Display);
    REQUIRE(prefs != nullptr);
    REQUIRE(MCRemadeTest::KeyOn(*prefs, id, SDL_SCANCODE_RIGHT));
    REQUIRE(MCRemadeTest::LeavePreferences(*prefs, "accept"));
    CHECK_EQ(GBattleResolution, Offered[0].first);
    MCFitIniFile saved;
    REQUIRE_EQ(saved.Open(UserPrefsPath().string()), 0);
    REQUIRE_EQ(saved.SeekBlock("MechCommander"), 0);
    CHECK_EQ(saved.Read<int32_t>("BattleResolution"), MCFitResult<int32_t>(Offered[0].first));

    // A window of 960 lines: 1080 isn't offered, and plays as native.
    const std::shared_ptr<MCDisplay> display = GuiSystem().Display();
    REQUIRE(display != nullptr);
    REQUIRE(SDL_SetWindowSize(&display->Window(), 1280, 960));
    SDL_SyncWindow(&display->Window());
    CHECK(!GuiSystem().BattleSize(GBattleResolution).has_value());
    prefs = MCRemadeTest::OpenPreferences(MCSettingsModel::MCSection::Display);
    REQUIRE(prefs != nullptr);
    CHECK_EQ(MCRemadeTest::StepWords(*prefs, id), "Native (1280x960)");
    REQUIRE(MCRemadeTest::LeavePreferences(*prefs, "accept"));
    CHECK_EQ(GBattleResolution, Offered[0].first);
}

/// <summary>The renderer's name in PREFS "Renderer" and on the command line (-renderer), any case.</summary>
TEST_CASE("presenter: renderer names")
{
    CHECK(MCRendererKindFromName("vulkan") == MCRendererKind::Vulkan);
    CHECK(MCRendererKindFromName("Vulkan") == MCRendererKind::Vulkan);
    CHECK(MCRendererKindFromName("SOFTWARE") == MCRendererKind::Software);
    CHECK(!MCRendererKindFromName("d3d12").has_value());
    CHECK(!MCRendererKindFromName("").has_value());
    CHECK(!MCRendererKindFromName("vulkan2").has_value());

    for (const MCRendererKind kind : {MCRendererKind::Vulkan, MCRendererKind::Software})
    {
        CHECK(MCRendererKindFromName(MCRendererKindName(kind)) == kind);
    }
}

/// <summary>
/// The software renderer (PREFS "Renderer" = software): the game boots on it, the frame it shows is the CPU's
/// composite, and the mouse maps into the view and back.
/// </summary>
TEST_CASE_ISOLATED("game: the software renderer shows the CPU's composite")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    CHECK(display->RendererKind() == MCRendererKind::Software);
    CHECK(!display->CompositesOnGpu());
    MCTestGame::RunFrame(1.0f / 15.0f);
    CheckReadFrame(*display);
    CheckFade(*display);
    CheckMouseRoundTrip(*display);
    CheckShowWait(*display);
}

/// <summary>
/// Port fix (Astra's review of 0.9.2's soft-frame, #6): the software renderer at an interface size of 200% (AUTO's at
/// 961 lines) in windows that leave its view an odd pixel to spare: where SDL puts the view half a pixel in (the screen
/// at its own size, letterboxed down a 640-wide window; a frame composited 1280 across, in a window 1281 across), the
/// view is shown, pointed at and read from the whole pixel SDL draws it from. Its viewport was SDL's own, .5 in, for
/// the screen at its own size.
/// </summary>
TEST_CASE_ISOLATED("game: the software renderer's view starts on the whole pixel SDL draws it from")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    SDL_Renderer* const renderer = SDL_GetRenderer(&display->Window());
    REQUIRE(renderer != nullptr);
    // (Twice the original's size: AUTO's at 961 lines.)
    constexpr int32_t TwiceInterfaceSize = 200;
    GInterfaceSize = TwiceInterfaceSize;
    int halfwayOwnSize = 0;
    int halfwayComposited = 0;
    int edgePicksOther = 0;

    for (const auto& [width, height] :
         {std::pair{640, 961}, std::pair{640, 963}, std::pair{640, 965}, std::pair{640, 967}, std::pair{1281, 961},
          std::pair{1283, 963}, std::pair{1301, 977}, std::pair{1280, 960}})
    {
        REQUIRE(SDL_SetWindowSize(&display->Window(), width, height));
        SDL_SyncWindow(&display->Window());
        MCTestGame::RunFrame(1.0f / 15.0f);
        SDL_FRect shown{};
        REQUIRE(SDL_GetRenderLogicalPresentationRect(renderer, &shown));
        const MCViewport viewport = display->ShownViewport();
        MCTest::Scope scope(std::format("{}x{}: SDL's {},{}, the view's {},{}", width, height, shown.x, shown.y,
                                        viewport.X, viewport.Y));
        int logicalWidth = 0;
        int logicalHeight = 0;
        SDL_RendererLogicalPresentation mode{};
        REQUIRE(SDL_GetRenderLogicalPresentation(renderer, &logicalWidth, &logicalHeight, &mode));
        const bool ownSize = logicalWidth == display->View().w && logicalHeight == display->View().h;
        const int halfway = shown.x != std::floor(shown.x) || shown.y != std::floor(shown.y) ? 1 : 0;
        (ownSize ? halfwayOwnSize : halfwayComposited) += halfway;
        CHECK_EQ(viewport.X, std::floor(shown.x));
        CHECK_EQ(viewport.Y, std::floor(shown.y));
        CheckMouseRoundTrip(*display);

        // (Composited, a screen pixel takes about two window pixels.)
        if (!ownSize)
        {
            edgePicksOther += CheckMousePicksPixelMiddles(*display);
        }
    }

    // (Some window put SDL's view half a pixel in, each way.)
    CHECK(halfwayOwnSize > 0);
    CHECK(halfwayComposited > 0);
    // (Some window pixel's left or top edge falls in the screen pixel before the one its middle shows.)
    CHECK(edgePicksOther > 0);
}

/// <summary>
/// The Vulkan renderer showing the world the CPU draws: by night it's sent the world as it's shown (MCWindowShade), so its
/// frame is the CPU's composite, by day and by night.
/// </summary>
TEST_CASE_ISOLATED("game: the Vulkan renderer shows the CPU's world by night as its composite does")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCRenderer::RequestGpuDrawing(MCGpuDrawing::Off);
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);

    if (display->RendererKind() != MCRendererKind::Vulkan)
    {
        MCTest::ReportSkip("Vulkan can't start on this machine");
        return;
    }

    REQUIRE(MCRenderer::GpuDrawing() == MCGpuDrawing::Off);

    for (const MCTimeOfDay time : {MCTimeOfDay::Day, MCTimeOfDay::Night})
    {
        MCSceneLights::SetMissionTime(time);
        MCTestGame::RunFrame(1.0f / 15.0f);
        const std::shared_ptr<MCViewWindow> view = Eye()->View();
        REQUIRE(view != nullptr);
        CHECK_EQ(view->WorldWindow->Shade != nullptr, time == MCTimeOfDay::Night);
        CheckReadFrame(*display);
    }
}

/// <summary>
/// The Vulkan renderer (the default): the game boots on it, presents through its swapchain, and the mouse maps into
/// the view and back.
/// </summary>
TEST_CASE_ISOLATED("game: the Vulkan renderer presents and maps the mouse")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);

    if (display->RendererKind() != MCRendererKind::Vulkan)
    {
        MCTest::ReportSkip("Vulkan can't start on this machine");
        return;
    }

    CHECK(display->CompositesOnGpu());
    // Port-only (the WIP 14 review): the menus' pipeline and the device's largest texture made as it started, not in
    // the first menu's frame.
    const auto* const vulkan = dynamic_cast<const MCVulkanPresenter*>(&display->Presenter());
    REQUIRE(vulkan != nullptr);
    CHECK(vulkan->MenusPrepared());

    for (int32_t frame = 0; frame < 3; frame++)
    {
        MCTestGame::RunFrame(1.0f / 15.0f);
        CHECK(display->Present().has_value());
    }

    // The GPU's surfaces hold colours already resolved through the palette, so this is the fade the palette can't do.
    CheckFade(*display);
    CheckMouseRoundTrip(*display);
    CheckShowWait(*display);
}

/// <summary>
/// Port-only (the WIP 14 review): a menus' draw failure is said once while it lasts, again when it changes, and a frame
/// whose menus are drawn ends it.
/// </summary>
TEST_CASE("presenter: menus that can't be drawn are said once while it lasts")
{
    const std::expected<void, std::string> drawn;
    const std::expected<void, std::string> noTexture = std::unexpected(std::string("no texture"));
    const std::expected<void, std::string> noPipeline = std::unexpected(std::string("no pipeline"));
    MCMenusFailure failure;
    CHECK(!failure.Noted("test", drawn).has_value());
    const std::optional<std::string> said = failure.Noted("test", noTexture);
    REQUIRE(said.has_value());
    CHECK(said->find("no texture") != std::string::npos);
    CHECK(!failure.Noted("test", noTexture).has_value());
    CHECK(failure.Noted("test", noPipeline).has_value());
    CHECK(!failure.Noted("test", drawn).has_value());
    CHECK(failure.Noted("test", noPipeline).has_value());
}

namespace
{
    /// <summary>A side of the menus' picture that can't be drawn.</summary>
    constexpr int32_t UndrawableSide = 4;
    /// <summary>The presents made with menus that can't be drawn.</summary>
    constexpr int32_t UndrawableFrames = 6;
    /// <summary>What the presenter's failure says of them (MCMenusFailure).</summary>
    constexpr std::string_view MenusNotDrawn = "the menus aren't drawn";

    /// <summary>The menus' draws of <paramref name="picture"/> alone, at its size, each frame.</summary>
    MCDisplay::MCOverlaySource MenusOf(std::shared_ptr<const MCUiTexture> picture)
    {
        return [picture = std::move(picture)](int width, int height)
        {
            auto draws = std::make_shared<MCUiDraws>(MCUiDraws{.Width = width, .Height = height});
            draws->Draws.push_back(
                MCUiDraw{.Geometry = MCUiPictureRectangle(picture->Width, picture->Height), .Texture = picture});
            return std::shared_ptr<const MCUiDraws>(std::move(draws));
        };
    }

    /// <summary>
    /// The menus' draws no presenter can draw, as a texture or pipeline the GPU can't make leaves them: each frame's the
    /// same picture with no pixels.
    /// </summary>
    MCDisplay::MCOverlaySource UndrawableMenus()
    {
        return MenusOf(MCUiMakeTexture(UndrawableSide, UndrawableSide, {}, false));
    }

    /// <summary>
    /// The display with a mission started on <paramref name="kind"/>'s renderer; none, said, where that can't start here.
    /// </summary>
    std::shared_ptr<MCDisplay> MissionOn(MCRendererKind kind)
    {
        GRenderer = static_cast<int>(kind);
        REQUIRE(MCTestGame::StartMission(1));
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        REQUIRE(display != nullptr);

        if (display->RendererKind() != kind)
        {
            MCTest::ReportSkip("the renderer can't start on this machine");
            return nullptr;
        }

        return display;
    }

    /// <summary>
    /// <paramref name="frames"/> presents of <paramref name="display"/> (and one more for a failure said late, as the
    /// GPU's are): those that said the menus aren't drawn.
    /// </summary>
    int32_t MenusFailuresSaid(MCDisplay& display, int32_t frames)
    {
        int32_t said = 0;

        for (int32_t frame = 0; frame <= frames; frame++)
        {
            if (const auto presented = display.Present();
                !presented && presented.error().find(MenusNotDrawn) != std::string::npos)
            {
                said++;
            }
        }

        return said;
    }

    /// <summary>
    /// Menus the presenter can't draw over a mission on <paramref name="kind"/>'s renderer: its failure once, however
    /// many frames it lasts; drawn again (no menus), then failing again, once more.
    /// </summary>
    void CheckUndrawableMenus(MCRendererKind kind)
    {
        const std::shared_ptr<MCDisplay> display = MissionOn(kind);

        if (display == nullptr)
        {
            return;
        }

        // The window recorded too: a test's hidden window has no image of the GPU's to draw the menus on.
        const bool recording = display->RecordWindow([](MCWindowFrame&&) {});
        CHECK_EQ(recording, kind == MCRendererKind::Vulkan);
        display->SetOverlaySource(UndrawableMenus());
        // The WIP 16 review: the GPU's one picture it can't make is left blank, the menus drawn (no failure); the
        // software renderer's draw of it fails the menus.
        CHECK_EQ(MenusFailuresSaid(*display, UndrawableFrames), kind == MCRendererKind::Vulkan ? 0 : 1);
        display->SetOverlaySource(nullptr);
        CHECK_EQ(MenusFailuresSaid(*display, 1), 0);
        display->SetOverlaySource(UndrawableMenus());
        // The WIP 16 review: the GPU's one picture it can't make is left blank, the menus drawn (no failure); the
        // software renderer's draw of it fails the menus.
        CHECK_EQ(MenusFailuresSaid(*display, UndrawableFrames), kind == MCRendererKind::Vulkan ? 0 : 1);
        display->SetOverlaySource(nullptr);
        display->RecordWindow({});
    }
}

/// <summary>
/// Port-only (the WIP 14 review): menus the software renderer can't draw are its failure, said once, and the frame is
/// still shown (it stopped at them before, the window frozen with nothing said).
/// </summary>
TEST_CASE_ISOLATED("game: menus the software renderer can't draw are its failure, said once")
{
    if (MCTestGame::Available())
    {
        CheckUndrawableMenus(MCRendererKind::Software);
    }
}

/// <summary>
/// Port-only (the WIP 14 review): menus the GPU can't draw are the Vulkan renderer's failure, said once at the next
/// present (logged each frame before, and never its failure).
/// </summary>
TEST_CASE_ISOLATED("game: a picture the GPU can't make is left blank, the menus drawn")
{
    if (MCTestGame::Available())
    {
        CheckUndrawableMenus(MCRendererKind::Vulkan);
    }
}

/// <summary>
/// Port-only (Astra's review of 0.9.5's memory work): a frame without menus lets go of the last menus' pictures (the
/// software renderer's: SdlPresenterResetTests): the loading picture stayed through CLASSIC's battle, in memory and on the
/// GPU, until the next menus.
/// </summary>
TEST_CASE_ISOLATED("game: a frame without menus lets go of the last menus' pictures on the GPU")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::shared_ptr<MCDisplay> display = MissionOn(MCRendererKind::Vulkan);

    if (display == nullptr)
    {
        return;
    }

    constexpr int32_t Side = 4;
    constexpr size_t TexelBytes = 4;
    constexpr uint8_t Opaque = 255;
    // The window recorded: a test's hidden window has no image of the GPU's to draw the menus on.
    REQUIRE(display->RecordWindow([](MCWindowFrame&&) {}));
    std::shared_ptr<const MCUiTexture> picture =
        MCUiMakeTexture(Side, Side, std::vector<uint8_t>(Side * Side * TexelBytes, Opaque), false);
    const std::weak_ptr<const MCUiTexture> kept = picture;
    display->SetOverlaySource(MenusOf(std::move(picture)));
    REQUIRE(display->Present().has_value());
    REQUIRE(!kept.expired());
    display->SetOverlaySource(nullptr);
    REQUIRE(display->Present().has_value());
    CHECK(kept.expired());
    display->RecordWindow({});
}

/// <summary>
/// Port-only (the WIP 15 review): a menus' draw failure has lasted once it has gone on for both its frames and its
/// time, none drawn between; a frame whose menus are drawn starts it again, and frames alone, or time alone, never do.
/// </summary>
TEST_CASE("presenter: menus that can't be drawn have lasted after their frames and their time")
{
    using MCClock = MCMenusFailure::MCClock;
    const std::expected<void, std::string> drawn;
    const std::expected<void, std::string> noTexture = std::unexpected(std::string("no texture"));
    const MCClock::time_point start{};
    const MCClock::duration step =
        std::chrono::duration_cast<MCClock::duration>(MCMenusFailure::LastingTime) / MCMenusFailure::LastingFrames;
    MCMenusFailure failure;

    // Failing frames half a step apart: lasted once both their count and LastingTime across them have passed.
    MCClock::time_point now = start;

    while (now - start < MCMenusFailure::LastingTime)
    {
        static_cast<void>(failure.Noted("test", noTexture, now));
        CHECK(!failure.Lasted(now).has_value());
        now += step / 2;
    }

    static_cast<void>(failure.Noted("test", noTexture, now));
    const std::optional<std::string> lasted = failure.Lasted(now);
    REQUIRE(lasted.has_value());
    CHECK_EQ(*lasted, std::string("no texture"));

    // A frame drawn starts it again: the time alone, one frame failing, isn't it.
    static_cast<void>(failure.Noted("test", drawn, now));
    CHECK(!failure.Lasted(now + MCMenusFailure::LastingTime).has_value());
    static_cast<void>(failure.Noted("test", noTexture, now));
    CHECK(!failure.Lasted(now + MCMenusFailure::LastingTime * 2).has_value());

    // The WIP 16 review: a window minimised (no frames drawn, none failing) stops the clock: the frames' count reached,
    // seconds later with no draw tried it hasn't lasted, nor at the next failed frame after the gap.
    for (uint32_t frame = 0; frame < MCMenusFailure::LastingFrames; ++frame)
    {
        static_cast<void>(failure.Noted("test", noTexture, now));
        now += step / 2;
    }

    const MCClock::time_point restored = now + MCMenusFailure::LastingTime * 3;
    CHECK(!failure.Lasted(restored).has_value());
    static_cast<void>(failure.Noted("test", noTexture, restored));
    CHECK(!failure.Lasted(restored).has_value());
}

TEST_CASE_ISOLATED("game: a GPU that can't make the menus' pipeline starts on the software renderer")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Vulkan);
    MCUiGpu::RefusePipelinesForTests(true);
    REQUIRE(MCTestGame::StartLogistics());
    MCUiGpu::RefusePipelinesForTests(false);
    REQUIRE(MCTestGame::FinishChanges());
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    CHECK(display->RendererKind() == MCRendererKind::Software);

    // The main menu's frames drawn, its menus with them.
    for (int32_t frame = 0; frame < UndrawableFrames; frame++)
    {
        MCTestGame::RunFrame(1.0f / 15.0f);
        CHECK(display->Present().has_value());
    }
}

namespace
{
    /// <summary>The longest the undrawable menus' test runs frames for (real time) before the game should stop.</summary>
    constexpr std::chrono::seconds MostUndrawnWait{10};
    /// <summary>What the game stops with then.</summary>
    constexpr std::string_view UndrawnReport = "The menus can't be drawn";
}

/// <summary>
/// Port-only (the WIP 15 review): menus no frame can draw (each frame's draw of them failing) end the game once that
/// has lasted, saying why, rather than leave it taking clicks and keys on menus no one sees; frames drawing them again
/// before then go on. On the software renderer, which every machine has.
/// </summary>
TEST_CASE_ISOLATED("game: menus no frame can draw for seconds end the game through its quit, saying why")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    // The WIP 16 review: said (the hook told), then the game's normal quit asked, not Fatal's exit.
    std::optional<std::string> stopped;
    MCFatalHook = [&stopped](std::string_view report) { stopped = std::string(report); };
    display->SetOverlaySource(UndrawableMenus());
    const auto start = std::chrono::steady_clock::now();

    while (!MCInput::QuitRequested() && std::chrono::steady_clock::now() - start < MostUndrawnWait)
    {
        MCTestGame::RunFrame(1.0f / 15.0f);
    }

    MCFatalHook = nullptr;
    CHECK(MCInput::QuitRequested());
    display->SetOverlaySource(nullptr);
    REQUIRE(stopped.has_value());
    CHECK(stopped->find(UndrawnReport) != std::string::npos);
    CHECK(std::chrono::steady_clock::now() - start >= MCMenusFailure::LastingTime);
}

/// <summary>
/// Port-only (Astra's soft-frame review, 21 Dec): a minimised window's frames, which the display doesn't show, are each
/// held to a refresh as frames that can't reach the screen, so a multiplayer game kept running behind neither waits nor
/// spins; shown again once the window is back, none is held. Through MCDisplay::Present, on the software renderer.
/// </summary>
TEST_CASE_ISOLATED("game: a minimised window's frames are each held to a refresh, and none once it's back")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    constexpr int32_t Frames = 5;
    constexpr double ShortestRefreshMs = 1000.0 / 500.0;
    constexpr double LongestRefreshMs = 1000.0 / 23.0;
    const auto run = [](int32_t frames)
    {
        for (int32_t frame = 0; frame < frames; frame++)
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
        }
    };

    run(Frames);
    CHECK_EQ(display->Presenter().HoldFrameMs(), 0.0);

    display->TakenAsMinimised = true;
    run(Frames);
    const double heldMs = display->Presenter().HoldFrameMs();
    CHECK(heldMs >= ShortestRefreshMs);
    CHECK(heldMs <= LongestRefreshMs);

    display->TakenAsMinimised = false;
    run(Frames);
    CHECK_EQ(display->Presenter().HoldFrameMs(), 0.0);
}

/// <summary>
/// Port-only: the game's own loop holds each frame the screen can't show (a minimised window's) to a refresh from its
/// start, where it ran them as fast as it could.
/// </summary>
TEST_CASE_ISOLATED("game: the loop runs a minimised window's frames no faster than a refresh each")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    // The holds are real time's, not the tests' clock's.
    MCGameContext::Current().SetClock(std::make_unique<MCSystemClock>());
    CountsPerSecond = MCPort::PerformanceFrequency();
    display->SetVSync(false);
    display->TakenAsMinimised = true;
    constexpr std::chrono::seconds Run{1};
    int frames = 0;
    const auto until = std::chrono::steady_clock::now() + Run;
    const auto counter = std::make_shared<MCGuiCallback>();
    counter->SetExec(
        [&frames, until]
        {
            ++frames;

            if (std::chrono::steady_clock::now() >= until)
            {
                MCInput::PostQuitMessage(0);
            }
        });
    GuiSystem().AddCallback(counter);
    GuiSystem().Run();
    GuiSystem().RemoveCallback(*counter);

    // A loaded machine's frames come late, never early.
    const double hz = 1000.0 / display->Presenter().HoldFrameMs();
    constexpr double Most = 1.05;
    CHECK(frames > 1);
    CHECK(frames <= hz * Most + 2.0);
}

namespace
{
    /// <summary>A nanosecond clock reading, for MCScreenPacing's tests.</summary>
    constexpr uint64_t MsToNs(double ms)
    {
        return static_cast<uint64_t>(ms * 1e6);
    }

    /// <summary>Whether <paramref name="actual"/> is <paramref name="expected"/> to within a microsecond (ms).</summary>
    bool NearMs(double actual, double expected)
    {
        constexpr double ToleranceMs = 0.001;
        return std::abs(actual - expected) < ToleranceMs;
    }

    /// <summary>A window full screen and in front, as MCScreenPacing's tests start it.</summary>
    constexpr SDL_WindowFlags FullScreenInFront = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_INPUT_FOCUS;
}

/// <summary>
/// Port-only: a frame can't reach a minimized or covered window (another Space shown in its place), nor, on the Mac, a
/// full-screen one in the moments after another app took the front (its Space sliding away, which held a game that
/// kept running a second for an image at every switch); each such frame is held to a refresh, and frames reach it
/// again once it's seen, or (on another screen) after the slide.
/// </summary>
TEST_CASE("presenter: frames don't reach a covered window or a full-screen one sliding away, each held to a refresh")
{
    MCScreenPacing pacing;
    CHECK(pacing.Reaches(FullScreenInFront, MsToNs(1000)));
    pacing.Shown(4.0, true, 120.0, MsToNs(1000));
    CHECK_EQ(pacing.HoldMs(), 0.0);

    CHECK(!pacing.Reaches(FullScreenInFront | SDL_WINDOW_MINIMIZED, MsToNs(1010)));
    CHECK(NearMs(pacing.HoldMs(), 1000.0 / 120.0));
    CHECK(!pacing.Reaches(FullScreenInFront | SDL_WINDOW_OCCLUDED, MsToNs(1020)));
    CHECK(pacing.Reaches(FullScreenInFront, MsToNs(1030)));
    CHECK_EQ(pacing.HoldMs(), 0.0);

    // Another app takes the front: on the Mac the full-screen window's Space slides away, then it's covered.
    const bool slides =
#if defined(__APPLE__)
        true;
#else
        false;
#endif
    CHECK_EQ(pacing.Reaches(SDL_WINDOW_FULLSCREEN, MsToNs(2000)), !slides);
    CHECK_EQ(pacing.Reaches(SDL_WINDOW_FULLSCREEN, MsToNs(2000) + MCScreenPacing::SpaceSlideNs - 1), !slides);
    CHECK(!pacing.Reaches(SDL_WINDOW_FULLSCREEN | SDL_WINDOW_OCCLUDED, MsToNs(3000)));
    CHECK(NearMs(pacing.HoldMs(), 1000.0 / 120.0));

    // Seen on a screen of its own, the slide over: frames reach it, front or not.
    CHECK(pacing.Reaches(SDL_WINDOW_FULLSCREEN, MsToNs(2000) + MCScreenPacing::SpaceSlideNs));
    CHECK(pacing.Reaches(FullScreenInFront, MsToNs(5000)));

    // A window that isn't full screen is seen behind the app in front; the tests' hidden window is drawn as ever, and
    // its frames, which no screen holds, aren't held either.
    CHECK(pacing.Reaches(0, MsToNs(6000)));
    CHECK(pacing.Reaches(SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED, MsToNs(6010)));

    for (int i = 0; i < MCScreenPacing::UnheldFrames * 2; i++)
    {
        const uint64_t atNs = MsToNs(6020.0 + i * 0.5);
        REQUIRE(pacing.Reaches(SDL_WINDOW_HIDDEN, atNs));
        pacing.Shown(0.0, true, 120.0, atNs);
    }

    CHECK_EQ(pacing.HoldMs(), 0.0);
}

/// <summary>
/// Port-only: with vsync on, a screen holds the frames shown to its refresh; one that hands an image at once many times
/// in a row isn't holding them (a compositor that has stopped: the 27 Nov hang's last 48 s at 2,180 frames a second),
/// so each is held to just under a refresh until a wait for an image shows the screen holding them again. Without
/// vsync nothing is held.
/// </summary>
TEST_CASE("presenter: frames shown at once with vsync on are held to most of a refresh until the screen holds them")
{
    MCScreenPacing pacing;
    constexpr double RefreshHz = 120.0;
    constexpr double QuickMs = 0.5;
    double atMs = 0.0;
    const auto show = [&](double imageWaitMs, bool vsync, double afterMs)
    {
        atMs += afterMs;
        REQUIRE(pacing.Reaches(FullScreenInFront, MsToNs(atMs)));
        pacing.Shown(imageWaitMs, vsync, RefreshHz, MsToNs(atMs));
    };

    // A few frames come at once from a queue for the screen; then it waits.
    for (int i = 0; i < 3; i++)
    {
        show(0.0, true, QuickMs);
    }

    show(7.0, true, 8.3);
    CHECK_EQ(pacing.HoldMs(), 0.0);

    // Frames a refresh apart, each image at once (the game's own work taking the refresh), aren't the screen's doing.
    for (int i = 0; i < MCScreenPacing::UnheldFrames * 2; i++)
    {
        show(0.0, true, 8.4);
    }

    CHECK_EQ(pacing.HoldMs(), 0.0);

    for (int i = 0; i < MCScreenPacing::UnheldFrames - 1; i++)
    {
        show(0.0, true, QuickMs);
    }

    CHECK_EQ(pacing.HoldMs(), 0.0);
    show(0.0, true, QuickMs);
    CHECK(NearMs(pacing.HoldMs(), 1000.0 / RefreshHz * MCScreenPacing::UnheldShare));

    // Held, the frames come a refresh apart with no wait for an image: still not the screen holding them.
    show(0.1, true, 1000.0 / RefreshHz * MCScreenPacing::UnheldShare);
    CHECK(pacing.HoldMs() > 0.0);

    // A wait for an image: the screen holds them again.
    show(1.5, true, 1000.0 / RefreshHz * MCScreenPacing::UnheldShare);
    CHECK_EQ(pacing.HoldMs(), 0.0);

    // Without vsync, frames at once are what was asked for.
    for (int i = 0; i < MCScreenPacing::UnheldFrames * 2; i++)
    {
        show(0.0, false, QuickMs);
    }

    CHECK_EQ(pacing.HoldMs(), 0.0);

    // By the player's choice of no vsync, not a benchmark's, they're limited to one a refresh: each held for what's left
    // of it, and not at all once late.
    constexpr bool Limited = true;
    constexpr double SpentMs = 3.0;
    pacing.Limit(Limited);
    CHECK(NearMs(pacing.HoldMs(), 1000.0 / RefreshHz));
    CHECK(NearMs(pacing.HoldLeftMs(SpentMs, MsToNs(atMs)), 1000.0 / RefreshHz - SpentMs));
    CHECK(pacing.HoldLeftMs(1000.0 / RefreshHz + SpentMs, MsToNs(atMs)) < 0.0);
    pacing.Limit(!Limited);
    CHECK_EQ(pacing.HoldMs(), 0.0);
    CHECK_EQ(pacing.HoldLeftMs(SpentMs, MsToNs(atMs)), 0.0);
}

/// <summary>
/// A load's steps show a frame at most every 50 ms, timed from the last one's end, its first and last always. Red before:
/// each step showed one, which waited for the screen. A whole mission's load goes by it, at the game's own 50 ms.
/// </summary>
TEST_CASE_ISOLATED("game: a mission's load shows its first and last frame, and one at most every 50 ms between")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t Gap = 50;
    // The first, and the last of each of the load's two parts: they always show.
    constexpr int32_t MostAtOnce = 3;
    // The game's own, not the tests' boot's (none, its clock standing still), for the mission's load.
    const uint32_t gamesGap = LoadFrameGapMs;
    CHECK_EQ(gamesGap, Gap);
    uint32_t at = 0;
    int32_t atOnce = 0;
    int32_t mostAtOnce = 0;
    MCTestGame::BootOptions.Started = [gamesGap]
    {
        CHECK_EQ(LoadFrameGapMs, 0u);
        LoadFrameGapMs = gamesGap;
    };

    // The load is one frame of the game's: the frames shown at one time are its own.
    MCTestGame::OnPresent = [&]
    {
        const uint32_t now = MCPort::Milliseconds();
        atOnce = now == at ? atOnce + 1 : 1;
        at = now;
        mostAtOnce = std::max(mostAtOnce, atOnce);
    };

    REQUIRE(MCTestGame::StartMission(1));
    CHECK(mostAtOnce > 1);
    CHECK(mostAtOnce <= MostAtOnce);

    constexpr int32_t NoiseChance = 30;
    LoadFrameGapMs = Gap;
    auto& clock = dynamic_cast<MCManualClock&>(MCGameContext::Current().Clock());
    int32_t frames = 0;
    MCTestGame::OnPresent = [&frames] { frames++; };

    // Each step: the time since the last, and whether it shows a frame.
    struct MCStep
    {
        int32_t Progress = 0;
        uint32_t After = 0;
        bool Shown = false;
    };

    for (const MCStep& step : {MCStep{0, 0, true}, MCStep{13, 0, false}, MCStep{15, Gap - 1, false},
                               MCStep{20, 1, true}, MCStep{25, 1, false}, MCStep{35, 2 * Gap, true},
                               MCStep{99, 1, false}, MCStep{100, 0, true}, MCStep{0, 0, true}})
    {
        MCTest::Scope scope(std::format("{}% after {} ms", step.Progress, step.After));
        clock.Advance(static_cast<uint64_t>(step.After) * SDL_NS_PER_MS);
        const int32_t before = frames;
        UpdateLoadDisplay(NoiseChance, step.Progress);
        CHECK_EQ(frames - before, step.Shown ? 1 : 0);
    }

    MCTestGame::OnPresent = nullptr;
    LoadFrameGapMs = 0;
}

/// <summary>
/// Port-only: a multiplayer game keeps running while another app has the front, and stays full screen: the original
/// left full screen for a window there (DirectDraw's exclusive mode ended at the switch), which on the Mac started the
/// window's way out of full screen in the middle of macOS's switch, and came back to a window.
/// </summary>
TEST_CASE_ISOLATED("game: a multiplayer game losing the front keeps running full screen")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    MCGameContext::Current().SetMultiPlayer(std::make_shared<MCMultiPlayer>());
    GFullScreen = 1;
    ApplicationActive = true;

    WindowProc(WM_ACTIVATEAPP, 0, 0);
    CHECK_EQ(GFullScreen, 1);
    CHECK(ApplicationActive);

    WindowProc(WM_ACTIVATEAPP, 1, 0);
    CHECK_EQ(GFullScreen, 1);
    CHECK(ApplicationActive);

    GFullScreen = 0;
    MCGameContext::Current().SetMultiPlayer(nullptr);
}

/// <summary>
/// Port-only (hotfix 0.8.1; the first tester's report): in a mission, Alt alone shows or hides the tactical map as it's
/// let go (SHOW MAP (HOLD)), once a press. Alt+Enter, the game's switch to full screen (once a press, not at each of a
/// held Enter's repeats), leaves the map as it was, Alt's own repeats after the Enter too; so does Alt+Tab, whose Alt SDL
/// lets go as the window loses the keyboard, before it says the focus went: a key-up the game then only notes.
/// </summary>
TEST_CASE_ISOLATED("game: in a mission Alt+Enter and Alt+Tab leave the tactical map as it was")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartMission(1));
    const std::shared_ptr<MCTacticalMap> map = TacticalMap();
    REQUIRE(map != nullptr);
    const int32_t hidden = map->IsHidden();
    // The switch counted, not made (the tests' window stays as it is); the key goes to the game as WindowProc gives it.
    int switches = 0;
    constexpr int32_t KeyWasDown = 1 << 30;
    MCInput::SetWindowProc(
        [&switches](uint32_t message, uint32_t wParam, int32_t lParam)
        {
            if (message == WM_SYSKEYDOWN && wParam == VK_RETURN)
            {
                switches += (lParam & KeyWasDown) == 0 ? 1 : 0;
                return TranslateGuiMessage(message, wParam, lParam);
            }

            return WindowProc(message, wParam, lParam);
        });
    const auto alt = [](bool down, bool repeat = false)
    {
        MCScreenInput::SendKeyEvent(SDL_SCANCODE_LALT, down, down ? SDL_KMOD_LALT : SDL_KMOD_NONE, repeat);
        MCTestGame::RunFrame(1.0f / 15.0f);
    };

    // Alt alone: the map shown or hidden as it's let go, and back.
    alt(true);
    alt(false);
    CHECK(map->IsHidden() != hidden);
    alt(true);
    alt(false);
    CHECK_EQ(map->IsHidden(), hidden);

    // Alt+Enter: the switch, the map as it was.
    MCScreenInput::RealChord(SDL_SCANCODE_LALT, SDL_KMOD_LALT, SDL_SCANCODE_RETURN);
    CHECK_EQ(switches, 1);
    CHECK_EQ(map->IsHidden(), hidden);

    // Alt held through Enter and its repeats, Alt's own repeat after it, then let go: one switch, the map as it was.
    alt(true);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_RETURN, true, SDL_KMOD_LALT);
    MCScreenInput::SendKeyEvent(SDL_SCANCODE_RETURN, true, SDL_KMOD_LALT, true);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_RETURN, false, SDL_KMOD_LALT);
    alt(true, true);
    alt(false);
    CHECK_EQ(switches, 2);
    CHECK_EQ(map->IsHidden(), hidden);

    // Alt+Tab: the window had the focus; SDL lets go of Alt with the keyboard already gone (the tests' window never has
    // it), then says so. The key noted let go, the map as it was.
    REQUIRE(SDL_GetKeyboardFocus() == nullptr);
    SDL_Event focus{};
    focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    MCInput::HandleEvent(focus);
    alt(true);
    CHECK((MCInput::GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
    alt(false);
    CHECK((MCInput::GetAsyncKeyState(VK_MENU) & 0x8000) == 0);
    CHECK_EQ(map->IsHidden(), hidden);
    focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    MCInput::HandleEvent(focus);

    // Back in front (as WM_ACTIVATEAPP says when the window comes back; the tests' window never has the keyboard, so
    // its focus isn't sent again): Alt alone shows or hides it again.
    ApplicationActive = true;
    alt(true);
    alt(false);
    CHECK(map->IsHidden() != hidden);
    MCInput::SetWindowProc(WindowProc);
}
