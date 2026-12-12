#include "stdafx.h"
#include "MCMenusPictures.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "gui/MCScreenChange.h"
#include "iface/MCInterfaceTypes.h"
#include "lib/MCFile.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCampaignClassic.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCChatView.h"
#include "logistics/MCClassicInventory.h"
#include "logistics/MCClassicPainter.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCCoopOrders.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCLogisticsTabs.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurVehicleList.h"
#include "logistics/MCRoomClassic.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCSaves.h"
#include "logistics/MCStore.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCGamePaths.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "network/MCGameDataHash.h"
#include "network/MCMultiPlayer.h"
#include "object/MCMasterComponent.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "platform/MCUtf8Path.h"
#include "platform/MCRenderer.h"
#include "sprite/MCHdArt.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlSystem.h"

#include <RmlUi/Core/Context.h>

#include <charconv>
#include <fstream>
#include <regex>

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
    /// <summary>The remade room's test's host address under CLASSIC (its own port too).</summary>
    constexpr std::string_view RemadeRoomAddress = "127.0.0.1:29123";
    /// <summary>The CLASSIC match's test's host address, its mission, and the teams its players are put on.</summary>
    constexpr std::string_view ClassicMatchAddress = "127.0.0.1:29127";
    /// <summary>The CLASSIC co-op planning's test's host address, its room's game, players and campaign mission.</summary>
    constexpr std::string_view ClassicPickAddress = "127.0.0.1:29413";
    constexpr std::string_view ClassicCarryAddress = "127.0.0.1:29415";
    constexpr std::string_view ClassicCoopGame = "Classic campaign";
    constexpr int32_t ClassicCoopPlayers = 2;
    constexpr int32_t ClassicCoopMission = 5;
    constexpr std::array<std::string_view, 2> ClassicCoopSeats = {"Fox", "Ironside"};
    /// <summary>Where the 'MECH BAY's force's first row is picked (release 12's test's "select first").</summary>
    constexpr int32_t ForceFirstRowX = 300;
    constexpr int32_t ForceFirstRowY = 60;
    /// <summary>The co-op seat the CLASSIC planning's test changes under the host's carry (Ironside's).</summary>
    constexpr size_t ClassicOtherSeat = 1;
    constexpr std::string_view ClassicMatchMission = "ARENA";
    constexpr int8_t HostTeam = 1;
    constexpr int8_t GuestTeam = 2;
    constexpr std::string_view RemadePicture = "art/main_menu.png";
    constexpr std::string_view MapPicture = "map:mis0101";
    constexpr std::string_view Picture1998 = "art:logart/lsrupm00";
    /// <summary>The window a shot is taken at when --window doesn't say.</summary>
    constexpr int32_t DefaultWidth = 1920;
    constexpr int32_t DefaultHeight = 1080;
    /// <summary>
    /// A frame's time, and the frames a drag takes to move (RmlUi's drag starts once the mouse moves): the room's, and
    /// release 12's logistics test's (its Drag's eight steps).
    /// </summary>
    constexpr float Frame = 1.0f / 15.0f;
    constexpr int32_t DragFrames = 4;
    constexpr int32_t LogisticsDragFrames = 8;
    /// <summary>The frames release 12's logistics test settled each step for.</summary>
    constexpr int32_t LogisticsSettleFrames = 30;
    /// <summary>
    /// Half the slide between pages (release 12's quarter-second Transition), and how long a settle waits at most for
    /// one to end, in SDL's milliseconds (the pages' clock).
    /// </summary>
    constexpr uint64_t HalfSlideMs = 125;
    constexpr uint64_t MostSlideWaitMs = 2000;
    /// <summary>Release 12's test's points and store stock to buy with.</summary>
    constexpr int32_t EnoughPoints = 100000;
    constexpr int32_t StockEach = 2;
    constexpr uint8_t LeftButton = 1;
    /// <summary>SDL's ticks in a second, as the menus' clock reads them.</summary>
    constexpr double NanosecondsPerSecond = 1e9;

    /// <summary>The menus' window in pixels.</summary>
    std::pair<int32_t, int32_t> WindowPixels()
    {
        const Rml::Vector2i size = MCRmlFlow::Menus().Menus().Context().GetDimensions();
        return {size.x, size.y};
    }

    /// <summary>
    /// How much wider than 640 CLASSIC's campaign stage is now (a page in a window wider than 4:3), 0 on any other
    /// screen.
    /// </summary>
    int32_t StageExtra()
    {
        const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();

        if (!screen.has_value())
        {
            return 0;
        }

        const MCOptionalRef<MCCampaignClassic> classic = screen->get().Classic();
        return classic.has_value() ? classic->get().Extra() : 0;
    }

    /// <summary>
    /// Where CLASSIC's campaign page puts its right part (1998's right of x 0xd2, below the bar's row) now: its left on
    /// the stage and its scale (more than 1 on PURCHASING and the 'MECH BAY past 16:9), and the rows of 1998's it cuts
    /// off at the stage's bottom; 1998's on any other screen.
    /// </summary>
    struct MCPanePlace
    {
        int32_t Left = MCClassicTokens::Screen::PaneLeft;
        double Scale = 1.0;
        int32_t Cut = 0;
    };

    MCPanePlace PanePlace()
    {
        const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();

        if (!screen.has_value())
        {
            return {};
        }

        const MCOptionalRef<MCCampaignClassic> classic = screen->get().Classic();
        return classic.has_value() ? MCPanePlace{.Left = classic->get().PaneLeft(),
                                                 .Scale = classic->get().PaneScale(),
                                                 .Cut = classic->get().PaneCut()}
                                   : MCPanePlace{};
    }

    /// <summary>
    /// Where a wide campaign page moves a point of release 12's 640x480 screen: its left column's own (left of its panes'
    /// columns) stays, the rest moves right by the left column's extra width; its right part's (right of
    /// MCClassicTokens::Screen::PaneLeft, below the bar's row) is drawn larger past 16:9 on PURCHASING and the 'MECH BAY.
    /// </summary>
    constexpr int32_t WideSplit = 176;

    /// <summary>A point <paramref name="y"/> of release 12's right part kept above where a wide stage cuts it off.</summary>
    int32_t AbovePaneCut(int32_t y)
    {
        constexpr int32_t Margin = 8;
        return std::min(y, MCRmlClassic::ScreenHeight - PanePlace().Cut - Margin);
    }

    /// <summary>
    /// A point of CLASSIC's 640x480 stage, the middle of its pixel, in the window's pixels; with
    /// <paramref name="centred"/>, a point of a box a wide stage centres (the purchase dialog, the message box).
    /// </summary>
    std::pair<float, float> OnStage(int32_t x, int32_t y, bool centred = false)
    {
        const auto [width, height] = WindowPixels();
        const int32_t extra = StageExtra();
        const int32_t stageWidth = MCRmlClassic::ScreenWidth + extra;
        const MCPanePlace pane = PanePlace();
        // The pixel's middle on the stage.
        double stageX = static_cast<double>(x) + 0.5;
        double stageY = static_cast<double>(y) + 0.5;

        if (centred)
        {
            stageX += extra / 2;
        }
        else if (x >= MCClassicTokens::Screen::PaneLeft && y >= MCClassicTokens::Screen::PaneTop)
        {
            stageX = pane.Left + (stageX - MCClassicTokens::Screen::PaneLeft) * pane.Scale;
            stageY = MCClassicTokens::Screen::PaneTop + (stageY - MCClassicTokens::Screen::PaneTop) * pane.Scale;
        }
        else if (x >= WideSplit)
        {
            stageX += pane.Left - MCClassicTokens::Screen::PaneLeft;
        }

        const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(width, height, stageWidth);
        return {static_cast<float>(view.X + stageX * view.Width / stageWidth),
                static_cast<float>(view.Y + stageY * view.Height / MCRmlClassic::ScreenHeight)};
    }

    void StageMove(int32_t x, int32_t y)
    {
        const auto [px, py] = OnStage(x, y);
        PixelMove(px, py, Frame);
    }

    void StageClick(int32_t x, int32_t y, bool centred = false)
    {
        const auto [px, py] = OnStage(x, y, centred);
        PixelMove(px, py, Frame);
        PixelButton(LeftButton, true, px, py, Frame);
        PixelButton(LeftButton, false, px, py, Frame);
    }

    /// <summary>Whether CLASSIC's campaign page shows a slide between pages.</summary>
    bool Sliding()
    {
        const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();

        if (!screen.has_value())
        {
            return false;
        }

        const MCOptionalRef<MCCampaignClassic> classic = screen->get().Classic();
        return classic.has_value() && classic->get().Sliding();
    }

    /// <summary>Frames run until <paramref name="done"/> or <paramref name="most"/> milliseconds have gone.</summary>
    void RunFramesFor(uint64_t most, const std::function<bool()>& done)
    {
        const uint64_t start = SDL_GetTicks();

        while (!done() && SDL_GetTicks() - start < most)
        {
            MCTestGame::RunFrame(Frame);
        }
    }

    /// <summary>A drag on the stage in <paramref name="steps"/> moves, each at a stage pixel, as release 12's test's Drag.</summary>
    void StageDrag(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t steps = DragFrames)
    {
        const auto [ax, ay] = OnStage(x0, y0);
        PixelMove(ax, ay, Frame);
        PixelButton(LeftButton, true, ax, ay, Frame);

        for (int32_t step = 1; step <= steps; ++step)
        {
            StageMove(x0 + (x1 - x0) * step / steps, y0 + (y1 - y0) * step / steps);
        }

        const auto [bx, by] = OnStage(x1, y1);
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
/// Port-only (CLASSIC; you, 12 Dec: CLASSIC's lobby for "every player"): under INTERFACE STYLE CLASSIC the room is 0.7.3's.
/// At the tests' 640x480 window, where release 12 drew its 1998 pictures, the menus
/// draw 1998's pictures as it did, and the remade screens' own pictures and the maps HD with HD ART on.
/// </summary>
TEST_CASE_ISOLATED("game: under CLASSIC the room is 0.7.3's, the remade screens' pictures HD at a 640x480 window")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    REQUIRE(MCTestGame::StartLogistics());
    GHdArt = 1;
    // The menus' art as HD ART and the window choose it (MCRmlFlow::Menus reads both).
    MCRmlFlow::Menus();
    const MCRmlArt::MCHd hd = MCRmlMenus::Running()->get().Hd();
    CHECK(hd.For(RemadePicture));
    CHECK(hd.For(MapPicture));
    CHECK(!hd.For(Picture1998));

    MCTestGuest::OpenLan();
    REQUIRE(MultiPlayer() != nullptr);
    MultiPlayer()->SessionManager->ConnectTcp(RemadeRoomAddress);
    MCTestGuest::HostOnLan("Commander", "Test game", 6);
    REQUIRE(SettleUntil([] { return RoomScreenShown(); }));
    const MCGuiHandle<MCRoomScreen> room = RoomScreen();
    REQUIRE(room);
    CHECK_EQ(room->DocumentPath(), std::string(MCRoomClassic::Document));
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
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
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

namespace
{
    /// <summary>
    /// Release 12's logistics test's PREFS.CFG (its MCRecordedPrefs: brightness 1, which its shots show), written in the
    /// test's user folder while it lives.
    /// </summary>
    class MCReleasedPrefs
    {
    public:
        MCReleasedPrefs() : _Path(MCTestGame::UserFolder() / "prefs.cfg")
        {
            std::filesystem::create_directories(_Path.parent_path());
            std::ofstream file(_Path, std::ios::binary);
            file << "FITini \r\n\r\n[MechCommander]\r\nb PaletteCycle=TRUE\r\nb DirectDraw=TRUE\r\n"
                    "b Use90Pixel=TRUE\r\nb Force45Pixel=FALSE\r\nb Force16Mb=FALSE\r\nb Force32Mb=FALSE\r\n"
                    "l Difficulty=1\r\nl Brightness=1\r\nl MusicVolume=0\r\nl RadioVolume=27\r\nl SFXVolume=27\r\n"
                    "FITend \r\n";
        }

        ~MCReleasedPrefs()
        {
            std::error_code error;
            std::filesystem::remove(_Path, error);

            if (error)
            {
                SDL_Log("the test's PREFS.CFG (%s) can't be removed: %s", _Path.string().c_str(),
                        error.message().c_str());
            }
        }

        MCReleasedPrefs(const MCReleasedPrefs&) = delete;
        MCReleasedPrefs& operator=(const MCReleasedPrefs&) = delete;

    private:
        std::filesystem::path _Path;
    };

    /// <summary>The campaign screen's page changed as release 12's test changed its screen (SetUp*Screen).</summary>
    void ShowPage(MCCampaignScreen::MCTab tab)
    {
        const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();
        REQUIRE(screen.has_value());
        screen->get().ChooseTab(tab);
    }

    /// <summary>The page's inventory on another tab as release 12's test set it up (SetUp*Inv(true, true)).</summary>
    void ShowInventory(MCClassicInventory::MCTab tab)
    {
        const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();
        REQUIRE(screen.has_value());
        const MCOptionalRef<MCCampaignClassic> classic = screen->get().Classic();
        REQUIRE(classic.has_value());
        classic->get().ShowInventory(tab);
    }

    /// <summary>Release 12's test's drag from a store row onto the inventory.</summary>
    void DragToInventory()
    {
        StageDrag(300, 80, 100, 200, LogisticsDragFrames);
    }

    /// <summary>The INVENTORY's first row, a place over the store, and the sale dialog's accept, on the stage.</summary>
    constexpr int32_t FirstRowX = MCClassicTokens::InventoryList::Left + MCClassicTokens::InventoryList::RowWidth / 2;
    constexpr int32_t FirstRowY = MCClassicTokens::InventoryList::Top + MCClassicTokens::InventoryList::RowHeight / 2;
    constexpr int32_t StoreDropX = 300;
    constexpr int32_t StoreDropY = 80;
    constexpr int32_t AcceptX = 316;
    constexpr int32_t AcceptY = 299;

    /// <summary>A sale's step settled: its frames run, and any slide between pages over.</summary>
    void SettleSales()
    {
        for (int32_t frame = 0; frame < LogisticsSettleFrames; frame++)
        {
            MCTestGame::RunFrame(Frame);
        }

        RunFramesFor(MostSlideWaitMs, [] { return !Sliding(); });
    }
}

/// <summary>
/// Scratch (classic-menus): --classic-shots &lt;folder&gt; shoots CLASSIC's campaign pages through release 12's logistics
/// test's steps (FrameHashTests' "game: the GPU alone draws the logistics screens' recorded frames"; a new campaign's
/// briefing with its video, the pages, the mission's tab, units dragged into the drop, between slots and back, the box's
/// list scrolled; PURCHASING's buys and sales; the 'MECH BAY's parts, MechWarriors and 'Mechs moved, its rows picked),
/// each settled as it settled them, its shot named as its, at --window, with --hd-pack's HD art.
/// </summary>
TEST_CASE_ISOLATED("tool: --classic-shots shoots CLASSIC's campaign pages through release 12's steps")
{
    using MCTab = MCCampaignScreen::MCTab;

    if (!MCTest::Option("classic-shots").has_value() || !MCTestGame::Available())
    {
        return;
    }

    MCRenderer::RequestGpuDrawing(MCGpuDrawing::On);
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    // Release 12's briefing played the operation's video by itself.
    MCCampaignMenu::AutoPlaysVideo = true;
    const MCReleasedPrefs prefs;
    std::optional<MCTestGame::PinnedSaves> saves;
    REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
    SetWindowAndArt();
    const auto settle = []
    {
        for (int32_t frame = 0; frame < LogisticsSettleFrames; frame++)
        {
            MCTestGame::RunFrame(Frame);
        }

        // Release 12's slide between pages held the frame until it was over (its Transition's loop).
        RunFramesFor(MostSlideWaitMs, [] { return !Sliding(); });
        CHECK(!Sliding());
    };

    settle();

    struct MCStep
    {
        int32_t Index = 0;
        std::string_view Name;
        std::function<void()> Act;
        /// <summary>Shot halfway through the slide the step starts, not settled (CLASSIC's own: release 12 had none).</summary>
        bool Midway = false;
    };

    // Release 12's steps from its briefing on, at its coordinates on the 640x480 screen, numbered as its shots.
    const MCStep steps[] = {
        {5, "briefing", [] { NewCampaign(); }},
        {6, "purchase", [] { ShowPage(MCTab::Purchasing); }},
        {7, "purchase, pilots", [] { ShowInventory(MCClassicInventory::MCTab::Pilots); }},
        {8, "purchase, components", [] { ShowInventory(MCClassicInventory::MCTab::Components); }},
        {9, "purchase, mechs", [] { ShowInventory(MCClassicInventory::MCTab::Mechs); }},
        {10, "repair", [] { ShowPage(MCTab::MechBay); }},
        {11, "briefing again", [] { ShowPage(MCTab::Briefing); }},
        {12, "briefing, mission tab", [] { StageClick(202, 265); }},
        {13, "briefing, deploy", [] { StageDrag(40, 385, 245, 60, LogisticsDragFrames); }},
        {14, "briefing, deploy second", [] { StageDrag(90, 385, 300, 60, LogisticsDragFrames); }},
        {15, "briefing, hover", [] { StageMove(100, 60); }},
        {16, "briefing, slot to slot", [] { StageDrag(250, 60, 250, 110, LogisticsDragFrames); }},
        {17, "briefing, onto a unit", [] { StageDrag(250, 110, 300, 60, LogisticsDragFrames); }},
        {18, "briefing, box list scroll", [] { StageClick(626, 467); }},
        {19, "briefing, back to pane", [] { StageDrag(300, 60, 60, 400, LogisticsDragFrames); }},
        {20, "briefing, deploy again", [] { StageDrag(40, 385, 245, 60, LogisticsDragFrames); }},
        {21, "purchase again",
         []
         {
             // Enough points and stock to buy with.
             ResourcePoints = EnoughPoints;
             MCTestGame::StockStore(StockEach);
             StageClick(100, 60);
         }},
        {22, "purchase, buy drag", [] { DragToInventory(); }},
        {23, "purchase, quantity up", [] { StageClick(378, 249, true); }},
        {24, "purchase, accept", [] { StageClick(316, 299, true); }},
        {25, "purchase, inventory row", [] { StageClick(100, 120); }},
        {26, "purchase, variant", [] { StageClick(393, 32); }},
        // The store's column's down arrow, its bottom where a wide stage cuts the pane off past 16:9.
        {27, "purchase, scroll", [] { StageClick(631, 474 - PanePlace().Cut); }},
        {28, "purchase, too poor",
         []
         {
             ResourcePoints = 0;
             DragToInventory();
         }},
        {29, "purchase, message ok", [] { StageClick(366, 283, true); }},
        {30, "purchase, inventory info", [] { StageClick(60, 165); }},
        {31, "purchase, pilots tab", [] { StageClick(202, 180); }},
        {32, "purchase, components tab",
         []
         {
             ResourcePoints = EnoughPoints;
             StageClick(202, 265);
         }},
        {33, "purchase, component drag", [] { DragToInventory(); }},
        {34, "purchase, component accept", [] { StageClick(316, 299, true); }},
        {35, "purchase, vehicles tab", [] { StageClick(202, 335); }},
        {36, "purchase, vehicle drag", [] { DragToInventory(); }},
        {37, "purchase, vehicle accept", [] { StageClick(316, 299, true); }},
        {38, "purchase, mechs tab", [] { StageClick(202, 125); }},
        {39, "repair again", [] { StageClick(100, 78); }},
        {40, "repair, payload", [] { StageClick(560, 60); }},
        {41, "repair, second mech", [] { StageClick(300, 170); }},
        {42, "repair, component info", [] { StageMove(100, 160); }},
        {43, "repair, weapon info", [] { StageMove(560, 175); }},
        {44, "repair, mech info", [] { StageMove(300, 200); }},
        {45, "repair, weapon off", [] { StageDrag(560, 175, 100, 200, LogisticsDragFrames); }},
        {46, "repair, mount laser", [] { StageDrag(100, 160, 300, 190, LogisticsDragFrames); }},
        {47, "repair, pilots tab", [] { StageClick(202, 180); }},
        {48, "repair, pilot info", [] { StageMove(100, 140); }},
        {49, "repair, vehicles tab", [] { StageClick(202, 335); }},
        {50, "repair, mechs tab", [] { StageClick(202, 125); }},
        {51, "repair, mech row info", [] { StageMove(100, 140); }},
        {52, "repair, mech into force", [] { StageDrag(100, 140, 300, AbovePaneCut(300), LogisticsDragFrames); }},
        {53, "repair, select first", [] { StageClick(300, 60); }},
        {54, "repair, mech out", [] { StageDrag(260, 170, 100, 200, LogisticsDragFrames); }},
        {55, "repair, weapon list scroll", [] { StageClick(560, 125); }},
        {56, "repair, first mech out", [] { StageDrag(260, 60, 100, 200, LogisticsDragFrames); }},
        {57, "briefing after repair", [] { ShowPage(MCTab::Briefing); }},
        {58, "briefing, unit out of slot", [] { StageDrag(300, 60, 60, 400, LogisticsDragFrames); }},
        // The bar's presses, each shot halfway through its slide: PURCHASING's pane in over BRIEFING, the 'MECH BAY's
        // in over PURCHASING's, the 'MECH BAY's out off BRIEFING.
        {59, "slide to purchase, midway", [] { StageClick(100, 60); }, true},
        {60, "slide to repair, midway", [] { StageClick(100, 78); }, true},
        {61, "slide to briefing, midway", [] { StageClick(100, 42); }, true},
    };

    for (const MCStep& step : steps)
    {
        const MCTest::Scope scope{std::string(step.Name)};

        if (step.Midway)
        {
            const uint64_t pressed = SDL_GetTicks();
            step.Act();
            CHECK(Sliding());
            RunFramesFor(HalfSlideMs, [pressed] { return SDL_GetTicks() - pressed >= HalfSlideMs; });
            Shoot(std::format("logistics{:02} {}", step.Index, step.Name));
            settle();
            continue;
        }

        step.Act();
        settle();
        Shoot(std::format("logistics{:02} {}", step.Index, step.Name));
    }

    MCCampaignMenu::AutoPlaysVideo = false;
}

namespace
{
    /// <summary>Whether the chat's last line holds <paramref name="words"/>.</summary>
    bool ChatEndsWith(std::string_view words)
    {
        const std::vector<MCChatView::MCLine> lines = MCChatView::Read(*GlobalLog()->Chat);
        return !lines.empty() && lines.back().Text.find(words) != std::string::npos;
    }

    /// <summary>
    /// <paramref name="text"/> typed in the chat box with the keys after Left, Home and Left again, which move nothing
    /// in a CLASSIC chat box (release 12's took letters at the line's end alone).
    /// </summary>
    void TypeAfterArrows(std::string_view text)
    {
        RealKey(SDL_SCANCODE_LEFT);
        RealKey(SDL_SCANCODE_HOME);
        RealKey(SDL_SCANCODE_LEFT);
        MCTestGuest::RealType(text);
        Settle();
    }

    /// <summary>CLASSIC's pages on the campaign screen shown.</summary>
    MCCampaignClassic& ClassicPages()
    {
        REQUIRE(MCCampaignMenu::Screen().has_value());
        const MCOptionalRef<MCCampaignClassic> classic = MCCampaignMenu::Screen()->get().Classic();
        REQUIRE(classic.has_value());
        return classic->get();
    }
}

/// <summary>
/// Port-only (CLASSIC; you, 9 Dec: "Map out what you need to do then do it"): a match's campaign pages are release
/// 12's too: BRIEFING opens on its chat (its operation tab), a line typed in its box sent on Enter, TEAM pressed in; a
/// line coming while the mission's tab or another page shows is unread (the chat's tab, or BRIEFING's button, blinks)
/// until the chat shows again; the bar's exit asks release 12's question in its message box. With --classic-shots
/// &lt;folder&gt;, each step shot at --window with --hd-pack's HD art.
/// </summary>
TEST_CASE_ISOLATED("game: a match's CLASSIC BRIEFING shows its chat on the operation tab, and lines unread blink")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    MCTestGuest::HostFromLan(std::string(ClassicMatchAddress), "COMMANDER", "COMMANDER'S GAME", 4);
    Settle();
    REQUIRE(MultiPlayer() != nullptr);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t sameData = MCMissionDataHash(GamePath(SavePath, ClassicMatchMission, ".mpk"));
    REQUIRE(sameData != 0);
    Guest ann("ANN", MCMatchRule::Supported);
    REQUIRE(ann.Join(*manager.DirectPlay, ClassicMatchAddress));
    REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(ann.Id()) && ann.SessionScreens() == 1; }));
    REQUIRE(manager.AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, ann.Id()));
    ann.AnswerFiles(sameData);
    MCRoomModel& room = GlobalLog()->Room;
    room.AssignPlayer(manager.MyPlayerID, HostTeam, 0, false);
    room.AssignPlayer(ann.Id(), GuestTeam, 0, false);
    room.LoadMission(std::string(ClassicMatchMission));
    REQUIRE(SettleUntil([&] { return ann.MissionsLoaded() == 1 && MCTestGuest::DialogText().empty(); }));
    Settle();
    const MCGuiHandle<MCRoomScreen> roomScreen = RoomScreen();
    REQUIRE(roomScreen);
    REQUIRE(roomScreen->Seen().CanBegin);
    roomScreen->PressBegin();
    REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
    Settle();

    // BRIEFING's CLASSIC page, on its chat.
    MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
    CHECK_EQ(screen.DocumentPath(), std::string(MCCampaignClassic::Document));
    CHECK(ClassicPages().ChatOpen());
    SetWindowAndArt();
    Settle();
    Shoot("match00 briefing, its chat");

    // ANN's line comes while the chat shows: read.
    ann.SendChat(manager.MyPlayerID, "Hold the ridge", std::nullopt);
    REQUIRE(SettleUntil([] { return ChatEndsWith("Hold the ridge"); }));
    CHECK(!MCChatView::Unread());
    Shoot("match01 a line comes");

    // A line typed in the box and sent on Enter; TEAM pressed in.
    constexpr int32_t SayX = 60;
    constexpr int32_t SayY = 310;
    StageClick(SayX, SayY);
    Settle();
    // The click read where it was on any window (RmlUi's point in the box's own units read as the window's landed on
    // the bar's PURCHASING full screen), the box given the keys.
    CHECK((ClassicPages().StageMouse() == std::pair{SayX, SayY}));
    CHECK_EQ(screen.Tab(), MCCampaignScreen::MCTab::Briefing);
    const Rml::Element* focus = screen.Layer().Context().GetFocusElement();
    REQUIRE(focus != nullptr);
    CHECK_EQ(focus->GetId(), std::string(MCCampaignMenu::ClassicSayId));
    MCTestGuest::RealType("On my way");
    Settle();
    TypeAfterArrows("!");
    Shoot("match02 a line typed");
    RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(SettleUntil([] { return ChatEndsWith("On my way!"); }));
    Shoot("match03 the line sent");

    // A word longer than a row breaks where the row ends, and the box takes no third row (the user's, 9 Dec: it ran on
    // past the box).
    constexpr size_t LongWord = 200;
    const std::string word(LongWord, 'w');
    MCTestGuest::RealType(word);
    Settle();
    const Rml::Element* say = screen.Layer().Context().GetFocusElement();
    REQUIRE(say != nullptr);
    const Rml::String kept = say->GetAttribute<Rml::String>("value", "");
    CHECK(!kept.empty());
    CHECK(kept.size() < word.size());
    Shoot("match03a a long word, two rows");
    RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(SettleUntil([&kept] { return ChatEndsWith(kept); }));
    constexpr int32_t TeamX = 13;
    StageClick(TeamX, SayY);
    Settle();
    Shoot("match04 TEAM pressed in");

    // The mission's tab: a line coming is unread, the chat's tab blinking.
    constexpr int32_t MissionTabX = 0xc8;
    constexpr int32_t MissionTabY = 0x110;
    StageClick(MissionTabX, MissionTabY);
    Settle();
    CHECK(!ClassicPages().ChatOpen());
    ann.SendChat(manager.MyPlayerID, "Contact north", std::nullopt);
    REQUIRE(SettleUntil([] { return ChatEndsWith("Contact north"); }));
    CHECK(MCChatView::Unread());
    Shoot("match05 the mission's tab, a line unread");

    // PURCHASING: still unread, BRIEFING's button blinking; back on BRIEFING, the chat shows and it's read.
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    Settle();
    CHECK(MCChatView::Unread());
    Shoot("match06 purchasing, a line unread");
    // The lights on their backing, BRIEFING's bar, as release 12 drew them on every screen: it covers PURCHASING's
    // INVENTORY title.
    const auto backingShown = [&screen]
    {
        Rml::Context& context = screen.Layer().Context();

        for (int document = 0; document < context.GetNumDocuments(); ++document)
        {
            Rml::ElementList pictures;
            context.GetDocument(document)->GetElementsByTagName(pictures, "img");

            if (std::ranges::any_of(pictures,
                                    [](Rml::Element* picture)
                                    {
                                        return picture->IsVisible(true) &&
                                               picture->GetAttribute<Rml::String>("src", "") ==
                                                   MCClassicTokens::Lights::BackArt;
                                    }))
            {
                return true;
            }
        }

        return false;
    };

    CHECK(backingShown());
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    Settle();
    CHECK(ClassicPages().ChatOpen());
    CHECK(!MCChatView::Unread());

    // The bar's exit: release 12's question.
    constexpr int32_t ExitX = 100;
    constexpr int32_t ExitY = 24;
    StageClick(ExitX, ExitY);
    Settle();
    Shoot("match07 the exit's question");
    CHECK(MCCampaignMenu::Shown());
}

/// <summary>
/// Port-only (CLASSIC; you, 9 Dec: "every classic value" in tokens): CLASSIC's sheets and documents (ui/classic/) take
/// every place, size and colour from CLASSIC's tokens (MCClassicTokens::CssTokens, var(--k-...)), each one the game
/// knows: no length but 0 written out, no colour.
/// </summary>
TEST_CASE("menus: CLASSIC's sheets and documents take their places and colours from CLASSIC's tokens")
{
    static const std::regex comment(R"(/\*[\s\S]*?\*/|<!--[\s\S]*?-->)");
    // A length not 0 written out (12px), not a token's (var(--k-x)px).
    static const std::regex length(R"((^|[^\w)-])-?(\d*\.\d+|\d*[1-9]\d*(\.\d+)?)px\b)");
    static const std::regex colour(R"(#[0-9a-fA-F]{3,8}\b)");
    const std::filesystem::path folder = MCRmlFiles::AppFolder();
    const MCRmlFiles files(folder);
    const auto tokensSheet = files.ReadFile(MCRmlMenus::TokensFile);
    REQUIRE(tokensSheet.has_value());
    MCRmlFiles::MCTokens tokens = MCRmlFiles::ParseTokens(std::string_view(tokensSheet->data(), tokensSheet->size()));
    MCRmlClassic::AddTokens(tokens);
    std::string problems;
    int read = 0;

    for (const auto& entry : std::filesystem::directory_iterator(folder / "classic"))
    {
        const std::string name = MCFileSystem::ToUtf8(entry.path().filename());

        if (entry.path().extension() != ".rcss" && entry.path().extension() != ".rml")
        {
            continue;
        }

        const auto bytes = files.ReadFile("classic/" + name);
        REQUIRE(bytes.has_value());
        const std::string text = std::regex_replace(std::string(bytes->data(), bytes->size()), comment, " ");
        ++read;

        for (const std::string& unknown : MCRmlFiles::ResolveTokens(text, tokens).Unknown)
        {
            problems += std::format("{}: {} isn't a token\n", name, unknown);
        }

        for (const std::regex* literal : {&length, &colour})
        {
            for (auto at = std::sregex_iterator(text.begin(), text.end(), *literal); at != std::sregex_iterator(); ++at)
            {
                problems += std::format("{}: {} written out\n", name, at->str());
            }
        }
    }

    CHECK(read > 0);
    CHECK_EQ(problems, "");
}

/// <summary>Port-only (CLASSIC): each of CLASSIC's colour tokens is its logistics palette entry's colour.</summary>
TEST_CASE_ISOLATED("game: CLASSIC's colour tokens are their palette entries' colours")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    int checked = 0;

    for (const MCClassicTokens::MCCssToken& token : MCClassicTokens::CssTokens)
    {
        if (!token.Colour.empty())
        {
            CHECK_EQ(std::format("{} {}", token.Name, MCPainter::ColourOf(token.Entry)),
                     std::format("{} {}", token.Name, token.Colour));
            ++checked;
        }
    }

    CHECK(checked > 0);
}

/// <summary>
/// CLASSIC's PURCHASING sells no unit the mission needs (the APC from 1-3 on), as the remade PURCHASING and 1998's
/// refuse it: a vehicle bought into the INVENTORY, marked required, dragged onto the store opens no sale and stays; once
/// not required the same drag sells it.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's PURCHASING doesn't sell a vehicle the mission needs")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    std::optional<MCTestGame::PinnedSaves> saves;
    REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
    const auto settle = []
    {
        for (int32_t frame = 0; frame < LogisticsSettleFrames; frame++)
        {
            MCTestGame::RunFrame(Frame);
        }

        RunFramesFor(MostSlideWaitMs, [] { return !Sliding(); });
    };

    settle();
    NewCampaign();
    settle();
    ShowPage(MCCampaignScreen::MCTab::Purchasing);
    settle();

    // A vehicle bought from the store's VEHICLES (release 12's test's tab, drag and accept).
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    ResourcePoints = EnoughPoints;
    MCTestGame::StockStore(StockEach);
    StageClick(202, 335);
    settle();
    DragToInventory();
    settle();
    StageClick(316, 299, true);
    settle();
    REQUIRE(logistics->VehicleList->Vehicles.size() == 1);
    const std::shared_ptr<MCLogVehicle> vehicle = logistics->VehicleList->Vehicles.front();
    ShowInventory(MCClassicInventory::MCTab::Vehicles);
    settle();

    // Its INVENTORY row dragged onto the store, then the sale's accept where one would open.
    const int32_t rowX = MCClassicTokens::InventoryList::Left + MCClassicTokens::InventoryList::RowWidth / 2;
    const int32_t rowY = MCClassicTokens::InventoryList::Top + MCClassicTokens::InventoryList::RowHeight / 2;
    const auto offerBack = [&]
    {
        StageDrag(rowX, rowY, 300, 80, LogisticsDragFrames);
        settle();
        StageClick(316, 299, true);
        settle();
    };

    vehicle->Required = true;
    const int32_t points = ResourcePoints;
    offerBack();
    CHECK(std::ranges::contains(logistics->VehicleList->Vehicles, vehicle));
    CHECK_EQ(ResourcePoints, points);

    vehicle->Required = false;
    offerBack();
    CHECK(!std::ranges::contains(logistics->VehicleList->Vehicles, vehicle));
    CHECK(ResourcePoints > points);
}

namespace
{
    using MCSaleKind = MCLogisticsTabs::MCKind;

    /// <summary>One thing of the player's, as the sales' table tries it: one of these.</summary>
    struct MCSaleThing
    {
        std::shared_ptr<MCLogPart> Unit;
        std::shared_ptr<MCLogWarrior> Warrior;
        std::shared_ptr<MCLogInventoryItem> Part;
    };

    /// <summary>A way to sell: the thing offered, then the offer taken; each a screen's, or a co-op guest's order.</summary>
    struct MCSaleWay
    {
        std::function<void(MCSaleKind kind, const MCSaleThing& thing)> Offer;
        std::function<void()> Take;
    };

    /// <summary>What changes before a sale's offer, or between it and its taking.</summary>
    enum class MCSaleChange : uint8_t
    {
        None,
        /// <summary>The mission needs the unit (the APC from 1-3 on).</summary>
        Required,
        /// <summary>The unit joined the force; the MechWarrior was taken up by the 'MECH BAY; the part's copies went.</summary>
        NotSpare,
    };

    /// <summary>A row of the sales' table: what is tried, and whether it sells.</summary>
    struct MCSaleCase
    {
        std::string_view Name;
        MCSaleKind Kind;
        MCSaleChange Before;
        MCSaleChange After;
        bool Sells;
    };

    constexpr std::array SaleCases = {
        MCSaleCase{"a spare 'Mech", MCSaleKind::Mechs, MCSaleChange::None, MCSaleChange::None, true},
        MCSaleCase{"a 'Mech the mission needs", MCSaleKind::Mechs, MCSaleChange::Required, MCSaleChange::None, false},
        MCSaleCase{"a 'Mech needed once offered", MCSaleKind::Mechs, MCSaleChange::None, MCSaleChange::Required, false},
        MCSaleCase{"a 'Mech in the force once offered", MCSaleKind::Mechs, MCSaleChange::None, MCSaleChange::NotSpare,
                   false},
        MCSaleCase{"a spare vehicle", MCSaleKind::Vehicles, MCSaleChange::None, MCSaleChange::None, true},
        MCSaleCase{"a vehicle the mission needs (an APC from 1-3 on)", MCSaleKind::Vehicles, MCSaleChange::Required,
                   MCSaleChange::None, false},
        MCSaleCase{"a vehicle needed once offered", MCSaleKind::Vehicles, MCSaleChange::None, MCSaleChange::Required,
                   false},
        MCSaleCase{"a vehicle in the force once offered", MCSaleKind::Vehicles, MCSaleChange::None,
                   MCSaleChange::NotSpare, false},
        MCSaleCase{"a spare MechWarrior", MCSaleKind::MechWarriors, MCSaleChange::None, MCSaleChange::None, true},
        MCSaleCase{"a MechWarrior aboard once offered", MCSaleKind::MechWarriors, MCSaleChange::None,
                   MCSaleChange::NotSpare, false},
        MCSaleCase{"a spare part", MCSaleKind::Components, MCSaleChange::None, MCSaleChange::None, true},
        MCSaleCase{"a part gone once offered", MCSaleKind::Components, MCSaleChange::None, MCSaleChange::NotSpare,
                   false},
    };

    /// <summary>The spare part the table sells, and how many of it there are.</summary>
    constexpr int32_t SaleCopies = 2;

    /// <summary>The one spare of <paramref name="kind"/>: every other spare of its kind gone, so it is its list's first row.</summary>
    MCSaleThing OneSpare(MCSaleKind kind)
    {
        MCLogistics& logistics = *GlobalLog();
        MCSaleThing thing;

        switch (kind)
        {
            case MCSaleKind::Mechs:
            {
                logistics.MechList->Mechs.clear();
                MCStore::BuyMechs(*logistics.PurMechList->Mechs.front(), 1, 0);
                thing.Unit = logistics.MechList->Mechs.front();
                logistics.NumberMechs();
                break;
            }
            case MCSaleKind::Vehicles:
            {
                REQUIRE(!logistics.PurVehicleList->Vehicles.empty());
                logistics.VehicleList->Vehicles.clear();
                MCStore::BuyVehicles(*logistics.PurVehicleList->Vehicles.front(), 1, 0);
                thing.Unit = logistics.VehicleList->Vehicles.front();
                logistics.NumberVehicles();
                break;
            }
            case MCSaleKind::MechWarriors:
            {
                // A company between missions may have none spare: one hired.
                if (logistics.WarriorList->Warriors.empty())
                {
                    const std::vector<std::shared_ptr<MCPurPilotData>>& pilots = logistics.PurPilotList->Pilots;
                    const auto hire = std::ranges::find(pilots, MCPurPilotData::OffShop, &MCPurPilotData::Status);
                    REQUIRE(hire != pilots.end());
                    MCStore::HirePilot(**hire, 0);
                }

                REQUIRE(!logistics.WarriorList->Warriors.empty());
                thing.Warrior = logistics.WarriorList->Warriors.front();
                break;
            }
            case MCSaleKind::Components:
            {
                const std::vector<std::shared_ptr<MCLogInventoryItem>>& spares = logistics.ComponentInventory->Items;

                if (spares.empty())
                {
                    REQUIRE(!logistics.PurchaseComponents->Items.empty());
                    MCMechBay::AddSpare(logistics.PurchaseComponents->Items.front()->MasterID);
                }

                REQUIRE(!spares.empty());

                for (const std::shared_ptr<MCLogInventoryItem>& spare : spares)
                {
                    spare->Count = 0;
                }

                thing.Part = spares.front();
                thing.Part->Count = SaleCopies;
                logistics.ReIndexInventory();
                break;
            }
        }

        return thing;
    }

    /// <summary>The campaign's price for <paramref name="thing"/>: half its worth, from its own figures.</summary>
    int32_t HalfWorth(const MCSaleThing& thing)
    {
        if (thing.Warrior != nullptr)
        {
            return GlobalLog()->PilotCosts[thing.Warrior->Rank] / 2;
        }

        if (thing.Part != nullptr)
        {
            return MasterComponentList[thing.Part->MasterID].ResourcePoints / 2;
        }

        if (thing.Unit->PartType != MCLogPart::MechPart)
        {
            return static_cast<const MCLogVehicle&>(*thing.Unit).VehicleResourcePoints / 2;
        }

        auto& mech = static_cast<MCLogMech&>(*thing.Unit);
        mech.CalcMechCost(false);
        return mech.ResourcePoints / 2;
    }

    void Change(MCSaleChange change, const MCSaleThing& thing)
    {
        if (change == MCSaleChange::Required)
        {
            thing.Unit->Required = true;
        }
        else if (change == MCSaleChange::NotSpare && thing.Warrior != nullptr)
        {
            MCMechBay::Assign(*thing.Warrior);
        }
        else if (change == MCSaleChange::NotSpare && thing.Part != nullptr)
        {
            thing.Part->Count = 0;
        }
        else if (change == MCSaleChange::NotSpare && thing.Unit->PartType == MCLogPart::MechPart)
        {
            MCMechBay::JoinForce(static_cast<MCLogMech&>(*thing.Unit));
        }
        else if (change == MCSaleChange::NotSpare)
        {
            MCMechBay::JoinForce(static_cast<MCLogVehicle&>(*thing.Unit));
        }
    }

    /// <summary>The player's copies of <paramref name="thing"/>, in the spares or the force.</summary>
    int32_t Held(const MCSaleThing& thing)
    {
        const MCLogistics& logistics = *GlobalLog();

        if (thing.Part != nullptr)
        {
            return thing.Part->Count;
        }

        if (thing.Warrior != nullptr)
        {
            return static_cast<int32_t>(std::ranges::count(logistics.WarriorList->Warriors, thing.Warrior) +
                                        std::ranges::count(logistics.AssignedWarriorList->Warriors, thing.Warrior));
        }

        return static_cast<int32_t>(std::ranges::count(logistics.MechList->Mechs, thing.Unit) +
                                    std::ranges::count(logistics.ForceMechList->Mechs, thing.Unit) +
                                    std::ranges::count(logistics.VehicleList->Vehicles, thing.Unit) +
                                    std::ranges::count(logistics.ForceVehicleList->Vehicles, thing.Unit));
    }

    /// <summary>
    /// The sales' table (<see cref="SaleCases"/>) through <paramref name="way"/>: what sells pays half its worth and is
    /// the player's no more; what doesn't pays nothing and stays.
    /// </summary>
    void CheckSales(const MCSaleWay& way)
    {
        MCTestGame::StockStore(StockEach);

        for (const MCSaleCase& tried : SaleCases)
        {
            MCTest::Scope scope{std::string(tried.Name)};
            const MCSaleThing thing = OneSpare(tried.Kind);
            const int32_t price = HalfWorth(thing);
            CHECK(price > 0);
            Change(tried.Before, thing);
            way.Offer(tried.Kind, thing);
            Change(tried.After, thing);
            const int32_t points = ResourcePoints;
            const int32_t held = Held(thing);
            way.Take();
            CHECK_EQ(ResourcePoints - points, tried.Sells ? price : 0);
            CHECK_EQ(held - Held(thing), tried.Sells ? 1 : 0);
        }
    }

    /// <summary>The game at a new campaign's PURCHASING in <paramref name="style"/>.</summary>
    void StartSales(MCInterfaceStyle style, std::optional<MCTestGame::PinnedSaves>& saves)
    {
        MCTestGame::BootOptions.MenusStyle = style;
        REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
        SettleSales();
        NewCampaign();
        SettleSales();
        ShowPage(MCCampaignScreen::MCTab::Purchasing);
        SettleSales();
    }
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE; you, 12 Dec): the campaign's pages switched by F7 and back, each where it
/// stands: the tab, the store's kind and its scroll, a unit put in the drop, the 'MECH BAY's one worked on; nothing
/// bought or moved by it. Not while a sale's window is open.
/// </summary>
TEST_CASE_ISOLATED("game: F7 switches BRIEFING, PURCHASING and the 'MECH BAY between CLASSIC and MODERN as they stand")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCTab = MCCampaignScreen::MCTab;
    using MCKind = MCLogisticsTabs::MCKind;
    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Classic, saves);
    MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
    const auto press = []
    {
        RealKey(SDL_SCANCODE_F7);
        SettleSales();
    };

    const auto toggle = [&screen, &press]
    {
        const bool classic = screen.Classic().has_value();
        const MCTab tab = screen.Tab();
        press();
        REQUIRE_EQ(screen.Classic().has_value(), !classic);
        CHECK(screen.Shown());
        CHECK(screen.Error().empty());
        CHECK(screen.Tab() == tab);
    };

    for (const auto& [width, height] : {std::pair{1280, 960}, std::pair{1920, 1080}, std::pair{3440, 1440}})
    {
        const MCTest::Scope window(std::format("{}x{}", width, height));
        REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), width, height));
        SettleSales();
        const int32_t points = ResourcePoints;

        // PURCHASING: the kind one picks the other shows.
        ShowPage(MCTab::Purchasing);
        SettleSales();
        toggle();
        screen.Logistics().ChooseKind(MCKind::Components);
        SettleSales();
        toggle();
        CHECK(screen.Classic()->get().Purchase().StoreTab() == MCClassicInventory::MCTab::Components);
        toggle();
        CHECK(screen.Logistics().Kind() == MCKind::Components);
        // A sale's window open holds the style.
        screen.Logistics().ChooseKind(MCKind::Mechs);
        screen.Logistics().Pick(MCLogisticsTabs::MCPlace::Store, 0);
        screen.Logistics().PressDeal();
        SettleSales();

        if (screen.Logistics().DealOpen())
        {
            press();
            CHECK(!screen.Classic().has_value());
            screen.Logistics().DealCancel();
            SettleSales();
        }

        // The 'MECH BAY: the one worked on.
        screen.ChooseTab(MCTab::MechBay);
        SettleSales();
        const auto& force = GlobalLog()->ForceMechList->Mechs;
        REQUIRE(force.size() > 1);
        screen.Logistics().Pick(MCLogisticsTabs::MCPlace::Aboard, 1);
        SettleSales();
        REQUIRE(screen.Logistics().LabUnit() == force[1]);
        toggle();
        CHECK(screen.Classic()->get().MechBay().PickedMech() == force[1]);
        toggle();
        CHECK(screen.Logistics().LabUnit() == force[1]);

        // BRIEFING: a unit sent into the drop in one is in it in the other, and back out.
        screen.ChooseTab(MCTab::Briefing);
        SettleSales();
        const size_t ready = MCDeploy::ReadyCount();
        screen.SendReady(0, std::nullopt);
        SettleSales();
        CHECK_EQ(MCDeploy::ReadyCount(), ready - 1);
        toggle();
        toggle();
        CHECK_EQ(MCDeploy::ReadyCount(), ready - 1);
        screen.SendBack(0);
        SettleSales();
        CHECK_EQ(MCDeploy::ReadyCount(), ready);
        toggle();
        CHECK_EQ(ResourcePoints, points);
        CHECK(InterfaceStyle() == MCInterfaceStyle::Classic);
    }
}

/// <summary>
/// The release 16 review: what sells is one rule (MCStore::Offer, MCStore::Sell). CLASSIC's PURCHASING through the sales'
/// table: each thing's INVENTORY row dragged onto the store, then the dialog's accept, where one opened.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's PURCHASING sells by the sales' one table")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Classic, saves);
    CheckSales({.Offer =
                    [](MCSaleKind kind, const MCSaleThing&)
                {
                    using MCTab = MCClassicInventory::MCTab;
                    ShowInventory(kind == MCSaleKind::Mechs          ? MCTab::Mechs
                                  : kind == MCSaleKind::Vehicles     ? MCTab::Vehicles
                                  : kind == MCSaleKind::MechWarriors ? MCTab::Pilots
                                                                     : MCTab::Components);
                    SettleSales();
                    StageDrag(FirstRowX, FirstRowY, StoreDropX, StoreDropY, LogisticsDragFrames);
                    SettleSales();
                },
                .Take =
                    []
                {
                    StageClick(AcceptX, AcceptY, true);
                    SettleSales();
                }});
}

/// <summary>The same table through the remade PURCHASING: each thing picked, SELL, then the window's SELL.</summary>
TEST_CASE_ISOLATED("game: the remade PURCHASING sells by the sales' one table")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Modern, saves);
    REQUIRE(MCCampaignMenu::Screen().has_value());
    MCLogisticsTabs& tabs = MCCampaignMenu::Screen()->get().Logistics();
    CheckSales({.Offer =
                    [&tabs](MCSaleKind kind, const MCSaleThing&)
                {
                    tabs.ChooseKind(kind);
                    MCTestGame::RunFrame(Frame);
                    const bool unit = kind == MCSaleKind::Mechs || kind == MCSaleKind::Vehicles;
                    tabs.Pick(unit ? MCLogisticsTabs::MCPlace::Stored : MCLogisticsTabs::MCPlace::Stock, 0);
                    MCTestGame::RunFrame(Frame);
                    tabs.Sell();
                },
                .Take =
                    [&tabs]
                {
                    tabs.DealConfirm();
                    MCTestGame::RunFrame(Frame);
                }});
}

/// <summary>
/// The same table through a co-op guest's orders, as its host does them on the guest's seat (MCCoopOrders::Apply): an
/// order names the thing as the guest saw it, and what has changed since is refused or not there.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host sells a guest's things by the sales' one table")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Modern, saves);
    MCCoopOrder order;
    CheckSales({.Offer =
                    [&order](MCSaleKind kind, const MCSaleThing& thing)
                {
                    order = {.Op = kind == MCSaleKind::Mechs          ? MCCoopOp::SellMech
                                   : kind == MCSaleKind::Vehicles     ? MCCoopOp::SellVehicle
                                   : kind == MCSaleKind::MechWarriors ? MCCoopOp::FirePilot
                                                                      : MCCoopOp::SellParts,
                             .Index = thing.Part != nullptr ? static_cast<int16_t>(thing.Part->MasterID) : int16_t{0},
                             .Count = 1,
                             .Name = thing.Unit != nullptr      ? thing.Unit->FileName
                                     : thing.Warrior != nullptr ? thing.Warrior->Callsign
                                                                : std::string()};
                },
                .Take =
                    [&order]
                {
                    const int32_t points = ResourcePoints;
                    const MCCoopAnswer answer = MCCoopOrders::Apply(order);
                    CHECK_EQ(answer == MCCoopAnswer::Done, ResourcePoints != points);
                }});
}

/// <summary>
/// OB-074 under CLASSIC (the release 16 review): Escape at the 'MECH BAY's refit question is its CANCEL, as every
/// yes-or-no question's: the damaged parts stay on. It answered OK, which took them off. Enter is still OK, and Escape
/// still closes a message with one button.
/// </summary>
TEST_CASE_ISOLATED("game: Escape at CLASSIC's refit question cancels it, the damaged parts kept (OB-074)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    std::optional<MCTestGame::PinnedSaves> saves;
    REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
    Settle();
    NewCampaign();
    Settle();
    ShowPage(MCCampaignScreen::MCTab::MechBay);
    RunFramesFor(MostSlideWaitMs, [] { return !Sliding(); });
    const MCOptionalRef<MCCampaignClassic> found = MCCampaignMenu::Screen()->get().Classic();
    REQUIRE(found.has_value());
    MCCampaignClassic& classic = *found;
    // What the 'MECH BAY asks its questions through.
    MCClassicHost& host = classic;
    int32_t stripped = 0;
    const auto ask = [&host, &stripped]
    {
        host.ShowRefit("Medium Laser", [&stripped] { stripped++; });
        Settle();
    };

    // Escape: cancelled, and closed (nothing left for the page's own Escape to close).
    ask();
    RealKey(SDL_SCANCODE_ESCAPE);
    Settle();
    CHECK_EQ(stripped, 0);
    CHECK(MCCampaignMenu::Shown());
    CHECK(!classic.Back());

    // Enter: OK.
    ask();
    RealKey(SDL_SCANCODE_RETURN);
    Settle();
    CHECK_EQ(stripped, 1);
    CHECK(!classic.Back());

    // One button: Escape closes it.
    host.ShowMessage("Not enough resource points.");
    Settle();
    RealKey(SDL_SCANCODE_ESCAPE);
    Settle();
    CHECK(MCCampaignMenu::Shown());
    CHECK(!classic.Back());
}

namespace
{
    /// <summary>The spares (components' copies) in <paramref name="list"/>, all told.</summary>
    int32_t SparesIn(const MCInventoryList& list)
    {
        int32_t spares = 0;

        for (const std::shared_ptr<MCLogInventoryItem>& item : list.Items)
        {
            spares += item->Count;
        }

        return spares;
    }
}

namespace
{
    /// <summary>The slide between pages over, settled (release 12's held the frame till it was).</summary>
    void SettleSlid()
    {
        Settle();
        RunFramesFor(MostSlideWaitMs, [] { return !Sliding(); });
        REQUIRE(!Sliding());
    }

    /// <summary>
    /// A lone co-op host's planning under CLASSIC (its kept campaign's room, BEGIN PLANNING), a part taken out of the
    /// force's first 'Mech to the spares (sent and its seat read back at once, as another seat's change reads it), then the
    /// 'MECH BAY shown: the page picks the force's first 'Mech as it shows. Hands the session. The host's at
    /// <paramref name="address"/>, each test's its own: the suite runs them at once.
    /// </summary>
    MCCoopSession& CoopHostOnClassicMechBay(std::optional<MCTestGame::PinnedSaves>& saves, std::string_view address)
    {
        MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
        REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
        const std::string kept =
            MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, ClassicCoopSeats, ClassicCoopMission);
        MCTestGuest::OpenLan();
        MCTestGuest::HostFromLan(address, ClassicCoopSeats[0], ClassicCoopGame, ClassicCoopPlayers);
        REQUIRE(SettleUntil(MCTestGuest::InRoom));
        REQUIRE(MCCoopSession::HostInRoom(MCSaves::StartFileOf(MCSaves::MCCampaign::Original), kept));
        REQUIRE(RoomScreenShown());
        MCRoomScreen& room = *RoomScreen();
        REQUIRE(SettleUntil([&room] { return room.Coop().Seen().CanBegin; }));
        room.PressBegin();
        REQUIRE(SettleUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); }));
        const MCOptionalRef<MCCoopSession> current = MCCoopSession::Current();
        REQUIRE(current.has_value());

        // The part fits that 'Mech again, the page's pick, so its row isn't greyed.
        REQUIRE(!GlobalLog()->ForceMechList->Mechs.empty());
        const std::vector<MCMechBay::MCFittedCopy> fitted =
            MCMechBay::FittedCopies(*GlobalLog()->ForceMechList->Mechs.front());
        REQUIRE(!fitted.empty());
        REQUIRE(MCCoopOrders::TakeOutPart(MCCoopBayList::Force, 0, fitted.front().Item->MasterID,
                                          static_cast<uint8_t>(fitted.front().Copy->ItemNum)) ==
                std::optional(MCCoopAnswer::Done));
        REQUIRE(MCCampaignMenu::Screen()->get().Classic().has_value());
        ShowPage(MCCampaignScreen::MCTab::MechBay);
        SettleSlid();
        return *current;
    }
}

/// <summary>
/// Port-only (Redux HD; the release 16 review's tests): a co-op host's CLASSIC 'MECH BAY shown on the frame its seat is
/// read back (a change of its own just sent) keeps the force's first 'Mech it picks as it shows. It lost the pick, every
/// spare row then greyed.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's CLASSIC 'MECH BAY keeps its pick when the seat is read back as it shows")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> saves;
    CoopHostOnClassicMechBay(saves, ClassicPickAddress);
    const MCOptionalRef<MCCampaignClassic> classic = MCCampaignMenu::Screen()->get().Classic();
    REQUIRE(classic.has_value());
    CHECK(classic->get().MechBay().PickedMech() == GlobalLog()->ForceMechList->Mechs.front());
}

/// <summary>
/// Port-only (Redux HD; the release 16 review): a co-op host's spare carried on CLASSIC's 'MECH BAY (picked up off its
/// INVENTORY row) while another seat changes (another player's purchase answered) goes back to its row as the page lets
/// go of the carry, and the host's seat is saved again with it. The page dropped the carry, the copy taken off the row
/// lost, and the host's save kept the loss.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op host's spare carried on CLASSIC's 'MECH BAY isn't lost to another player's purchase")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    std::optional<MCTestGame::PinnedSaves> saves;
    MCCoopSession& session = CoopHostOnClassicMechBay(saves, ClassicCarryAddress);
    const std::optional<size_t> own = session.OwnSeatIn;
    REQUIRE(own.has_value());
    const auto settle = [] { SettleSlid(); };
    ShowInventory(MCClassicInventory::MCTab::Components);
    settle();
    const int32_t spares = SparesIn(*GlobalLog()->ComponentInventory);
    REQUIRE(spares > 0);

    // A row's copy picked up, the button held (its release puts it down): the first row shown not greyed
    // (a press on a greyed one takes nothing).
    float rowX = 0.0f;
    float rowY = 0.0f;
    const int32_t rowsShown = MCClassicTokens::InventoryList::Height / MCClassicTokens::InventoryList::RowHeight;

    for (int32_t row = 0; row < rowsShown && SparesIn(*GlobalLog()->ComponentInventory) == spares; row++)
    {
        std::tie(rowX, rowY) =
            OnStage(MCClassicTokens::InventoryList::Left + MCClassicTokens::InventoryList::RowWidth / 2,
                    MCClassicTokens::InventoryList::Top + MCClassicTokens::InventoryList::RowHeight * row +
                        MCClassicTokens::InventoryList::RowHeight / 2);
        PixelMove(rowX, rowY, Frame);
        PixelButton(LeftButton, true, rowX, rowY, Frame);

        if (SparesIn(*GlobalLog()->ComponentInventory) == spares)
        {
            PixelButton(LeftButton, false, rowX, rowY, Frame);
        }
    }

    REQUIRE_EQ(SparesIn(*GlobalLog()->ComponentInventory), spares - 1);

    // Another seat changed meanwhile (the host saves the campaign, the seat read back): the carry let go, its copy back.
    session.SeatChanged(ClassicOtherSeat);
    const uint32_t serial = session.Campaign.Serial;
    Settle();
    CHECK_EQ(SparesIn(*GlobalLog()->ComponentInventory), spares);

    // The host's own seat saved again with it (its image every guest holds).
    CHECK(SettleUntil([&session, serial] { return session.Campaign.Serial != serial; }));
    std::expected<MCCoopCompany, std::string> image = MCCoopCompany::FromImage(session.SeatImages[*own]);
    REQUIRE(image.has_value());
    CHECK_EQ(SparesIn(*image->ComponentInventory), spares);
    PixelButton(LeftButton, false, rowX, rowY, Frame);
}

/// <summary>
/// Port-only (CLASSIC): a list shows what a frame painted, so isn't made again, when every thing painted is drawn the
/// same with the same picture and words and the rest of the list is padding; not when one moved, says another thing or
/// shows another picture, nor when a thing came or went.
/// </summary>
TEST_CASE("menus: CLASSIC makes a drawn list again only when what's painted differs from what shows")
{
    constexpr size_t Padded = 5;
    const std::vector<MCDrawn> painted = {
        {.Kind = MCPainter::PictureKind, .X = 1, .CutWidth = 2, .CutHeight = 3, .Source = "art:logart/lsbdf07"},
        {.Kind = MCPainter::TextKind, .X = 4, .CutWidth = 5, .CutHeight = 6, .Family = "mc-green", .Text = "COMMANDO"}};
    std::vector<MCDrawn> shown = painted;
    MCPainter::PadTo(shown, Padded);
    MCPainter::Style(shown, {});
    CHECK(MCPainter::Shows(shown, painted));

    const auto changed = [&](const std::function<void(std::vector<MCDrawn>&)>& change)
    {
        std::vector<MCDrawn> now = painted;
        change(now);
        return !MCPainter::Shows(shown, now);
    };

    CHECK(changed([](std::vector<MCDrawn>& now) { now.back().Text = "RAVEN"; }));
    CHECK(changed([](std::vector<MCDrawn>& now) { now.front().Source = "art:logart/lsbdf08"; }));
    CHECK(changed([](std::vector<MCDrawn>& now) { ++now.front().X; }));
    CHECK(changed([](std::vector<MCDrawn>& now) { now.push_back(now.back()); }));
    CHECK(changed([](std::vector<MCDrawn>& now) { now.pop_back(); }));
    CHECK(changed([](std::vector<MCDrawn>& now) { now.clear(); }));
    CHECK(changed([](std::vector<MCDrawn>& now) { now.resize(Padded + 1, now.back()); }));

    // Nothing painted over a list of padding alone (the slide, between slides), and an empty list.
    std::vector<MCDrawn> padding;
    MCPainter::PadTo(padding, Padded);
    CHECK(MCPainter::Shows(padding, {}));
    CHECK(MCPainter::Shows({}, {}));
}

/// <summary>
/// Port-only (CLASSIC): PURCHASING and the 'MECH BAY left alone make none of their drawn lists again, frame after frame
/// (2,200 things' styles and padding each frame, a seventh of a millisecond); the mouse over a button of the bar, and a
/// purchase, do.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's PURCHASING and MECH BAY left alone make no drawn list again; a hover and a buy do")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t OwnedUnits = 20;
    constexpr int32_t IdleFrames = 10;
    // The bar's clock moves on while the frames run: those frames are run again.
    constexpr int32_t ClockTries = 20;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    std::optional<MCTestGame::PinnedSaves> saves;
    REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
    const auto settle = []
    {
        for (int32_t frame = 0; frame < LogisticsSettleFrames; frame++)
        {
            MCTestGame::RunFrame(Frame);
        }

        RunFramesFor(MostSlideWaitMs, [] { return !Sliding(); });
    };

    const auto madeBy = [](const std::function<void()>& act)
    {
        const uint64_t before = ClassicPages().ListsMade();
        act();
        return ClassicPages().ListsMade() - before;
    };

    const auto idleMakes = [&madeBy]
    {
        uint64_t made = 0;

        for (int32_t attempt = 0; attempt < ClockTries; ++attempt)
        {
            const std::string clock = MCPort::StrTime();
            MCTestGame::RunFrame(Frame);
            made = madeBy(
                []
                {
                    for (int32_t frame = 0; frame < IdleFrames; ++frame)
                    {
                        MCTestGame::RunFrame(Frame);
                    }
                });

            if (clock == MCPort::StrTime())
            {
                break;
            }
        }

        return made;
    };

    settle();
    NewCampaign();
    settle();
    ResourcePoints = EnoughPoints;
    MCTestGame::StockStore(StockEach);
    MCTestGame::OwnUnits(OwnedUnits);
    ShowPage(MCCampaignScreen::MCTab::MechBay);
    settle();
    CHECK_EQ(idleMakes(), uint64_t{0});
    ShowPage(MCCampaignScreen::MCTab::Purchasing);
    settle();
    CHECK_EQ(idleMakes(), uint64_t{0});

    // The bar's first button lit under the mouse, with its help line.
    CHECK(madeBy(
              []
              {
                  StageMove(MCClassicTokens::Campaign::ButtonLeft + MCClassicTokens::Campaign::ButtonWidth / 2,
                            MCClassicTokens::Campaign::ButtonTop + MCClassicTokens::Campaign::ButtonHeight / 2);
                  MCTestGame::RunFrame(Frame);
              }) > 0);

    // A vehicle bought (release 12's test's tab, drag and accept): its row and the points.
    const int32_t points = ResourcePoints;
    StageClick(202, 335);
    settle();
    DragToInventory();
    settle();
    CHECK(madeBy(
              []
              {
                  StageClick(316, 299, true);
                  MCTestGame::RunFrame(Frame);
              }) > 0);
    CHECK(ResourcePoints < points);
    settle();
    CHECK_EQ(idleMakes(), uint64_t{0});
}
