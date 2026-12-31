#include "stdafx.h"
#include "MCTest.h"
#include "MCScratchFolder.h"
#include "MCTestGuest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "fakes/MCFakeReports.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiInput.h"
#include "gui/MCGuiPort.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCHardwareCursor.h"
#include "gui/MCScreenChange.h"
#include "gui/MCUpdateDisplay.h"
#include "logistics/MCPauseScreen.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "platform/MCCursor.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "platform/MCStringTable.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlScreen.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

namespace
{
    /// <summary>A player's 16:9 window, which the remade menus fill.</summary>
    constexpr int WideWidth = 1280;
    constexpr int WideHeight = 720;
    constexpr float FlowFrame = 1.0f / 60.0f;
    constexpr int32_t MostFrames = 3000;

    /// <summary>A window area as the checks print it.</summary>
    std::string AreaWords(const std::optional<SDL_Rect>& area)
    {
        return area ? std::format("{},{} {}x{}", area->x, area->y, area->w, area->h) : std::string("anywhere");
    }

    /// <summary>The area SDL was last asked to keep the mouse to (SDL_SetWindowMouseRect), or none.</summary>
    std::optional<SDL_Rect> AskedArea()
    {
        const SDL_Rect* asked = SDL_GetWindowMouseRect(&MCInput::Display()->Window());
        return asked != nullptr ? std::optional<SDL_Rect>(*asked) : std::nullopt;
    }

    /// <summary>The wide window kept off its corners and foot: where the mouse may go over the remade menus, full screen.</summary>
    SDL_Rect WideWindowGuarded()
    {
        return MCInput::GuardEdges(SDL_Rect{0, 0, WideWidth, WideHeight});
    }

    /// <summary>The picture (the game's screen) kept off its corners and foot: where the mouse may go over the game's own, full screen.</summary>
    SDL_Rect PictureGuarded()
    {
        const std::optional<SDL_Rect> picture = MCInput::PictureArea();
        REQUIRE(picture.has_value());
        return MCInput::GuardEdges(*picture);
    }

    /// <summary>The exposed event's data1 from SDL's timer in the system's own loop (a plain expose's is 0).</summary>
    constexpr int32_t FromHeldLoop = 1;

    /// <summary>What SDL sends its watches when the window is exposed, by the system or by its timer in a held loop.</summary>
    void PushExposed(int32_t data1)
    {
        SDL_Event exposed{};
        exposed.type = SDL_EVENT_WINDOW_EXPOSED;
        exposed.window.data1 = data1;
        REQUIRE(SDL_PushEvent(&exposed));
    }

    /// <summary>
    /// The player takes hold of the window: its close button stands in for its title bar, an event of SDL's the window
    /// procedure hears of within the pump (WM_CLOSE), where a test's own holds it.
    /// </summary>
    void PushHold()
    {
        SDL_Event press{};
        press.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        REQUIRE(SDL_PushEvent(&press));
    }

    /// <summary>MCTestGame::RunWhileChanging, at these tests' frames.</summary>
    void RunWhileChanging()
    {
        MCTestGame::RunWhileChanging(FlowFrame);
    }
}

TEST_CASE("input: key lParam and Windows-1252")
{
    MCInput::MCScanCode escape = MCInput::Win32ScanCode(SDL_SCANCODE_ESCAPE);
    CHECK_EQ(escape.Code, 0x01);
    CHECK_EQ(MCInput::MakeKeyLParam(escape, false, false, false), 0x00010001);
    MCInput::MCScanCode up = MCInput::Win32ScanCode(SDL_SCANCODE_UP);
    CHECK(up.Extended);
    CHECK_EQ(static_cast<uint32_t>(MCInput::MakeKeyLParam(up, false, true, true)), 0xc1480001u);
    CHECK_EQ(MCInput::VirtualKeyFromScancode(SDL_SCANCODE_KP_8, SDLK_UNKNOWN, true), VK_NUMPAD8);
    CHECK_EQ(MCInput::VirtualKeyFromScancode(SDL_SCANCODE_KP_8, SDLK_UNKNOWN, false), VK_UP);
    // The key left of Z on European keyboards (a German one's <) has Windows' codes, so it can be bound.
    CHECK_EQ(MCInput::Win32ScanCode(SDL_SCANCODE_NONUSBACKSLASH).Code, 0x56);
    CHECK_EQ(MCInput::VirtualKeyFromScancode(SDL_SCANCODE_NONUSBACKSLASH, SDLK_LESS, true), VK_OEM_102);
    CHECK_EQ(MCInput::CodePointToWindows1252('A'), 'A');
    CHECK_EQ(MCInput::CodePointToWindows1252(0x20ac), 0x80);
    CHECK_EQ(MCInput::CodePointToWindows1252(0x00e9), 0xe9);
    CHECK_EQ(MCInput::CodePointToWindows1252(0x4e00), -1);
    // Back from the code page's bytes: ™ and € as themselves, an undefined one as its byte, Latin-1 its own.
    CHECK_EQ(MCInput::Windows1252ToCodePoint(0x99), 0x2122u);
    CHECK_EQ(MCInput::Windows1252ToCodePoint(0x80), 0x20acu);
    CHECK_EQ(MCInput::Windows1252ToCodePoint(0x81), 0x81u);
    CHECK_EQ(MCInput::Windows1252ToCodePoint('A'), static_cast<uint32_t>('A'));
    CHECK_EQ(MCInput::Windows1252ToCodePoint(0xe9), 0xe9u);

    for (uint32_t byte = 0x80; byte < 0xa0; byte++)
    {
        CHECK_EQ(MCInput::CodePointToWindows1252(MCInput::Windows1252ToCodePoint(static_cast<uint8_t>(byte))),
                 static_cast<int>(byte));
    }

    CHECK_EQ(MCInput::MakePointLParam(-1, 2), 0x0002ffff);
}

TEST_CASE("input: full screen, the cursor stays off the screen's corners and foot and still reaches its sides")
{
    // A 1512x982-point screen showing a 1663x1080 picture: the cursor keeps two points from either side and from the
    // foot, where macOS brings up a full-screen window's Dock (the user's, 26 Nov); the top, its menu bar hidden, whole.
    const SDL_Rect guarded = MCInput::GuardEdges(SDL_Rect{0, 0, 1512, 982});
    CHECK_EQ(guarded.x, MCInput::EdgeGuardPoints);
    CHECK_EQ(guarded.x + guarded.w, 1512 - MCInput::EdgeGuardPoints);
    CHECK_EQ(guarded.y, 0);
    CHECK_EQ(guarded.y + guarded.h, 982 - MCInput::EdgeGuardPoints);

    // The last point it reaches at a side is that side, for edge scrolling; inside, the plain mapping holds.
    CHECK_EQ(MCInput::GuardedX(2.0f, guarded, 2, 0, 1663), 0);
    CHECK_EQ(MCInput::GuardedX(2.9f, guarded, 3, 0, 1663), 0);
    CHECK_EQ(MCInput::GuardedX(3.0f, guarded, 3, 0, 1663), 3);
    CHECK_EQ(MCInput::GuardedX(1508.9f, guarded, 1659, 0, 1663), 1659);
    CHECK_EQ(MCInput::GuardedX(1509.0f, guarded, 1659, 0, 1663), 1662);
    CHECK_EQ(MCInput::GuardedY(0.0f, guarded, 0, 0, 1080), 0);
    CHECK_EQ(MCInput::GuardedY(978.9f, guarded, 1075, 0, 1080), 1075);
    CHECK_EQ(MCInput::GuardedY(979.0f, guarded, 1076, 0, 1080), 1079);

    // Too small to lose four points a way, an area is kept whole that way.
    const SDL_Rect narrow = MCInput::GuardEdges(SDL_Rect{10, 0, 4, 10});
    CHECK_EQ(narrow.x, 10);
    CHECK_EQ(narrow.w, 4);
    CHECK_EQ(narrow.h, 10 - MCInput::EdgeGuardPoints);
    const SDL_Rect flat = MCInput::GuardEdges(SDL_Rect{0, 10, 10, 4});
    CHECK_EQ(flat.y, 10);
    CHECK_EQ(flat.h, 4);
}

/// <summary>
/// Full screen, the mouse is kept to the picture over the game's own screens and to the whole window while the layer over
/// the game fills it (the remade menus, whose screen is the window), either off its corners and foot; the game's ClipCursor
/// rectangle wins; windowed it goes anywhere.
/// </summary>
TEST_CASE("input: full screen, the mouse reaches the whole window while the menus fill it, else the picture")
{
    // A 1512x982-point window (an M1 Air's screen) with the game's picture 1309 points wide in its middle.
    MCInput::MCMouseAreaState area;
    area.FullscreenFocused = true;
    area.Picture = SDL_Rect{101, 0, 1309, 982};
    area.Window = SDL_Point{1512, 982};
    CHECK_EQ(AreaWords(MCInput::MouseArea(area)), AreaWords(SDL_Rect{103, 0, 1305, 980}));

    area.LayerFillsWindow = true;
    CHECK_EQ(AreaWords(MCInput::MouseArea(area)), AreaWords(SDL_Rect{2, 0, 1508, 980}));

    // A window whose size couldn't be read keeps the picture's.
    area.Window = SDL_Point{0, 0};
    CHECK_EQ(AreaWords(MCInput::MouseArea(area)), AreaWords(SDL_Rect{103, 0, 1305, 980}));
    area.Window = SDL_Point{1512, 982};

    const SDL_Rect clip{200, 100, 300, 200};
    area.Clip = clip;
    CHECK_EQ(AreaWords(MCInput::MouseArea(area)), AreaWords(clip));

    // Windowed (or without the focus), anywhere but the game's rectangle.
    area.FullscreenFocused = false;
    CHECK_EQ(AreaWords(MCInput::MouseArea(area)), AreaWords(clip));
    area.Clip.reset();
    CHECK_EQ(AreaWords(MCInput::MouseArea(area)), AreaWords(std::nullopt));
}

/// <summary>
/// The cursor shown: the game's own as a system cursor wherever it gives one; none of the system's wherever the game
/// draws its own (in its frame over the picture, and, port-only, drawn over the window where the frame can't carry it:
/// under the layer's screens and over the bars); a cursor the game hides stays hidden over the screens (a load's), and
/// with no screen up the arrow shows over the bars.
/// </summary>
TEST_CASE("input: no system cursor where the game draws its own, over the menus' screens and the bars too")
{
    using MCInput::MCLayerShows;
    using MCInput::MCShownCursor;
    MCInput::MCCursorShowing showing;
    CHECK(MCInput::ShownCursor(showing) == MCShownCursor::Arrow);

    // The game hid the system's and draws its own: none of the system's, over the picture, the bars and the screens.
    showing.Counter = -1;
    showing.DrawnCursor = true;

    for (const MCLayerShows layer : {MCLayerShows::Nothing, MCLayerShows::Window, MCLayerShows::OverPicture})
    {
        for (const bool bars : {false, true})
        {
            MCTest::Scope scope(std::format("layer {}, bars {}", static_cast<int>(layer), bars));
            showing.Layer = layer;
            showing.OutsidePicture = bars;
            CHECK(MCInput::ShownCursor(showing) == MCShownCursor::None);
        }
    }

    // The game shows no cursor (a load): none over the screens, over the bars too; with none up, the arrow there.
    showing.DrawnCursor = false;

    for (const MCLayerShows layer : {MCLayerShows::Window, MCLayerShows::OverPicture})
    {
        showing.Layer = layer;
        CHECK(MCInput::ShownCursor(showing) == MCShownCursor::None);
    }

    showing.Layer = MCLayerShows::Nothing;
    CHECK(MCInput::ShownCursor(showing) == MCShownCursor::Arrow);
    showing.OutsidePicture = false;
    CHECK(MCInput::ShownCursor(showing) == MCShownCursor::None);

    // The game's cursor as a system cursor (the default, hardware): it, over the screens and the bars too.
    showing.GameCursor = true;
    CHECK(MCInput::ShownCursor(showing) == MCShownCursor::Game);
    showing.OutsidePicture = true;
    showing.Layer = MCLayerShows::Window;
    CHECK(MCInput::ShownCursor(showing) == MCShownCursor::Game);
}

/// <summary>
/// Full screen in a 16:9 window: over the remade main menu the mouse reaches the whole window (playtest 1's "15%
/// deadzone on each side" was the 1998 frame in its middle, gone with the 1998 menus), and a move at the window's edge
/// is the menus'; in the mission begun from them, and under its pause, it stays on the battle's picture as before.
/// </summary>
TEST_CASE_ISOLATED(
    "game: full screen, the mouse reaches the whole window over the remade menus, the battle's picture in a mission")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.WindowWidth = WideWidth;
    MCTestGame::BootOptions.WindowHeight = WideHeight;
    const MCTestGame::KeepPrefs keptPrefs;
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    REQUIRE(MCRmlFlow::Showing());
    MCInput::TakeAsFullscreen(true);
    MCTestGame::RunFrame(FlowFrame);

    // The mouse reaches the window's sides.
    REQUIRE(MCInput::PictureArea().has_value());
    CHECK_EQ(AreaWords(AskedArea()), AreaWords(WideWindowGuarded()));

    // A move at the window's left side reaches the main menu's document.
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
    REQUIRE(menus.has_value());
    const MCOptionalRef<MCRmlScreen> top = menus->get().Menus().Top();
    REQUIRE(top.has_value());
    MCScreenInput::PixelMove(static_cast<float>(MCInput::EdgeGuardPoints), static_cast<float>(WideHeight / 2),
                             FlowFrame);
    const Rml::Element* hovered = menus->get().Menus().Context().GetHoverElement();
    REQUIRE(hovered != nullptr);
    REQUIRE(top->get().Document().has_value());
    CHECK(hovered->GetOwnerDocument() == &top->get().Document()->get());

    // The mission begun from the remade campaign screens: the battle's picture.
    REQUIRE(MCTestGame::StartCampaignMission());

    for (int32_t step = 0; step < MostFrames && Turn <= Scenario()->StartUpTurns; step++)
    {
        MCTestGame::RunFrame(FlowFrame);
    }

    REQUIRE(Turn > Scenario()->StartUpTurns);
    CHECK(!MCRmlFlow::Showing());
    CHECK_EQ(AreaWords(AskedArea()), AreaWords(PictureGuarded()));

    // The pause floats over the battle, which fills the window: the battle's picture still.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    REQUIRE(MCPauseScreen::Shows());
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(AreaWords(AskedArea()), AreaWords(PictureGuarded()));
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    CHECK(!MCPauseScreen::Shows());
    MCInput::TakeAsFullscreen(false);
}

namespace
{
    /// <summary>
    /// Whether the game's frame (the screen as shown) has its cursor drawn where the game last drew it (UpdateDisplay's
    /// MouseScreenX, MouseScreenY): every pixel of the shape's picture there.
    /// </summary>
    bool CursorDrawnInFrame()
    {
        const int32_t shape = GuiSystem().CursorShape;

        if (shape < 0)
        {
            return false;
        }

        const MCCursorImage image = MCCursorImageFromShape(GuiSystem().CursorShapeData(shape), 0);
        const MCWindow& screen = ScreenPort()->Bitmap();
        const int32_t width = screen.XMax + 1;
        const int32_t height = screen.YMax + 1;
        const std::vector<uint8_t> shown = MCScreenInput::ShownScreen();
        int32_t opaque = 0;
        int32_t matching = 0;

        for (int32_t y = 0; y < image.Height; y++)
        {
            for (int32_t x = 0; x < image.Width; x++)
            {
                const size_t from = static_cast<size_t>(y) * static_cast<size_t>(image.Width) + static_cast<size_t>(x);
                const int32_t screenX = MouseScreenX - image.HotX + x;
                const int32_t screenY = MouseScreenY - image.HotY + y;

                if (image.Opaque[from] == 0 || screenX < 0 || screenY < 0 || screenX >= width || screenY >= height)
                {
                    continue;
                }

                opaque++;

                if (shown[static_cast<size_t>(screenY) * static_cast<size_t>(width) + static_cast<size_t>(screenX)] ==
                    image.Pixels[from])
                {
                    matching++;
                }
            }
        }

        return opaque > 0 && matching == opaque;
    }

    /// <summary>
    /// Whether the window's picture (MCDisplay::ReadWindow: the game's frame, the menus over it and what's drawn over
    /// them) shows the game's pointer with its hot spot on window pixel (<paramref name="x"/>, <paramref name="y"/>): every
    /// opaque pixel of the picture the hardware cursor shows for its shape (MCCursor::Rasterize, in the colours
    /// shown), at the size the battle shows it in this window (its screen for the window, shown whole).
    /// </summary>
    bool CursorDrawnOverWindow(float x, float y)
    {
        const int32_t shape = MCCursorShapeShown();
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        int width = 0;
        int height = 0;

        if (shape < 0 || display == nullptr || !SDL_GetWindowSizeInPixels(&display->Window(), &width, &height))
        {
            return false;
        }

        const SDL_Point screen = display->ScreenSizeFor(width, height);
        const MCViewport battle = display->Presenter().Viewport(screen.x, screen.y);
        REQUIRE(screen.x > 0);
        REQUIRE(screen.y > 0);
        std::array<SDL_Color, 256> colors{};
        display->GetShownColors(colors);
        const MCCursorBitmap cursor = MCCursor::Rasterize(
            MCCursorImage::WithHotSpotInside(MCCursor::ShapeImage(static_cast<size_t>(shape))), colors,
            battle.W / static_cast<float>(screen.x), battle.H / static_cast<float>(screen.y));
        const auto window = display->ReadWindow();
        REQUIRE(window.has_value());
        const int left = static_cast<int>(std::floor(x)) - cursor.HotX;
        const int top = static_cast<int>(std::floor(y)) - cursor.HotY;
        constexpr uint8_t Opaque = 255;
        int32_t opaque = 0;
        int32_t matching = 0;

        for (int row = 0; row < cursor.Height; row++)
        {
            for (int column = 0; column < cursor.Width; column++)
            {
                const size_t from =
                    (static_cast<size_t>(row) * static_cast<size_t>(cursor.Width) + static_cast<size_t>(column)) * 4;
                const int atX = left + column;
                const int atY = top + row;

                if (cursor.Rgba[from + 3] != Opaque || atX < 0 || atY < 0 || atX >= window->Width ||
                    atY >= window->Height)
                {
                    continue;
                }

                opaque++;
                const SDL_Color shown = window->Pixels[static_cast<size_t>(atY) * static_cast<size_t>(window->Width) +
                                                       static_cast<size_t>(atX)];

                if (shown.r == cursor.Rgba[from] && shown.g == cursor.Rgba[from + 1] &&
                    shown.b == cursor.Rgba[from + 2])
                {
                    matching++;
                }
            }
        }

        return opaque > 0 && matching == opaque;
    }

    /// <summary>Where the mouse is put over the remade main menu: the window's middle, and near its left edge.</summary>
    constexpr float MenuMiddleX = WideWidth / 2.0f;
    constexpr float MenuSideX = 40.0f;
    constexpr float MenuY = WideHeight / 2.0f;
    /// <summary>Where the mouse is put over the battle: its world, clear of the edges that scroll it and of the pause.</summary>
    constexpr float BattleX = WideWidth / 2.0f;
    constexpr float BattleY = WideHeight / 3.0f;
    /// <summary>Where the mouse is put round the pause: on its panel, in the window's middle, and over the battle beside it.</summary>
    constexpr float PauseX = WideWidth / 2.0f;
    constexpr float PauseY = WideHeight / 2.0f;
    constexpr float BesidePauseX = WideWidth / 8.0f;
    constexpr float BesidePauseY = WideHeight / 8.0f;
}

/// <summary>
/// With the software cursor (PREFS SoftwareCursor: the game's cursor drawn into its frame, the system's hidden), the
/// game's cursor shows everywhere, as in the battle (you, 25 Nov: "why can't we just do the same everywhere?"): over the
/// remade screens, which are drawn over that frame, it's drawn over them at the mouse, the picture the hardware cursor
/// shows at the battle's size for the window, and none into the frame (round a screen that floats over the battle, the
/// pause, it would show beside it), the system's hidden; a cursor the game hides stays hidden; in the battle it's drawn
/// into the frame at the mouse, as before.
/// </summary>
TEST_CASE_ISOLATED("game: with the software cursor, the game's cursor drawn over the remade screens as in battle")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.WindowWidth = WideWidth;
    MCTestGame::BootOptions.WindowHeight = WideHeight;
    MCTestGame::BootOptions.Started = [] { GSoftwareCursor = 1; };
    const MCTestGame::KeepPrefs keptPrefs;
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    REQUIRE(MCRmlFlow::Showing());
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);

    // The remade main menu: the game's cursor over it at the mouse, at the window's middle and near its left edge.
    for (const float x : {MenuMiddleX, MenuSideX})
    {
        MCTest::Scope scope(std::format("the main menu at {}", x));
        MCScreenInput::PixelMove(x, MenuY, FlowFrame);
        REQUIRE(GuiSystem().CursorShape >= 0);
        CHECK(!SDL_CursorVisible());
        CHECK(CursorDrawnOverWindow(x, MenuY));
        CHECK(!CursorDrawnInFrame());
    }

    // A cursor the game hides stays hidden over the menu: a load's frame (the logistics' frames show it again).
    GuiSystem().SetCursorVisible(false);
    BlankScreen();
    CHECK(!SDL_CursorVisible());
    CHECK(!display->CursorOver().has_value());
    MCTestGame::RunFrame(FlowFrame);
    CHECK(GuiSystem().CursorShape >= 0);
    CHECK(display->CursorOver().has_value());

    // The mission begun from the remade campaign screens: the cursor drawn into the battle's frame at the mouse.
    REQUIRE(MCTestGame::StartCampaignMission());

    for (int32_t step = 0; step < MostFrames && Turn <= Scenario()->StartUpTurns; step++)
    {
        MCTestGame::RunFrame(FlowFrame);
    }

    REQUIRE(Turn > Scenario()->StartUpTurns);
    REQUIRE(!MCRmlFlow::Showing());
    MCScreenInput::PixelMove(BattleX, BattleY, FlowFrame);
    CHECK(!SDL_CursorVisible());
    CHECK(CursorDrawnInFrame());
    CHECK(!display->CursorOver().has_value());

    // The pause over the battle: the game's cursor over it at the mouse, on its panel and over the battle beside it: the
    // menus' arrow, whatever the battle's was (GUARD's here).
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    REQUIRE(MCPauseScreen::Shows());
    GuiSystem().SetCurrentCursor(static_cast<MCCursorType>(MCInterfaceCursor::Guard));

    for (const auto [x, y] : {std::pair{PauseX, PauseY}, std::pair{BesidePauseX, BesidePauseY}})
    {
        MCTest::Scope scope(std::format("the pause at {},{}", x, y));
        MCScreenInput::PixelMove(x, y, FlowFrame);
        REQUIRE(GuiSystem().CursorShape >= 0);
        CHECK(!SDL_CursorVisible());
        CHECK(CursorDrawnOverWindow(x, y));
        CHECK(!CursorDrawnInFrame());
        CHECK_EQ(MCCursorShapeShown(), std::to_underlying(MCInterfaceCursor::Normal));
    }

    // Back in the battle: drawn into the frame again, none over the window, the system's hidden.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    REQUIRE(!MCPauseScreen::Shows());
    MCScreenInput::PixelMove(BattleX, BattleY, FlowFrame);
    CHECK(!SDL_CursorVisible());
    CHECK(CursorDrawnInFrame());
    CHECK(!display->CursorOver().has_value());
}

TEST_CASE("input: posted messages reach the window procedure")
{
    MCInput::Reset();
    std::vector<uint32_t> seen;
    MCInput::SetWindowProc(
        [&seen](uint32_t message, uint32_t, int32_t)
        {
            seen.push_back(message);
            return 0;
        });
    MCInput::PostMessage(WM_USER + 1, 0, 0);
    CHECK(MCInput::PumpMessages());
    REQUIRE_EQ(seen.size(), size_t{1});
    CHECK_EQ(seen[0], WM_USER + 1);
    MCInput::PostMessage(WM_QUIT, 3, 0);
    CHECK(!MCInput::PumpMessages());
    CHECK_EQ(MCInput::QuitCode(), 3);
    MCInput::SetWindowProc({});
    MCInput::Reset();
}

/// <summary>
/// H010: while the system holds the pump (Windows' own loop for a move, a resize or a menu, which SDL's timer reaches
/// into with an exposed event), the frame's work goes on: once for each of the timer's events, never within itself, not
/// for a plain expose, and not outside the pump. What it throws comes out of the pump, not through the system's loop.
/// </summary>
TEST_CASE_ISOLATED("input: the pump's work goes on while the system holds the window")
{
    constexpr int32_t Ticks = 3;
    REQUIRE(SDL_InitSubSystem(SDL_INIT_EVENTS));
    MCInput::Reset();
    int32_t held = 0;
    int32_t atEnd = 0;
    MCInput::SetWindowProc(
        [&](uint32_t message, uint32_t, int32_t)
        {
            if (message == WM_CLOSE)
            {
                PushExposed(0);

                for (int32_t tick = 0; tick < Ticks; tick++)
                {
                    PushExposed(FromHeldLoop);
                }

                atEnd = held;
            }

            return 1;
        });
    const auto hold = [](const std::function<void()>& work)
    {
        PushHold();
        return MCInput::PumpMessages(work);
    };

    CHECK(hold(
        [&]
        {
            held++;
            PushExposed(FromHeldLoop);
        }));
    CHECK_EQ(atEnd, Ticks);
    CHECK_EQ(held, Ticks);

    // Outside the pump, and in a pump given no work: nothing.
    PushExposed(FromHeldLoop);
    CHECK(hold({}));
    CHECK_EQ(held, Ticks);

    // The game ended from within (a launcher's room closed): once the system lets go.
    std::string thrown;

    try
    {
        hold(
            [&]
            {
                held++;
                throw std::runtime_error("the game ends");
            });
    }
    catch (const std::runtime_error& ended)
    {
        thrown = ended.what();
    }

    CHECK_EQ(thrown, "the game ends");
    CHECK_EQ(atEnd, Ticks + 1);
    CHECK_EQ(held, Ticks + 1);
    MCInput::SetWindowProc({});
    MCInput::Reset();
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
}

/// <summary>
/// H010: a host whose player holds the window's title bar is still on the network, in the game's own frame loop: a guest
/// who leaves meanwhile is heard to leave before the window is let go. Red before: nothing was read or answered until
/// then, and long enough in a battle had the host drop a guest who held it (128 messages unanswered). What it does to the
/// room waits for the frame that shows it, once the window is let go: a question put up in the hold would be answered for
/// a player who can't see it.
/// </summary>
TEST_CASE_ISOLATED("game: a multiplayer game's network goes on while the system holds the window")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29721";
    REQUIRE(MCTestGame::StartLobby(std::format("-host -port {} -player BOB", Port)));
    REQUIRE(MCTestGuest::SettleUntil(
        [] { return MCTestGuest::InSession() && MCTestGuest::OnScreen(MCMenuScreens::Room()); }));
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    REQUIRE(ann.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", Port)));
    REQUIRE(MCTestGuest::SettleUntil([&] { return MCTestGuest::RoomShows(ann.Id()); }));
    const uint32_t annId = ann.Id();
    bool heardInHold = false;
    bool actedInHold = false;
    MCInput::SetWindowProc(
        [&](uint32_t message, uint32_t wParam, int32_t lParam)
        {
            if (message == WM_CLOSE)
            {
                ann.Leave();
                const auto until = std::chrono::steady_clock::now() + MCTestGuest::AnswerWait;

                const auto heard = [&] { return !manager.HeldInOrder.empty(); };
                const auto acted = [&] { return manager.GetPlayer(annId) == nullptr; };

                while (!heard() && !acted() && std::chrono::steady_clock::now() < until)
                {
                    PushExposed(FromHeldLoop);
                    SDL_Delay(1);
                }

                heardInHold = heard() || acted();
                actedInHold = acted();
                MCInput::PostMessage(WM_QUIT, 0, 0);
                return 1;
            }

            return WindowProc(message, wParam, lParam);
        });
    PushHold();
    GuiSystem().Run();
    MCInput::SetWindowProc(WindowProc);
    CHECK(heardInHold);
    CHECK(!actedInHold);
    CHECK(manager.GetPlayer(annId) == nullptr);
}

/// <summary>
/// Port-only (Redux HD): the reports' freezes are the game's, not the player's hold of the window: Windows keeps the game
/// inside the pump for as long as its title bar, an edge or its menu is held. The next frame is measured again.
/// </summary>
TEST_CASE_ISOLATED("game: the reports count no freeze for a frame the system held the window in")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Frames = 13000;
    constexpr std::chrono::milliseconds Steady{10};
    constexpr std::chrono::seconds Hold{15};
    const MCTestGame::KeepPrefs prefs;
    MCReportsTest::MCFakeReports reports;
    REQUIRE(MCTestGame::StartLogistics());
    StartReporting(reports);
    MCTelemetry::PlayLoading("mc2mp_01", true);
    MCTelemetry::PlayStarted(2, true);

    for (int32_t frame = 0; frame < Frames; frame++)
    {
        MCTelemetry::Frame(static_cast<double>(Steady.count()));
    }

    // A frame of the game's loop: the pump, then the rest of it.
    const auto frame = [&reports](std::chrono::milliseconds rest)
    {
        MCTelemetry::Frame();
        GuiSystem().PumpMessages();
        reports.Log->Awake += rest;
    };

    MCInput::SetWindowProc(
        [&](uint32_t message, uint32_t wParam, int32_t lParam)
        {
            if (message != WM_CLOSE)
            {
                return WindowProc(message, wParam, lParam);
            }

            PushExposed(FromHeldLoop);
            reports.Log->Awake += Hold;
            return 1;
        });
    frame(Steady);
    PushHold();
    frame(Steady);
    frame(Steady);
    MCInput::SetWindowProc(WindowProc);
    // As long a frame with the window not held is one.
    frame(std::chrono::milliseconds(150));
    MCTelemetry::Frame();
    MCTelemetry::PlayEnded();
    REQUIRE_EQ(reports.Log->Requests.size(), size_t{1});
    CHECK(reports.Log->Requests[0].second.contains(R"("worst":150.00,"over33":1,"over100":1,"freezes":{"ms":150.00,)"));
}

TEST_CASE("input: a posted WM_CLOSE destroys the window and quits, as DefWindowProc did")
{
    MCInput::Reset();
    std::vector<uint32_t> seen;
    bool cancel = true;
    MCInput::SetWindowProc(
        [&seen, &cancel](uint32_t message, uint32_t, int32_t)
        {
            seen.push_back(message);
            return message == WM_CLOSE && cancel ? 1 : 0;
        });

    // A window procedure that cancels the close keeps the game running.
    MCInput::PostMessage(WM_CLOSE, 0, 0);
    CHECK(MCInput::PumpMessages());
    CHECK(seen == std::vector<uint32_t>{WM_CLOSE});

    seen.clear();
    cancel = false;
    MCInput::PostMessage(WM_CLOSE, 0, 0);
    CHECK(!MCInput::PumpMessages());
    CHECK(seen == (std::vector<uint32_t>{WM_CLOSE, WM_DESTROY}));
    CHECK_EQ(MCInput::QuitCode(), 0);
    MCInput::SetWindowProc({});
    MCInput::Reset();
}

/// <summary>
/// The Mac's Command held is Ctrl held to the game (its key message is Ctrl's, which a forced order starts by), and
/// let go with it; a letter pressed with it types nothing, where Ctrl's types a control character. Elsewhere the Windows
/// key stays itself.
/// </summary>
TEST_CASE("input: the Mac's Command is Ctrl while it's held, and its letters type nothing")
{
#ifdef __APPLE__
    constexpr bool IsCtrl = true;
#else
    constexpr bool IsCtrl = false;
#endif
    constexpr int CtrlScanCode = 0x1d;
    MCInput::Reset();
    std::vector<std::pair<uint32_t, uint32_t>> seen;
    int scanCode = 0;
    MCInput::SetWindowProc(
        [&](uint32_t message, uint32_t wParam, int32_t lParam)
        {
            seen.emplace_back(message, wParam);
            scanCode = (lParam >> 16) & 0x1ff;
            return 0;
        });

    const auto key = [](SDL_Keycode code, SDL_Scancode scancode, bool down, SDL_Keymod mod)
    {
        SDL_Event made{};
        made.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        made.key.key = code;
        made.key.scancode = scancode;
        made.key.mod = mod;
        made.key.down = down;
        MCInput::HandleEvent(made);
    };

    key(SDLK_LGUI, SDL_SCANCODE_LGUI, true, SDL_KMOD_LGUI);
    CHECK_EQ(MCInput::IsKeyDown(VK_CONTROL), IsCtrl);
    CHECK_EQ(MCInput::IsKeyDown(VK_LWIN), !IsCtrl);
    CHECK_EQ(scanCode == CtrlScanCode, IsCtrl);
    seen.clear();
    key(SDLK_C, SDL_SCANCODE_C, true, SDL_KMOD_LGUI);
    CHECK(seen == (std::vector<std::pair<uint32_t, uint32_t>>{{WM_KEYDOWN, 'C'}}));
    key(SDLK_C, SDL_SCANCODE_C, false, SDL_KMOD_LGUI);
    key(SDLK_LGUI, SDL_SCANCODE_LGUI, false, SDL_KMOD_NONE);
    CHECK(!MCInput::IsKeyDown(VK_CONTROL));
    CHECK(!MCInput::IsKeyDown(VK_LWIN));
    MCInput::SetWindowProc({});
    MCInput::Reset();
}

/// <summary>
/// Ctrl is held to the game as long as one of its keys is: another let go meanwhile (a Ctrl beside the Mac's Command, or
/// beside the other Ctrl) says nothing, where a forced order begun by the first ended.
/// </summary>
TEST_CASE("input: one of two keys held as Ctrl let go leaves Ctrl held")
{
#ifdef __APPLE__
    constexpr std::array Others{std::pair{SDL_SCANCODE_LGUI, SDL_KMOD_LGUI},
                                std::pair{SDL_SCANCODE_RCTRL, SDL_KMOD_RCTRL}};
#else
    constexpr std::array Others{std::pair{SDL_SCANCODE_RCTRL, SDL_KMOD_RCTRL}};
#endif

    for (const auto& [other, otherMod] : Others)
    {
        MCTest::Scope scope(SDL_GetScancodeName(other));
        MCInput::Reset();
        std::vector<uint32_t> ups;
        MCInput::SetWindowProc(
            [&ups](uint32_t message, uint32_t wParam, int32_t)
            {
                if (message == WM_KEYUP)
                {
                    ups.push_back(wParam);
                }

                return 0;
            });

        // As SDL sends them: the modifiers held once the key is down or up.
        const auto key = [](SDL_Scancode scancode, bool down, SDL_Keymod mod)
        {
            SDL_Event made{};
            made.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            made.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
            made.key.scancode = scancode;
            made.key.mod = mod;
            made.key.down = down;
            MCInput::HandleEvent(made);
        };

        key(other, true, otherMod);
        key(SDL_SCANCODE_LCTRL, true, static_cast<SDL_Keymod>(otherMod | SDL_KMOD_LCTRL));
        key(SDL_SCANCODE_LCTRL, false, otherMod);
        CHECK(MCInput::IsKeyDown(VK_CONTROL));
        CHECK(ups.empty());
        key(other, false, SDL_KMOD_NONE);
        CHECK(!MCInput::IsKeyDown(VK_CONTROL));
        CHECK(ups == std::vector<uint32_t>{VK_CONTROL});
    }

    MCInput::SetWindowProc({});
    MCInput::Reset();
}

/// <summary>
/// Port-only (Redux HD): Ctrl goes down in the game and its release never comes (another program or an input method took
/// it): once the system, which had it held, has it up, the pump lets it go to the game as its release does, once. A Ctrl
/// the system never had stays down till its release; one held stays held.
/// </summary>
TEST_CASE("input: a Ctrl whose release never comes is let go once the system has it up")
{
    MCInput::Reset();
    std::vector<std::pair<uint32_t, uint32_t>> seen;
    MCInput::SetWindowProc(
        [&seen](uint32_t message, uint32_t wParam, int32_t)
        {
            if (message == WM_KEYDOWN || message == WM_KEYUP)
            {
                seen.emplace_back(message, wParam);
            }

            return 0;
        });
    bool held = false;
    MCInput::SetSystemCtrl([&held] { return held; });
    const auto ctrl = [](bool down)
    {
        SDL_Event made{};
        made.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        made.key.key = SDLK_LCTRL;
        made.key.scancode = SDL_SCANCODE_LCTRL;
        made.key.mod = down ? SDL_KMOD_LCTRL : SDL_KMOD_NONE;
        made.key.down = down;
        MCInput::HandleEvent(made);
    };

    using Keys = std::vector<std::pair<uint32_t, uint32_t>>;

    // Never the system's: only its own release lets it go.
    ctrl(true);
    MCInput::PumpMessages();
    MCInput::PumpMessages();
    CHECK(MCInput::IsKeyDown(VK_CONTROL));
    CHECK(seen == (Keys{{WM_KEYDOWN, VK_CONTROL}}));
    ctrl(false);
    CHECK(!MCInput::IsKeyDown(VK_CONTROL));
    seen.clear();

    // Held a while, then up in the system with no word of it.
    ctrl(true);
    held = true;
    MCInput::PumpMessages();
    MCInput::PumpMessages();
    CHECK(MCInput::IsKeyDown(VK_CONTROL));
    // (At once it isn't: a release is read a little after the system has the key up.)
    constexpr uint32_t PastAReleaseMs = 120;
    held = false;
    MCInput::PumpMessages();
    CHECK(MCInput::IsKeyDown(VK_CONTROL));
    SDL_Delay(PastAReleaseMs);
    MCInput::PumpMessages();
    CHECK(!MCInput::IsKeyDown(VK_CONTROL));
    CHECK(seen == (Keys{{WM_KEYDOWN, VK_CONTROL}, {WM_KEYUP, VK_CONTROL}}));
    MCInput::PumpMessages();
    CHECK_EQ(seen.size(), size_t{2});

    // The next press is a new one: its own release lets it go, once.
    seen.clear();
    held = true;
    ctrl(true);
    MCInput::PumpMessages();
    CHECK(MCInput::IsKeyDown(VK_CONTROL));
    held = false;
    MCInput::PumpMessages();
    ctrl(false);
    SDL_Delay(PastAReleaseMs);
    MCInput::PumpMessages();
    CHECK(seen == (Keys{{WM_KEYDOWN, VK_CONTROL}, {WM_KEYUP, VK_CONTROL}}));

    // One pressed again before the pump looks (by a program that makes keys up) starts afresh: never the system's, it stays.
    held = true;
    ctrl(true);
    MCInput::PumpMessages();
    held = false;
    ctrl(false);
    ctrl(true);
    MCInput::PumpMessages();
    SDL_Delay(PastAReleaseMs);
    MCInput::PumpMessages();
    CHECK(MCInput::IsKeyDown(VK_CONTROL));
    ctrl(false);

    // A menu that opened with it held takes the release, and would take one made up: the game's told past it, once.
    seen.clear();
    held = true;
    ctrl(true);
    MCInput::PumpMessages();
    int32_t taken = 0;
    MCInput::SetEventLayer(
        [&taken](const SDL_Event& event)
        {
            taken += event.type == SDL_EVENT_KEY_UP ? 1 : 0;
            return true;
        });
    held = false;
    ctrl(false);
    CHECK_EQ(taken, 1);
    CHECK(MCInput::IsKeyDown(VK_CONTROL));
    MCInput::PumpMessages();
    SDL_Delay(PastAReleaseMs);
    MCInput::PumpMessages();
    CHECK(!MCInput::IsKeyDown(VK_CONTROL));
    SDL_Delay(PastAReleaseMs);
    MCInput::PumpMessages();
    CHECK(seen == (Keys{{WM_KEYDOWN, VK_CONTROL}, {WM_KEYUP, VK_CONTROL}}));
    CHECK_EQ(taken, 1);
    MCInput::SetEventLayer({});

    MCInput::SetSystemCtrl({});
    MCInput::SetWindowProc({});
    MCInput::Reset();
}

TEST_CASE("input: held, the mouse and keys reach nothing but Escape's own, and quitting still works")
{
    MCInput::Reset();
    std::vector<uint32_t> seen;
    MCInput::SetWindowProc(
        [&seen](uint32_t message, uint32_t, int32_t)
        {
            seen.push_back(message);
            return 0;
        });

    const auto key = [](SDL_Keycode code, SDL_Scancode scancode, bool down, bool repeat = false)
    {
        SDL_Event made{};
        made.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        made.key.key = code;
        made.key.scancode = scancode;
        made.key.down = down;
        made.key.repeat = repeat;
        MCInput::HandleEvent(made);
    };

    const auto motion = [](float x, float y)
    {
        SDL_Event made{};
        made.type = SDL_EVENT_MOUSE_MOTION;
        made.motion.x = x;
        made.motion.y = y;
        MCInput::HandleEvent(made);
    };

    // An A held as the hold starts is let go: its release would never come.
    key(SDLK_A, SDL_SCANCODE_A, true);
    REQUIRE(MCInput::IsKeyDown('A'));
    int32_t escapes = 0;
    MCInput::HoldInput(true, [&escapes] { escapes++; });
    CHECK(!MCInput::IsKeyDown('A'));
    MCInput::SetCursorPos(100, 80);
    seen.clear();

    key(SDLK_B, SDL_SCANCODE_B, true);
    key(SDLK_B, SDL_SCANCODE_B, false);
    motion(30.0f, 40.0f);
    SDL_Event button{};
    button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    button.button.button = SDL_BUTTON_LEFT;
    button.button.down = true;
    MCInput::HandleEvent(button);
    SDL_Event wheel{};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.y = 1.0f;
    MCInput::HandleEvent(wheel);
    CHECK(seen.empty());
    CHECK(!MCInput::IsKeyDown('B'));
    CHECK(!MCInput::IsKeyDown(VK_LBUTTON));
    CHECK_EQ(MCInput::GetCursorPos().x, 100);
    CHECK_EQ(MCInput::GetCursorPos().y, 80);

    // Escape is the hold's own, once a press; the game never sees it.
    key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, true);
    key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, true, true);
    key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, false);
    CHECK_EQ(escapes, 1);
    CHECK(seen.empty());

    // Closing the window still closes it.
    SDL_Event close{};
    close.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    MCInput::HandleEvent(close);
    CHECK(seen == (std::vector<uint32_t>{WM_CLOSE, WM_DESTROY}));

    // Let go, the mouse and keys reach the game again.
    MCInput::HoldInput(false);
    seen.clear();
    key(SDLK_B, SDL_SCANCODE_B, true);
    motion(30.0f, 40.0f);
    CHECK(MCInput::IsKeyDown('B'));
    CHECK(std::ranges::find(seen, WM_KEYDOWN) != seen.end());
    CHECK_EQ(MCInput::GetCursorPos().x, 30);
    CHECK_EQ(MCInput::GetCursorPos().y, 40);
    MCInput::SetWindowProc({});
    MCInput::Reset();
}

TEST_CASE("game: MCX.EXE string table loads")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCStringTable& table = MCStringTable::Game();
    CHECK(table.Count() > 100);
    char buffer[256];
    int found = 0;

    for (uint32_t id = 0; id < 0x1000 && found == 0; id++)
    {
        found = table.LoadString(id, buffer);
    }

    CHECK(found > 0);
    CHECK_EQ(static_cast<int>(std::strlen(buffer)), found);
}

namespace
{
    /// <summary>The string tests' scratch folders' group.</summary>
    constexpr std::string_view StringsGroup = "mc_tests_strings";

    void WriteFile(const std::filesystem::path& path, std::string_view bytes)
    {
        std::ofstream file(path, std::ios::binary);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }

    std::string Text(const MCStringTable& table, uint32_t id)
    {
        return table.Find(id).value_or("<none>");
    }
}

TEST_CASE("strings: MCX.EXE's table read from its text file, escapes and all")
{
    // As tools/release/game_strings.py writes it, a comment first; a line ended as Windows' editors end them.
    const auto table = MCStringTable::ParseText("# The original game's texts.\n"
                                                "1\tObjective %i: %s --  \n"
                                                "97\tPre-Release build\\nDo Not Distribute\r\n"
                                                "\n"
                                                "153\ta\\\\b\\tc\\rd\n"
                                                "200\tcaf\xc3\xa9 \xe2\x82\xac \xe4\xb8\x80 \xff\n"
                                                "201\t");
    REQUIRE(table.has_value());
    CHECK_EQ(table->Count(), 5u);
    CHECK_EQ(Text(*table, 1), "Objective %i: %s --  ");
    CHECK_EQ(Text(*table, 97), "Pre-Release build\nDo Not Distribute");
    CHECK_EQ(Text(*table, 153), "a\\b\tc\rd");
    // Windows-1252, as the executable's table is: e acute and the euro sign kept, what it lacks (and bad UTF-8) '?'.
    CHECK_EQ(Text(*table, 200), "caf\xe9 \x80 ? ?");
    CHECK_EQ(Text(*table, 201), "");

    // No tab, no number, an unknown or cut-off escape, a text twice, a number past 32 bits, a NUL character.
    constexpr std::array<std::string_view, 8> refused{
        "x\ty",   "1 y",        "\tno number",         "1\ta\\q",
        "1\ta\\", "1\ta\n1\tb", "4294967296\ttoo big", std::string_view("1\ta\0b", 5)};

    for (const std::string_view line : refused)
    {
        if (MCStringTable::ParseText(line).has_value())
        {
            FAIL_CHECK(std::format("read, though it shouldn't be: {}", line));
        }
    }

    CHECK_EQ(MCStringTable::ParseText("1\ta\n1\tb").error(), "line 2: text 1 again");
}

TEST_CASE("strings: the game reads MCX.EXE's texts, and the text file's when MCX.EXE holds none")
{
    const MCScratchFolder folder(StringsGroup, "game");
    const std::filesystem::path exe = folder.Path() / "MCX.EXE";
    const std::filesystem::path text = folder.Path() / MCStringTable::TextFileName;

    // Neither: why not, both named.
    const auto neither = MCStringTable::LoadGame(exe, text);
    REQUIRE(!neither.has_value());
    CHECK(neither.error().find("MCX.EXE") != std::string::npos);
    CHECK(neither.error().find(MCStringTable::TextFileName) != std::string::npos);

    // The Windows setup's launcher in MCX.EXE's place: a program without the game's texts.
    WriteFile(exe, "MZ, a launcher");
    WriteFile(text, "1\tfrom the text file\n");
    const auto launcher = MCStringTable::LoadGame(exe, text);
    REQUIRE(launcher.has_value());
    CHECK_EQ(Text(*launcher, 1), "from the text file");

    // A text file that can't be read says where.
    WriteFile(text, "1\tfine\nnot a line\n");
    const auto broken = MCStringTable::LoadGame(exe, text);
    REQUIRE(!broken.has_value());
    CHECK(broken.error().find("line 2") != std::string::npos);

    if (!MCTestGame::Available())
    {
        return;
    }

    // A real program holding no texts, as the launcher is (the original's MCCONFIG.DLL has no resources).
    std::filesystem::copy_file(MCFileSystem::Resolve("MCCONFIG.DLL"), exe,
                               std::filesystem::copy_options::overwrite_existing);
    WriteFile(text, "1\tfrom the text file\n");
    const auto program = MCStringTable::LoadGame(exe, text);
    REQUIRE(program.has_value());
    CHECK_EQ(program->Count(), 1u);

    // The original's MCX.EXE: its own texts, whatever the text file holds (a copy in another language keeps its own).
    const auto original = MCStringTable::Load(MCFileSystem::Resolve("MCX.EXE"));
    REQUIRE(original.has_value());
    std::filesystem::copy_file(MCFileSystem::Resolve("MCX.EXE"), exe,
                               std::filesystem::copy_options::overwrite_existing);
    WriteFile(text, "1\tnot the executable's\n");
    const auto own = MCStringTable::LoadGame(exe, text);
    REQUIRE(own.has_value());
    CHECK(*own == *original);
}

/// <summary>
/// Tool: <c>--strings-exe &lt;MCX.EXE&gt; --strings-text &lt;MCX strings.txt&gt;</c> reads the original's table from
/// both with the game's code and checks they're the same: the release script's text file (tools/release/test_make.sh).
/// </summary>
TEST_CASE_ISOLATED("tool: --strings-exe and --strings-text hold the same texts")
{
    const std::optional<std::string_view> exe = MCTest::Option("strings-exe");

    if (!exe.has_value())
    {
        return;
    }

    const std::optional<std::string_view> text = MCTest::Option("strings-text");
    REQUIRE(text.has_value());
    const auto fromExe = MCStringTable::Load(MCFileSystem::FromUtf8(*exe));
    const auto fromText = MCStringTable::LoadText(MCFileSystem::FromUtf8(*text));

    if (!fromExe || !fromText)
    {
        std::cout << std::format("  {}\n", !fromExe ? fromExe.error() : fromText.error());
    }

    REQUIRE(fromExe.has_value());
    REQUIRE(fromText.has_value());
    REQUIRE(fromExe->Count() > 0);
    CHECK(*fromExe == *fromText);
    std::cout << std::format("  {} texts, {}\n", fromExe->Count(),
                             *fromExe == *fromText ? "the same in both" : "differing");
}
