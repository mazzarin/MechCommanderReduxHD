#include "stdafx.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "iface/MCInterfaceTypes.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCRoomScreen.h"
#include "main/MCLogistics.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "platform/MCRenderer.h"
#include "sprite/MCHdArt.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Context.h>

#include <charconv>

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the CLASSIC screens drawn as release 12 (0.7.3) drew them,
// driven through release 12's own test steps (its SessionScreenTests' and FrameHashTests'), at any window.

using namespace MCScreenInput;
using MCTestGuest::Guest;
using MCTestGuest::Settle;
using MCTestGuest::SettleUntil;

namespace
{
    /// <summary>The CLASSIC room's test's host address (its own port, so it runs beside the others).</summary>
    constexpr std::string_view ClassicRoomAddress = "127.0.0.1:29121";
    /// <summary>The window a shot is taken at when --window doesn't say.</summary>
    constexpr int32_t DefaultWidth = 1920;
    constexpr int32_t DefaultHeight = 1080;
    /// <summary>A frame's time, and the frames a drag takes to move (RmlUi's drag starts once the mouse moves).</summary>
    constexpr float Frame = 1.0f / 15.0f;
    constexpr int32_t DragFrames = 4;
    constexpr uint8_t LeftButton = 1;
    /// <summary>SDL's ticks in a second, as the menus' clock reads them.</summary>
    constexpr double NanosecondsPerSecond = 1e9;

    /// <summary>The menus' window in pixels.</summary>
    std::pair<int32_t, int32_t> WindowPixels()
    {
        const Rml::Vector2i size = MCRmlFlow::Menus().Menus().Context().GetDimensions();
        return {size.x, size.y};
    }

    /// <summary>A point of CLASSIC's 640x480 stage, the middle of its pixel, in the window's pixels.</summary>
    std::pair<float, float> OnStage(int32_t x, int32_t y)
    {
        const auto [width, height] = WindowPixels();
        const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(width, height);
        return {static_cast<float>(view.X) + (static_cast<float>(x) + 0.5f) * static_cast<float>(view.Width) /
                                                 static_cast<float>(MCRmlClassic::ScreenWidth),
                static_cast<float>(view.Y) + (static_cast<float>(y) + 0.5f) * static_cast<float>(view.Height) /
                                                 static_cast<float>(MCRmlClassic::ScreenHeight)};
    }

    void StageMove(int32_t x, int32_t y)
    {
        const auto [px, py] = OnStage(x, y);
        PixelMove(px, py, Frame);
    }

    void StageClick(int32_t x, int32_t y)
    {
        const auto [px, py] = OnStage(x, y);
        PixelMove(px, py, Frame);
        PixelButton(LeftButton, true, px, py, Frame);
        PixelButton(LeftButton, false, px, py, Frame);
    }

    void StageDrag(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
    {
        const auto [ax, ay] = OnStage(x0, y0);
        const auto [bx, by] = OnStage(x1, y1);
        PixelMove(ax, ay, Frame);
        PixelButton(LeftButton, true, ax, ay, Frame);

        for (int32_t step = 1; step <= DragFrames; ++step)
        {
            const float along = static_cast<float>(step) / static_cast<float>(DragFrames);
            PixelMove(ax + (bx - ax) * along, ay + (by - ay) * along, Frame);
        }

        PixelButton(LeftButton, false, bx, by, Frame);
    }

    /// <summary>
    /// The window set to --window WxH (1920x1080 without), HD art from --hd-pack (none without), as release 12's
    /// reference shots were taken.
    /// </summary>
    void SetWindowAndArt()
    {
        int32_t width = DefaultWidth;
        int32_t height = DefaultHeight;

        if (const std::optional<std::string_view> window = MCTest::Option("window"); window.has_value())
        {
            const size_t x = window->find('x');
            std::from_chars(window->data(), window->data() + x, width);
            std::from_chars(window->data() + x + 1, window->data() + window->size(), height);
        }

        REQUIRE(SDL_SetWindowSize(&MCInput::Display()->Window(), width, height));
        SDL_SyncWindow(&MCInput::Display()->Window());
        const std::optional<std::string_view> pack = MCTest::Option("hd-pack");
        GHdArt = pack.has_value() ? 1 : 0;
        MCHdArt::SetPackFolder(pack.has_value() ? std::filesystem::absolute(std::filesystem::path(*pack))
                                                : std::filesystem::path());
        GlobalLog()->AttachHdArt();
        // The menus' art as HD ART and the window choose it (MCRmlFlow::Menus reads both).
        MCRmlFlow::Menus();
    }

    /// <summary>--classic-shots &lt;folder&gt;: the window as shown saved there as <paramref name="name"/>.png.</summary>
    void Shoot(const std::string& name)
    {
        const std::optional<std::string_view> folder = MCTest::Option("classic-shots");

        if (!folder.has_value())
        {
            return;
        }

        const std::filesystem::path path(*folder);
        std::filesystem::create_directories(path);
        CHECK(MCTestGame::SaveWholeWindow(path / (name + ".png")));
    }
}

/// <summary>
/// Scratch (classic-menus): --classic-shots &lt;folder&gt; shoots CLASSIC's room through release 12's room test's steps
/// (host Commander's "Test game" for six, Guest joining; names dragged onto the teams, points, tech base, a light
/// pointed at, a chat line typed and sent, a name dragged back; MATCH OPTIONS brought in front, a row pointed at, a
/// setting stepped), at --window, with --hd-pack's HD art.
/// </summary>
TEST_CASE_ISOLATED("tool: --classic-shots shoots CLASSIC's room through release 12's steps")
{
    if (!MCTest::Option("classic-shots").has_value() || !MCTestGame::Available())
    {
        return;
    }

    MCRenderer::RequestGpuDrawing(MCGpuDrawing::On);
    MCTestGame::BootOptions.Started = [] { GInterfaceStyle = std::to_underlying(MCInterfaceStyle::Classic); };
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    REQUIRE(MultiPlayer() != nullptr);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    manager.ConnectTcp(ClassicRoomAddress);
    MCTestGuest::HostOnLan("Commander", "Test game", 6);
    Settle();
    REQUIRE(manager.DirectPlay != nullptr);
    Guest guest("Guest");
    REQUIRE(guest.Join(*manager.DirectPlay, ClassicRoomAddress));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(guest.Id()); }));
    Settle();
    REQUIRE(RoomScreenShown());
    // The window and art as release 12's shots were taken, once its room showed (the main menu's presses are the
    // tests' 640x480 window's).
    SetWindowAndArt();
    Settle();
    // The chat box's caret held still (it blinks by the menus' clock).
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    const double stillAt = static_cast<double>(SDL_GetTicksNS()) / NanosecondsPerSecond;
    menus.SetClock([stillAt] { return stillAt; });

    struct MCStep
    {
        std::string_view Name;
        std::function<void()> Act;
    };

    // Release 12's steps, at its coordinates on the 640x480 screen (its cursor at the screen's corner before the first).
    const MCStep steps[] = {
        {"session", [] { StageMove(0, 0); }},
        {"first name to team 1", [] { StageDrag(0x15, 0x16a, 0x100, 0x13a); }},
        {"next name to team 2", [] { StageDrag(0x15, 0x16a, 0x1c4, 0x13a); }},
        {"team 1 points up", [] { StageClick(0x106, 0x186); }},
        {"team 2 Inner Sphere", [] { StageClick(0x225, 0x112); }},
        {"hover a light", [] { StageMove(0xdc, 5); }},
        {"chat typed",
         []
         {
             StageClick(0x40, 0x130);
             MCTestGuest::RealType("hello there");
         }},
        {"chat sent", [] { RealKey(SDL_SCANCODE_RETURN); }},
        {"name back off the team", [] { StageDrag(0x105, 0x13a, 0x40, 0x1c0); }},
        {"match options", [] { StageClick(0xca, 0xf0); }},
        {"options hover", [] { StageMove(0x8c, 0x83); }},
        {"options stepped", [] { StageClick(0x8c, 0x73); }},
    };

    int32_t index = 0;

    for (const MCStep& step : steps)
    {
        const MCTest::Scope scope{std::string(step.Name)};
        step.Act();
        Settle();
        Shoot(std::format("session{:02} {}", index, step.Name));
        index++;
    }

    menus.SetClock({});
}
