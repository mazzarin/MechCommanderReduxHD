#include "stdafx.h"
#include "ClassicStage.h"
#include "MCMenusPictures.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "gui/MCGuiPort.h"
#include "gui/MCScreenChange.h"
#include "iface/MCInterfaceTypes.h"
#include "lib/MCFile.h"
#include "linkup/MCSessionManager.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "logistics/MCCampaignClassic.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCChatView.h"
#include "logistics/MCClassicInventory.h"
#include "logistics/MCClassicPainter.h"
#include "logistics/MCClassicParts.h"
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
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurVehicleList.h"
#include "logistics/MCPurchaseClassic.h"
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
#include "linkup/MCFidpPlayer.h"
#include "network/MCMultiPlayer.h"
#include "object/MCMasterComponent.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "platform/MCUtf8Path.h"
#include "platform/MCRenderer.h"
#include "sprite/MCHdArt.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlSystem.h"
#include "ui/MCRmlArt.h"
#include "MCScratchFolder.h"
#include "MCTestArchive.h"
#include "platform/MCFileSystem.h"
#include "sprite/MCShapeFile.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>

#include <nlohmann/json.hpp>

#include <charconv>
#include <fstream>
#include <regex>
#include <set>

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the CLASSIC screens drawn as release 12 (0.7.3) drew them,
// driven through release 12's own test steps (its SessionScreenTests' and FrameHashTests'), at any window.

using namespace MCClassicStage;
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
    /// <summary>The switched match's test's host address.</summary>
    constexpr std::string_view SwitchedMatchAddress = "127.0.0.1:29417";
    constexpr std::string_view ClassicMatchMission = "ARENA";
    constexpr int8_t HostTeam = 1;
    constexpr int8_t GuestTeam = 2;
    constexpr std::string_view RemadePicture = "art/main_menu.png";
    constexpr std::string_view MapPicture = "map:mis0101";
    constexpr std::string_view Picture1998 = "art:logart/lsrupm00";
    /// <summary>An RGBA pixel's bytes.</summary>
    constexpr size_t PixelBytes = 4;
    /// <summary>The window a shot is taken at when --window doesn't say.</summary>
    constexpr int32_t DefaultWidth = 1920;
    constexpr int32_t DefaultHeight = 1080;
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
    /// <summary>SDL's ticks in a second, as the menus' clock reads them.</summary>
    constexpr double NanosecondsPerSecond = 1e9;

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
        MCMenusPictures::SetSmoothFontFromOption();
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
    // A wide page's piece with its page: HD over 1998's would be another metal.
    CHECK(!hd.For(MCRmlArt::WideSource(MCRmlArt::MCWide{.Width = 1, .Height = 1, .Page = std::string(Picture1998)})));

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
/// each settled as it settled them, its shot named as its, at --window, with --hd-pack's HD art; --campaign-pick <id>
/// plays the game folder's fan campaign <id> instead.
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
        {5, "briefing",
         []
         {
             // --campaign-pick <id>: a fan campaign's package in place of 1998's campaign, picked from CAMPAIGNS.
             if (const std::optional<std::string_view> pick = MCTest::Option("campaign-pick"); pick.has_value())
             {
                 MCTestGuest::NewFromCampaigns(*pick, MCSaves::MCCampaign::Original);
                 return;
             }

             NewCampaign();
         }},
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
        {27, "purchase, scroll", [] { StageClick(631, 474 - PaneCut()); }},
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

    /// <summary>
    /// A match hosted at <paramref name="address"/> under CLASSIC, ANN on the other team, its planning shown: her game.
    /// </summary>
    std::unique_ptr<Guest> PlanClassicMatch(std::string_view address)
    {
        MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
        REQUIRE(MCTestGame::StartLogistics());
        MCTestGuest::OpenLan();
        MCTestGuest::HostFromLan(std::string(address), "COMMANDER", "COMMANDER'S GAME", 4);
        Settle();
        REQUIRE(MultiPlayer() != nullptr);
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        const uint32_t sameData = MCMissionDataHash(GamePath(SavePath, ClassicMatchMission, ".mpk"));
        REQUIRE(sameData != 0);
        auto guest = std::make_unique<Guest>("ANN", MCMatchRule::Supported);
        Guest& ann = *guest;
        REQUIRE(ann.Join(*manager.DirectPlay, address));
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
        return guest;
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

    const std::unique_ptr<Guest> guest = PlanClassicMatch(ClassicMatchAddress);
    Guest& ann = *guest;
    MCSessionManager& manager = *MultiPlayer()->SessionManager;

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
/// Port-only (CLASSIC; a player's report, 17 Dec: magenta corners on ALL): no picture of the app's, small or HD, shows
/// 1998's see-through colour; and the room's own two buttons (ALL, CAMPAIGN), made from 1998's, are drawn as the 1998
/// ones beside them: in pixels without the pack's HD art, HD with it, and clear at the same corners.
/// </summary>
TEST_CASE(
    "menus: no picture of the app's shows 1998's see-through colour, and CLASSIC's own buttons are drawn as 1998's")
{
    constexpr int KeyLeast = 248;
    constexpr int KeyMostGreen = 8;
    const std::filesystem::path folder = MCRmlFiles::AppFolder();
    const MCRmlFiles files(folder);
    // The pictures the screens' sheets and documents name, and their HD copies (a build's folder may keep older files).
    static const std::regex picture(R"(art/(\w+\.png))");
    std::set<std::string> sources;

    for (const auto& entry : std::filesystem::recursive_directory_iterator(folder))
    {
        if (entry.path().extension() != ".rcss" && entry.path().extension() != ".rml")
        {
            continue;
        }

        const auto sheet = files.ReadFile(MCFileSystem::ToUtf8(std::filesystem::relative(entry.path(), folder)));

        if (!sheet.has_value())
        {
            FAIL(sheet.error());
        }

        const std::string text(sheet->data(), sheet->size());

        for (std::sregex_iterator at(text.begin(), text.end(), picture), end; at != end; ++at)
        {
            sources.insert(at->str());
        }
    }

    std::string keyed;

    for (const std::string& source : sources)
    {
        for (const std::string& file : {source, MCRmlArt::HdPath(source)})
        {
            if (file != source && !files.Has(file))
            {
                continue;
            }

            const auto loaded = MCRmlArt::Load(file, false, files);

            if (!loaded.has_value())
            {
                FAIL(loaded.error());
            }

            const std::vector<uint8_t>& pixels = loaded->Texture->Pixels;

            for (size_t at = 0; at + PixelBytes <= pixels.size(); at += PixelBytes)
            {
                if (pixels[at] >= KeyLeast && pixels[at + 1] <= KeyMostGreen && pixels[at + 2] >= KeyLeast)
                {
                    keyed += file + " ";
                    break;
                }
            }
        }
    }

    CHECK(sources.contains("art/room_all.png"));
    CHECK_EQ(keyed, std::string());

    for (const std::string_view button :
         {"art/room_all.png", "art/room_all_held.png", "art/room_campaign.png", "art/room_campaign_held.png"})
    {
        const MCTest::Scope scope{std::string(button)};
        // Not HD where the 1998 pictures aren't, for the window's size or with no pack.
        CHECK(!MCRmlArt::MCHd(true, false).For(button));
        CHECK_EQ(MCRmlArt::MCHd(true).For(button), MCHdArt::Active());
        const auto small = MCRmlArt::Load(button, false, files);
        const auto big = MCRmlArt::Load(MCRmlArt::HdPath(button), false, files);
        REQUIRE(small.has_value());
        REQUIRE(big.has_value());
        CHECK(!small->Texture->Smooth);
        CHECK(big->Texture->Smooth);
        // The corners clear in both, or in neither.
        CHECK_EQ(small->Texture->Pixels[3] == 0, big->Texture->Pixels[3] == 0);
        CHECK_EQ(small->Texture->Pixels[3] == 0, button.contains("_all"));
    }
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

namespace
{
    /// <summary>
    /// The longest callsign a campaign gives a MechWarrior: 1998's FIRESTORM, which no fan campaign's pilot files pass
    /// (Darkest Hours', Exodus/Turncoat's and the rest's, 13 Dec).
    /// </summary>
    constexpr std::string_view LongestCallsign = "FIRESTORM";
}

/// <summary>
/// Port-only (the user's, 13 Dec: "Yes check classic screens"): CLASSIC's BRIEFING, PURCHASING (its MechWarriors shown)
/// and the 'MECH BAY, every MechWarrior called by the longest callsign, at each of the players' windows: every word
/// whole in its box, nothing past the window or over words but as 1998 drew it (MCTestGame::ClassicProblems).
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's pages keep the longest callsign whole and clear at the players' windows")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCTab = MCCampaignScreen::MCTab;
    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Classic, saves);
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(!logistics->WarriorList->Warriors.empty());

    for (MCLogWarriorList* list : {logistics->WarriorList.get(), logistics->AssignedWarriorList.get()})
    {
        for (const std::shared_ptr<MCLogWarrior>& warrior : list->Warriors)
        {
            warrior->Callsign = std::string(LongestCallsign);
        }
    }

    for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), window.Width, window.Height));

        for (const MCTab tab : {MCTab::Briefing, MCTab::Purchasing, MCTab::MechBay})
        {
            ShowPage(tab);
            SettleSales();

            if (tab == MCTab::Purchasing)
            {
                ShowInventory(MCClassicInventory::MCTab::Pilots);
                SettleSales();
            }

            const std::string where =
                std::format("{}x{}, page {}: ", window.Width, window.Height, static_cast<int>(tab));
            CHECK_EQ(where + MCTestGame::ClassicProblems(MCRmlFlow::Menus().Menus().Context()), where);
        }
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

namespace
{
    using MCShelf = MCClassicInventory::MCTab;

    /// <summary>The points, stock and 'Mech damage the two looks' script begins with.</summary>
    constexpr int32_t SwitchPoints = 2'000'000;
    constexpr int32_t SwitchStock = 5;
    /// <summary>More than any location's armour: the slider's floor at its left.</summary>
    constexpr uint8_t SwitchArmourCut = 250;
    /// <summary>Where the script drags the armour's slider, and its repair taken back.</summary>
    constexpr int32_t SwitchKnob = (MCMechBay::KnobLeft + MCMechBay::KnobRight) / 2;
    /// <summary>A place on CLASSIC's INVENTORY a part off a 'Mech is let go of over: to the spares.</summary>
    constexpr int32_t SparesX = 100;
    constexpr int32_t SparesY = 200;
    /// <summary>The window the two looks' tests play in.</summary>
    constexpr int32_t SwitchWindowWidth = 1280;
    constexpr int32_t SwitchWindowHeight = 960;

    MCCampaignScreen& SwitchScreen()
    {
        REQUIRE(MCCampaignMenu::Screen().has_value());
        return MCCampaignMenu::Screen()->get();
    }

    /// <summary>The other look by F7, no frame but the switch's own before the next thing done.</summary>
    void SwitchTo(bool classic)
    {
        if (SwitchScreen().Classic().has_value() != classic)
        {
            RealKey(SDL_SCANCODE_F7);
            REQUIRE_EQ(SwitchScreen().Classic().has_value(), classic);
        }
    }

    /// <summary>A page's INVENTORY (and PURCHASING's store) on <paramref name="shelf"/>, in the look shown.</summary>
    void OpenShelf(MCCampaignScreen::MCTab page, MCShelf shelf)
    {
        using MCKind = MCLogisticsTabs::MCKind;
        MCCampaignScreen& screen = SwitchScreen();

        if (screen.Tab() != page)
        {
            screen.ChooseTab(page);
            SettleSales();
        }

        if (screen.Classic().has_value())
        {
            constexpr int32_t TabX = 202;
            constexpr std::array<std::pair<MCShelf, int32_t>, 4> TabYs = {
                {{MCShelf::Mechs, 125}, {MCShelf::Pilots, 180}, {MCShelf::Components, 265}, {MCShelf::Vehicles, 335}}};
            StageClick(TabX, std::ranges::find(TabYs, shelf, &std::pair<MCShelf, int32_t>::first)->second);
        }
        else
        {
            screen.Logistics().ChooseKind(shelf == MCShelf::Mechs        ? MCKind::Mechs
                                          : shelf == MCShelf::Pilots     ? MCKind::MechWarriors
                                          : shelf == MCShelf::Components ? MCKind::Components
                                                                         : MCKind::Vehicles);
            MCTestGame::RunFrame(Frame);
        }
    }

    /// <summary>The store's first row bought, or the INVENTORY's first sold, by the look shown, as its player does.</summary>
    void DealOne(MCShelf shelf, bool sale)
    {
        OpenShelf(MCCampaignScreen::MCTab::Purchasing, shelf);

        if (SwitchScreen().Classic().has_value())
        {
            if (sale)
            {
                StageDrag(FirstRowX, FirstRowY, StoreDropX, StoreDropY, LogisticsDragFrames);
            }
            else
            {
                DragToInventory();
            }

            StageClick(AcceptX, AcceptY, true);
            return;
        }

        using MCPlace = MCLogisticsTabs::MCPlace;
        MCLogisticsTabs& tabs = SwitchScreen().Logistics();
        const bool unit = shelf == MCShelf::Mechs || shelf == MCShelf::Vehicles;
        tabs.Pick(!sale ? MCPlace::Store : unit ? MCPlace::Stored : MCPlace::Stock, 0);

        if (sale)
        {
            tabs.Sell();
        }
        else
        {
            tabs.PressDeal();
        }

        REQUIRE(tabs.DealOpen());
        tabs.DealConfirm();
    }

    /// <summary>The 'MECH BAY, the force's first 'Mech the one worked on.</summary>
    MCLogMech& WorkOnFirst(MCShelf shelf)
    {
        OpenShelf(MCCampaignScreen::MCTab::MechBay, shelf);
        const std::shared_ptr<MCLogMech> first = GlobalLog()->ForceMechList->Mechs.front();

        if (const MCOptionalRef<MCCampaignClassic> classic = SwitchScreen().Classic(); !classic.has_value())
        {
            SwitchScreen().Logistics().Pick(MCLogisticsTabs::MCPlace::Force, 0);
            MCTestGame::RunFrame(Frame);
        }
        else if (classic->get().MechBay().PickedMech() != first)
        {
            StageClick(ForceFirstRowX, ForceFirstRowY);
        }

        return *first;
    }

    void SlideArmour(int32_t knob)
    {
        const MCLogMech& mech = WorkOnFirst(MCShelf::Components);

        if (!SwitchScreen().Classic().has_value())
        {
            SwitchScreen().Logistics().MoveSlider(MCMechBay::MCKnob::Armor, knob);
            return;
        }

        constexpr auto Row = MCClassicTokens::MechBay::KnobRows.front();
        constexpr int32_t Middle = (Row.first + Row.second) / 2;
        const auto [x, y] = OnFirstRow(MCMechBay::KnobAt(mech, MCMechBay::MCKnob::Armor), Middle);
        StageDrag(x, y, MCClassicTokens::MechBay::UnitsLeft + knob, y, LogisticsDragFrames);
    }

    void RepairFirst()
    {
        static_cast<void>(WorkOnFirst(MCShelf::Components));

        if (!SwitchScreen().Classic().has_value())
        {
            SwitchScreen().Logistics().RepairAll();
            return;
        }

        constexpr auto Rows = MCClassicTokens::MechBay::RepairRows;
        constexpr int32_t ButtonX = MCClassicTokens::MechBay::ButtonsRight - 20;
        const auto [x, y] = OnFirstRow(ButtonX, (Rows.first + Rows.second) / 2);
        StageClick(x, y);
    }

    /// <summary>The line of CLASSIC's weapon list <paramref name="line"/>, on the first row, dragged to the spares.</summary>
    void DragWeaponLine(int32_t line)
    {
        constexpr int32_t ListX = MCClassicTokens::UnitRow::RowListLeft + 20;
        const int32_t lineHeight = GreenFont->Height() + MCClassicTokens::UnitRow::ListLineGap;
        const auto [x, y] =
            OnFirstRow(ListX, MCClassicTokens::UnitRow::RowListTop + line * lineHeight + lineHeight / 2);
        StageDrag(x, y, SparesX, SparesY, LogisticsDragFrames);
    }

    /// <summary>The master component named <paramref name="name"/>.</summary>
    uint8_t ComponentNamed(std::string_view name)
    {
        const auto found = std::ranges::find(MasterComponentList, name, &MCMasterComponent::Name);
        REQUIRE(found != MasterComponentList.end());
        return static_cast<uint8_t>(found - MasterComponentList.begin());
    }

    /// <summary>The weapon on the first line of CLASSIC's list of the first 'Mech, off to the spares.</summary>
    void TakeWeaponOff()
    {
        const MCLogMech& mech = WorkOnFirst(MCShelf::Components);
        // The first line that isn't a heading.
        const MCClassicParts::MCWeaponLists lists = MCClassicParts::WeaponLists(mech);
        int32_t line = 0;

        while (line < lists.Lines && !MCClassicParts::CopyAtLine(mech, lists, line).has_value())
        {
            ++line;
        }

        const std::optional<MCClassicParts::MCListedCopy> copy = MCClassicParts::CopyAtLine(mech, lists, line);
        REQUIRE(copy.has_value());

        if (SwitchScreen().Classic().has_value())
        {
            DragWeaponLine(line);
            return;
        }

        const std::vector<MCMechBay::MCFittedCopy> fitted = MCMechBay::FittedCopies(mech);
        const auto at =
            std::ranges::find_if(fitted, [&copy](const MCMechBay::MCFittedCopy& held)
                                 { return held.Item == copy->Item && held.Copy->ItemNum == copy->ItemNum; });
        REQUIRE(at != fitted.end());
        SwitchScreen().Logistics().Send(MCLogisticsTabs::MCPlace::Fitted, static_cast<size_t>(at - fitted.begin()));
    }

    /// <summary>The INVENTORY's first spare part, the weapon taken off, put back on.</summary>
    void PutWeaponOn()
    {
        static_cast<void>(WorkOnFirst(MCShelf::Components));

        if (SwitchScreen().Classic().has_value())
        {
            StageDrag(FirstRowX, FirstRowY, ForceFirstRowX, ForceFirstRowY, LogisticsDragFrames);
            return;
        }

        SwitchScreen().Logistics().Send(MCLogisticsTabs::MCPlace::Stock, 0);
    }

    /// <summary>The INVENTORY's first 'Mech into the force, or the force's first (just joined) back out.</summary>
    void MoveMech(bool in)
    {
        OpenShelf(MCCampaignScreen::MCTab::MechBay, MCShelf::Mechs);

        if (!in)
        {
            static_cast<void>(WorkOnFirst(MCShelf::Mechs));
        }

        if (!SwitchScreen().Classic().has_value())
        {
            SwitchScreen().Logistics().Send(in ? MCLogisticsTabs::MCPlace::Stored : MCLogisticsTabs::MCPlace::Force, 0);
            return;
        }

        constexpr int32_t MechX = 260;
        constexpr int32_t InventoryY = 200;

        if (in)
        {
            StageDrag(FirstRowX, FirstRowY, ForceFirstRowX, AbovePaneCut(ForceFirstRowX), LogisticsDragFrames);
        }
        else
        {
            StageDrag(MechX, ForceFirstRowY, FirstRowX, InventoryY, LogisticsDragFrames);
        }
    }

    /// <summary>What the two looks' script does, each step on what an earlier one left.</summary>
    struct MCSwitchStep
    {
        std::string_view Name;
        std::function<void()> Act;
    };

    std::vector<MCSwitchStep> SwitchScript()
    {
        return {
            {"a 'Mech bought", [] { DealOne(MCShelf::Mechs, false); }},
            {"another 'Mech bought", [] { DealOne(MCShelf::Mechs, false); }},
            {"one sold", [] { DealOne(MCShelf::Mechs, true); }},
            {"a vehicle bought", [] { DealOne(MCShelf::Vehicles, false); }},
            {"the vehicle sold", [] { DealOne(MCShelf::Vehicles, true); }},
            {"a part bought", [] { DealOne(MCShelf::Components, false); }},
            {"the part sold", [] { DealOne(MCShelf::Components, true); }},
            {"a MechWarrior hired", [] { DealOne(MCShelf::Pilots, false); }},
            {"the MechWarrior dismissed", [] { DealOne(MCShelf::Pilots, true); }},
            {"the armour's slider moved", [] { SlideArmour(SwitchKnob); }},
            {"the repair taken back", [] { SlideArmour(MCMechBay::KnobLeft); }},
            {"REPAIR ALL", [] { RepairFirst(); }},
            {"a weapon off", [] { TakeWeaponOff(); }},
            {"the weapon on again", [] { PutWeaponOn(); }},
            {"the 'Mech into the force", [] { MoveMech(true); }},
            {"the 'Mech out of it", [] { MoveMech(false); }},
            {"the 'Mech sold", [] { DealOne(MCShelf::Mechs, true); }},
        };
    }

    /// <summary>Which look does step <c>step</c>.</summary>
    using MCLookOf = std::function<bool(size_t step)>;

    /// <summary>The script from the company <paramref name="image"/> holds: the books after each step.</summary>
    std::vector<std::string> RunSwitchScript(std::span<const uint8_t> image, const MCLookOf& classicAt)
    {
        std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(image);
        REQUIRE(company.has_value());
        company->SwapWith(*GlobalLog());
        SettleSales();
        std::vector<std::string> books;
        const std::vector<MCSwitchStep> script = SwitchScript();

        for (size_t step = 0; step < script.size(); ++step)
        {
            const bool classic = classicAt(step);
            const MCTest::Scope scope(std::format("{}, {}", script[step].Name, classic ? "CLASSIC" : "MODERN"));
            SwitchTo(classic);
            script[step].Act();
            // A frame for the change, then the next look has it at once.
            MCTestGame::RunFrame(Frame);
            CHECK(MCTestGuest::DialogText().empty());
            books.push_back(MCTestGame::BooksOf(*GlobalLog()));
        }

        return books;
    }
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE): what one look changes the other works on at once. A 'Mech, a vehicle, a
/// part and a MechWarrior bought and sold, a slider moved and taken back, REPAIR ALL, a weapon swapped, a 'Mech in and out
/// of the force: all in MODERN, all in CLASSIC, and each step in the other look than the last, both ways, give the same
/// points, force, spares and store after every step.
/// </summary>
TEST_CASE_ISOLATED("game: buys, sales, repairs and refits come out the same whichever look does each")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Modern, saves);
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), SwitchWindowWidth, SwitchWindowHeight));
    MCLogistics& logistics = *GlobalLog();
    ResourcePoints = SwitchPoints;
    MCTestGame::StockStore(SwitchStock);
    // The company's spares none, so what is bought is the first; a MechWarrior for hire; the first 'Mech's armour worn.
    logistics.MechList->Clear();
    logistics.VehicleList->Vehicles.clear();
    logistics.WarriorList->Warriors.clear();

    for (const std::shared_ptr<MCLogInventoryItem>& spare : logistics.ComponentInventory->Items)
    {
        spare->Count = 0;
    }

    const auto hire =
        std::ranges::find(logistics.PurPilotList->Pilots, MCPurPilotData::OffShop, &MCPurPilotData::Status);
    REQUIRE(hire != logistics.PurPilotList->Pilots.end());
    (*hire)->Status = MCPurPilotData::ForHire;

    for (MCLogMech::ArmorPoints& points : logistics.ForceMechList->Mechs.front()->Armor)
    {
        points.CurArmor = static_cast<uint8_t>(points.CurArmor - std::min(points.CurArmor, SwitchArmourCut));
    }

    logistics.ForceMechList->Mechs.front()->TakeArrivalState();
    logistics.NumberHoldings();
    logistics.ReIndexInventory();
    std::vector<uint8_t> image;
    {
        MCCoopCompany company;
        company.SwapWith(logistics);
        const std::expected<std::vector<uint8_t>, std::string> made = company.Image();
        company.SwapWith(logistics);
        REQUIRE(made.has_value());
        image = *made;
    }

    const std::vector<std::string> modern = RunSwitchScript(image, [](size_t) { return false; });
    const std::vector<MCSwitchStep> script = SwitchScript();

    // Each step does something: no look's miss passes as both having done nothing.
    for (size_t step = 1; step < modern.size(); ++step)
    {
        const MCTest::Scope scope{std::string(script[step].Name)};
        CHECK(modern[step] != modern[step - 1]);
    }

    const std::pair<std::string_view, MCLookOf> ways[] = {
        {"all in CLASSIC", [](size_t) { return true; }},
        {"MODERN first, then each in the other", [](size_t step) { return step % 2 == 1; }},
        {"CLASSIC first, then each in the other", [](size_t step) { return step % 2 == 0; }}};

    for (const auto& [name, way] : ways)
    {
        const MCTest::Scope scope{std::string(name)};
        const std::vector<std::string> books = RunSwitchScript(image, way);

        for (size_t step = 0; step < books.size(); ++step)
        {
            const MCTest::Scope at{std::string(script[step].Name)};
            CHECK_EQ(books[step], modern[step]);
        }
    }

    // The very 'Mech picked in one look sold in the other: gone from the first, nothing left picked to sell again.
    for (const bool first : {false, true})
    {
        const MCTest::Scope scope(first ? "picked in CLASSIC" : "picked in MODERN");
        SwitchTo(first);
        DealOne(MCShelf::Mechs, false);
        MCTestGame::RunFrame(Frame);
        REQUIRE_EQ(logistics.MechList->Mechs.size(), size_t{1});

        if (first)
        {
            StageClick(FirstRowX, FirstRowY);
        }
        else
        {
            SwitchScreen().Logistics().Pick(MCLogisticsTabs::MCPlace::Stored, 0);
            MCTestGame::RunFrame(Frame);
            REQUIRE(SwitchScreen().Logistics().InvShown());
        }

        SwitchTo(!first);
        DealOne(MCShelf::Mechs, true);
        MCTestGame::RunFrame(Frame);
        REQUIRE(logistics.MechList->Mechs.empty());
        const int32_t points = ResourcePoints;
        SwitchTo(false);
        MCTestGame::RunFrame(Frame);
        CHECK(!SwitchScreen().Logistics().InvShown());
        SwitchScreen().Logistics().Sell();
        CHECK(!SwitchScreen().Logistics().DealOpen());
        SwitchTo(true);
        StageDrag(FirstRowX, FirstRowY, StoreDropX, StoreDropY, LogisticsDragFrames);
        StageClick(AcceptX, AcceptY, true);
        SettleSales();
        CHECK_EQ(ResourcePoints, points);
    }
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE; the review of 12 Dec): the 'Mech worked on sent back to the spares in
/// MODERN, then F7: CLASSIC's 'MECH BAY works on one that is in the force, as when it left the one picked there, and a
/// MechWarrior put aboard goes to none but the one picked, every other keeping its own.
/// </summary>
TEST_CASE_ISOLATED("game: a 'Mech sent to the spares in MODERN isn't the one CLASSIC's 'MECH BAY puts a MechWarrior in")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Modern, saves);
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), SwitchWindowWidth, SwitchWindowHeight));
    const MCLogistics& logistics = *GlobalLog();
    using MCPlace = MCLogisticsTabs::MCPlace;

    // Once picked in MODERN alone, once in CLASSIC first, which keeps its own pick over the switch.
    for (const bool inClassicFirst : {false, true})
    {
        const MCTest::Scope scope(inClassicFirst ? "picked in CLASSIC first" : "picked in MODERN");
        SwitchTo(inClassicFirst);
        const std::shared_ptr<MCLogPart> sent = logistics.ForceMechList->Mechs.front();
        static_cast<void>(WorkOnFirst(MCShelf::Mechs));
        SettleSales();
        SwitchTo(false);
        SwitchScreen().Logistics().Send(MCPlace::Force, 0);
        SettleSales();
        REQUIRE(!std::ranges::contains(logistics.ForceMechList->Mechs, sent));
        REQUIRE(!logistics.ForceMechList->Mechs.empty());
        std::vector<std::shared_ptr<MCLogWarrior>> aboard;

        for (const std::shared_ptr<MCLogMech>& mech : logistics.ForceMechList->Mechs)
        {
            aboard.push_back(MCClassicParts::PilotOf(*mech));
            REQUIRE(aboard.back() != nullptr);
        }

        const size_t spares = logistics.WarriorList->Warriors.size();
        REQUIRE(spares > 0);
        SwitchTo(true);
        SettleSales();
        const std::shared_ptr<MCLogPart> picked = ClassicPages().MechBay().PickedUnit();
        CHECK(std::ranges::contains(logistics.ForceMechList->Mechs, picked));
        OpenShelf(MCCampaignScreen::MCTab::MechBay, MCShelf::Pilots);
        const auto [x, y] = OnStage(FirstRowX, FirstRowY);
        PixelMove(x, y, Frame);
        PixelButton(SDL_BUTTON_RIGHT, true, x, y, Frame);
        PixelButton(SDL_BUTTON_RIGHT, false, x, y, Frame);
        SettleSales();
        REQUIRE_EQ(logistics.ForceMechList->Mechs.size(), aboard.size());

        for (size_t at = 0; at < aboard.size(); ++at)
        {
            CHECK(MCClassicParts::PilotOf(*logistics.ForceMechList->Mechs[at]) == aboard[at]);
        }

        CHECK_EQ(logistics.WarriorList->Warriors.size(), spares);
    }
}

/// <summary>
/// OB-291 (fixed): a line of CLASSIC's weapon list takes off the copy it shows. A 'Mech's two Lasers, the second hit, and
/// an SR Missile Pack in one range's list (the pack's damage the lowest: the sort lists it first, then the hit Laser):
/// the hit Laser's line dragged to the spares throws it away, the whole one still fitted and no spare added (red before:
/// the whole one went to the spares, the hit one left in the 'Mech).
/// </summary>
TEST_CASE_ISOLATED(
    "game: a line of CLASSIC's weapon list takes off the copy it shows, a hit Laser behind a missile pack")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint8_t LaserHits = 2;
    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Classic, saves);
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), SwitchWindowWidth, SwitchWindowHeight));
    MCLogistics& logistics = *GlobalLog();
    const uint8_t laser = ComponentNamed("Laser");
    const uint8_t missiles = ComponentNamed("SR Missile Pack");

    for (const std::shared_ptr<MCLogInventoryItem>& spare : logistics.ComponentInventory->Items)
    {
        spare->Count = 0;
    }

    // The first 'Mech: its parts off, two Lasers on and the missile pack, numbered as a mission's end numbers them (a
    // copy fitted since has none), the second Laser hit.
    MCLogMech& mech = *logistics.ForceMechList->Mechs.front();
    MCTestGame::StripFitted(mech);

    for (const uint8_t part : {laser, laser, missiles})
    {
        REQUIRE(MCMechBay::Fit(mech, part));
    }

    MCMissionLogisticsBridge::NumberMechItems(mech);
    const std::shared_ptr<MCLogInventoryItem> lasers =
        mech.Inventory->GetItemInfo(mech.Inventory->GetIndexFromMasterID(laser));
    REQUIRE(lasers != nullptr);
    REQUIRE_EQ(lasers->Stats.size(), 2u);
    REQUIRE(lasers->Stats[0]->ItemNum != lasers->Stats[1]->ItemNum);
    lasers->Stats[1]->Hits = LaserHits;

    // The three in one range's list (each empty one above it a heading's line): the missile pack, then the hit Laser.
    const MCClassicParts::MCWeaponLists lists = MCClassicParts::WeaponLists(mech);
    const std::array<const std::vector<int32_t>*, 3> ranges = {&lists.Short, &lists.Medium, &lists.Long};
    const auto inRange = std::ranges::find_if(ranges, [](const std::vector<int32_t>* list) { return !list->empty(); });
    REQUIRE(inRange != ranges.end());
    REQUIRE_EQ((*inRange)->size(), 3u);
    CHECK_EQ(mech.Inventory->GetMasterIDFromIndex((*inRange)->front()), missiles);
    CHECK_EQ(lists.Hits, (std::vector<int32_t>{0, LaserHits, 0}));
    const int32_t hitLine = static_cast<int32_t>(inRange - ranges.begin()) + 2;
    const std::optional<MCClassicParts::MCListedCopy> shown = MCClassicParts::CopyAtLine(mech, lists, hitLine);
    REQUIRE(shown.has_value());
    CHECK_EQ(shown->ItemNum, lasers->Stats[1]->ItemNum);

    static_cast<void>(WorkOnFirst(MCShelf::Components));
    DragWeaponLine(hitLine);
    SettleSales();
    REQUIRE_EQ(lasers->Stats.size(), 1u);
    CHECK_EQ(lasers->Stats.front()->Hits, 0);
    const std::shared_ptr<MCLogInventoryItem> spare =
        logistics.ComponentInventory->GetItemInfo(logistics.ComponentInventory->GetIndexFromMasterID(laser));
    CHECK((spare == nullptr || spare->Count == 0));
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE): a match's planning switched as it goes: a line half typed and one that
/// comes as it switches, the players' ready lights, a buy in one look sold in the other; then ANN gone in a switch's own
/// frame.
/// </summary>
TEST_CASE_ISOLATED("game: a match's planning keeps its chat, ready lights and buys across F7, a player leaving with it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    std::unique_ptr<Guest> ann = PlanClassicMatch(SwitchedMatchAddress);
    const uint32_t annId = ann->Id();
    const uint32_t host = MultiPlayer()->SessionManager->MyPlayerID;
    MCCampaignScreen& screen = SwitchScreen();

    // A line half typed goes on in the other look; ANN's comes in the switch's own frame.
    constexpr int32_t SayX = 60;
    constexpr int32_t SayY = 310;
    StageClick(SayX, SayY);
    Settle();
    MCTestGuest::RealType("On my ");
    ann->SendChat(host, "Hold the ridge", std::nullopt);
    SwitchTo(false);
    MCTestGuest::RealType("way");
    REQUIRE(SettleUntil([] { return ChatEndsWith("Hold the ridge"); }));
    SwitchTo(true);
    Settle();
    RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(SettleUntil([] { return ChatEndsWith("On my way"); }));
    CHECK_EQ(screen.Tab(), MCCampaignScreen::MCTab::Briefing);

    // A line longer than CLASSIC's box holds goes over to it and back, and is sent, whole.
    SwitchTo(false);
    constexpr int32_t Repeats = 30;
    constexpr std::string_view Again = "hold ";
    constexpr std::string_view Ending = "WAIT FOR ME";
    std::string longLine;

    for (int32_t at = 0; at < Repeats; ++at)
    {
        longLine += Again;
    }

    longLine += Ending;
    MCTestGuest::RealType(longLine);
    Settle();
    SwitchTo(true);
    Settle();
    SwitchTo(false);
    Settle();
    SwitchTo(true);
    Settle();
    RealKey(SDL_SCANCODE_RETURN);
    CHECK(SettleUntil([Ending] { return ChatEndsWith(Ending); }));

    // A part bought in each look, sold in the other at a match's full price.
    ResourcePoints = SwitchPoints;

    for (const bool first : {true, false})
    {
        const MCTest::Scope scope(first ? "bought in CLASSIC" : "bought in MODERN");
        const int32_t points = ResourcePoints;
        SwitchTo(first);
        DealOne(MCShelf::Components, false);
        MCTestGame::RunFrame(Frame);
        CHECK(ResourcePoints < points);
        SwitchTo(!first);
        DealOne(MCShelf::Components, true);
        MCTestGame::RunFrame(Frame);
        CHECK_EQ(ResourcePoints, points);
    }

    // ANN ready as it switches: her light in both looks.
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    SettleSales();
    const auto annReady = [annId]
    {
        const std::vector<MCCampaignMenu::MCMatchPlayer> players = MCCampaignMenu::MatchPlayers();
        const auto found = std::ranges::find(players, annId, &MCCampaignMenu::MCMatchPlayer::Id);
        return found != players.end() && found->Ready;
    };

    CHECK(!annReady());
    const std::shared_ptr<MCFidpPlayer> player = MultiPlayer()->SessionManager->GetPlayer(annId);
    REQUIRE(player != nullptr);
    MCMPPlayerCheckInMessage checkIn{};
    checkIn.Header = PlainHeader(MCMPMessageType::ReadyForBattle);
    checkIn.CheckInId = static_cast<int8_t>(player->PlayerNumber);
    ann->SendTo(host, checkIn);
    SwitchTo(true);
    REQUIRE(SettleUntil(annReady));

    for (const bool classic : {false, true})
    {
        SwitchTo(classic);
        Settle();
        CHECK(annReady());
        CHECK(screen.Error().empty());
    }

    // ANN leaves in the switch's own frame: either look shows the match as it is without her.
    MCMenusStyle::Press();
    ann.reset();
    REQUIRE(SettleUntil([] { return ChatEndsWith("ANN has left the game."); }));
    CHECK(!MCMenusStyle::Classic());
    Settle();
    CHECK(MCCampaignMenu::MatchPlayers().size() <= 1);

    if (MCCampaignMenu::Shown() && MCTestGuest::DialogText().empty())
    {
        SwitchTo(true);
        Settle();
        CHECK(screen.Error().empty());
    }
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE; you, 12 Dec): the switch on CLASSIC's bar, left of RP: under the mouse the
/// red help line says what it does, whole, and clears when the mouse leaves or the menus switch; a click switches. With
/// --classic-shots &lt;folder&gt;, each page shot with the line.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's bar's switch says what it does on the help line, and a click shows MODERN")
{
    using MCTab = MCCampaignScreen::MCTab;

    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Classic, saves);
    SetWindowAndArt();
    // The switch's middle in the window, at the bar's right end on a wide stage.
    const auto onSwitch = []
    {
        constexpr auto Switch = MCClassicTokens::StyleSwitch::Zone;
        constexpr double Middle = 0.5;
        const auto [width, height] = WindowPixels();
        const int32_t stageWidth = MCRmlClassic::ScreenWidth + StageExtra();
        const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(width, height, stageWidth);
        const double x = (Switch.Left + Switch.Right) * Middle + StageExtra();
        const double y = (Switch.Top + Switch.Bottom) * Middle;
        return std::pair{static_cast<float>(view.X + x * view.Width / stageWidth),
                         static_cast<float>(view.Y + y * view.Height / MCRmlClassic::ScreenHeight)};
    };

    const auto away = [] { PixelMove(0.0f, static_cast<float>(MCRmlClassic::ScreenHeight) / 2, Frame); };
    CHECK(MedWhiteFont->Width(std::string(MCClassicTokens::StyleSwitch::Help)) <=
          MCClassicTokens::Campaign::TickerWidth);

    for (const auto& [width, height] : {std::pair{1280, 960}, std::pair{1920, 1080}, std::pair{3440, 1440}})
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), width, height));
        SettleSales();

        for (const auto& [tab, name] :
             {std::pair{MCTab::Briefing, "briefing"}, std::pair{MCTab::Purchasing, "purchasing"},
              std::pair{MCTab::MechBay, "mech bay"}})
        {
            const MCTest::Scope scope(std::format("{}, {}x{}", name, width, height));
            ShowPage(tab);
            SettleSales();
            away();
            const auto [x, y] = onSwitch();
            PixelMove(x, y, Frame);
            SettleSales();
            CHECK_EQ(ClassicPages().HelpLine(), std::string(MCClassicTokens::StyleSwitch::Help));
            Shoot(std::format("switch {} {}x{}", name, width, height));
            away();
            SettleSales();
            CHECK(ClassicPages().HelpLine() != MCClassicTokens::StyleSwitch::Help);
            PixelMove(x, y, Frame);
            PixelButton(LeftButton, true, x, y, Frame);
            PixelButton(LeftButton, false, x, y, Frame);
            SettleSales();
            REQUIRE(!SwitchScreen().Classic().has_value());
            RealKey(SDL_SCANCODE_F7);
            CHECK(ClassicPages().HelpLine().empty());
        }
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
    /// force's first 'Mech to the spares and another seat changed (another player's purchase done), then the 'MECH BAY
    /// shown: the page picks the force's first 'Mech as it shows. Hands the session. The host's at <paramref
    /// name="address"/>, each test's its own: the suite runs them at once.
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
        current->get().SeatChanged(ClassicOtherSeat);
        ShowPage(MCCampaignScreen::MCTab::MechBay);
        SettleSlid();
        return *current;
    }
}

/// <summary>
/// Port-only (Redux HD; the release 16 review's tests): a co-op host's CLASSIC 'MECH BAY shown on the frame another
/// player's order is done keeps the force's first 'Mech it picks as it shows. It lost the pick, every spare row then
/// greyed.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op host's CLASSIC 'MECH BAY keeps its pick when another player's order is done as it shows")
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
/// INVENTORY row) while another seat changes (another player's purchase answered) stays carried, the save made meanwhile
/// holding it on its row; put down there, it's back. The page dropped the carry, the copy taken off the row lost, and the
/// host's save kept the loss; then it let go of the carry, and the save made meanwhile was one short.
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

    // Another seat changed meanwhile (the host saves the campaign): still carried, saved on its row.
    session.SeatChanged(ClassicOtherSeat);
    Settle();
    CHECK(MCCampaignMenu::Screen()->get().Classic()->get().MechBay().Holds());
    CHECK_EQ(SparesIn(*GlobalLog()->ComponentInventory), spares - 1);
    const std::vector<uint8_t> carried = session.SeatImages[*own];

    // Put down where it was picked up: back.
    PixelButton(LeftButton, false, rowX, rowY, Frame);
    Settle();
    CHECK_EQ(SparesIn(*GlobalLog()->ComponentInventory), spares);
    std::expected<MCCoopCompany, std::string> image = MCCoopCompany::FromImage(carried);
    REQUIRE(image.has_value());
    CHECK_EQ(SparesIn(*image->ComponentInventory), spares);
    Settle();

    // A list scrolled by a finger as another seat is read (a guest's host's, changed) goes on with it.
    constexpr int32_t MoreThanShown = 20;
    MCTestGame::OwnUnits(MoreThanShown);
    ShowInventory(MCClassicInventory::MCTab::Mechs);
    settle();
    const MCTouchScreen touchScreen;
    const MCScrollClock clock;
    constexpr float Step = 40.0f;
    MCCampaignClassic& pages = MCCampaignMenu::Screen()->get().Classic()->get();
    const std::optional<MCRmlScreen::MCDrawnList> list = pages.ListAt({static_cast<int>(rowX), static_cast<int>(rowY)});
    REQUIRE(list.has_value());
    PixelFinger(SDL_EVENT_FINGER_DOWN, rowX, rowY, Frame);
    PixelFinger(SDL_EVENT_FINGER_MOTION, rowX, rowY - Step, Frame);
    const int32_t before = pages.ListOffset(list->Which);
    CHECK(before > list->Offset);
    REQUIRE(MCCoopCompany::FromImage(carried).has_value());
    Settle();
    PixelFinger(SDL_EVENT_FINGER_MOTION, rowX, rowY - Step - Step, Frame);
    CHECK(pages.ListOffset(list->Which) > before);
    PixelFinger(SDL_EVENT_FINGER_UP, rowX, rowY - Step - Step, Frame);
    CHECK(!pages.Holds());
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
/// Port-only (CLASSIC): a box clips only what it must. A picture past it (drawn cut, or cut by a pane's view) is clipped;
/// one within it isn't where the menus draw edges where they lie (the GPU's), and is where they draw them on whole pixels
/// (the software renderer's far edge at half a pixel takes a pixel a clip leaves out); a fill never is. Padding, and the
/// picture and words a thing doesn't draw, are hidden by one short style, alike in every row.
/// </summary>
TEST_CASE("menus: CLASSIC's boxes clip a picture past them, not one within them")
{
    constexpr int Left = 10;
    constexpr int Top = 20;
    constexpr int Size = 16;
    constexpr int Half = Size / 2;
    constexpr uint8_t Colour = 1;
    constexpr std::string_view Source = "art:logart/lsbdf07";
    constexpr size_t Within = 0;
    constexpr size_t DrawnCut = 1;
    constexpr size_t ViewCut = 2;
    constexpr size_t Filled = 3;
    constexpr size_t Things = 4;

    const auto paint = [&](MCPainter::MCEdges edges)
    {
        std::vector<MCDrawn> drawn;
        MCPainter painter(drawn, 0, 0, edges);
        painter.Picture(Left, Top, Size, Size, Source);
        painter.Picture(Left, Top, Size, Size, Source, Half, Size);
        painter.Clipped(Left + Half, Top, Size, Size).Picture(Left, Top, Size, Size, Source);
        painter.Fill(Left, Top, Size, Size, Colour);
        REQUIRE_EQ(drawn.size(), Things);
        return drawn;
    };

    const std::vector<MCDrawn> exact = paint(MCPainter::MCEdges::Exact);
    CHECK(!exact[Within].Clips);
    CHECK(exact[DrawnCut].Clips);
    CHECK(exact[ViewCut].Clips);
    CHECK(!exact[Filled].Clips);

    const std::vector<MCDrawn> whole = paint(MCPainter::MCEdges::WholePixels);
    CHECK(whole[Within].Clips);
    CHECK(whole[DrawnCut].Clips);
    CHECK(whole[ViewCut].Clips);
    CHECK(!whole[Filled].Clips);

    std::vector<MCDrawn> shown = exact;
    MCPainter::PadTo(shown, Things + 1);
    MCPainter::Style(shown, {});
    CHECK(shown[Within].BoxStyle.ends_with("overflow:visible;clip:auto"));
    CHECK(shown[DrawnCut].BoxStyle.ends_with("overflow:hidden;clip:always"));
    CHECK_EQ(shown[Filled].PictureStyle, "display:none");
    CHECK_EQ(shown[Things].BoxStyle, "display:none");
    CHECK_EQ(shown[Things].PictureStyle, shown[Filled].PictureStyle);
    CHECK_EQ(shown[Things].TextStyle, shown[Filled].TextStyle);

    // Words, measured by the install's font as the menus draw it: within their box (its foot their line's), cut short
    // of their end, and over two lines.
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const std::string savedFontPath = FontPath;
    FontPath = "data\\fonts\\";
    const auto font = MCGuiFont::Create("white.fnt");
    FontPath = savedFontPath;
    REQUIRE(font.has_value());
    constexpr std::string_view Words = "COMMANDO";
    const int wide = (*font)->Width(Words);
    REQUIRE(wide > 1);
    constexpr size_t Fits = 0;
    constexpr size_t CutShort = 1;
    constexpr size_t TwoLines = 2;
    constexpr size_t Lines = 3;

    const auto write = [&](MCPainter::MCEdges edges)
    {
        std::vector<MCDrawn> drawn;
        MCPainter painter(drawn, 0, 0, edges);
        painter.Text(Left, Top, **font, Words, wide + 1);
        painter.Text(Left, Top, **font, Words, wide - 1);
        painter.Text(Left, Top, **font, "COMMANDO\nCOMMANDO");
        REQUIRE_EQ(drawn.size(), Lines);
        return drawn;
    };

    const std::vector<MCDrawn> exactWords = write(MCPainter::MCEdges::Exact);
    CHECK(!exactWords[Fits].Clips);
    CHECK(exactWords[CutShort].Clips);
    CHECK(exactWords[TwoLines].Clips);
    CHECK(write(MCPainter::MCEdges::WholePixels)[Fits].Clips);

    // Their style gives them their box's width from their left, so RmlUi doesn't measure them first.
    std::vector<MCDrawn> written = exactWords;
    MCPainter::Style(written, {});
    CHECK(written[Fits].TextStyle.contains(std::format(";width:{}px;", wide + 1)));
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

    // Where the slide's picture over is drawn.
    const auto slidTo = []
    {
        const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();
        REQUIRE(screen.has_value());
        REQUIRE(screen->get().Document().has_value());
        Rml::Element* over = screen->get().Document()->get().GetElementById("slide-over");
        REQUIRE(over != nullptr);
        const Rml::Property* moved = over->GetLocalProperty(Rml::PropertyId::Transform);
        return moved != nullptr ? moved->ToString() : std::string();
    };

    // The bar's 'MECH BAY, then BRIEFING pressed (a pane in, then a pane out): the slide's two pictures made as it
    // starts, then only moved (but for the bar's clock, a frame it moved on in left out).
    constexpr int32_t BarButtonX = 100;
    constexpr int32_t MechBayButtonY = 78;
    constexpr int32_t BriefingButtonY = 42;

    for (const int32_t button : {MechBayButtonY, BriefingButtonY})
    {
        StageClick(BarButtonX, button);
        RunFramesFor(MostSlideWaitMs, [] { return Sliding(); });
        REQUIRE(Sliding());
        MCTestGame::RunFrame(Frame);
        uint64_t remade = 0;
        std::vector<std::string> places;

        while (Sliding())
        {
            const std::string clock = MCPort::StrTime();
            const uint64_t made = madeBy([] { MCTestGame::RunFrame(Frame); });

            // Its last frame takes its pictures away.
            if (Sliding() && clock == MCPort::StrTime())
            {
                remade += made;
            }

            places.push_back(slidTo());
        }

        CHECK_EQ(remade, uint64_t{0});
        // A machine too busy for a few frames in the slide shows too few places to tell.
        constexpr size_t FewestPlaces = 3;
        CHECK(places.size() < FewestPlaces ||
              std::ranges::any_of(places, [&places](const std::string& place) { return place != places.front(); }));
        settle();
    }
}

/// <summary>
/// Port-only (CLASSIC): the slide's picture over stands where release 12 moved it (whole pixels of 1998's), then left to
/// the window's next whole pixel: never past release 12's place, so none of it shows as it starts in.
/// </summary>
TEST_CASE("game: CLASSIC's slide moves its picture by release 12's steps, on the window's own pixels")
{
    using namespace MCClassicTokens::Campaign;
    // Windows 480, 540, 900 and 1080 high.
    constexpr std::array<double, 4> Scales{1.0, 1.125, 1.875, 2.25};
    constexpr double Close = 1e-6;

    for (const double pixels : Scales)
    {
        for (const bool in : {true, false})
        {
            for (uint64_t elapsed = 0; elapsed < SlideMs; ++elapsed)
            {
                const MCTest::Scope scope{std::format("{} pixels, {}, {} ms", pixels, in ? "in" : "out", elapsed)};
                const auto offset = static_cast<int>(elapsed * SlideWidth / SlideMs);
                const int place = in ? offset - SlideWidth : -offset;
                const double shift = MCCampaignClassic::SlideShift(in, elapsed, SlideWidth, pixels);
                CHECK(shift <= place + Close);
                CHECK((place - shift) * pixels < 1.0);
                CHECK(std::abs(shift * pixels - std::round(shift * pixels)) < Close);
            }
        }
    }
}

namespace
{
    /// <summary>A TGA's header: its size, its colour map's length and entry size, and where its pixels start.</summary>
    constexpr size_t TgaHeaderBytes = 18;
    constexpr size_t TgaTypeAt = 2;
    constexpr uint8_t TgaColourMapped = 1;
    constexpr size_t TgaMapLengthAt = 5;
    constexpr size_t TgaMapBitsAt = 7;
    constexpr size_t TgaWidthAt = 12;
    constexpr size_t TgaHeightAt = 14;
    constexpr size_t TgaPixelBitsAt = 16;
    constexpr size_t TgaDescriptorAt = 17;
    constexpr uint8_t TgaTopDown = 0x20;
    constexpr int BitsPerByte = 8;

    /// <summary>A 1998 picture of the game's art (<c>logart/lsbbk00</c>): its file's bytes, and where its pixels lie.</summary>
    struct MCArtFile
    {
        std::string Path;
        std::vector<uint8_t> Bytes;
        size_t PixelsAt = 0;
        int32_t Width = 0;
        int32_t Height = 0;

        std::span<const uint8_t> Pixels() const
        {
            return std::span(Bytes).subspan(PixelsAt, static_cast<size_t>(Width) * static_cast<size_t>(Height));
        }
    };

    /// <summary>The game's art picture <paramref name="name"/>, read as the menus read it (an 8-bit colour-mapped TGA, top down).</summary>
    MCArtFile ReadArtFile(std::string_view name)
    {
        MCArtFile art{.Path = std::format("{}{}.tga", ArtPath, name)};
        std::ranges::replace(art.Path, '/', '\\');
        MCShapeFile file;
        REQUIRE_EQ(file.Open(art.Path), 0);
        art.Bytes.resize(file.FileSize());
        file.Read(art.Bytes);
        file.Close();
        REQUIRE(art.Bytes.size() > TgaHeaderBytes);
        const auto word = [&art](size_t at) { return art.Bytes[at] | (art.Bytes[at + 1] << BitsPerByte); };
        REQUIRE_EQ(art.Bytes[TgaTypeAt], TgaColourMapped);
        REQUIRE_EQ(art.Bytes[TgaPixelBitsAt], BitsPerByte);
        REQUIRE((art.Bytes[TgaDescriptorAt] & TgaTopDown) != 0);
        art.Width = word(TgaWidthAt);
        art.Height = word(TgaHeightAt);
        art.PixelsAt = TgaHeaderBytes + art.Bytes[0] + word(TgaMapLengthAt) * art.Bytes[TgaMapBitsAt] / BitsPerByte;
        REQUIRE_EQ(art.Bytes.size(), art.PixelsAt + static_cast<size_t>(art.Width) * static_cast<size_t>(art.Height));
        return art;
    }

    /// <summary>An opaque RGB PNG of one colour (the app's art, as its pieces are).</summary>
    void WriteFilledPng(const std::filesystem::path& path, int width, int height, SDL_Color color)
    {
        std::filesystem::create_directories(path.parent_path());
        const MCSdlHandle<SDL_Surface> surface(SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGB24));
        REQUIRE(surface != nullptr);
        SDL_FillSurfaceRect(surface.get(), nullptr, SDL_MapSurfaceRGB(surface.get(), color.r, color.g, color.b));
        REQUIRE(SDL_SavePNG(surface.get(), MCFileSystem::ToUtf8(path).c_str()));
    }

    /// <summary>
    /// An HD pack's picture of one colour, its 1998 size <paramref name="width"/> x <paramref name="height"/> at
    /// <paramref name="scale"/>, without 1998 indices (a wide piece's: tools/upscale/wide_pieces.py's).
    /// </summary>
    std::vector<uint8_t> FilledHdf(int32_t width, int32_t height, int32_t scale, SDL_Color color)
    {
        MCHdArt::Frame frame;
        frame.Scale = scale;
        frame.Width = width * scale;
        frame.Height = height * scale;
        frame.Format = MCHdArt::ColorFormat::Rgba8;
        frame.Colors.resize(static_cast<size_t>(frame.Width) * static_cast<size_t>(frame.Height) * PixelBytes);

        for (size_t at = 0; at < frame.Colors.size(); at += PixelBytes)
        {
            std::ranges::copy(std::array{color.r, color.g, color.b, color.a},
                              frame.Colors.begin() + static_cast<ptrdiff_t>(at));
        }

        frame.Indices.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * MCHdArt::IndexBytes);
        return MCHdArt::EncodeHdf(frame);
    }

    /// <summary>Retail's pages and boxes the app's wide pieces are cut from, by their files.</summary>
    constexpr std::array<std::pair<std::string_view, MCRmlArt::MCRetailPage>, 8> RetailPages = {
        {{"logart/lsbbk00", MCClassicTokens::Campaign::RetailPicture},
         {"logart/lspbk00", MCClassicTokens::InventoryList::PurchaseRetailPicture},
         {"logart/lsrbk00", MCClassicTokens::InventoryList::MechBayRetailPicture},
         {"ses_bk00", MCClassicTokens::Room::RetailPicture},
         {"logart/lsciim", MCClassicTokens::Inventory::RetailInfoPictures[0]},
         {"logart/lsciip", MCClassicTokens::Inventory::RetailInfoPictures[1]},
         {"logart/lsciic", MCClassicTokens::Inventory::RetailInfoPictures[2]},
         {"logart/lsciiv", MCClassicTokens::Inventory::RetailInfoPictures[3]}}};

    /// <summary>HD art, the files the test put, and the menus' pictures given put back as they were.</summary>
    struct MCWidePiecesRestore
    {
        int Previous = GHdArt;

        MCWidePiecesRestore() = default;
        MCWidePiecesRestore(const MCWidePiecesRestore&) = delete;
        MCWidePiecesRestore& operator=(const MCWidePiecesRestore&) = delete;

        ~MCWidePiecesRestore()
        {
            MCRmlArt::SetReadsAtOnce(false);
            MCFileSystem::ClearPutImages();
            MCRmlArt::TexturesReleased();
            GHdArt = Previous;
            MCHdArt::SetPackFolder({});
        }
    };
}

/// <summary>
/// Port-only (the user's, 13 Dec: "the vehicle icon isn't centered in the purchase vehicle screen"): with HD art,
/// PURCHASE VEHICLE draws a vehicle's outline centred (its drawing centred in its outline, at a 'Mech's place); without,
/// release 12's place and 1998's pixels.
/// </summary>
TEST_CASE_ISOLATED("game: PURCHASE VEHICLE centres a vehicle's outline with HD art, release 12's place without")
{
    using namespace MCClassicTokens::Purchase;
    const MCWidePiecesRestore restore;
    const MCScratchFolder scratch("mc_classic_tests", "vehicle-deal");
    const std::filesystem::path pack = scratch.Path() / "pack";
    std::filesystem::create_directories(pack);
    constexpr int32_t Savannah = 3;

    const auto outline = []
    {
        std::vector<MCDrawn> drawn;
        MCPainter painter(drawn);
        MCPurchaseClassic::PaintVehicleDeal(painter, Savannah);
        const auto found = std::ranges::find(drawn, MCPainter::PictureKind, &MCDrawn::Kind);
        REQUIRE(found != drawn.end());
        return *found;
    };

    GHdArt = 0;
    MCHdArt::SetPackFolder(pack);
    const MCDrawn released = outline();
    CHECK_EQ(released.X, VehicleDialogOutlineLeft);
    CHECK(released.Source.ends_with(MCRmlArt::AsReleasedPixels));

    GHdArt = 1;
    MCHdArt::SetPackFolder(pack);
    REQUIRE(MCHdArt::Active());
    const MCDrawn centred = outline();
    CHECK_EQ(centred.X, VehicleDialogOutlineCentred);
    // Its drawing centred in its outline (no release 12 ending), the outline half a pixel off the box's middle at most.
    CHECK_EQ(centred.Source, MCRmlArt::WholeUnitSource(false, Savannah));
    CHECK(std::abs((DialogPictureSize - MCClassicTokens::Tile::OutlineWidth) - 2 * VehicleDialogOutlineCentred) <= 1);
}

/// <summary>
/// Port-only (CLASSIC's switch to MODERN, the user's, 13 Dec: its cyan icon stood out on a fan campaign's rust and tan
/// bars). Its icon takes the colour of the page's RP lettering when that isn't grey: a page's lettering is the commonest
/// colour of the RP zone's pixels well darker than the zone's middle; retail's grey RP gives none (the labels' cyan).
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's switch to MODERN takes a fan campaign's page's RP colour, retail's its cyan")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());

    using namespace MCClassicTokens;
    constexpr std::string_view Page = "art:logart/lsbbk00";
    constexpr MCRmlArt::MCZone Rp{
        .Left = BarStrip::RpLeft, .Top = 0, .Width = BarStrip::RpWidth, .Height = BarStrip::Rows};
    constexpr uint8_t Ground = 250;
    constexpr uint8_t Letters = 251;
    constexpr SDL_Color Light{200, 190, 170, 255};
    constexpr SDL_Color Rust{150, 40, 30, 255};
    constexpr SDL_Color Grey{60, 60, 64, 255};
    // The lettering's block in the zone: fewer pixels than the ground's, so the middle brightness is the ground's.
    constexpr int LettersWidth = 12;
    constexpr int LettersHeight = 8;
    constexpr int LettersTop = 3;

    CHECK(!MCRmlArt::LetteringColour(Page, Rp).has_value());

    const MCArtFile retail = ReadArtFile("logart/lsbbk00");
    const size_t colours = TgaHeaderBytes + retail.Bytes[0];
    const auto page = [&](SDL_Color letters)
    {
        MCArtFile own = retail;

        for (const auto& [index, colour] : {std::pair{Ground, Light}, {Letters, letters}})
        {
            own.Bytes[colours + index * MCTgaColorBytes] = colour.b;
            own.Bytes[colours + index * MCTgaColorBytes + 1] = colour.g;
            own.Bytes[colours + index * MCTgaColorBytes + 2] = colour.r;
        }

        for (int y = Rp.Top; y < Rp.Top + Rp.Height; ++y)
        {
            for (int x = Rp.Left; x < Rp.Left + Rp.Width; ++x)
            {
                const bool letter = y >= LettersTop && y < LettersTop + LettersHeight && x < Rp.Left + LettersWidth;
                own.Bytes[own.PixelsAt + static_cast<size_t>(y) * own.Width + x] = letter ? Letters : Ground;
            }
        }

        MCFileSystem::PutImage(retail.Path, [own] { return std::optional(own.Bytes); });
    };

    page(Rust);
    const std::optional<SDL_Color> rust = MCRmlArt::LetteringColour(Page, Rp);
    REQUIRE(rust.has_value());
    CHECK_EQ(rust->r, Rust.r);
    CHECK_EQ(rust->g, Rust.g);
    CHECK_EQ(rust->b, Rust.b);

    page(Grey);
    CHECK(!MCRmlArt::LetteringColour(Page, Rp).has_value());
}

/// <summary>
/// Port-only (CLASSIC's wide pages, the user's, 13 Dec: a fan campaign's own page showed 1998's grey steel beside its
/// frames at 16:9). Each band of BRIEFING's left column that takes the extra width draws its piece over its own slices
/// repeated: retail's page the app's piece (its pixels' hash the tokens' retail hash, which every retail page's is) cut
/// from the page as it's drawn: today's HD copy, the earlier pack's, or 1998's pixels without one or with HD art off (the
/// user's, 17 Dec: the slices repeated there "looks awful"); over any other HD copy nothing (a player's screen, 16 Dec: a
/// hard edge between two metals). Another page draws its own piece from the pack's pictures (the fan campaigns' shared
/// HD), named by its pixels' hash and the band's top, and with no piece of its own nothing over its own slices, never the
/// app's grey. Read ahead as a screen reads its pictures, the same.
/// </summary>
TEST_CASE_ISOLATED(
    "game: CLASSIC's wide pages draw the pieces cut from the page as it's drawn, a fan campaign's its own")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());

    using namespace MCClassicTokens::Campaign;
    constexpr std::string_view Page = "art:logart/lsbbk00";
    constexpr int Extra = 213;
    constexpr int HdScale = 4;
    constexpr int PackScale = 2;
    constexpr SDL_Color AppGrey{120, 120, 124, 255};
    constexpr SDL_Color EarlierGrey{90, 90, 90, 255};
    constexpr SDL_Color PixelGrey{60, 60, 60, 255};
    constexpr SDL_Color OwnRust{150, 70, 40, 255};
    constexpr SDL_Color OwnPixelRust{110, 50, 30, 255};
    constexpr SDL_Color CurrentSteel{200, 200, 204, 255};
    constexpr SDL_Color OlderSteel{170, 168, 160, 255};
    constexpr SDL_Color OtherSteel{140, 144, 150, 255};
    // BC7's rounding (the pack's colours).
    constexpr int Tolerance = 3;

    // Every retail page's pixels hash to its tokens' retail hash.
    const MCArtFile retail = ReadArtFile("logart/lsbbk00");

    for (const auto& [name, page] : RetailPages)
    {
        const MCArtFile art = ReadArtFile(name);
        const MCTest::Scope scope{std::string(name)};
        CHECK_EQ(MCHdArt::PictureHash(art.Pixels(), art.Width, art.Height), page.Pixels);
    }

    // A fan campaign's page: retail's with a pixel changed (another hash), its own piece for the band at 14 alone.
    MCArtFile own = retail;
    own.Bytes[own.PixelsAt] ^= 1;
    const uint64_t ownHash = MCHdArt::PictureHash(own.Pixels(), own.Width, own.Height);
    REQUIRE(ownHash != RetailPicture.Pixels);
    const auto bandAt = [](int top) { return *std::ranges::find(Bands, top, &MCPainter::MCBand::Top); };
    const MCPainter::MCBand header = bandAt(14);
    const MCPainter::MCBand pane = bandAt(102);
    const int pieceWidth = MCPainter::PieceWidth(header);
    const int rows = header.Bottom - header.Top;
    const MCScratchFolder scratch("mc_classic_tests", "wide-pieces");
    const std::filesystem::path pack = scratch.Path() / "pack";
    const std::filesystem::path pieces = pack / "campaigns" / "HD" / "menus";
    std::filesystem::create_directories(pieces);
    MCTestArchive::WriteBytes(pieces / (MCHdArt::PictureName(MCHdArt::PieceHash(ownHash, header.Top)) + ".hdf"),
                              FilledHdf(pieceWidth, rows, PackScale, OwnRust));
    // Its end piece for that band, where the page goes on past the piece.
    MCTestArchive::WriteBytes(
        pieces / (MCHdArt::PictureName(MCHdArt::PieceHash(ownHash, MCPainter::EndKey(header.Top))) + ".hdf"),
        FilledHdf(MCPainter::EndFeather, rows, PackScale, OwnRust));
    // The app's pieces for the header's band, each set its own grey.
    const std::filesystem::path ui = scratch.Path() / "ui";
    WriteFilledPng(ui / header.Piece, pieceWidth, rows, PixelGrey);
    WriteFilledPng(ui / MCRmlArt::EarlierHdPath(header.Piece), pieceWidth * HdScale, rows * HdScale, EarlierGrey);
    WriteFilledPng(ui / MCRmlArt::HdPath(header.Piece), pieceWidth * HdScale, rows * HdScale, AppGrey);
    // The app's piece of the campaign's page's pixels.
    WriteFilledPng(ui / MCRmlArt::OwnPiecePath(ownHash, header.Top), pieceWidth, rows, OwnPixelRust);
    const MCRmlFiles files(ui);
    const MCWidePiecesRestore restore;

    // Packs with an HD copy of retail's page: the ones the app's two sets are taken as cut from, and another.
    const auto packWithPage = [&](std::string_view name, SDL_Color colour)
    {
        const std::filesystem::path made = scratch.Path() / name;
        std::filesystem::create_directories(made / "menus");
        MCTestArchive::WriteBytes(made / "menus" / (MCHdArt::PictureName(RetailPicture.Pixels) + ".hdf"),
                                  FilledHdf(retail.Width, retail.Height, PackScale, colour));
        return made;
    };

    const std::filesystem::path currentPack = packWithPage("current", CurrentSteel);
    const std::filesystem::path olderPack = packWithPage("older", OlderSteel);
    const std::filesystem::path otherPack = packWithPage("other", OtherSteel);
    GHdArt = 1;
    const auto copyIn = [&retail](const std::filesystem::path& folder)
    {
        MCHdArt::SetPackFolder(folder);
        const std::optional<uint64_t> copy = MCRmlArt::HdCopyHash(retail.Pixels(), retail.Width, retail.Height);
        REQUIRE(copy.has_value());
        return *copy;
    };

    const MCRmlArt::MCRetailPage retailPage{
        .Pixels = RetailPicture.Pixels, .HdCopy = copyIn(currentPack), .EarlierHdCopy = copyIn(olderPack)};

    // The page painted as BRIEFING paints it: its wide pieces' sources, by their band's top.
    const auto painted = [&]
    {
        std::vector<MCDrawn> drawn;
        MCPainter(drawn).PictureInBands(MCClassicTokens::Screen::ScreenWidth, MCClassicTokens::Screen::ScreenHeight,
                                        Page, Extra, Bands, retailPage);
        return drawn;
    };

    const auto pieceOf = [](const std::vector<MCDrawn>& drawn, int top)
    {
        const auto found = std::ranges::find_if(drawn,
                                                [top](const MCDrawn& one)
                                                {
                                                    const std::optional<MCRmlArt::MCWide> wide =
                                                        MCRmlArt::WideOf(one.Source);
                                                    return wide.has_value() && wide->Top == top;
                                                });
        const MCTest::Scope scope{std::format("the wide piece in the band at {}", top)};
        REQUIRE(found != drawn.end());
        return found->Source;
    };

    // A picture's first pixel, and its size in HD pixels.
    const auto first = [](const std::expected<MCRmlRecorder::MCLoaded, std::string>& loaded)
    {
        if (!loaded.has_value())
        {
            FAIL(loaded.error());
        }

        const MCUiTexture& texture = *loaded->Texture;
        REQUIRE(texture.Pixels.size() >= PixelBytes);
        return std::tuple{SDL_Color{texture.Pixels[0], texture.Pixels[1], texture.Pixels[2], texture.Pixels[3]},
                          texture.Width, texture.Height, loaded->Width, loaded->Height};
    };

    const auto near = [](SDL_Color a, SDL_Color b)
    {
        return std::abs(a.r - b.r) <= Tolerance && std::abs(a.g - b.g) <= Tolerance &&
               std::abs(a.b - b.b) <= Tolerance && std::abs(a.a - b.a) <= Tolerance;
    };

    // HD art off: 1998's pixels' piece, drawn as its pictures are.
    GHdArt = 0;
    MCHdArt::SetPackFolder(pack);
    REQUIRE(!MCHdArt::Active());
    {
        const auto [colour, width, height, shownWidth, shownHeight] =
            first(MCRmlArt::Load(pieceOf(painted(), header.Top), false, files));
        CHECK(near(colour, PixelGrey));
        CHECK_EQ(width, pieceWidth);
        CHECK_EQ(shownWidth, pieceWidth);
    }

    // Retail's page, as the pack the app's pieces are cut from draws it: the app's piece.
    GHdArt = 1;
    MCHdArt::SetPackFolder(currentPack);
    REQUIRE(MCHdArt::Active());
    const std::vector<MCDrawn> drawn = painted();
    const std::string headerPiece = pieceOf(drawn, header.Top);
    const std::string panePiece = pieceOf(drawn, pane.Top);
    const std::string headerEnd = pieceOf(drawn, MCPainter::EndKey(header.Top));
    // The end piece where the page goes on, past the piece's stretch moved by the extra width; retail's has none.
    CHECK(std::ranges::any_of(drawn,
                              [&](const MCDrawn& one)
                              {
                                  return one.Source == headerEnd &&
                                         one.X == header.Through + Extra - MCPainter::EndFeather &&
                                         one.Width == MCPainter::EndFeather;
                              }));
    CHECK_EQ(std::get<0>(first(MCRmlArt::Load(headerEnd, true, files))).a, 0);
    {
        const auto [colour, width, height, shownWidth, shownHeight] = first(MCRmlArt::Load(headerPiece, true, files));
        CHECK(near(colour, AppGrey));
        CHECK_EQ(width, pieceWidth * HdScale);
        CHECK_EQ(shownWidth, pieceWidth);
        CHECK_EQ(shownHeight, rows);
    }

    // Made at once and read ahead as a screen's: each pack's page the piece cut from it, 1998's pixels' where the pack has
    // no copy of the page, or at a window where CLASSIC draws 1998's pages with HD ART on; over another copy nothing.
    const bool pages1998 = MCRmlArt::MCHd(true, false).For(headerPiece);
    REQUIRE(!pages1998);

    for (const auto& [folder, hd, shown] :
         {std::tuple{currentPack, true, std::optional(AppGrey)},
          std::tuple{currentPack, pages1998, std::optional(PixelGrey)},
          std::tuple{olderPack, true, std::optional(EarlierGrey)},
          std::tuple{otherPack, true, std::optional<SDL_Color>()}, std::tuple{pack, true, std::optional(PixelGrey)}})
    {
        for (const bool ahead : {false, true})
        {
            const MCTest::Scope scope{std::format("{}{}, {}", MCFileSystem::ToUtf8(folder.filename()),
                                                  hd ? "" : " (1998's pages)", ahead ? "read ahead" : "made at once")};
            MCHdArt::SetPackFolder(folder);
            MCRmlArt::TexturesReleased();
            std::shared_ptr<MCRmlArt::MCPicturesAhead> read;

            if (ahead)
            {
                MCRmlArt::SetReadsAtOnce(true);
                const std::array sources = {headerPiece};
                read = MCRmlArt::ReadAhead(sources, hd, files);
            }

            const auto [colour, width, height, shownWidth, shownHeight] = first(MCRmlArt::Load(headerPiece, hd, files));
            CHECK_EQ(colour.a != 0, shown.has_value());
            CHECK(!shown.has_value() || near(colour, *shown));
            CHECK_EQ(shownWidth, pieceWidth);
            CHECK_EQ(shownHeight, rows);
            MCRmlArt::SetReadsAtOnce(false);
        }
    }

    MCHdArt::SetPackFolder(pack);

    // Under each piece, the page's own slices across the extra width: the pane's slice drawn past its 1998 place.
    CHECK(std::ranges::any_of(drawn,
                              [&](const MCDrawn& one)
                              {
                                  return one.Source == Page && one.Y == pane.Top &&
                                         one.X > pane.SliceLeft + pane.SliceWidth && one.X < pane.Through + Extra;
                              }));

    // The campaign's page: its own piece, made at once and read ahead as a screen's; no piece of its own: clear.
    MCFileSystem::PutImage(retail.Path, [&own] { return std::optional(own.Bytes); });
    MCRmlArt::TexturesReleased();

    for (const bool ahead : {false, true})
    {
        const MCTest::Scope scope{std::string(ahead ? "read ahead" : "made at once")};
        std::shared_ptr<MCRmlArt::MCPicturesAhead> read;

        if (ahead)
        {
            MCRmlArt::SetReadsAtOnce(true);
            const std::array sources = {headerPiece, panePiece};
            read = MCRmlArt::ReadAhead(sources, true, files);
        }

        const auto [colour, width, height, shownWidth, shownHeight] = first(MCRmlArt::Load(headerPiece, true, files));
        CHECK(near(colour, OwnRust));
        CHECK_EQ(width, pieceWidth * PackScale);
        CHECK_EQ(height, rows * PackScale);
        CHECK_EQ(shownWidth, pieceWidth);
        const auto [ending, endWidth, endHeight, endShown, endRows] = first(MCRmlArt::Load(headerEnd, true, files));
        CHECK(near(ending, OwnRust));
        CHECK_EQ(endShown, MCPainter::EndFeather);
        const auto [clear, clearWidth, clearHeight, paneWidth, paneHeight] =
            first(MCRmlArt::Load(panePiece, true, files));
        CHECK_EQ(clear.a, 0);
        CHECK_EQ(paneWidth, MCPainter::PieceWidth(pane));
        CHECK_EQ(paneHeight, pane.Bottom - pane.Top);
        MCRmlArt::SetReadsAtOnce(false);
        MCRmlArt::TexturesReleased();
    }

    // Without HD art, the app's piece of its own pixels.
    for (const bool ahead : {false, true})
    {
        const MCTest::Scope scope{std::format("without HD, {}", ahead ? "read ahead" : "made at once")};
        std::shared_ptr<MCRmlArt::MCPicturesAhead> read;

        if (ahead)
        {
            MCRmlArt::SetReadsAtOnce(true);
            const std::array sources = {headerPiece, panePiece};
            read = MCRmlArt::ReadAhead(sources, false, files);
        }

        CHECK(near(std::get<0>(first(MCRmlArt::Load(headerPiece, false, files))), OwnPixelRust));
        CHECK_EQ(std::get<0>(first(MCRmlArt::Load(panePiece, false, files))).a, 0);
        MCRmlArt::SetReadsAtOnce(false);
        MCRmlArt::TexturesReleased();
    }
}

/// <summary>
/// Port-only: an update leaves a file the app no longer has in the install's ui folder, and a page drawn without HD art
/// takes a piece wherever there's a file of it. So the bar's two pieces, of today's pack alone, have no 1x file and don't
/// go by the names 0.8.6 had 1x files of: its metal would lie over 1998's bar.
/// </summary>
TEST_CASE("CLASSIC's bar asks for no 1x piece an earlier release left behind")
{
    using namespace MCClassicTokens;

    constexpr std::array<std::string_view, 2> LeftBehind{"art/bar_metal.png", "art/bar_rp.png"};
    const std::filesystem::path ui = MCRmlFiles::AppFolder();

    for (const std::string_view piece : {BarStrip::Art, BarStrip::RpArt})
    {
        const MCTest::Scope scope{std::string(piece)};
        CHECK(std::ranges::find(LeftBehind, piece) == LeftBehind.end());
        CHECK(!std::filesystem::exists(ui / piece));
        CHECK(std::filesystem::exists(ui / MCRmlArt::HdPath(piece)));
    }
}

/// <summary>
/// Port-only (CLASSIC's wide pages, the user's, 17 Dec: "its the same patch repeated which looks awful"): the app has a
/// piece of 1998's pixels and one of the earlier pack's for every band that takes the extra width, at the size the game
/// draws it, and none of 1998's has a stretch of its material again further along.
/// </summary>
TEST_CASE("CLASSIC's wide pieces of 1998's pixels and of the earlier pack's are all there, and never repeat")
{
    constexpr int HdScale = 4;
    // A slice repeated matches itself whole at its width; the widest was 60, the pieces' stretches are told apart by this.
    constexpr int WidestShift = 400;
    constexpr int NarrowestShift = 8;
    constexpr double MostAlike = 0.5;
    const std::filesystem::path ui = MCRmlFiles::AppFolder();

    const auto loaded = [&ui](const std::string& path)
    {
        const MCTest::Scope scope{std::string(path)};
        MCSdlHandle<SDL_Surface> file(SDL_LoadPNG(MCFileSystem::ToUtf8(ui / path).c_str()));
        REQUIRE(file != nullptr);
        MCSdlHandle<SDL_Surface> rgba(SDL_ConvertSurface(file.get(), SDL_PIXELFORMAT_RGBA32));
        REQUIRE(rgba != nullptr);
        return rgba;
    };

    const auto check = [&](std::string_view piece, int width, int rows)
    {
        const MCTest::Scope scope{std::string(piece)};
        const MCSdlHandle<SDL_Surface> pixels = loaded(std::string(piece));
        const MCSdlHandle<SDL_Surface> earlier = loaded(MCRmlArt::EarlierHdPath(piece));
        CHECK_EQ(pixels->w, width);
        CHECK_EQ(pixels->h, rows);
        CHECK_EQ(earlier->w, width * HdScale);
        CHECK_EQ(earlier->h, rows * HdScale);

        const auto at = [&pixels](int x, int y)
        {
            uint32_t pixel = 0;
            std::memcpy(&pixel,
                        static_cast<const uint8_t*>(pixels->pixels) + static_cast<ptrdiff_t>(y) * pixels->pitch +
                            static_cast<ptrdiff_t>(x) * static_cast<ptrdiff_t>(PixelBytes),
                        sizeof(pixel));
            return pixel;
        };

        // The material's rows: those of more than one colour across.
        std::vector<int> textured;

        for (int y = 0; y < pixels->h; ++y)
        {
            for (int x = 1; x < pixels->w; ++x)
            {
                if (at(x, y) != at(0, y))
                {
                    textured.push_back(y);
                    break;
                }
            }
        }

        REQUIRE(!textured.empty());
        double most = 0;

        for (int shift = NarrowestShift; shift <= WidestShift; ++shift)
        {
            int alike = 0;

            for (int x = 0; x + shift < pixels->w; ++x)
            {
                alike += std::ranges::all_of(textured, [&](int y) { return at(x, y) == at(x + shift, y); }) ? 1 : 0;
            }

            most = std::max(most, static_cast<double>(alike) / (pixels->w - shift));
        }

        CHECK(most < MostAlike);
    };

    const auto checkBand = [&](const MCPainter::MCBand& band)
    { check(band.Piece, MCPainter::PieceWidth(band), band.Bottom - band.Top); };

    for (const std::span<const MCPainter::MCBand> bands :
         {std::span<const MCPainter::MCBand>(MCClassicTokens::InventoryList::PageBands),
          std::span<const MCPainter::MCBand>(MCClassicTokens::Campaign::Bands),
          std::span<const MCPainter::MCBand>(MCClassicTokens::Room::Bands)})
    {
        for (const MCPainter::MCBand& band : bands)
        {
            if (!band.Piece.empty())
            {
                checkBand(band);
            }
        }
    }

    checkBand(MCClassicTokens::Inventory::TickerBand);
    checkBand(MCClassicTokens::Inventory::LabelBand);
    check(MCClassicTokens::Inventory::StoneArt, MCClassicTokens::Inventory::StoneWidth,
          MCClassicTokens::Inventory::InfoHeight);
}

/// <summary>
/// The labels CLASSIC writes over 1998's pictures (ui/art/labels, MCRmlRecorder::MCLabels) are those pictures' own: each
/// listed picture is the game's, by its pixels' hash, and every letter and shadow pixel of a label is the picture's at the
/// label's place, in the picture's colour. With --hd-pack (the one the releases ship), its HD copy is the one they're laid
/// over: one drawn again for the pack needs the labels made again.
/// </summary>
TEST_CASE_ISOLATED("game: the labels CLASSIC writes are 1998's pictures' own pixels")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());

    constexpr std::string_view Retail = "1998 ";
    // The one picture that isn't in logart's folder.
    constexpr std::string_view LoadScreen = "ses_bk00";
    constexpr size_t RetailPictures = 25;
    constexpr int Opaque = 255;
    const std::filesystem::path folder = MCRmlFiles::AppFolder() / "art" / "labels";
    std::ifstream listed(folder / "labels.json");
    const nlohmann::json list = nlohmann::json::parse(listed, nullptr, false);
    REQUIRE(list.is_object());
    const MCSdlHandle<SDL_Surface> loaded(SDL_LoadPNG(MCFileSystem::ToUtf8(folder / "letters.png").c_str()));
    REQUIRE(loaded != nullptr);
    const MCSdlHandle<SDL_Surface> letters(SDL_ConvertSurface(loaded.get(), SDL_PIXELFORMAT_RGBA32));
    REQUIRE(letters != nullptr);
    size_t pictures = 0;
    const MCWidePiecesRestore restore;
    const std::optional<std::string_view> pack = MCTest::Option("hd-pack");

    if (pack.has_value())
    {
        GHdArt = 1;
        MCHdArt::SetPackFolder(std::filesystem::absolute(std::filesystem::path(*pack)));
    }

    for (const auto& [hash, picture] : list["pictures"].items())
    {
        const std::string name = picture["name"].get<std::string>();

        if (!name.starts_with(Retail))
        {
            continue;
        }

        const MCTest::Scope scope(name);
        const std::string file = name.substr(Retail.size());
        const MCArtFile art = ReadArtFile(file == LoadScreen ? file : "logart/" + file);
        const size_t colours = TgaHeaderBytes + art.Bytes[0];
        CHECK_EQ(std::format("{:016x}", MCHdArt::PictureHash(art.Pixels(), art.Width, art.Height)), hash);
        ++pictures;

        if (pack.has_value())
        {
            const std::optional<uint64_t> copy = MCRmlArt::HdCopyHash(art.Pixels(), art.Width, art.Height);
            CHECK_EQ(std::format("{:016x}", copy.value_or(0)), picture["hd"].get<std::string>());
        }

        size_t wrong = 0;

        for (const nlohmann::json& label : picture["labels"])
        {
            const auto [x, y, width, height] =
                std::array{label[0].get<int>(), label[1].get<int>(), label[2].get<int>(), label[3].get<int>()};
            const int lettersX = label[10].get<int>();
            const int lettersY = label[11].get<int>();
            REQUIRE(x >= 0 && y >= 0 && width > 0 && height > 0 && x + width <= art.Width && y + height <= art.Height);
            size_t inked = 0;

            for (int row = 0; row < height; ++row)
            {
                for (int column = 0; column < width; ++column)
                {
                    SDL_Color ink{};
                    REQUIRE(SDL_ReadSurfacePixel(letters.get(), lettersX + column, lettersY + row, &ink.r, &ink.g,
                                                 &ink.b, &ink.a));

                    if (ink.a != Opaque)
                    {
                        continue;
                    }

                    const size_t index = art.Pixels()[static_cast<size_t>(y + row) * static_cast<size_t>(art.Width) +
                                                      static_cast<size_t>(x + column)];
                    const size_t colour = colours + index * MCTgaColorBytes;
                    ++inked;
                    wrong +=
                        art.Bytes[colour] != ink.b || art.Bytes[colour + 1] != ink.g || art.Bytes[colour + 2] != ink.r
                            ? 1
                            : 0;
                }
            }

            CHECK(inked > 0);
        }

        CHECK_EQ(wrong, size_t{0});
    }

    CHECK_EQ(pictures, RetailPictures);
}

/// <summary>
/// Port-only (CLASSIC's wide pages): the app's pieces are cut from the HD pack's copies of retail's pages (--hd-pack's, the
/// one the releases ship): the tokens name those copies. A page or a box drawn again for the pack needs its pieces cut
/// again (tools/upscale/wide_pieces.py, info_stone.py, bar_strip.py), then its hash here.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's wide pieces are cut from the HD pack's own copies of retail's pages")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::optional<std::string_view> pack = MCTest::Option("hd-pack");

    if (!pack.has_value())
    {
        MCTest::ReportSkip("pass --hd-pack <the HD pack>");
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());

    const MCWidePiecesRestore restore;
    GHdArt = 1;
    MCHdArt::SetPackFolder(std::filesystem::absolute(std::filesystem::path(*pack)));

    for (const auto& [name, page] : RetailPages)
    {
        const MCArtFile art = ReadArtFile(name);
        const MCTest::Scope scope{std::string(name)};
        CHECK_EQ(std::format("{:016x}", MCRmlArt::HdCopyHash(art.Pixels(), art.Width, art.Height).value_or(0)),
                 std::format("{:016x}", page.HdCopy));
    }
}

namespace
{
    /// <summary>
    /// The pictures of a 'Mech's model on screen: all of them, and those that show its damage as it is now.
    /// </summary>
    struct MCOutlinesShown
    {
        int32_t All = 0;
        int32_t Now = 0;
    };

    MCOutlinesShown OutlinesShown(const MCLogMech& mech)
    {
        const std::string now = MCRmlArt::UnitSource(mech);
        // A picture's name ends in its parts' states.
        const std::string_view model = std::string_view(now).substr(0, now.rfind('/') + 1);
        Rml::ElementList pictures;
        SwitchScreen().Document()->get().GetElementsByTagName(pictures, "img");
        MCOutlinesShown shown;

        for (Rml::Element* picture : pictures)
        {
            const Rml::String source = picture->GetAttribute<Rml::String>("src", "");

            if (source.starts_with(model) && picture->IsVisible(true))
            {
                ++shown.All;
                shown.Now += source.starts_with(now) ? 1 : 0;
            }
        }

        return shown;
    }
}

/// <summary>
/// Port-only (CLASSIC; a player's report, 17 Dec: "on tab "Purchase" you see 2 mechs damaged; on tab "Bay" both shown as
/// repaired"): a 'Mech's small diagrams show its damage as it is now on every page: the inventory's row in PURCHASING and
/// the 'MECH BAY, INVENTORY INFORMATION and the sale's dialog, after it's hit, joins the force, is repaired and comes back.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC shows a 'Mech's damage as it is on every page, after it's repaired too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    std::optional<MCTestGame::PinnedSaves> saves;
    REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
    SettleSales();
    NewCampaign();
    SettleSales();
    ResourcePoints = EnoughPoints;
    MCLogistics& logistics = *GlobalLog();
    // One in the inventory, with no MechWarrior.
    logistics.MechList->Clear();
    MCTestGame::OwnUnits(NumUnits() + 1);
    REQUIRE_EQ(logistics.MechList->Mechs.size(), 1U);
    const std::shared_ptr<MCLogMech> mech = logistics.MechList->Mechs.front();

    const auto check = [&mech](std::string_view step)
    {
        const MCTest::Scope scope{std::string(step)};
        // Each shows it in the inventory's row and INVENTORY INFORMATION, the mouse on the row.
        const auto shows = [&mech](int32_t least)
        {
            const MCOutlinesShown shown = OutlinesShown(*mech);
            CHECK(shown.All >= least);
            CHECK_EQ(shown.Now, shown.All);
        };

        for (const MCCampaignScreen::MCTab page :
             {MCCampaignScreen::MCTab::Purchasing, MCCampaignScreen::MCTab::MechBay})
        {
            const bool store = page == MCCampaignScreen::MCTab::Purchasing;
            const MCTest::Scope on(store ? "PURCHASING" : "'MECH BAY");
            OpenShelf(page, MCShelf::Mechs);
            SettleSales();
            StageMove(FirstRowX, FirstRowY);
            shows(2);

            if (store)
            {
                // Its sale offered: in the dialog too.
                StageDrag(FirstRowX, FirstRowY, StoreDropX, StoreDropY, LogisticsDragFrames);
                REQUIRE(ClassicPages().Purchase().DialogShown());
                shows(1);
                MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
                SettleSales();
                REQUIRE(!ClassicPages().Purchase().DialogShown());
            }
        }
    };

    // Its left torso's armour gone and its right arm's shot through.
    constexpr int32_t Torso = 2;
    constexpr int32_t Arm = 5;
    const std::string whole = MCRmlArt::UnitSource(*mech);
    mech->Armor[Torso].CurArmor = 0;
    mech->Armor[Arm].CurArmor = 0;
    mech->Internals[Arm].CurArmor = 0;
    REQUIRE(MCRmlArt::UnitSource(*mech) != whole);
    check("hit");

    // Into the force and back out, it keeps its damage.
    MoveMech(true);
    SettleSales();
    REQUIRE(std::ranges::find(logistics.ForceMechList->Mechs, mech) != logistics.ForceMechList->Mechs.end());
    CHECK(MCRmlArt::UnitSource(*mech) != whole);

    // Repaired in the force (by another player's order in a co-op game as by this one's press), then back in the inventory.
    CHECK(!MCMechBay::RepairAll(*mech));
    CHECK_EQ(MCRmlArt::UnitSource(*mech), whole);
    const auto row = std::ranges::find(logistics.ForceMechList->Mechs, mech) - logistics.ForceMechList->Mechs.begin();
    std::rotate(logistics.ForceMechList->Mechs.begin(), logistics.ForceMechList->Mechs.begin() + row,
                logistics.ForceMechList->Mechs.end());
    MoveMech(false);
    SettleSales();
    REQUIRE_EQ(logistics.MechList->Mechs.size(), 1U);
    REQUIRE(logistics.MechList->Mechs.front() == mech);
    check("repaired");
}

/// <summary>
/// Port-only (the user's, 17 Dec: "a little bit more left padding"): the purchase dialog's words stand as far from its
/// picture as an inventory row's from its own, and every name sold still fits the dialog.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's purchase dialog's words stand clear of its picture, and every name fits")
{
    using namespace MCClassicTokens::Purchase;

    if (!MCTestGame::Available())
    {
        return;
    }

    CHECK_EQ(DialogWordsGap, MCClassicTokens::Inventory::NameLeft - MCClassicTokens::Inventory::SquareLeft -
                                 MCClassicTokens::Tile::SquareSize);
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    std::optional<MCTestGame::PinnedSaves> saves;
    REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
    SettleSales();
    NewCampaign();
    SettleSales();
    REQUIRE(!GlobalLog()->PurchaseComponents->Items.empty());
    REQUIRE(!GlobalLog()->PurMechList->Mechs.empty());
    REQUIRE(!GlobalLog()->PurVehicleList->Vehicles.empty());
    // The dialog's frame's line on its right.
    constexpr int32_t Edge = 5;
    const auto fits = [](std::string_view name)
    {
        const MCTest::Scope scope{std::string(name)};
        CHECK(TitleLeft + MedWhiteFont->Width(name) <= DialogFrameWidth - Edge);
    };

    for (const std::shared_ptr<MCLogInventoryItem>& component : GlobalLog()->PurchaseComponents->Items)
    {
        fits(MasterComponentList[component->MasterID].Name);
    }

    for (const std::shared_ptr<MCPurMech>& mech : GlobalLog()->PurMechList->Mechs)
    {
        for (const std::unique_ptr<MCPurMechData>& variant : mech->Variants)
        {
            if (variant != nullptr)
            {
                fits(variant->Name);
                fits(variant->FileName);
            }
        }
    }

    for (const std::shared_ptr<MCPurVehicle>& vehicle : GlobalLog()->PurVehicleList->Vehicles)
    {
        fits(vehicle->Data->Name);
    }

    fits("100 Ton Assault 'Mech");
}

namespace
{
    /// <summary>The scrolling match's test's host address (its own port).</summary>
    constexpr std::string_view ScrolledMatchAddress = "127.0.0.1:29419";
    /// <summary>The windows the lists are scrolled in: 4:3, 16:9 and 21:9 (its right part drawn larger).</summary>
    constexpr std::array ScrollWindows = {std::pair{1280, 960}, std::pair{1920, 1080}, std::pair{3440, 1440}};

    void SetScrollWindow(int32_t width, int32_t height)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), width, height));
        Settle();
    }

    /// <summary>The page's list at a point of the stage scrolled each way a player does, nothing picked up by it.</summary>
    void CheckPageScrolls(std::string_view name, int32_t x, int32_t y)
    {
        const MCTest::Scope scope{std::string(name)};
        const auto [px, py] = OnStage(x, y);
        const std::optional<MCRmlScreen::MCDrawnList> list =
            ClassicPages().ListAt({static_cast<int>(px), static_cast<int>(py)});
        REQUIRE(list.has_value());
        CHECK(!list->OnColumn);
        constexpr int32_t Rows = 10;
        const float step = (OnStage(x, y + Rows).second - py) / Rows;
        CheckScrolls({px, py}, step, [which = list->Which] { return ClassicPages().ListOffset(which); });
        CHECK(!ClassicPages().Holds());
    }
}

/// <summary>
/// Port-only (CLASSIC; a player's report, 17 Dec: "middle button scrolling" and touch did nothing in BRIEFING, PURCHASING and
/// the 'MECH BAY): every list of the campaign's pages scrolls by the wheel turned, by the wheel pressed or clicked and the
/// mouse moved, and by a finger, which picks nothing up as it does; a finger moved sideways, or held and moved, carries
/// what it's on, and a tap presses. A list thrown goes on a while.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's campaign lists scroll by the wheel, the wheel pressed and a finger")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t OwnedUnits = 20;
    // READY AREA's rows past 1998's pane at 21:9 too, where they're longest.
    constexpr int32_t ReadyVehicles = 40;
    constexpr int32_t Guns = 10;
    constexpr int32_t MissionTabX = 202;
    constexpr int32_t MissionTabY = 265;
    constexpr int32_t WeaponsX = 540;
    constexpr int32_t WeaponsY = 70;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    std::optional<MCTestGame::PinnedSaves> saves;
    REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
    SettleSales();
    NewCampaign();
    SettleSales();
    ResourcePoints = EnoughPoints;
    MCTestGame::StockStore(StockEach);
    MCTestGame::OwnUnits(OwnedUnits);
    MCLogistics& logistics = *GlobalLog();

    for (int32_t vehicle = 0; vehicle < ReadyVehicles; ++vehicle)
    {
        REQUIRE(logistics.ForceVehicleList->AddVehicle(logistics.PurVehicleList->Vehicles.front()->Data->FileName,
                                                       false, true, true) != nullptr);
    }

    logistics.NumberVehicles();

    // More weapons on the first 'Mech than its list shows.
    MCLogMech& armed = *logistics.ForceMechList->Mechs.front();
    MCTestGame::StripFitted(armed);

    for (int32_t gun = 0; gun < Guns; ++gun)
    {
        REQUIRE(MCMechBay::Fit(armed, ComponentNamed("Machine Gun")));
    }

    for (const auto& [width, height] : ScrollWindows)
    {
        const MCTest::Scope shape(std::format("{}x{}", width, height));
        SetScrollWindow(width, height);
        ShowPage(MCCampaignScreen::MCTab::MechBay);
        SettleSales();
        CheckPageScrolls("'MECH BAY, the inventory", 100, 200);
        CheckPageScrolls("'MECH BAY, the force", 300, 150);
        CheckPageScrolls("'MECH BAY, a 'Mech's weapons", WeaponsX, WeaponsY);
        ShowPage(MCCampaignScreen::MCTab::Purchasing);
        SettleSales();
        CheckPageScrolls("PURCHASING, the inventory", 100, 200);
        CheckPageScrolls("PURCHASING, the store", 300, 150);
        ShowPage(MCCampaignScreen::MCTab::Briefing);
        SettleSales();
        StageClick(MissionTabX, MissionTabY);
        SettleSales();
        CheckPageScrolls("BRIEFING, the orders", 60, 200);
        CheckPageScrolls("BRIEFING, READY AREA", 40, 400);
        CheckPageScrolls("BRIEFING, the unit's weapons", 560, 430);
    }

    // What else a finger does, where its press waits: a tap presses (the force's second row picked).
    const MCTouchScreen touchScreen;
    MCScrollClock clock;
    constexpr double Soon = 0.02;
    constexpr double Rest = 0.25;
    constexpr double Held = 0.5;
    const auto finger = [](uint32_t type, int32_t x, int32_t y)
    {
        const auto [px, py] = OnStage(x, y);
        PixelFinger(type, px, py, Frame);
    };

    ShowPage(MCCampaignScreen::MCTab::MechBay);
    SettleSales();
    const std::shared_ptr<MCLogPart> first = ClassicPages().MechBay().PickedUnit();
    constexpr int32_t SecondRowY = ForceFirstRowY + MCClassicTokens::UnitRow::RepairRowHeight;
    finger(SDL_EVENT_FINGER_DOWN, ForceFirstRowX, SecondRowY);
    CHECK(ClassicPages().MechBay().PickedUnit() == first);
    finger(SDL_EVENT_FINGER_UP, ForceFirstRowX, SecondRowY);
    CHECK(ClassicPages().MechBay().PickedUnit() != first);

    // The wheel turned as a tap waits: the row under it is another by then, and the tap presses nothing.
    const std::shared_ptr<MCLogPart> second = ClassicPages().MechBay().PickedUnit();
    finger(SDL_EVENT_FINGER_DOWN, ForceFirstRowX, ForceFirstRowY);
    RealWheel(-1);
    Settle();
    finger(SDL_EVENT_FINGER_UP, ForceFirstRowX, ForceFirstRowY);
    CHECK(ClassicPages().MechBay().PickedUnit() == second);
    RealWheel(1);
    Settle();

    // A 'Mech's weapons aren't the force, and their column is theirs to its last pixel.
    const auto listAt = [](int32_t x, int32_t y)
    {
        const auto [px, py] = OnStage(x, y);
        return ClassicPages().ListAt({static_cast<int>(px), static_cast<int>(py)}).value();
    };

    const MCRmlScreen::MCDrawnList weapons = listAt(WeaponsX, WeaponsY);
    const MCRmlScreen::MCDrawnList lastPixel = listAt(MCClassicTokens::MechBay::ListRight, WeaponsY);
    CHECK(weapons.Which != listAt(ForceFirstRowX, SecondRowY).Which);
    CHECK_EQ(lastPixel.Which, weapons.Which);
    CHECK(lastPixel.OnColumn);

    // Sideways, it carries: a store's 'Mech to the inventory, the purchase asked (room made for it in the force's limit).
    logistics.ForceVehicleList->Clear();
    logistics.MechList->Clear();
    ShowPage(MCCampaignScreen::MCTab::Purchasing);
    SettleSales();
    constexpr int32_t Steps = 8;
    finger(SDL_EVENT_FINGER_DOWN, StoreDropX, StoreDropY);

    for (int32_t step = 1; step <= Steps; ++step)
    {
        clock.Add(Soon);
        finger(SDL_EVENT_FINGER_MOTION, StoreDropX + (FirstRowX - StoreDropX) * step / Steps, StoreDropY + step);
    }

    CHECK(ClassicPages().Holds());
    finger(SDL_EVENT_FINGER_UP, FirstRowX, StoreDropY + FirstRowY);
    SettleSales();
    CHECK(ClassicPages().Purchase().DialogShown());
    RealKey(SDL_SCANCODE_ESCAPE);
    SettleSales();
    REQUIRE(!ClassicPages().Holds());

    // Held still a moment, it carries whichever way it goes then; put down where it was, nothing is bought.
    finger(SDL_EVENT_FINGER_DOWN, StoreDropX, StoreDropY);
    CHECK(!ClassicPages().Holds());
    clock.Run(Held);
    CHECK(ClassicPages().Holds());
    finger(SDL_EVENT_FINGER_MOTION, StoreDropX, StoreDropY + FirstRowY);
    CHECK(ClassicPages().Holds());
    finger(SDL_EVENT_FINGER_UP, StoreDropX, StoreDropY + FirstRowY);
    SettleSales();
    CHECK(!ClassicPages().Holds());

    // Let go on the move, the list goes on and comes to rest; the next finger down stops one.
    const auto [storeX, storeY] = OnStage(StoreDropX, AbovePaneCut(FirstRowX + StoreDropX));
    const int32_t store = ClassicPages().ListAt({static_cast<int>(storeX), static_cast<int>(storeY)}).value().Which;
    const auto offset = [store] { return ClassicPages().ListOffset(store); };
    const auto flick = [&]
    {
        PixelFinger(SDL_EVENT_FINGER_DOWN, storeX, storeY, Frame);

        for (int32_t step = 1; step <= Steps; ++step)
        {
            clock.Add(Soon);
            PixelFinger(SDL_EVENT_FINGER_MOTION, storeX, storeY - static_cast<float>(step * Steps), Frame);
        }

        PixelFinger(SDL_EVENT_FINGER_UP, storeX, storeY - static_cast<float>(Steps * Steps), Frame);
    };

    REQUIRE_EQ(offset(), 0);
    flick();
    const int32_t thrown = offset();
    CHECK(thrown > 0);
    clock.Run(Rest);
    CHECK(offset() > thrown);
    constexpr double LongRest = 4.0;
    constexpr int32_t Rests = 4;

    for (int32_t rest = 0; rest < Rests; ++rest)
    {
        clock.Run(LongRest / Rests);
    }

    const int32_t rested = offset();
    clock.Run(Rest);
    CHECK_EQ(offset(), rested);

    // Turned back before it's let go, it goes on the way it went last.
    const auto dragged = [&](float y)
    {
        clock.Add(Soon);
        PixelFinger(SDL_EVENT_FINGER_MOTION, storeX, storeY + y, Frame);
    };

    constexpr float Up = -80.0f;
    constexpr float Back = 10.0f;
    PixelFinger(SDL_EVENT_FINGER_DOWN, storeX, storeY, Frame);
    dragged(Up);
    dragged(Up + Back);
    dragged(Up + Back + Back);
    const int32_t turned = offset();
    PixelFinger(SDL_EVENT_FINGER_UP, storeX, storeY + Up + Back + Back, Frame);
    clock.Run(Rest);
    CHECK(offset() < turned);
    clock.Run(LongRest);

    // The menus' look switched under a finger that scrolls: it scrolls no more, there or back here.
    PixelFinger(SDL_EVENT_FINGER_DOWN, storeX, storeY, Frame);
    dragged(-Back);
    dragged(Up);
    RealKey(SDL_SCANCODE_F7);
    Settle();
    REQUIRE(!SwitchScreen().Classic().has_value());
    dragged(0.0f);
    RealKey(SDL_SCANCODE_F7);
    Settle();
    REQUIRE(SwitchScreen().Classic().has_value());
    const int32_t back = offset();
    dragged(Up);
    PixelFinger(SDL_EVENT_FINGER_UP, storeX, storeY + Up, Frame);
    clock.Run(Rest);
    CHECK_EQ(offset(), back);
    CHECK(!ClassicPages().Holds());
    flick();
    PixelFinger(SDL_EVENT_FINGER_DOWN, storeX, storeY, Frame);
    const int32_t caught = offset();
    clock.Run(Rest);
    CHECK_EQ(offset(), caught);
    PixelFinger(SDL_EVENT_FINGER_CANCELED, storeX, storeY, Frame);
    CHECK(!ClassicPages().Holds());

    // With a force that fits its pane, a 'Mech's weapons' column is theirs to its last pixel as well.
    ShowPage(MCCampaignScreen::MCTab::MechBay);
    SettleSales();
    const MCRmlScreen::MCDrawnList few = listAt(MCClassicTokens::MechBay::ListRight, WeaponsY);
    CHECK_EQ(few.Which, weapons.Which);
    CHECK(few.OnColumn);
}

/// <summary>Port-only (CLASSIC; the same report): a match's BRIEFING's chat scrolls each way a player does.</summary>
TEST_CASE_ISOLATED("game: a match's CLASSIC BRIEFING's chat scrolls by the wheel, the wheel pressed and a finger")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    static constexpr int32_t Lines = 60;
    const std::unique_ptr<Guest> ann = PlanClassicMatch(ScrolledMatchAddress);
    REQUIRE(ClassicPages().ChatOpen());

    for (int32_t line = 1; line <= Lines; ++line)
    {
        ann->SendChat(MultiPlayer()->SessionManager->MyPlayerID, std::format("Line {}", line), std::nullopt);
    }

    REQUIRE(SettleUntil([] { return ChatEndsWith(std::format("Line {}", Lines)); }));

    for (const auto& [width, height] : ScrollWindows)
    {
        const MCTest::Scope shape(std::format("{}x{}", width, height));
        SetScrollWindow(width, height);
        CheckPageScrolls("the chat", 60, 200);
    }
}
