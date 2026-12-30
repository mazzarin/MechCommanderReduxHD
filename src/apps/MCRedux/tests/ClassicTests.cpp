#include "stdafx.h"
#include "ClassicStage.h"
#include "ClassicLooksLog.h"
#include "MCCoopHostSide.h"
#include "MCMenusPictures.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "gui/MCGuiPort.h"
#include "gui/MCScreenChange.h"
#include "iface/MCInterfaceTypes.h"
#include "lib/MCFile.h"
#include "lib/MCPacketFile.h"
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
#include "logistics/MCLoadingMenu.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCLogisticsTabs.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPlanningActions.h"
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
#include "network/MCRoomEnd.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechWarrior.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "platform/MCUtf8Path.h"
#include "platform/MCRenderer.h"
#include "sound/MCMenuSounds.h"
#include "sound/MCPilotVoices.h"
#include "sound/MCRadio.h"
#include "sound/MCRadioMessage.h"
#include "sound/MCSoundSystem.h"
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
#include "platform/MCManualClock.h"
#include "platform/MCFileSystem.h"
#include "sprite/MCShapeFile.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>

#include <nlohmann/json.hpp>

#include <charconv>
#include <fstream>
#include <limits>
#include <numeric>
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
    constexpr std::string_view WideRoomAddress = "127.0.0.1:29558";
    /// <summary>The remade room's test's host address under CLASSIC (its own port too).</summary>
    constexpr std::string_view RemadeRoomAddress = "127.0.0.1:29123";
    /// <summary>The CLASSIC match's test's host address, its mission, and the teams its players are put on.</summary>
    constexpr std::string_view ClassicMatchAddress = "127.0.0.1:29127";
    /// <summary>The CLASSIC co-op planning's test's host address, its room's game, players and campaign mission.</summary>
    constexpr std::string_view ClassicPickAddress = "127.0.0.1:29413";
    constexpr std::string_view ClassicCarryAddress = "127.0.0.1:29415";
    constexpr std::string_view ClassicGuestAddress = "127.0.0.1:29438";
    constexpr std::string_view GuestDealsAddress = "127.0.0.1:29551";
    constexpr std::string_view GuestRefusedAddress = "127.0.0.1:29553";
    constexpr std::string_view GuestReplacedAddress = "127.0.0.1:29555";
    constexpr std::string_view UnsentLineAddress = "127.0.0.1:29557";
    constexpr std::string_view ChatTargetAddress = "127.0.0.1:29559";
    constexpr std::string_view TeamGoneAddress = "127.0.0.1:29529";
    constexpr std::string_view RemoveAddress = "127.0.0.1:29919";
    constexpr std::string_view RemoveLoadAddress = "127.0.0.1:29965";
    constexpr std::string_view RemoveGoneAddress = "127.0.0.1:29967";
    constexpr std::string_view RemoveShiftedAddress = "127.0.0.1:28627";
    constexpr std::string_view LastMateAddress = "127.0.0.1:28742";
    constexpr std::string_view GuestManyUnitsAddress = "127.0.0.1:29679";
    constexpr std::string_view GuestPartDealAddress = "127.0.0.1:29680";
    constexpr std::string_view GuestVariantAddress = "127.0.0.1:29683";
    constexpr std::string_view GuestWhyAddress = "127.0.0.1:29684";
    constexpr std::string_view HostSavesAddress = "127.0.0.1:28629";
    constexpr std::string_view GuestPressAddress = "127.0.0.1:28631";
    constexpr std::string_view GuestWaitingAddress = "127.0.0.1:28660";
    constexpr std::string_view RemoveTypingAddress = "127.0.0.1:28662";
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
        const std::vector<MCChatView::MCLine> lines = MCChatView::Read(MultiPlayer()->Chat);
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
    /// A match hosted at <paramref name="address"/> under CLASSIC, ANN on the other team and <paramref name="mate"/>, if
    /// given, on this player's, its planning shown: her game.
    /// </summary>
    std::unique_ptr<Guest> PlanClassicMatch(std::string_view address, MCOptionalRef<Guest> mate = std::nullopt)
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
        std::vector<std::reference_wrapper<Guest>> guests{ann};

        if (mate.has_value())
        {
            guests.push_back(mate->get());
        }

        for (Guest& joined : guests)
        {
            REQUIRE(joined.Join(*manager.DirectPlay, address));
            REQUIRE(SettleUntil([&] { return MCTestGuest::RoomShows(joined.Id()) && joined.SessionScreens() == 1; }));
            REQUIRE(manager.AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, joined.Id()));
            joined.AnswerFiles(sameData);
        }

        MCRoomModel& room = GlobalLog()->Room;
        room.AssignPlayer(manager.MyPlayerID, HostTeam, 0, false);
        room.AssignPlayer(ann.Id(), GuestTeam, 0, false);

        if (mate.has_value())
        {
            room.AssignPlayer(mate->get().Id(), HostTeam, 1, false);
        }

        room.LoadMission(std::string(ClassicMatchMission));
        REQUIRE(SettleUntil(
            [&]
            {
                return std::ranges::all_of(guests, [](const Guest& joined) { return joined.MissionsLoaded() == 1; }) &&
                       MCTestGuest::DialogText().empty();
            }));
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
/// 12's too: BRIEFING opens on its chat (its operation tab), a line typed in its box sent on Enter, TEAM staying out (Redux
/// HD) with nobody else on the team; a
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
    CHECK(!screen.ToTeam());
    Shoot("match04 TEAM pressed with nobody else on the team");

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
    // One of each to sell, and the points for it: a new campaign's first 'Mech opens no sale's window (sold out, too dear).
    MCTestGame::StockStore(1);
    ResourcePoints = EnoughPoints;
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
        REQUIRE(screen.Logistics().DealOpen());
        press();
        CHECK(!screen.Classic().has_value());
        screen.Logistics().DealCancel();
        SettleSales();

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
/// Port-only (SPEC-menus.md's INTERFACE STYLE): the 'Mech variant picked in MODERN's store is CLASSIC's when F7 first
/// shows its PURCHASING, though the first variant is on sale too: what's bought next is the one the player chose. A visit
/// from another page still shows each 'Mech's first on sale, as release 12's.
/// </summary>
TEST_CASE_ISOLATED("game: the 'Mech variant picked in MODERN's PURCHASING is still picked when F7 shows CLASSIC's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCTab = MCCampaignScreen::MCTab;
    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Modern, saves);
    MCTestGame::StockStore(StockEach);
    MCCampaignScreen& screen = MCCampaignMenu::Screen()->get();
    screen.Logistics().ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    SettleSales();
    const MCPurMech& first = *GlobalLog()->PurMechList->Mechs.front();
    constexpr int32_t VariantW = 1;
    REQUIRE_EQ(first.CurVariant, 0);
    REQUIRE(first.Variants[static_cast<size_t>(VariantW)] != nullptr);
    screen.Logistics().ChooseVariantOf(0, VariantW);
    SettleSales();
    REQUIRE_EQ(first.CurVariant, VariantW);
    RealKey(SDL_SCANCODE_F7);
    SettleSales();
    REQUIRE(screen.Classic().has_value());
    CHECK_EQ(first.CurVariant, VariantW);

    // Another page and back: release 12's rule.
    ShowPage(MCTab::MechBay);
    SettleSales();
    ShowPage(MCTab::Purchasing);
    SettleSales();
    CHECK_EQ(first.CurVariant, 0);
}

/// <summary>
/// Port-only (0.9.5): CLASSIC's page changes with a unit lifted off its drop slot (a bar's press whose page waited for its
/// pictures): it goes back into its slot as BRIEFING is left. Still in the hand, the unit taken out of the force
/// meanwhile was put in its old slot as BRIEFING came back, in the drop and not in the force.
/// </summary>
TEST_CASE_ISOLATED("game: a unit in hand as CLASSIC leaves BRIEFING goes back into its slot then, not on the way back")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using namespace MCClassicTokens::Campaign;
    using MCTab = MCCampaignScreen::MCTab;
    constexpr int32_t InTile = 20;
    constexpr int32_t RoomyTons = 10000;
    constexpr std::pair<int32_t, int32_t> Map = {480, 180};
    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Classic, saves);
    ShowPage(MCTab::Briefing);
    SettleSales();
    GlobalLog()->LocalDropSlot.fill(true);
    MaxDeployTonnage = RoomyTons;
    MCDeploy::Changed();
    const std::vector<std::shared_ptr<MCLogMech>> force = GlobalLog()->ForceMechList->Mechs;
    REQUIRE(force.size() >= 2);

    for (size_t slot : {size_t{0}, size_t{1}})
    {
        REQUIRE(MCDeploy::Lift(*force[slot]) == MCDeploy::MCRefusal::None);
        REQUIRE(MCDeploy::Send(*force[slot], std::nullopt) == MCDeploy::MCRefusal::None);
        REQUIRE(MCDeploy::SlotUnit(slot) == force[slot]);
    }

    SettleSales();
    StageDrag(OddSlotLeft + InTile, SlotTops[0] + InTile, Map.first, Map.second, LogisticsDragFrames, false);
    REQUIRE(MCDeploy::SlotUnit(1) == nullptr);
    ShowPage(MCTab::MechBay);
    CHECK(MCDeploy::SlotUnit(1) == force[1]);
    StageLetGo(Map.first, Map.second);
    SettleSales();

    // Out of the force, and so out of the drop.
    REQUIRE(MCPlanningActions::LeaveForce(*force[1]).has_value());
    ShowPage(MCTab::Briefing);
    SettleSales();
    CHECK(force[1]->Deployed == 0);
    CHECK(MCDeploy::SlotUnit(1) == nullptr);
    CHECK(MCDeploy::SlotUnit(0) == force[0]);
}

namespace
{
    using MCShelf = MCClassicInventory::MCTab;
    using MCPlanningTab = MCCampaignScreen::MCTab;

    /// <summary>The points and stock the two looks' script begins with.</summary>
    constexpr int32_t SwitchPoints = 2'000'000;
    constexpr int32_t SwitchStock = 5;
    /// <summary>More than any location's armour: the slider's floor at its left.</summary>
    constexpr uint8_t SwitchArmourCut = 250;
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

    bool InClassic()
    {
        return SwitchScreen().Classic().has_value();
    }

    /// <summary>The other look by F7, no frame but the switch's own before the next thing done.</summary>
    void SwitchTo(bool classic)
    {
        if (InClassic() != classic)
        {
            RealKey(SDL_SCANCODE_F7);
            REQUIRE_EQ(InClassic(), classic);
        }
    }

    /// <summary>A page's INVENTORY (and PURCHASING's store) on <paramref name="shelf"/>, in the look shown.</summary>
    void OpenShelf(MCPlanningTab page, MCShelf shelf)
    {
        MCCampaignScreen& screen = SwitchScreen();

        if (screen.Tab() != page)
        {
            screen.ChooseTab(page);
            SettleSales();
        }

        if (InClassic())
        {
            constexpr int32_t TabX = 202;
            constexpr std::array<std::pair<MCShelf, int32_t>, 4> TabYs = {
                {{MCShelf::Mechs, 125}, {MCShelf::Pilots, 180}, {MCShelf::Components, 265}, {MCShelf::Vehicles, 335}}};
            StageClick(TabX, std::ranges::find(TabYs, shelf, &std::pair<MCShelf, int32_t>::first)->second);
            return;
        }

        constexpr std::array Choices = {MCShelf::Mechs, MCShelf::Pilots, MCShelf::Components, MCShelf::Vehicles};
        REQUIRE(MCRemadeTest::ClickChoice(screen, page == MCPlanningTab::Purchasing ? "kinds" : "stock-kinds",
                                          static_cast<int>(std::ranges::find(Choices, shelf) - Choices.begin())));
        MCTestGame::RunFrame(Frame);
    }

    /// <summary>
    /// A thing on a planning page in each look: CLASSIC's stage pixel (<paramref name="Centred"/>, one of a box a wide
    /// stage centres), and MODERN's element (what <paramref name="Within"/> finds on it, or the element itself).
    /// </summary>
    struct MCOnPage
    {
        std::pair<int32_t, int32_t> Stage;
        std::string Id;
        std::string Within;
        bool Centred = false;
    };

    /// <summary>MODERN's element for <paramref name="at"/>, scrolled into its list's view.</summary>
    Rml::Element& RemadeAt(const MCOnPage& at)
    {
        MCCampaignScreen& screen = SwitchScreen();
        Rml::Element& found =
            at.Within.empty() ? MCRemadeTest::ElementOf(screen, at.Id) : MCRemadeTest::OnRow(screen, at.Id, at.Within);
        found.ScrollIntoView({Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest});
        MCTestGame::RunFrame(Frame);
        return found;
    }

    void Click(const MCOnPage& at)
    {
        if (InClassic())
        {
            StageClick(at.Stage.first, at.Stage.second, at.Centred);
            return;
        }

        MCRemadeTest::ClickOn(RemadeAt(at));
    }

    void RightClick(const MCOnPage& at)
    {
        if (InClassic())
        {
            StageRightClick(at.Stage.first, at.Stage.second);
            return;
        }

        MCRemadeTest::ClickOn(RemadeAt(at), SDL_BUTTON_RIGHT);
    }

    /// <summary>A left drag from one place to another, the button still down there when <paramref name="release"/> is false.</summary>
    void Drag(const MCOnPage& from, const MCOnPage& to, bool release = true)
    {
        if (InClassic())
        {
            StageDrag(from.Stage.first, from.Stage.second, to.Stage.first, to.Stage.second, LogisticsDragFrames,
                      release);
            return;
        }

        static_cast<void>(RemadeAt(to));
        MCRemadeTest::DragTo(RemadeAt(from), RemadeAt(to), release);
    }

    /// <summary>The left button let go where <see cref="Drag"/> left it.</summary>
    void LetGo(const MCOnPage& at)
    {
        if (InClassic())
        {
            StageLetGo(at.Stage.first, at.Stage.second);
            return;
        }

        const Rml::Vector2f middle = MCRemadeTest::Middle(RemadeAt(at));
        PixelButton(SDL_BUTTON_LEFT, false, middle.x, middle.y, Frame);
    }

    /// <summary>The store's first row, its column, and INVENTORY's.</summary>
    const MCOnPage StoreRow = {.Stage = {StoreDropX, StoreDropY}, .Id = "store0"};
    const MCOnPage StoreColumn = {.Stage = {StoreDropX, StoreDropY}, .Id = "store"};
    const MCOnPage InventoryColumn = {.Stage = {SparesX, SparesY}, .Id = "inventory"};
    /// <summary>INVENTORY's first row: a unit, and a part or a MechWarrior.</summary>
    const MCOnPage SpareUnit = {.Stage = {FirstRowX, FirstRowY}, .Id = "stored0"};
    const MCOnPage SpareGood = {.Stage = {FirstRowX, FirstRowY}, .Id = "stock0"};
    /// <summary>The bar over the page, where nothing carried lands.</summary>
    const MCOnPage Nowhere = {.Stage = {100, 95}, .Id = "topbar"};
    /// <summary>The deal's window: its OK, its Cancel, and its arrows.</summary>
    const MCOnPage DealOk = {.Stage = {AcceptX, AcceptY}, .Id = "deal-confirm", .Centred = true};
    const MCOnPage DealCancel = {
        .Stage = {MCClassicTokens::Purchase::DialogLeft + 0x8a, AcceptY}, .Id = "deal-cancel", .Centred = true};
    const MCOnPage DealMore = {.Stage = {379, 248}, .Id = "deal-count", .Within = ".arrow:last-child", .Centred = true};
    const MCOnPage DealFewer = {
        .Stage = {379, 256}, .Id = "deal-count", .Within = ".arrow:first-child", .Centred = true};

    /// <summary>A point of CLASSIC's force row <paramref name="row"/>, from the row's left and top.</summary>
    std::pair<int32_t, int32_t> OnForceRow(size_t row, int32_t x, int32_t y)
    {
        const auto [stageX, stageY] = OnFirstRow(x, y);
        return {stageX, stageY + static_cast<int32_t>(row) * MCClassicTokens::MechBay::UnitRowHeight};
    }

    /// <summary>The 'MECH BAY's force row <paramref name="row"/>: its unit, its MechWarrior, and its two buttons.</summary>
    MCOnPage ForceUnit(size_t row)
    {
        constexpr int32_t UnitX = 150;
        constexpr int32_t UnitY = 50;
        return {.Stage = OnForceRow(row, UnitX, UnitY), .Id = std::format("force{}", row), .Within = ".u-name"};
    }

    /// <summary>The force's first vehicle, under its 'Mechs.</summary>
    MCOnPage FirstForceVehicle()
    {
        return ForceUnit(GlobalLog()->ForceMechList->Mechs.size());
    }

    MCOnPage ForcePilot(size_t row)
    {
        constexpr int32_t PilotX = 50;
        constexpr int32_t PilotY = 60;
        return {.Stage = OnForceRow(row, PilotX, PilotY), .Id = std::format("force{}", row), .Within = ".photo"};
    }

    MCOnPage ForceButton(size_t row, const std::pair<int, int>& rows, std::string_view selector)
    {
        constexpr int32_t ButtonX = MCClassicTokens::MechBay::ButtonsRight - 20;
        return {.Stage = OnForceRow(row, ButtonX, (rows.first + rows.second) / 2),
                .Id = std::format("force{}", row),
                .Within = std::string(selector)};
    }

    MCOnPage RepairAllOf(size_t row)
    {
        return ForceButton(row, MCClassicTokens::MechBay::RepairRows, ".repair");
    }

    MCOnPage RefitAllOf(size_t row)
    {
        return ForceButton(row, MCClassicTokens::MechBay::RefitRows, ".refit");
    }

    /// <summary>BRIEFING's READY AREA card <paramref name="card"/>, its pane, drop slot <paramref name="slot"/>, and BEGIN MISSION.</summary>
    MCOnPage ReadyCard(size_t card)
    {
        using namespace MCClassicTokens::Campaign;
        constexpr int32_t InTile = 20;
        return {.Stage = {ReadyLeft + ReadyInLeft + static_cast<int32_t>(card) * ReadyColumnWidth + InTile,
                          ReadyTop + ReadyInTop + InTile},
                .Id = std::format("ready{}", card)};
    }

    MCOnPage DropSlot(size_t slot)
    {
        using namespace MCClassicTokens::Campaign;
        constexpr int32_t InTile = 20;
        return {.Stage = {(slot % 2 != 0 ? OddSlotLeft : EvenSlotLeft) + InTile, SlotTops[slot / 2] + InTile},
                .Id = std::format("slot{}", slot)};
    }

    const MCOnPage ReadyArea = {.Stage = {60, 440}, .Id = "bf-ready"};
    const MCOnPage BriefingMap = {.Stage = {480, 180}, .Id = "bf-map"};
    const MCOnPage BeginMission = {.Stage = {570, 339}, .Id = "begin"};

    /// <summary>The store's first row bought, or the INVENTORY's first sold, by the look shown, as its player does.</summary>
    void DealOne(MCShelf shelf, bool sale)
    {
        OpenShelf(MCPlanningTab::Purchasing, shelf);
        const bool unit = shelf == MCShelf::Mechs || shelf == MCShelf::Vehicles;
        Drag(sale ? (unit ? SpareUnit : SpareGood) : StoreRow, sale ? StoreColumn : InventoryColumn);
        Click(DealOk);
    }

    /// <summary>The 'MECH BAY shown, the force's first 'Mech made the one worked on.</summary>
    MCLogMech& WorkOnFirst()
    {
        const std::shared_ptr<MCLogMech> first = GlobalLog()->ForceMechList->Mechs.front();
        const MCOptionalRef<MCCampaignClassic> classic = SwitchScreen().Classic();
        const std::shared_ptr<MCLogPart> worked =
            classic.has_value() ? classic->get().MechBay().PickedUnit() : SwitchScreen().Logistics().LabUnit();

        if (worked != first)
        {
            Click(ForceUnit(0));
            MCTestGame::RunFrame(Frame);
        }

        return *first;
    }

    /// <summary>The INVENTORY's first 'Mech into the force, or the force's first (just joined) back out.</summary>
    void MoveMech(bool in)
    {
        if (in)
        {
            OpenShelf(MCPlanningTab::MechBay, MCShelf::Mechs);
            Drag(SpareUnit, ForceUnit(0));
            return;
        }

        OpenShelf(MCPlanningTab::MechBay, MCShelf::Mechs);
        static_cast<void>(WorkOnFirst());
        Drag(ForceUnit(0), InventoryColumn);
    }

    /// <summary>
    /// The first 'Mech's slider <paramref name="knob"/>, worked on, taken to its right end (repaired whole) or its left (as
    /// it arrived): CLASSIC's knob dragged there, MODERN's stepped by the keys and past its end by none.
    /// </summary>
    void SlideKnob(MCMechBay::MCKnob knob, bool right)
    {
        const MCLogMech& mech = *GlobalLog()->ForceMechList->Mechs.front();
        const auto at = static_cast<size_t>(knob);

        if (InClassic())
        {
            const auto [top, bottom] = MCClassicTokens::MechBay::KnobRows[at];
            const auto [x, y] = OnFirstRow(MCMechBay::KnobAt(mech, knob), (top + bottom) / 2);
            StageDrag(x, y, MCClassicTokens::MechBay::UnitsLeft + (right ? MCMechBay::KnobRight : MCMechBay::KnobLeft),
                      y, LogisticsDragFrames);
            return;
        }

        constexpr std::array Sliders = {"armor", "structure", "engine"};
        constexpr int32_t Steps = MCMechBay::KnobRight - MCMechBay::KnobLeft;
        constexpr int32_t EngineSteps = MCMechBay::MostEngineHits;
        REQUIRE(MCRemadeTest::KeyOn(SwitchScreen(), Sliders[at], right ? SDL_SCANCODE_RIGHT : SDL_SCANCODE_LEFT,
                                    knob == MCMechBay::MCKnob::Engine ? EngineSteps : Steps));
    }

    /// <summary>The line of CLASSIC's weapon list <paramref name="line"/> on the first row.</summary>
    std::pair<int32_t, int32_t> WeaponLine(int32_t line)
    {
        constexpr int32_t ListX = MCClassicTokens::UnitRow::RowListLeft + 20;
        const int32_t lineHeight = GreenFont->Height() + MCClassicTokens::UnitRow::ListLineGap;
        return OnFirstRow(ListX, MCClassicTokens::UnitRow::RowListTop + line * lineHeight + lineHeight / 2);
    }

    /// <summary>The line of CLASSIC's weapon list <paramref name="line"/>, on the first row, dragged to the spares.</summary>
    void DragWeaponLine(int32_t line)
    {
        const auto [x, y] = WeaponLine(line);
        StageDrag(x, y, SparesX, SparesY, LogisticsDragFrames);
    }

    /// <summary>The master component named <paramref name="name"/>.</summary>
    uint8_t ComponentNamed(std::string_view name)
    {
        const auto found = std::ranges::find(MasterComponentList, name, &MCMasterComponent::Name);
        REQUIRE(found != MasterComponentList.end());
        return static_cast<uint8_t>(found - MasterComponentList.begin());
    }

    /// <summary>The weapon on the first line of CLASSIC's list of the first 'Mech, worked on: the same copy in both looks.</summary>
    MCOnPage FittedWeapon()
    {
        const MCLogMech& mech = *GlobalLog()->ForceMechList->Mechs.front();
        // The first line that isn't a heading.
        const MCClassicParts::MCWeaponLists lists = MCClassicParts::WeaponLists(mech);
        int32_t line = 0;

        while (line < lists.Lines && !MCClassicParts::CopyAtLine(mech, lists, line).has_value())
        {
            ++line;
        }

        const std::optional<MCClassicParts::MCListedCopy> copy = MCClassicParts::CopyAtLine(mech, lists, line);
        REQUIRE(copy.has_value());
        const std::vector<MCMechBay::MCFittedCopy> fitted = MCMechBay::FittedCopies(mech);
        const auto at =
            std::ranges::find_if(fitted, [&copy](const MCMechBay::MCFittedCopy& held)
                                 { return held.Item == copy->Item && held.Copy->ItemNum == copy->ItemNum; });
        REQUIRE(at != fitted.end());
        return {.Stage = WeaponLine(line), .Id = std::format("fit{}", at - fitted.begin())};
    }
}

namespace
{
    /// <summary>What the looks' script leaves after a step: each thing of the company by its place, and what it is.</summary>
    using MCPlanningState = std::vector<std::pair<std::string, std::string>>;

    /// <summary>FNV-1a of <paramref name="values"/>' bytes: a line of the log says many numbers in one.</summary>
    template <typename Range> uint32_t HashOf(const Range& values)
    {
        constexpr uint32_t Basis = 2166136261u;
        constexpr uint32_t Prime = 16777619u;
        uint32_t hash = Basis;

        for (const auto& value : values)
        {
            hash = (hash ^ static_cast<uint8_t>(value)) * Prime;
        }

        return hash;
    }

    std::string PilotText(int32_t row)
    {
        std::shared_ptr<MCLogWarrior> pilot;

        if (row >= 0)
        {
            GlobalLog()->AssignedWarriorList->GetWarriorInfo(row, pilot);
        }

        return std::format("{}={}", row, pilot != nullptr ? pilot->Callsign : "-");
    }

    std::string MechText(const MCLogMech& mech)
    {
        std::vector<uint8_t> armour;
        int32_t points = 0;

        for (const std::span<const MCLogMech::ArmorPoints> each :
             {std::span<const MCLogMech::ArmorPoints>(mech.Armor),
              std::span<const MCLogMech::ArmorPoints>(mech.Internals)})
        {
            for (const MCLogMech::ArmorPoints& location : each)
            {
                armour.push_back(location.CurArmor);
                points += location.CurArmor;
            }
        }

        std::string parts;
        size_t copies = 0;

        for (const MCMechBay::MCFittedCopy& copy : MCMechBay::FittedCopies(mech))
        {
            parts += std::format("{}:{} ", copy.Item->MasterID, copy.Copy->Hits);
            ++copies;
        }

        const std::shared_ptr<MCLogInventoryStat> engine = MCMechBay::EngineOf(mech);
        return std::format("{} list {} slot {} MechWarrior {} armour {} #{:08x} engine {} parts {} #{:08x}{}",
                           mech.FileName, mech.ListIndex, mech.SlotIndex, PilotText(mech.PilotIndex), points,
                           HashOf(armour), engine != nullptr ? engine->Hits : 0, copies, HashOf(parts),
                           mech.Deployed ? " deployed" : "");
    }

    /// <summary>A unit by where it stands: the force's or the spares', its row.</summary>
    std::string UnitText(const std::shared_ptr<MCLogPart>& unit)
    {
        const MCLogistics& logistics = *GlobalLog();
        const auto place = [&unit](const auto& list, std::string_view word) -> std::string
        {
            const auto found = std::ranges::find_if(list, [&unit](const auto& each) { return each == unit; });
            return found != list.end() ? std::format("{} {}", word, found - list.begin()) : std::string();
        };

        for (const std::string& at :
             {place(logistics.ForceMechList->Mechs, "force"), place(logistics.MechList->Mechs, "spare"),
              place(logistics.ForceVehicleList->Vehicles, "force vehicle"),
              place(logistics.VehicleList->Vehicles, "spare vehicle")})
        {
            if (!at.empty())
            {
                return at;
            }
        }

        return "-";
    }

    /// <summary>The company the logistics holds, as its save's bytes.</summary>
    std::vector<uint8_t> CompanyImage()
    {
        MCLogistics& logistics = *GlobalLog();
        MCCoopCompany company;
        company.SwapWith(logistics);
        std::expected<std::vector<uint8_t>, std::string> image = company.Image();
        company.SwapWith(logistics);
        REQUIRE(image.has_value());
        return std::move(*image);
    }

    /// <summary>
    /// The company as it stands: the points, every list in its own order with each thing's own number in it, the store's
    /// stock, the drop, and the company's save (a hash of its bytes).
    /// </summary>
    MCPlanningState CompanyNow()
    {
        MCLogistics& logistics = *GlobalLog();
        MCPlanningState state;
        const auto add = [&state](std::string key, std::string value)
        { state.emplace_back(std::move(key), std::move(value)); };
        add("points", std::to_string(ResourcePoints));

        for (const auto& [word, list] :
             {std::pair{"force", logistics.ForceMechList.get()}, std::pair{"spare", logistics.MechList.get()}})
        {
            for (size_t at = 0; at < list->Mechs.size(); ++at)
            {
                add(std::format("{} {}", word, at), MechText(*list->Mechs[at]));
            }
        }

        for (const auto& [word, list] : {std::pair{"force vehicle", logistics.ForceVehicleList.get()},
                                         std::pair{"spare vehicle", logistics.VehicleList.get()}})
        {
            for (size_t at = 0; at < list->Vehicles.size(); ++at)
            {
                const MCLogVehicle& vehicle = *list->Vehicles[at];
                add(std::format("{} {}", word, at),
                    std::format("{} list {} slot {}{}", vehicle.FileName, vehicle.ListIndex, vehicle.SlotIndex,
                                vehicle.Deployed ? " deployed" : ""));
            }
        }

        // (The row of one aboard is only the count of MechWarriors this game has made.)
        for (const auto& [word, list, rows] : {std::tuple{"aboard", logistics.AssignedWarriorList.get(), false},
                                               std::tuple{"spare MechWarrior", logistics.WarriorList.get(), true}})
        {
            for (size_t at = 0; at < list->Warriors.size(); ++at)
            {
                const MCLogWarrior& warrior = *list->Warriors[at];
                add(std::format("{} {}", word, at),
                    std::format("{}{}{}{}", warrior.Callsign, rows ? std::format(" list {}", warrior.ListIndex) : "",
                                warrior.Assigned ? " assigned" : "", warrior.Deployed ? " deployed" : ""));
            }
        }

        for (const auto& [word, list] : {std::pair{"spare part", logistics.ComponentInventory.get()},
                                         std::pair{"store part", logistics.PurchaseComponents.get()}})
        {
            for (const std::shared_ptr<MCLogInventoryItem>& item : list->Items)
            {
                if (item->Count != 0)
                {
                    add(std::format("{} {}", word, MasterComponentList[item->MasterID].Name),
                        std::format("x{} list {} row {}", item->Count, item->ListIndex, item->InventoryIndex));
                }
            }
        }

        for (const std::shared_ptr<MCPurMech>& mech : logistics.PurMechList->Mechs)
        {
            for (const std::unique_ptr<MCPurMechData>& data : mech->Variants)
            {
                if (data != nullptr)
                {
                    add(std::format("store {}", data->FileName), std::format("x{}", data->NumAvailable));
                }
            }
        }

        for (const std::shared_ptr<MCPurVehicle>& vehicle : logistics.PurVehicleList->Vehicles)
        {
            add(std::format("store {}", vehicle->Data->FileName), std::format("x{}", vehicle->Data->NumAvailable));
        }

        for (const std::shared_ptr<MCPurPilotData>& pilot : logistics.PurPilotList->Pilots)
        {
            add(std::format("store {}", pilot->FileName), std::format("status {}", pilot->Status));
        }

        std::string drop = std::format("{} tons:", CurDeployTonnage);

        for (size_t slot = 0; slot < MCDeploy::Slots; ++slot)
        {
            if (const std::shared_ptr<MCLogPart> unit = MCDeploy::SlotUnit(slot); unit != nullptr)
            {
                drop += std::format(" {}={}", slot, UnitText(unit));
            }
        }

        add("drop", drop);
        add("save", std::format("#{:08x}", HashOf(CompanyImage())));
        return state;
    }

    /// <summary><see cref="PageNow"/>'s keys.</summary>
    constexpr std::string_view WorkedOnKey = "worked on";
    constexpr std::string_view InHandKey = "in hand";

    /// <summary>What the page shown works on, and whether it holds something.</summary>
    MCPlanningState PageNow()
    {
        MCPlanningState state;
        MCCampaignScreen& screen = SwitchScreen();
        const MCOptionalRef<MCCampaignClassic> classic = screen.Classic();
        const bool briefing = screen.Tab() == MCPlanningTab::Briefing;

        if (screen.Tab() != MCPlanningTab::Purchasing)
        {
            state.emplace_back(WorkedOnKey,
                               UnitText(classic.has_value() ? (briefing ? classic->get().BoxUnit()
                                                                        : classic->get().MechBay().PickedUnit())
                                        : briefing          ? screen.PickedUnit()
                                                            : screen.Logistics().LabUnit()));
        }

        if (classic.has_value() ? classic->get().Holds() && classic->get().MessageWords().empty()
                                : screen.Logistics().Holds() || screen.Carried() != nullptr)
        {
            state.emplace_back(InHandKey, "yes");
        }

        return state;
    }

    /// <summary>The lines of <paramref name="now"/> that aren't <paramref name="before"/>'s, and the ones gone.</summary>
    std::string Changes(const MCPlanningState& before, const MCPlanningState& now)
    {
        const std::map<std::string, std::string> was(before.begin(), before.end());
        const std::map<std::string, std::string> is(now.begin(), now.end());
        std::string text;

        for (const auto& [key, value] : now)
        {
            if (const auto old = was.find(key); old == was.end() || old->second != value)
            {
                text += std::format("{}: {}\n", key, value);
            }
        }

        for (const auto& [key, value] : before)
        {
            if (!is.contains(key))
            {
                text += std::format("{}: gone\n", key);
            }
        }

        return text;
    }

    /// <summary>
    /// What a player hears and reads while a step goes: each sound asked for in its order (the same one asked twice in a
    /// frame is heard once: the second finds it playing), and each message as it's read.
    /// </summary>
    class MCSaid
    {
    public:
        MCSaid()
        {
            SoundSystem()->OnAsked = [this](const MCAskedSound& sound) { Hear(sound); };
        }

        ~MCSaid() { SoundSystem()->OnAsked = nullptr; }

        MCSaid(const MCSaid&) = delete;
        MCSaid& operator=(const MCSaid&) = delete;

        /// <summary>The words shown now: a message over the page, or MODERN's reason under a card.</summary>
        void Read()
        {
            if (const std::string words = Words(); !words.empty() && words != _Read)
            {
                _Text += std::format("says \"{}\"\n", words);
                _Read = words;
            }
        }

        /// <summary>What was heard and read since the last time.</summary>
        std::string Take()
        {
            _Read.clear();
            return std::exchange(_Text, std::string());
        }

        static std::string Words()
        {
            MCCampaignScreen& screen = SwitchScreen();

            if (const MCOptionalRef<MCCampaignClassic> classic = screen.Classic(); classic.has_value())
            {
                // (The box's words are 1998's bytes, as its font draws them.)
                return MCChatView::AsUtf8(classic->get().MessageWords());
            }

            if (const std::string words = MCTestGuest::DialogText(); !words.empty())
            {
                return words;
            }

            const auto why = std::ranges::find_if(screen.ReadyCards(), [](const MCCampaignScreen::MCCard& card)
                                                  { return !card.Why.empty(); });
            return why != screen.ReadyCards().end() ? why->Why : std::string();
        }

    private:
        void Hear(const MCAskedSound& sound)
        {
            const uint64_t now = dynamic_cast<const MCManualClock&>(MCGameContext::Current().Clock()).Nanoseconds();
            const std::string name = sound.Kind == MCAskedSound::MCKind::Interface ? std::format("{:#x}", sound.Id)
                                     : sound.Kind == MCAskedSound::MCKind::Betty
                                         ? std::format("Betty {}", sound.Id)
                                         : std::format("MechWarrior {}", sound.Id);

            if (now == _HeardAt && std::ranges::contains(_HeardNow, name))
            {
                return;
            }

            if (now != _HeardAt)
            {
                _HeardNow.clear();
            }

            _HeardAt = now;
            _HeardNow.push_back(name);
            _Text += std::format("sounds {}\n", name);
        }

        std::string _Text;
        std::string _Read;
        uint64_t _HeardAt = 0;
        std::vector<std::string> _HeardNow;
    };

    /// <summary>
    /// The campaign's way out by Escape noted for the log, not taken (CLASSIC's Escape with something in hand is the
    /// page's, so it leaves), while it stands.
    /// </summary>
    class MCLeavingNoted
    {
    public:
        MCLeavingNoted()
        {
            const MCOptionalRef<const MCScreenFlow::MCScreenKind> kind = MCScreenFlow::Kind(MCScreenFlow::Shown());
            REQUIRE(kind.has_value());
            _Kind = kind->get();
            MCScreenFlow::MCScreenKind noted = _Kind;
            noted.Leave = [this] { _Left = true; };
            MCScreenFlow::Register(std::move(noted));
        }

        ~MCLeavingNoted() { MCScreenFlow::Register(_Kind); }

        MCLeavingNoted(const MCLeavingNoted&) = delete;
        MCLeavingNoted& operator=(const MCLeavingNoted&) = delete;

        bool Take() { return std::exchange(_Left, false); }

    private:
        MCScreenFlow::MCScreenKind _Kind;
        bool _Left = false;
    };

    /// <summary>What the script's steps share: what a step hears and reads, said as it goes.</summary>
    struct MCScriptRun
    {
        MCSaid Said;
        MCLeavingNoted Leaving;
        MCScrollClock Clock;
    };

    /// <summary>
    /// A step of the script: what its player does, on what an earlier one left and what is made ready for it (the kind of
    /// goods shown, the company changed, the unit worked on, the first with none named), none of that in the log.
    /// </summary>
    struct MCScriptStep
    {
        std::string_view Name;
        std::function<void(MCScriptRun& run)> Act;
        std::optional<MCShelf> Shelf;
        std::function<void()> Ready;
        /// <summary>Whether it starts from the chapter's own company (the two looks left a step before differently).</summary>
        bool Afresh = false;
        std::function<MCOnPage()> WorkedOn;
    };

    /// <summary>
    /// A chapter of the script: a page, the company it starts with (every chapter from the same one, so a look's own
    /// difference in one doesn't carry over to the next), and its steps.
    /// </summary>
    struct MCScriptChapter
    {
        std::string_view Name;
        MCPlanningTab Page = MCPlanningTab::Purchasing;
        std::function<void()> SetUp;
        std::vector<MCScriptStep> Steps;
    };

    /// <summary>The force's 'Mechs the script keeps, and the points short of a REPAIR ALL's cost.</summary>
    constexpr size_t ScriptForce = 3;
    constexpr int32_t ShortPoints = 500;
    /// <summary>The hits a part of the first 'Mech is damaged by, its structure's points gone at each location, its engine's.</summary>
    constexpr uint8_t PartHits = 2;
    constexpr uint8_t StructureCut = 1;
    constexpr uint8_t EngineHits = 2;
    /// <summary>The first 'Mech's weapons the refit's steps damage.</summary>
    constexpr size_t DamagedParts = 2;

    /// <summary>All the first 'Mech's weapons, however many are on it (the co-op test's has one taken out).</summary>
    constexpr size_t EveryWeapon = std::numeric_limits<size_t>::max();

    /// <summary>The first 'Mech's first weapons, <paramref name="most"/> of them, damaged as a battle leaves them.</summary>
    void DamageParts(size_t most = DamagedParts)
    {
        size_t damaged = 0;

        for (const MCMechBay::MCFittedCopy& copy : MCMechBay::FittedCopies(*GlobalLog()->ForceMechList->Mechs.front()))
        {
            if (damaged < most && IsWeapon(MasterComponentList[copy.Item->MasterID].Form))
            {
                copy.Copy->Hits = PartHits;
                ++damaged;
            }
        }

        REQUIRE(damaged >= DamagedParts);
        MCDeploy::Changed();
    }

    /// <summary>A spare for each of the first 'Mech's damaged parts.</summary>
    void SpareEachDamaged()
    {
        for (const MCMechBay::MCFittedCopy& copy : MCMechBay::FittedCopies(*GlobalLog()->ForceMechList->Mechs.front()))
        {
            if (copy.Copy->Hits != 0)
            {
                ++MCMechBay::AddSpare(copy.Item->MasterID)->Count;
            }
        }

        GlobalLog()->ReIndexInventory();
        MCDeploy::Changed();
    }

    /// <summary>No spare parts.</summary>
    void NoSpareParts()
    {
        for (const std::shared_ptr<MCLogInventoryItem>& spare : GlobalLog()->ComponentInventory->Items)
        {
            spare->Count = 0;
        }

        GlobalLog()->ReIndexInventory();
    }

    /// <summary>The spares one part alone: the heaviest weapon there is.</summary>
    void HeavySpareOnly()
    {
        NoSpareParts();
        uint8_t heaviest = 0;

        for (size_t part = 0; part < MasterComponentList.size(); ++part)
        {
            const auto id = static_cast<uint8_t>(part);

            if (IsWeapon(MasterComponentList[part].Form) &&
                (!IsWeapon(MasterComponentList[heaviest].Form) ||
                 MCMechBay::FittedTons(id) > MCMechBay::FittedTons(heaviest)))
            {
                heaviest = id;
            }
        }

        MCMechBay::AddSpare(heaviest)->Count = 1;
        GlobalLog()->ReIndexInventory();
        MCDeploy::Changed();
    }

    /// <summary>One of the store's MechWarriors not yet in it put up for hire.</summary>
    void MechWarriorForHire()
    {
        const std::vector<std::shared_ptr<MCPurPilotData>>& pilots = GlobalLog()->PurPilotList->Pilots;
        const auto hire = std::ranges::find(pilots, MCPurPilotData::OffShop, &MCPurPilotData::Status);
        REQUIRE(hire != pilots.end());
        (*hire)->Status = MCPurPilotData::ForHire;
    }

    /// <summary>The store's first vehicle bought for nothing, and its first 'Mech.</summary>
    void OwnSpareVehicle()
    {
        MCStore::BuyVehicles(*GlobalLog()->PurVehicleList->Vehicles.front(), 1, 0);
    }

    void OwnSpareMech()
    {
        MCStore::BuyMechs(*GlobalLog()->PurMechList->Mechs.front(), 1, 0);
    }

    /// <summary>The force as many units as it takes, vehicles, and a spare vehicle besides.</summary>
    void FillForce()
    {
        MCLogistics& logistics = *GlobalLog();

        do
        {
            OwnSpareVehicle();
        } while (MCMechBay::JoinForce(*logistics.VehicleList->Vehicles.front()));

        logistics.NumberHoldings();
        MCDeploy::Changed();
    }

    /// <summary>The 'MECH BAY's chapter's spares: a 'Mech, a vehicle and a MechWarrior; its first 'Mech as a battle left it.</summary>
    void SetUpMechBay()
    {
        MCLogistics& logistics = *GlobalLog();
        OwnSpareMech();
        OwnSpareVehicle();
        const auto hire =
            std::ranges::find(logistics.PurPilotList->Pilots, MCPurPilotData::ForHire, &MCPurPilotData::Status);
        REQUIRE(hire != logistics.PurPilotList->Pilots.end());
        MCStore::HirePilot(**hire, 0);
        MCLogMech& first = *logistics.ForceMechList->Mechs.front();

        for (MCLogMech::ArmorPoints& points : first.Armor)
        {
            points.CurArmor = static_cast<uint8_t>(points.CurArmor - std::min(points.CurArmor, SwitchArmourCut));
        }

        for (MCLogMech::ArmorPoints& points : first.Internals)
        {
            // (A location keeps a point: one at none is destroyed.)
            points.CurArmor = std::max<uint8_t>(points.CurArmor, StructureCut + 1) - StructureCut;
        }

        const std::shared_ptr<MCLogInventoryStat> engine = MCMechBay::EngineOf(first);
        REQUIRE(engine != nullptr);
        engine->Hits = EngineHits;
        MCMechBay::PlaceKnobs(first);
        first.TakeArrivalState();
    }

    /// <summary>The first 'Mech's MechWarrior out of it, to the spares.</summary>
    void EmptyFirst()
    {
        if (MCMechBay::PilotOut(*GlobalLog()->ForceMechList->Mechs.front()) != nullptr)
        {
            GlobalLog()->NumberPilots();
        }
    }

    using MCScriptAct = std::function<void(MCScriptRun&)>;

    /// <summary>Escape with what <paramref name="from"/> starts in hand over nothing, then the button let go there.</summary>
    MCScriptAct EscapeCarrying(const MCOnPage& from)
    {
        return [from](MCScriptRun&)
        {
            const MCOnPage& nowhere = SwitchScreen().Tab() == MCPlanningTab::Briefing ? BriefingMap : Nowhere;
            Drag(from, nowhere, false);
            RealKey(SDL_SCANCODE_ESCAPE);
            LetGo(nowhere);
        };
    }

    MCScriptAct Dragged(const MCOnPage& from, const MCOnPage& to)
    {
        return [from, to](MCScriptRun&) { Drag(from, to); };
    }

    MCScriptAct Clicked(const MCOnPage& at)
    {
        return [at](MCScriptRun&) { Click(at); };
    }

    MCScriptAct RightClicked(const MCOnPage& at)
    {
        return [at](MCScriptRun&) { RightClick(at); };
    }

    /// <summary>What <paramref name="from"/> starts let go on the other side, its deal's count up by <paramref name="more"/>, OK.</summary>
    MCScriptAct Dealt(const MCOnPage& from, const MCOnPage& to, int32_t more = 0)
    {
        return [from, to, more](MCScriptRun&)
        {
            Drag(from, to);

            for (int32_t press = 0; press < more; ++press)
            {
                Click(DealMore);
            }

            Click(DealOk);
        };
    }

    std::vector<MCScriptStep> PurchasingSteps()
    {
        const MCScriptAct buy = Dragged(StoreRow, InventoryColumn);
        const auto entered = [](const MCOnPage& at, int32_t more)
        {
            return [at, more](MCScriptRun&)
            {
                RightClick(at);

                for (int32_t press = 0; press < more; ++press)
                {
                    Click(DealMore);
                }

                RealKey(SDL_SCANCODE_RETURN);
            };
        };

        const auto pastEnds = [](MCScriptRun&)
        {
            Drag(StoreRow, InventoryColumn);

            for (const MCOnPage& arrow : {DealMore, DealFewer})
            {
                for (int32_t press = 0; press < SwitchStock; ++press)
                {
                    Click(arrow);
                }
            }

            Click(DealCancel);
        };

        const auto thenKey = [](const MCOnPage& from, const MCOnPage& to, SDL_Scancode key)
        {
            return [from, to, key](MCScriptRun&)
            {
                Drag(from, to);
                RealKey(key);
            };
        };

        const auto cancelled = [](MCScriptRun&)
        {
            Drag(SpareUnit, StoreColumn);
            Click(DealCancel);
        };

        const auto missionsOwn = [] { GlobalLog()->MechList->Mechs.front()->Required = true; };
        const auto noPoints = [] { ResourcePoints = 0; };
        const auto points = [] { ResourcePoints = SwitchPoints; };
        const auto noneLeft = [points]
        {
            points();
            MCTestGame::StockStore(0);
        };

        const auto oneShort = [points]
        {
            points();
            MCTestGame::StockStore(SwitchStock);
            MCTestGame::OwnUnits(OriginalMaxUnits - 1);
            GlobalLog()->NumberHoldings();
        };

        using enum MCShelf;

        return {
            {"a 'Mech bought", Dealt(StoreRow, InventoryColumn), Mechs},
            {"two more bought, right button, arrow and Enter", entered(StoreRow, 1), Mechs},
            {"a buy's count past its most and under one, then cancelled", pastEnds, Mechs},
            {"a buy left with Escape", thenKey(StoreRow, InventoryColumn, SDL_SCANCODE_ESCAPE), Mechs},
            {"a store 'Mech let go back on the store", Dragged(StoreRow, StoreColumn), Mechs},
            {"a store 'Mech let go nowhere", Dragged(StoreRow, Nowhere), Mechs},
            {"Escape with a store 'Mech in hand", EscapeCarrying(StoreRow), Mechs},
            {"a 'Mech sold", Dealt(SpareUnit, StoreColumn), Mechs},
            {"a 'Mech sold, right button and Enter", entered(SpareUnit, 0), Mechs},
            {"a sale cancelled", cancelled, Mechs},
            {"a spare 'Mech let go back in INVENTORY", Dragged(SpareUnit, InventoryColumn), Mechs},
            {"a spare 'Mech let go nowhere", Dragged(SpareUnit, Nowhere), Mechs},
            {"Escape with a spare 'Mech in hand", EscapeCarrying(SpareUnit), Mechs},
            {"the mission's own 'Mech not sold", Dragged(SpareUnit, StoreColumn), Mechs, missionsOwn},
            {"a vehicle bought", Dealt(StoreRow, InventoryColumn), Vehicles},
            {"the vehicle sold", Dealt(SpareUnit, StoreColumn), Vehicles},
            {"three of a part bought", Dealt(StoreRow, InventoryColumn, 2), Components},
            {"two of the part sold", Dealt(SpareGood, StoreColumn, 1), Components},
            {"Escape with a spare part in hand", EscapeCarrying(SpareGood), Components},
            {"the last of the part sold", Dealt(SpareGood, StoreColumn), Components},
            {"a MechWarrior hired", Dealt(StoreRow, InventoryColumn), Pilots},
            {"Escape with a spare MechWarrior in hand", EscapeCarrying(SpareGood), Pilots},
            {"a MechWarrior let go nowhere", Dragged(SpareGood, Nowhere), Pilots},
            {"the MechWarrior dismissed", Dealt(SpareGood, StoreColumn), Pilots},
            {"no points for a 'Mech", buy, Mechs, noPoints},
            {"no points for a vehicle", buy, Vehicles, noPoints},
            {"no points for a part", buy, Components, noPoints},
            {"no points for a MechWarrior", buy, Pilots, MechWarriorForHire},
            {"a 'Mech none are left of", buy, Mechs, noneLeft},
            {"a vehicle none are left of", buy, Vehicles, noneLeft},
            {"a part none are left of", buy, Components, noneLeft},
            {"a 'Mech none are left of, and no points", buy, Mechs, noPoints},
            {"a buy that takes the units to their limit", Dealt(StoreRow, InventoryColumn), Mechs, oneShort},
            {"a 'Mech with no room for a unit", buy, Mechs},
            {"a vehicle with no room for a unit", buy, Vehicles},
            {"a 'Mech with no room and no points", buy, Mechs, noPoints},
        };
    }

    /// <summary>The 'MECH BAY's units in and out of the force.</summary>
    std::vector<MCScriptStep> ForceSteps()
    {
        const auto vehicleOut = [](MCScriptRun&) { Drag(FirstForceVehicle(), InventoryColumn); };
        const auto vehicleOutRight = [](MCScriptRun&) { RightClick(FirstForceVehicle()); };
        const auto clickVehicle = [](MCScriptRun&) { Click(FirstForceVehicle()); };
        const auto second = [] { return ForceUnit(1); };
        const auto joinedVehicle = []
        {
            REQUIRE(MCMechBay::JoinForce(*GlobalLog()->VehicleList->Vehicles.front()));
            GlobalLog()->NumberHoldings();
        };

        // A whole 'Mech first in the force, then the damaged one worked on.
        const auto joined = []
        {
            MCMechBay::JoinForce(*GlobalLog()->MechList->Mechs.front());
            GlobalLog()->NumberHoldings();
        };

        using enum MCShelf;

        return {
            {"the second 'Mech worked on", Clicked(ForceUnit(1)), Mechs},
            {"the first 'Mech worked on", Clicked(ForceUnit(0)), Mechs, {}, false, second},
            {"a 'Mech into the force", Dragged(SpareUnit, ForceUnit(0)), Mechs},
            {"the 'Mech out of it", Dragged(ForceUnit(0), InventoryColumn), Mechs},
            {"a 'Mech into the force, right button", RightClicked(SpareUnit), Mechs},
            {"the 'Mech out of it, right button", RightClicked(ForceUnit(0)), Mechs},
            {"a spare 'Mech let go nowhere", Dragged(SpareUnit, Nowhere), Mechs},
            {"Escape with a spare 'Mech in hand", EscapeCarrying(SpareUnit), Mechs},
            {"a force 'Mech let go nowhere", Dragged(ForceUnit(0), Nowhere), Mechs},
            {"Escape with a force 'Mech in hand", EscapeCarrying(ForceUnit(0)), Mechs},
            {"a vehicle into the force", Dragged(SpareUnit, ForceUnit(0)), Vehicles},
            {"the vehicle out of it", vehicleOut, Vehicles, {}, false, FirstForceVehicle},
            {"a vehicle into the force, right button", RightClicked(SpareUnit), Vehicles},
            {"the vehicle out of it, right button", vehicleOutRight, Vehicles, {}, false, FirstForceVehicle},
            {"Escape with a spare vehicle in hand", EscapeCarrying(SpareUnit), Vehicles},
            {"a 'Mech into a full force", Dragged(SpareUnit, ForceUnit(0)), Mechs, FillForce},
            {"a vehicle into a full force", Dragged(SpareUnit, ForceUnit(0)), Vehicles},
            {"the 'Mech over the one worked on out", Dragged(ForceUnit(0), InventoryColumn), Mechs, joined, true,
             second},
            {"a 'Mech with its MechWarrior out of the force",
             Dragged(ForceUnit(1), InventoryColumn),
             Mechs,
             {},
             true,
             second},
            {"a 'Mech not worked on out of the force", Dragged(ForceUnit(1), InventoryColumn), Mechs, {}, true},
            {"a 'Mech not worked on, right button", RightClicked(ForceUnit(1)), Mechs, {}, true},
            {"a vehicle not worked on clicked", clickVehicle, Vehicles, joinedVehicle, true},
            {"a vehicle not worked on out of the force", vehicleOut, Vehicles, {}},
        };
    }

    /// <summary>Its MechWarriors in and out of the 'Mechs.</summary>
    std::vector<MCScriptStep> BoardingSteps()
    {
        using enum MCShelf;

        return {
            {"a 'Mech's MechWarrior out", Dragged(ForcePilot(0), InventoryColumn), Pilots},
            {"a MechWarrior aboard the empty 'Mech", Dragged(SpareGood, ForceUnit(0)), Pilots},
            {"a 'Mech's MechWarrior out, right button", RightClicked(ForcePilot(0)), Pilots},
            {"a MechWarrior aboard the 'Mech worked on, right button", RightClicked(SpareGood), Pilots},
            {"a 'Mech's MechWarrior let go nowhere", Dragged(ForcePilot(0), Nowhere), Pilots},
            {"Escape with a 'Mech's MechWarrior in hand", EscapeCarrying(ForcePilot(0)), Pilots},
            {"a spare MechWarrior let go nowhere", Dragged(SpareGood, Nowhere), Pilots, EmptyFirst},
            {"Escape with a spare MechWarrior in hand", EscapeCarrying(SpareGood), Pilots, EmptyFirst},
            {"a MechWarrior aboard a 'Mech with one", Dragged(SpareGood, ForceUnit(0)), Pilots, {}, true},
            {"a 'Mech's MechWarrior let go on another 'Mech", Dragged(ForcePilot(0), ForceUnit(1)), Pilots, {}, true},
            {"the MechWarrior of a 'Mech not worked on out", Dragged(ForcePilot(1), InventoryColumn), Pilots, {}, true},
            {"the MechWarrior of a 'Mech not worked on clicked", Clicked(ForcePilot(1)), Pilots, {}, true},
        };
    }

    /// <summary>Its parts on and off the 'Mech worked on, its repairs and its refits.</summary>
    std::vector<MCScriptStep> PartsSteps()
    {
        const auto weaponTo = [](const MCOnPage& to) { return [to](MCScriptRun&) { Drag(FittedWeapon(), to); }; };
        const auto offThenNowhere = [weaponTo](MCScriptRun& run)
        {
            weaponTo(InventoryColumn)(run);
            Drag(SpareGood, Nowhere);
        };

        const auto slid = [](MCMechBay::MCKnob knob, bool right)
        { return [knob, right](MCScriptRun&) { SlideKnob(knob, right); }; };
        const auto refitThen = [](SDL_Scancode key)
        {
            return [key](MCScriptRun& run)
            {
                Click(RefitAllOf(0));
                run.Said.Read();
                RealKey(key);
            };
        };

        const auto points = [] { ResourcePoints = SwitchPoints; };
        const auto damagedNoSpares = []
        {
            NoSpareParts();
            DamageParts();
        };

        const auto damagedWithSpares = [damagedNoSpares]
        {
            damagedNoSpares();
            SpareEachDamaged();
        };

        const auto damagedNoneSold = [damagedNoSpares]
        {
            damagedNoSpares();
            MCTestGame::StockStore(0);
        };

        const auto damagedOneSold = [damagedNoSpares]
        {
            damagedNoSpares();
            MCTestGame::StockStore(1);
        };

        const auto damagedNoPacksSold = []
        {
            NoSpareParts();
            DamageParts(EveryWeapon);

            for (const std::shared_ptr<MCLogInventoryItem>& part : GlobalLog()->PurchaseComponents->Items)
            {
                if (part->MasterID == ComponentNamed("SR Missile Pack"))
                {
                    part->Count = 0;
                }
            }
        };

        const auto damagedShort = [damagedNoSpares]
        {
            damagedNoSpares();
            ResourcePoints = ShortPoints;
        };

        const auto second = [] { return ForceUnit(1); };

        using enum MCMechBay::MCKnob;
        constexpr MCShelf Parts = MCShelf::Components;

        return {
            {"a weapon off", weaponTo(InventoryColumn), Parts},
            {"the weapon on again", Dragged(SpareGood, ForceUnit(0)), Parts},
            {"a weapon let go nowhere", weaponTo(Nowhere), Parts},
            {"Escape with a weapon in hand", [](MCScriptRun& run) { EscapeCarrying(FittedWeapon())(run); }, Parts},
            {"a weapon off, then let go nowhere", offThenNowhere, Parts},
            {"Escape with a spare part in hand", EscapeCarrying(SpareGood), Parts},
            {"the part on, right button", RightClicked(SpareGood), Parts},
            {"a part too heavy for the 'Mech", Dragged(SpareGood, ForceUnit(0)), Parts, HeavySpareOnly},
            {"the armour's slider to its end", slid(Armor, true), Parts},
            {"the armour's slider back", slid(Armor, false), Parts},
            {"the structure's slider to its end", slid(Internal, true), Parts},
            {"the structure's slider back", slid(Internal, false), Parts},
            {"the engine's slider to its end", slid(Engine, true), Parts},
            {"the engine's slider back", slid(Engine, false), Parts},
            {"REPAIR ALL short of points", Clicked(RepairAllOf(0)), Parts, [] { ResourcePoints = ShortPoints; }},
            {"REPAIR ALL", Clicked(RepairAllOf(0)), Parts, points, true},
            {"REFIT ALL with a spare for each", Clicked(RefitAllOf(0)), Parts, damagedWithSpares},
            {"REFIT ALL with no spares, cancelled", refitThen(SDL_SCANCODE_ESCAPE), Parts, damagedNoSpares},
            {"REFIT ALL with no spares, answered yes", refitThen(SDL_SCANCODE_RETURN), Parts, damagedNoSpares},
            {"REFIT ALL with none in the store, cancelled", refitThen(SDL_SCANCODE_ESCAPE), Parts, damagedNoneSold,
             true},
            {"REFIT ALL with none in the store, answered yes", refitThen(SDL_SCANCODE_RETURN), Parts, damagedNoneSold,
             true},
            {"REFIT ALL with one of two in the store, answered yes", refitThen(SDL_SCANCODE_RETURN), Parts,
             damagedOneSold, true},
            {"REFIT ALL with its Laser in the store and no missile packs, answered yes", refitThen(SDL_SCANCODE_RETURN),
             Parts, damagedNoPacksSold, true},
            {"REFIT ALL short of the store's price, cancelled", refitThen(SDL_SCANCODE_ESCAPE), Parts, damagedShort,
             true},
            {"REFIT ALL short of the store's price, answered yes", refitThen(SDL_SCANCODE_RETURN), Parts, damagedShort,
             true},
            {"REPAIR ALL on a 'Mech not worked on", Clicked(RepairAllOf(0)), Parts, {}, true, second},
            {"REFIT ALL on a 'Mech not worked on, a spare for each", Clicked(RefitAllOf(0)), Parts, damagedWithSpares,
             true, second},
        };
    }

    /// <summary>The drop as a step of BRIEFING's finds it: the force's 'Mechs, in its order, in <paramref name="slots"/>.</summary>
    std::function<void()> DropIn(std::vector<size_t> slots)
    {
        return [slots = std::move(slots)]
        {
            for (size_t slot = 0; slot < MCDeploy::Slots; ++slot)
            {
                MCDeploy::TakeOut(slot);
            }

            const std::vector<std::shared_ptr<MCLogMech>>& force = GlobalLog()->ForceMechList->Mechs;
            REQUIRE(slots.size() < force.size());

            for (size_t at = 0; at < slots.size(); ++at)
            {
                REQUIRE(MCDeploy::Lift(*force[at]) == MCDeploy::MCRefusal::None);
                REQUIRE(MCDeploy::Place(*force[at], slots[at]) == MCDeploy::MCRefusal::None);
            }
        };
    }

    std::vector<MCScriptStep> BriefingSteps()
    {
        const auto sentHolding = [](SDL_Scancode key)
        {
            return [key](MCScriptRun&)
            {
                RealKeyEvent(key, true, SDL_KMOD_NONE);
                RightClick(ReadyCard(0));
                RealKeyEvent(key, false, SDL_KMOD_NONE);
            };
        };

        const auto heavy = [](const std::function<void()>& act)
        {
            const int32_t most = std::exchange(MaxDeployTonnage, 1);
            MCDeploy::Changed();
            act();
            MaxDeployTonnage = most;
            MCDeploy::Changed();
        };

        const auto damagedEngine = [](MCScriptRun&)
        {
            const std::shared_ptr<MCLogPart> unit = MCDeploy::ReadyUnits().front();
            const std::shared_ptr<MCLogInventoryStat> engine =
                MCMechBay::EngineOf(static_cast<const MCLogMech&>(*unit));
            REQUIRE(engine != nullptr);
            engine->Hits = 1;
            Drag(ReadyCard(0), DropSlot(1));
            engine->Hits = 0;
        };

        const auto noSlotOpen = [](MCScriptRun&)
        {
            // The first slot, filled, the only one the player can fill.
            auto& open = GlobalLog()->LocalDropSlot;
            const auto were = open;
            open.fill(false);
            open.front() = true;
            RightClick(ReadyCard(0));
            open = were;
        };

        constexpr size_t SecondGroup = MCDeploy::GroupSlots;

        const auto tooHeavy = [heavy](const MCScriptAct& act)
        { return [heavy, act](MCScriptRun& run) { heavy([&] { act(run); }); }; };
        const auto tooManyUnits = []
        {
            DropIn({0})();
            MCTestGame::OwnUnits(OriginalMaxUnits + 1);
        };

        const MCScriptAct begin = Clicked(BeginMission);
        const MCScriptAct first = Dragged(ReadyCard(0), DropSlot(0));

        return {
            {"BEGIN MISSION with nothing in the drop", begin, {}, DropIn({})},
            {"a ready 'Mech clicked", Clicked(ReadyCard(1)), {}, DropIn({})},
            {"a ready 'Mech into a slot", first, {}, DropIn({})},
            {"a ready one onto another", first, {}, DropIn({0})},
            {"a slot's moved to another slot", Dragged(DropSlot(0), DropSlot(1)), {}, DropIn({0})},
            {"one slot's onto another's", Dragged(DropSlot(0), DropSlot(1)), {}, DropIn({0, 1})},
            {"a slot's let go back in its slot", Dragged(DropSlot(0), DropSlot(0)), {}, DropIn({0, 1})},
            {"a ready one sent, right button", RightClicked(ReadyCard(0)), {}, DropIn({})},
            {"a ready one sent holding 1", sentHolding(SDL_SCANCODE_1), {}, DropIn({0})},
            {"a ready one sent holding 2", sentHolding(SDL_SCANCODE_2), {}, DropIn({})},
            {"a ready one sent holding 3", sentHolding(SDL_SCANCODE_3), {}, DropIn({})},
            {"a ready one let go nowhere", Dragged(ReadyCard(0), BriefingMap), {}, DropIn({})},
            {"a ready one let go back in READY AREA", Dragged(ReadyCard(0), ReadyArea), {}, DropIn({})},
            {"Escape with a ready one in hand", EscapeCarrying(ReadyCard(0)), {}, DropIn({})},
            {"a slot's let go nowhere", Dragged(DropSlot(1), BriefingMap), {}, DropIn({0, 1})},
            {"Escape with a slot's in hand", EscapeCarrying(DropSlot(1)), {}, DropIn({0, 1})},
            {"a slot's back to READY AREA", Dragged(DropSlot(0), ReadyArea), {}, DropIn({0, 1})},
            {"a slot's sent back, right button", RightClicked(DropSlot(SecondGroup)), {}, DropIn({0, SecondGroup})},
            {"one too heavy into a slot", tooHeavy(first), {}, DropIn({})},
            {"one too heavy sent, right button", tooHeavy(RightClicked(ReadyCard(0))), {}, DropIn({})},
            {"one too heavy onto another", tooHeavy(first), {}, DropIn({0})},
            {"one with a damaged engine", damagedEngine, {}, DropIn({})},
            {"one sent with no slot open", noSlotOpen, {}, DropIn({0})},
            {"BEGIN MISSION with the drop too heavy", tooHeavy(begin), {}, DropIn({0})},
            {"BEGIN MISSION with more units than allowed", begin, {}, tooManyUnits},
        };
    }

    std::vector<MCScriptChapter> LooksScript()
    {
        return {
            {"PURCHASING", MCPlanningTab::Purchasing, {}, PurchasingSteps()},
            {"the 'MECH BAY's force", MCPlanningTab::MechBay, SetUpMechBay, ForceSteps()},
            {"the 'MECH BAY's MechWarriors", MCPlanningTab::MechBay, SetUpMechBay, BoardingSteps()},
            {"the 'MECH BAY's parts and repairs", MCPlanningTab::MechBay, SetUpMechBay, PartsSteps()},
            {"BRIEFING", MCPlanningTab::Briefing, [] { GlobalLog()->LocalDropSlot.fill(true); }, BriefingSteps()},
        };
    }

    /// <summary>The company every chapter starts from made the logistics': its save's bytes.</summary>
    std::vector<uint8_t> StartingCompany()
    {
        MCLogistics& logistics = *GlobalLog();
        ResourcePoints = SwitchPoints;
        MCTestGame::StockStore(SwitchStock);

        // The force three 'Mechs, the company's spares none (what is bought is the first), a MechWarrior for hire.
        while (logistics.ForceMechList->Mechs.size() > ScriptForce)
        {
            static_cast<void>(MCMechBay::LeaveForce(*logistics.ForceMechList->Mechs.back()));
        }

        while (!logistics.ForceVehicleList->Vehicles.empty())
        {
            MCMechBay::LeaveForce(*logistics.ForceVehicleList->Vehicles.back());
        }

        logistics.MechList->Clear();
        logistics.VehicleList->Vehicles.clear();
        logistics.WarriorList->Warriors.clear();

        for (const std::shared_ptr<MCLogInventoryItem>& spare : logistics.ComponentInventory->Items)
        {
            spare->Count = 0;
        }

        MechWarriorForHire();
        logistics.NumberHoldings();
        logistics.ReIndexInventory();
        return CompanyImage();
    }

    /// <summary>Which look does step <c>step</c>.</summary>
    using MCLookOf = std::function<bool(size_t step)>;

    /// <summary>Longer than a refusal's reason shows under its card: none left from a step before.</summary>
    constexpr double ReasonGoneSeconds = 10.0;

    /// <summary>The company <paramref name="image"/> holds (its store with it) made the logistics', as the chapter starts.</summary>
    void StartCompany(std::span<const uint8_t> image, const MCScriptChapter& chapter)
    {
        std::expected<MCCoopCompany, std::string> company = MCCoopCompany::FromImage(image);
        REQUIRE(company.has_value());
        company->SwapWith(*GlobalLog());

        if (chapter.SetUp)
        {
            chapter.SetUp();
        }

        GlobalLog()->NumberHoldings();
        GlobalLog()->ReIndexInventory();
        MCDeploy::CountTons();
        MCDeploy::Changed();
    }

    /// <summary>What a step did: to the company, to its page, and what its player heard and read.</summary>
    struct MCStepLog
    {
        std::string Company;
        std::string Page;
        std::string Said;

        std::string Text() const { return Company + Page + Said; }
    };

    /// <summary>The step ready to do, in the look shown: its company, its goods shown, the 'MECH BAY on its first 'Mech.</summary>
    void ReadyStep(std::span<const uint8_t> image, const MCScriptChapter& chapter, const MCScriptStep& step)
    {
        if (step.Afresh)
        {
            StartCompany(image, chapter);
            MCTestGame::RunFrame(Frame);
        }

        if (step.Shelf.has_value())
        {
            OpenShelf(chapter.Page, *step.Shelf);
        }

        if (step.Ready)
        {
            step.Ready();
            MCDeploy::Changed();
            MCTestGame::RunFrame(Frame);
        }

        if (chapter.Page == MCPlanningTab::MechBay)
        {
            static_cast<void>(WorkOnFirst());
        }

        if (step.WorkedOn)
        {
            Click(step.WorkedOn());
        }

        MCTestGame::RunFrame(Frame);
    }

    /// <summary>
    /// The chapter <paramref name="chapter"/> from the company <paramref name="image"/> holds, each step in the look <paramref
    /// name="classicAt"/> names: what each did. <paramref name="after"/> is called as each step is done.
    /// </summary>
    std::vector<MCStepLog> PlayChapter(std::span<const uint8_t> image, const MCScriptChapter& chapter,
                                       const MCLookOf& classicAt, const std::function<void()>& after = {})
    {
        const auto showPage = [](MCPlanningTab page)
        {
            SwitchScreen().ChooseTab(page);
            SettleSales();
        };

        // Another page meanwhile: the chapter's opens afresh on its own company.
        showPage(chapter.Page == MCPlanningTab::Briefing ? MCPlanningTab::MechBay : MCPlanningTab::Briefing);
        StartCompany(image, chapter);
        showPage(chapter.Page);

        MCScriptRun run;
        std::vector<MCStepLog> logs;
        logs.reserve(chapter.Steps.size());

        for (size_t at = 0; at < chapter.Steps.size(); ++at)
        {
            const MCScriptStep& step = chapter.Steps[at];
            const bool classic = classicAt(at);
            const MCTest::Scope scope(
                std::format("{}: {}, {}", chapter.Name, step.Name, classic ? "CLASSIC" : "MODERN"));
            SwitchTo(classic);
            ReadyStep(image, chapter, step);

            if (!MCSaid::Words().empty())
            {
                run.Clock.Run(ReasonGoneSeconds);
            }

            static_cast<void>(run.Said.Take());
            const MCPlanningState company = CompanyNow();
            const MCPlanningState page = PageNow();
            step.Act(run);
            // A frame for the change, then the next look has it at once.
            MCTestGame::RunFrame(Frame);
            run.Said.Read();
            logs.push_back({.Company = Changes(company, CompanyNow()),
                            .Page = Changes(page, PageNow()),
                            .Said = run.Said.Take() + (run.Leaving.Take() ? "leaves the campaign\n" : "")});

            // Read, and put away.
            if (!MCSaid::Words().empty())
            {
                RealKey(SDL_SCANCODE_ESCAPE);
                SettleSales();
                static_cast<void>(run.Leaving.Take());
            }

            if (after)
            {
                after();
            }
        }

        return logs;
    }

    /// <summary>ClassicLooksLog.h round its steps.</summary>
    constexpr std::string_view LooksLogHead = R"(#pragma once

#include <array>
#include <string_view>

// What each planning page's step changed, sounded and said, as game: "buys, sales, repairs, refits and the drop come out
// as recorded whichever look does each" (ClassicTests.cpp) checks it. Recorded from 0.9.4, before the two looks' rules
// were made one; a step whose text has changed since changed on purpose. Written afresh with that test's --looks-log.
namespace MCLooksLog
{
    struct MCStep
    {
        std::string_view Chapter;
        std::string_view Name;
        std::string_view Modern;
        /// <summary>CLASSIC's, or <see cref="SameAsModern"/>.</summary>
        std::string_view Classic;
    };

    inline constexpr std::string_view SameAsModern = "=";

    // clang-format off
    inline constexpr auto Steps = std::to_array<MCStep>({
)";
    constexpr std::string_view LooksLogFoot = R"(    });
    // clang-format on
}
)";

    /// <summary>--looks-log &lt;file&gt;: ClassicLooksLog.h written from what each look does now, <paramref name="file"/>.</summary>
    void WriteLooksLog(const std::filesystem::path& file, const std::vector<MCScriptChapter>& script,
                       const std::vector<std::array<std::vector<MCStepLog>, 2>>& logs)
    {
        std::ofstream out(file, std::ios::binary);
        REQUIRE(out.good());
        out << LooksLogHead;

        for (size_t chapter = 0; chapter < script.size(); ++chapter)
        {
            const auto& [modern, classic] = logs[chapter];

            for (size_t step = 0; step < modern.size(); ++step)
            {
                const std::string text = modern[step].Text();
                const std::string other = classic[step].Text();
                out << std::format("        {{\"{}\", \"{}\",\n         R\"({})\",\n         {}}},\n",
                                   script[chapter].Name, script[chapter].Steps[step].Name, text,
                                   text == other ? "SameAsModern" : std::format("R\"({})\"", other));
            }
        }

        out << LooksLogFoot;
        std::cout << std::format("  {} written\n", file.string());
    }

    /// <summary>
    /// What ClassicLooksLog.h has for each step of <paramref name="script"/> in the look <paramref name="classic"/>, a
    /// chapter's steps together: the very script, or the test fails.
    /// </summary>
    std::vector<std::vector<std::string_view>> RecordedLog(const std::vector<MCScriptChapter>& script, bool classic)
    {
        std::vector<std::vector<std::string_view>> recorded;
        size_t at = 0;

        for (const MCScriptChapter& chapter : script)
        {
            std::vector<std::string_view>& steps = recorded.emplace_back();

            for (const MCScriptStep& step : chapter.Steps)
            {
                REQUIRE(at < MCLooksLog::Steps.size());
                const MCLooksLog::MCStep& was = MCLooksLog::Steps[at++];
                REQUIRE_EQ(was.Chapter, chapter.Name);
                REQUIRE_EQ(was.Name, step.Name);
                steps.push_back(classic && was.Classic != MCLooksLog::SameAsModern ? was.Classic : was.Modern);
            }
        }

        REQUIRE_EQ(at, MCLooksLog::Steps.size());
        return recorded;
    }

    /// <summary>A step's log <paramref name="text"/> without what its page works on and holds (PageNow's).</summary>
    std::string WithoutPage(std::string_view text)
    {
        std::string left;

        for (const auto& part : std::views::split(text, '\n'))
        {
            const std::string_view line(part);

            if (!line.empty() && !line.starts_with(WorkedOnKey) && !line.starts_with(InHandKey))
            {
                left += std::format("{}\n", line);
            }
        }

        return left;
    }

    /// <summary>The script's game: MODERN's planning pages, their company <see cref="StartingCompany"/>.</summary>
    std::vector<uint8_t> StartScript(std::optional<MCTestGame::PinnedSaves>& saves)
    {
        StartSales(MCInterfaceStyle::Modern, saves);
        REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), SwitchWindowWidth, SwitchWindowHeight));
        return StartingCompany();
    }
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE): the planning pages do the same whichever look does it. Every buy, sale,
/// move, repair, refit and drop, each way its player does it (dragged, the right button, let go nowhere, Escape with it
/// in hand) and each refusal, by the real mouse and keys: what a step changes (every list in its own order, each thing's
/// number in it, the drop, the company's save), the sounds heard and the words read are the ones ClassicLooksLog.h has
/// (0.9.4's, recorded before the two looks' rules were made one), in each look; where the two differ, it says so.
/// </summary>
TEST_CASE_ISOLATED("game: buys, sales, repairs, refits and the drop come out as recorded whichever look does each")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    const std::vector<uint8_t> image = StartScript(saves);
    const std::vector<MCScriptChapter> script = LooksScript();
    std::vector<std::array<std::vector<MCStepLog>, 2>> logs;

    for (const MCScriptChapter& chapter : script)
    {
        logs.push_back({PlayChapter(image, chapter, [](size_t) { return false; }),
                        PlayChapter(image, chapter, [](size_t) { return true; })});
    }

    if (const std::optional<std::string_view> file = MCTest::Option("looks-log"); file.has_value())
    {
        WriteLooksLog(MCFileSystem::FromUtf8(*file), script, logs);
        return;
    }

    for (const bool classic : {false, true})
    {
        const std::vector<std::vector<std::string_view>> recorded = RecordedLog(script, classic);

        for (size_t chapter = 0; chapter < script.size(); ++chapter)
        {
            for (size_t step = 0; step < script[chapter].Steps.size(); ++step)
            {
                const MCTest::Scope scope(std::format("{}: {}, {}", script[chapter].Name,
                                                      script[chapter].Steps[step].Name,
                                                      classic ? "CLASSIC" : "MODERN"));
                CHECK_EQ(logs[chapter][classic ? 1 : 0][step].Text(), recorded[chapter][step]);
            }
        }
    }
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE): the same script with F7 pressed before each step, both ways: each step
/// does to the company, sounds and says what it does in its own look alone. (What the page works on is the look's own,
/// and is handed over.)
/// </summary>
TEST_CASE_ISOLATED("game: buys, sales, repairs, refits and the drop come out as recorded with F7 before each")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    const std::vector<uint8_t> image = StartScript(saves);
    const std::vector<MCScriptChapter> script = LooksScript();
    const std::array<std::vector<std::vector<std::string_view>>, 2> recorded = {RecordedLog(script, false),
                                                                                RecordedLog(script, true)};

    for (const bool classicFirst : {false, true})
    {
        const auto look = [classicFirst](size_t step) { return (step % 2 == 0) == classicFirst; };

        for (size_t chapter = 0; chapter < script.size(); ++chapter)
        {
            const std::vector<MCStepLog> logs = PlayChapter(image, script[chapter], look);

            for (size_t step = 0; step < logs.size(); ++step)
            {
                const MCTest::Scope scope(std::format("{}: {}, {} after the other", script[chapter].Name,
                                                      script[chapter].Steps[step].Name,
                                                      look(step) ? "CLASSIC" : "MODERN"));
                CHECK_EQ(WithoutPage(logs[step].Text()), WithoutPage(recorded[look(step) ? 1 : 0][chapter][step]));
            }
        }
    }
}

/// <summary>
/// Port-only (SPEC-menus.md's INTERFACE STYLE): the very 'Mech picked in one look sold in the other: gone from the
/// first, nothing left picked to sell again.
/// </summary>
TEST_CASE_ISOLATED("game: a 'Mech picked in one look and sold in the other is gone from both")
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
    logistics.MechList->Clear();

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
        OpenShelf(MCPlanningTab::MechBay, MCShelf::Mechs);
        static_cast<void>(WorkOnFirst());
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
/// Port fix (Redux HD): a MechWarrior whose voice has no line for being picked up is picked up silently in CLASSIC's
/// PURCHASING and 'MECH BAY. DSC Raid starts with such voices, which the base game's data has too (crewb's empty line).
/// Red before: the empty line, taken for a sound, ended the game ("Unknown Sound File Format!").
/// </summary>
TEST_CASE_ISOLATED("game: a MechWarrior whose voice lacks the line is picked up silently in CLASSIC")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view VoiceWithoutTheLine = "crewb";
    const std::string pickedUp = std::format("sounds MechWarrior {}\n", MCMenuSounds::PilotPickedSpeech);
    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Classic, saves);
    static_cast<void>(StartingCompany());
    SetUpMechBay();
    // The 'MECH BAY's 'Mech with its seat free: a spare MechWarrior is gray there otherwise.
    EmptyFirst();
    const std::vector<std::shared_ptr<MCLogWarrior>>& spares = GlobalLog()->WarriorList->Warriors;
    REQUIRE(!spares.empty());

    for (const std::shared_ptr<MCLogWarrior>& spare : spares)
    {
        spare->PilotAudio = VoiceWithoutTheLine;
    }

    for (const MCPlanningTab page : {MCPlanningTab::Purchasing, MCPlanningTab::MechBay})
    {
        const MCTest::Scope scope(page == MCPlanningTab::MechBay ? "the 'MECH BAY" : "PURCHASING");
        ShowPage(page);
        SettleSales();
        ShowInventory(MCClassicInventory::MCTab::Pilots);
        MCTestGame::RunFrame(Frame);
        MCSaid said;
        Drag(SpareGood, Nowhere);
        CHECK(said.Take().contains(pickedUp));
        CHECK(!SoundSystem()->IsChannelPlaying(PILOT_SPEECH_CHANNEL));
    }
}

/// <summary>
/// Port fix (Redux HD): a MechWarrior whose voice is another's, as Prometheus's Cleopatra and Leya have Isis's, gives
/// no name: picked up in CLASSIC they take the order ("Leave it to me, sir."), and on the radio they say their message
/// alone. Isis says hers. Red before: "This is Isis." from all three.
/// </summary>
TEST_CASE_ISOLATED("game: a MechWarrior with another's voice doesn't give the other's name")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Voice = "pilote";
    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Classic, saves);
    static_cast<void>(StartingCompany());
    SetUpMechBay();
    EmptyFirst();
    MCSoundSystem& sound = *SoundSystem();
    MCPacketFile voice;
    REQUIRE(voice.Open(GamePath(CDsoundPath, Voice, ".pak")) == 0);
    const auto line = [&voice](int32_t packet)
    {
        REQUIRE(voice.SeekPacket(packet) == 0);
        std::vector<uint8_t> wave(static_cast<size_t>(voice.GetPacketSize()));
        voice.ReadPacket(packet, wave);
        return wave;
    };

    const std::vector<uint8_t> hereIsis = line(MCPilotVoices::NameHereLine);
    const std::vector<uint8_t> thisIsIsis = line(MCPilotVoices::ThisIsNameLine);
    const std::vector<uint8_t> orderTaken = line(MCPilotVoices::OrderTakenLine);
    CHECK(!MCPilotVoices::SaysAnothersCallsign(orderTaken, "CLEO"));
    // The tests' games run without sound, and a radio without it queues nothing.
    UseSound = 1;

    struct MCSpeaker
    {
        std::string_view Callsign;
        bool Isis;
    };

    // The files write callsigns in capitals; Isis in any case is Isis.
    for (const MCSpeaker& speaker : {MCSpeaker{"CLEO", false}, MCSpeaker{"ISIS", true}, MCSpeaker{"Isis", true}})
    {
        const MCTest::Scope who(std::string(speaker.Callsign));

        for (const MCLogWarriorList* list : {GlobalLog()->WarriorList.get(), GlobalLog()->AssignedWarriorList.get()})
        {
            for (const std::shared_ptr<MCLogWarrior>& warrior : list->Warriors)
            {
                warrior->PilotAudio = Voice;
                warrior->Callsign = speaker.Callsign;
            }
        }

        for (const std::shared_ptr<MCPurPilotData>& sold : GlobalLog()->PurPilotList->Pilots)
        {
            // On sale, the one SetUpMechBay hired too: the store has no other.
            sold->Status = MCPurPilotData::ForHire;
            sold->PilotAudio = Voice;
            sold->Callsign = speaker.Callsign;
        }

        const std::vector<uint8_t>& pickedUp = speaker.Isis ? thisIsIsis : orderTaken;
        const auto picksUp = [&](std::string_view from, const MCOnPage& pilot)
        {
            const MCTest::Scope scope(std::string{from});
            sound.PilotLogisticsSpeech.clear();
            Drag(pilot, Nowhere);
            CHECK(sound.PilotLogisticsSpeech == pickedUp);
        };

        for (const MCPlanningTab page : {MCPlanningTab::Purchasing, MCPlanningTab::MechBay})
        {
            const MCTest::Scope scope(page == MCPlanningTab::MechBay ? "the 'MECH BAY" : "PURCHASING");
            OpenShelf(page, MCShelf::Pilots);
            SettleSales();

            if (page == MCPlanningTab::MechBay)
            {
                // The empty 'Mech worked on: a crewed one greys the spares out.
                Click(ForceUnit(0));
            }

            picksUp("the inventory", SpareGood);

            if (page == MCPlanningTab::Purchasing)
            {
                picksUp("the store", StoreRow);
            }
            else
            {
                picksUp("a 'Mech", ForcePilot(1));
            }
        }

        // The radio: a message in which the pilot may say who he is first, so many times that he would have.
        constexpr int32_t Messages = 200;
        std::expected<std::unique_ptr<MCRadio>, int32_t> radio = MCRadio::Create(sound, Voice, "");
        REQUIRE(radio.has_value());
        const auto pilot = std::make_shared<MCMechWarrior>();
        pilot->Callsign = speaker.Callsign;
        (*radio)->Owner = pilot;
        const auto named = std::ranges::find_if(sound.RadioMessageInfo, &MCRadioMessageInfo::PilotIdentifiesSelf);
        REQUIRE(named != sound.RadioMessageInfo.end());
        const auto type = static_cast<MCRadioMessageType>(named - sound.RadioMessageInfo.begin());
        int32_t names = 0;
        int32_t said = 0;

        for (int32_t i = 0; i < Messages; i++)
        {
            sound.RadioQueue.Clear();

            if ((*radio)->PlayMessage(type); sound.RadioQueue.Size() == 0)
            {
                continue;
            }

            const std::vector<std::vector<uint8_t>>& fragments = sound.RadioQueue.At(0).Fragments;
            REQUIRE(!fragments.empty());
            names += static_cast<int32_t>(std::ranges::count(fragments, hereIsis) +
                                          std::ranges::count(fragments, thisIsIsis));
            said += fragments.back() != hereIsis && fragments.back() != thisIsIsis ? 1 : 0;
        }

        sound.RadioQueue.Clear();
        CHECK(said > 0);
        CHECK_EQ(names > 0, speaker.Isis);
    }
}

/// <summary>
/// Port-only (Redux HD; the user's, 23 Dec): the first left press on a 'Mech in CLASSIC's 'MECH BAY picks its row and does
/// what it does on the one picked: a slider follows the mouse, and what a drag takes along (the 'Mech, a part of it) is in
/// hand once the mouse has moved, a click alone picking the row and nothing more. The right button's first press only
/// picks the row. Red before: the left's too. (REPAIR ALL, REFIT ALL, a MechWarrior and a vehicle: the looks' script.)
/// </summary>
TEST_CASE_ISOLATED("game: the first left press on a 'Mech in CLASSIC's 'MECH BAY acts at once, the right's picks it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Classic, saves);
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), SwitchWindowWidth, SwitchWindowHeight));
    static_cast<void>(StartingCompany());
    SetUpMechBay();
    OpenShelf(MCPlanningTab::MechBay, MCShelf::Components);
    const std::vector<std::shared_ptr<MCLogMech>>& force = GlobalLog()->ForceMechList->Mechs;
    MCLogMech& first = *force.front();
    const MCMechBayClassic& bay = ClassicPages().MechBay();
    MCSaid said;

    // The second picked, so that a press on the first is its row's first.
    const auto pickSecond = [&]
    {
        if (bay.PickedMech() != force[1])
        {
            Click(ForceUnit(1));
        }

        MCTestGame::RunFrame(Frame);
        REQUIRE(bay.PickedMech() == force[1]);
        static_cast<void>(said.Take());
    };

    const MCOnPage mechAt = ForceUnit(0);
    const auto [mechX, mechY] = OnStage(mechAt.Stage.first, mechAt.Stage.second);
    constexpr float DraggedBy = 60.0f;

    {
        const MCTest::Scope scope("the armour's slider dragged");
        pickSecond();
        const int32_t armour = MCMechBay::Points(first.Armor, false);
        SlideKnob(MCMechBay::MCKnob::Armor, true);
        CHECK(bay.PickedMech().get() == &first);
        CHECK(MCMechBay::Points(first.Armor, false) > armour);
    }

    {
        const MCTest::Scope scope("the 'Mech clicked, the mouse not quite still");
        pickSecond();
        PixelMove(mechX, mechY, Frame);
        PixelButton(SDL_BUTTON_LEFT, true, mechX, mechY, Frame);
        PixelMove(mechX + 1.0f, mechY, Frame);
        CHECK(!ClassicPages().Holds());
        PixelButton(SDL_BUTTON_LEFT, false, mechX + 1.0f, mechY, Frame);
        CHECK(bay.PickedMech().get() == &first);
        CHECK_EQ(said.Take(), std::string());
        // The press is over: the mouse goes on alone.
        PixelMove(mechX, mechY + DraggedBy, Frame);
        CHECK(!ClassicPages().Holds());
    }

    {
        const MCTest::Scope scope("the 'Mech dragged");
        pickSecond();
        Drag(mechAt, Nowhere, false);
        CHECK(ClassicPages().Holds());
        CHECK(bay.PickedMech().get() == &first);
        LetGo(Nowhere);
        CHECK(!ClassicPages().Holds());
        CHECK_EQ(force.front().get(), &first);
    }

    {
        const MCTest::Scope scope("the 'Mech pressed and the wheel turned: another row may be under it then");
        pickSecond();
        PixelMove(mechX, mechY, Frame);
        PixelButton(SDL_BUTTON_LEFT, true, mechX, mechY, Frame);
        RealWheel(1);
        PixelMove(mechX, mechY + DraggedBy, Frame);
        CHECK(!ClassicPages().Holds());
        PixelButton(SDL_BUTTON_LEFT, false, mechX, mechY + DraggedBy, Frame);
    }

    {
        const MCTest::Scope scope("the 'Mech dragged sideways by a finger");
        pickSecond();
        const MCTouchScreen touchScreen;
        PixelFinger(SDL_EVENT_FINGER_DOWN, mechX, mechY, Frame);
        PixelFinger(SDL_EVENT_FINGER_MOTION, mechX - DraggedBy, mechY, Frame);
        CHECK(ClassicPages().Holds());
        CHECK(bay.PickedMech().get() == &first);
        PixelFinger(SDL_EVENT_FINGER_UP, mechX - DraggedBy, mechY, Frame);
        CHECK(!ClassicPages().Holds());
        CHECK_EQ(force.front().get(), &first);
    }

    {
        const MCTest::Scope scope("a part of the 'Mech dragged to INVENTORY");
        pickSecond();
        const size_t fitted = MCMechBay::FittedCopies(first).size();
        Drag(FittedWeapon(), InventoryColumn);
        CHECK(bay.PickedMech().get() == &first);
        CHECK_EQ(MCMechBay::FittedCopies(first).size(), fitted - 1);
    }

    for (const auto& [name, at] : {std::pair{"the 'Mech", ForceUnit(0)}, std::pair{"its REPAIR ALL", RepairAllOf(0)},
                                   std::pair{"its MechWarrior", ForcePilot(0)}})
    {
        const MCTest::Scope scope(std::format("{} pressed with the right button", name));
        pickSecond();
        const int32_t points = ResourcePoints;
        const size_t spares = GlobalLog()->WarriorList->Warriors.size();
        RightClick(at);
        CHECK(bay.PickedMech().get() == &first);
        CHECK_EQ(force.front().get(), &first);
        CHECK_EQ(ResourcePoints, points);
        CHECK_EQ(GlobalLog()->WarriorList->Warriors.size(), spares);
        CHECK_EQ(said.Take(), std::string());
    }
}

/// <summary>
/// Port-only (Redux HD; the user's, 23 Dec): while CLASSIC's REFIT ALL offers the store's parts, nothing is bought, fitted
/// or taken off by a second press of the button or by F7. Its OK to an offer that no longer stands (another co-op player
/// bought one of the parts, or spent the points) asks again as things are now, and one that stands pays for the parts once.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's REFIT ALL asks again once another player has bought its part, and pays once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    StartSales(MCInterfaceStyle::Classic, saves);
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), SwitchWindowWidth, SwitchWindowHeight));
    static_cast<void>(StartingCompany());
    SetUpMechBay();
    OpenShelf(MCPlanningTab::MechBay, MCShelf::Components);
    NoSpareParts();
    DamageParts();
    const MCLogMech& mech = WorkOnFirst();
    const uint8_t pack = ComponentNamed("SR Missile Pack");
    const int32_t each = MasterComponentList[pack].ResourcePoints;
    const std::vector<std::shared_ptr<MCLogInventoryItem>>& store = GlobalLog()->PurchaseComponents->Items;
    const auto inStore = [&store, pack]
    { return std::ranges::find(store, pack, [](const auto& part) { return part->MasterID; }); };
    const auto books = [] { return MCTestGame::BooksOf(*GlobalLog()); };
    const auto words = [] { return ClassicPages().MessageWords(); };
    const auto offers = [each](size_t parts)
    {
        return std::format("Buy {} part{} for {} RP?", parts, parts == 1 ? "" : "s",
                           MCGroupedPoints(static_cast<int32_t>(parts) * each));
    };

    MCTestGame::StockStore(static_cast<int32_t>(DamagedParts));
    const int32_t points = ResourcePoints;
    const std::string asked = books();
    Click(RefitAllOf(0));
    Click(RefitAllOf(0));
    CHECK_EQ(words(), offers(DamagedParts));
    RealKey(SDL_SCANCODE_F7);
    CHECK(InClassic());
    CHECK_EQ(words(), offers(DamagedParts));
    CHECK_EQ(books(), asked);

    // One of the two bought meanwhile: the other offered, the one with none left coming off.
    REQUIRE(inStore() != store.end());
    (*inStore())->Count = 1;
    const std::string oneLeft = books();
    RealKey(SDL_SCANCODE_RETURN);
    CHECK_EQ(words(), offers(1) + " Not in the store, so these come off: SR Missile Pack");
    CHECK_EQ(books(), oneLeft);

    // The points spent meanwhile: 1998's question, and its CANCEL leaves the parts on.
    ResourcePoints = each - 1;
    const std::string tooDear = books();
    RealKey(SDL_SCANCODE_RETURN);
    CHECK(words().starts_with("The following components could not be replaced:"));
    RealKey(SDL_SCANCODE_ESCAPE);
    CHECK_EQ(words(), std::string());
    CHECK_EQ(books(), tooDear);
    CHECK(MCMechBay::ItemsDamaged(mech));

    // As it stands, its OK pressed twice: paid for once.
    ResourcePoints = points;
    (*inStore())->Count = static_cast<int32_t>(DamagedParts);
    const size_t fitted = MCMechBay::FittedCopies(mech).size();
    Click(RefitAllOf(0));
    CHECK_EQ(words(), offers(DamagedParts));
    RealKey(SDL_SCANCODE_RETURN);
    RealKey(SDL_SCANCODE_RETURN);
    CHECK_EQ(words(), std::string());
    CHECK(!MCMechBay::ItemsDamaged(mech));
    CHECK_EQ(MCMechBay::FittedCopies(mech).size(), fitted);
    CHECK_EQ(ResourcePoints, points - static_cast<int32_t>(DamagedParts) * each);
    CHECK_EQ(inStore() != store.end() ? (*inStore())->Count : 0, 0);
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

    OpenShelf(MCPlanningTab::MechBay, MCShelf::Components);
    static_cast<void>(WorkOnFirst());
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

namespace
{
    /// <summary>A unit put in the drop and BEGIN MISSION pressed in <paramref name="look"/>: its sound, once, no word.</summary>
    void CheckBeginSound(MCInterfaceStyle look)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        const MCTestGame::KeepPrefs kept;
        std::optional<MCTestGame::PinnedSaves> saves;
        StartSales(look, saves);
        SwitchScreen().ChooseTab(MCPlanningTab::Briefing);
        SettleSales();
        const std::shared_ptr<MCLogMech> dropped = GlobalLog()->ForceMechList->Mechs.front();
        MaxDeployTonnage = static_cast<int32_t>(dropped->CurTonnage);
        DropIn({0})();
        MCDeploy::Changed();
        SettleSales();
        REQUIRE(MCDeploy::CanBegin());
        MCSaid said;
        Click(BeginMission);
        said.Read();
        // MODERN's buttons click as they're pressed.
        CHECK_EQ(said.Take(),
                 std::string(look == MCInterfaceStyle::Classic ? "sounds 0x3a\n" : "sounds 0xf\nsounds 0x3a\n"));
    }

    /// <summary>The longest a repair's slider's last order waits to go (it goes at most every quarter second), in SDL's milliseconds.</summary>
    constexpr uint64_t MostKnobWaitMs = 2000;

    /// <summary>What a step of a guest's leaves for its host: its orders, and the books they should come to.</summary>
    struct MCGuestStep
    {
        std::vector<MCCoopOrder> Orders;
        std::string Books;
    };

    /// <summary>
    /// The guest's orders out (its slider's last place too) taken as the host takes them, all done: the seat stays as the
    /// guest shows it.
    /// </summary>
    std::vector<MCCoopOrder> TakeOrders(MCCoopSession& session)
    {
        std::vector<MCCoopOrder> taken;
        const auto answer = [&session, &taken]
        {
            for (MCCoopOrder& order : MCPlanningActions::OrdersOut())
            {
                session.OrdersAnswered = order.Number;
                MCPlanningActions::Reconcile({{order.Number, MCCoopAnswer::Done}}, false);
                taken.push_back(std::move(order));
            }

            return !MCPlanningActions::AheadOfHost();
        };

        RunFramesFor(MostKnobWaitMs, answer);
        CHECK(answer());
        return taken;
    }

    /// <summary>
    /// A co-op guest's planning under CLASSIC: the lone host's (<see cref="CoopHostOnClassicMechBay"/>), its campaign made
    /// a guest's copy, on the looks' script's company. Hands the session; the host's again when done.
    /// </summary>
    class MCGuestPlanning
    {
    public:
        explicit MCGuestPlanning(std::string_view address) : _Session(CoopHostOnClassicMechBay(_Saves, address))
        {
            REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), SwitchWindowWidth, SwitchWindowHeight));
            Image = StartingCompany();
            _Session.Hosting = false;
        }

        ~MCGuestPlanning() { _Session.Hosting = true; }

        MCGuestPlanning(const MCGuestPlanning&) = delete;
        MCGuestPlanning& operator=(const MCGuestPlanning&) = delete;

        /// <summary>
        /// The seat the host's as the script begins, changed by <paramref name="change"/> (what another player's order,
        /// done first, leaves it), the company's lists all new ones.
        /// </summary>
        void HostsSeat(const std::function<void()>& change = {}) const
        {
            StartCompany(Image, MCScriptChapter{});

            if (change)
            {
                change();
            }
        }

        std::vector<uint8_t> Image;

    private:
        std::optional<MCTestGame::PinnedSaves> _Saves;
        MCCoopSession& _Session;
    };
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"; the two looks' script): a co-op guest's
/// PURCHASING and 'MECH BAY do, in each look, what the host's do there, step for step: the same changes shown at once, the
/// same sounds and words. And the orders each step sends, done on the company as it was, give the host the same books. One
/// game: the host's, its campaign made a guest's copy, its orders answered as the host's game would.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's planning pages do as the host's in each look, and its orders do so there")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    MCCoopSession& session = CoopHostOnClassicMechBay(saves, ClassicGuestAddress);
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), SwitchWindowWidth, SwitchWindowHeight));
    const std::vector<uint8_t> image = StartingCompany();

    for (const MCScriptChapter& chapter : LooksScript())
    {
        // (The drop is each game's own: no order.)
        if (chapter.Page == MCPlanningTab::Briefing)
        {
            continue;
        }

        for (const bool classic : {false, true})
        {
            const MCTest::Scope look(classic ? "CLASSIC" : "MODERN");
            const auto inLook = [classic](size_t) { return classic; };
            session.Hosting = true;
            const std::vector<MCStepLog> host = PlayChapter(image, chapter, inLook);
            session.Hosting = false;
            std::vector<MCGuestStep> steps;
            const std::vector<MCStepLog> guest =
                PlayChapter(image, chapter, inLook,
                            [&session, &steps]
                            {
                                std::vector<MCCoopOrder> orders = TakeOrders(session);
                                steps.push_back({std::move(orders), MCTestGame::BooksOf(*GlobalLog())});
                            });
            REQUIRE_EQ(guest.size(), host.size());

            for (size_t at = 0; at < guest.size(); ++at)
            {
                const MCTest::Scope scope(std::format("{}: {}", chapter.Name, chapter.Steps[at].Name));
                CHECK_EQ(guest[at].Text(), host[at].Text());
            }

            // The same orders on the company as each step found it, its things numbered as the guest's were: the host's
            // books.
            session.Hosting = true;
            StartCompany(image, chapter);
            GlobalLog()->GiveSeatNumbers();

            for (size_t at = 0; at < steps.size(); ++at)
            {
                const MCTest::Scope scope(std::format("{}: {}, on the host", chapter.Name, chapter.Steps[at].Name));

                if (chapter.Steps[at].Afresh)
                {
                    StartCompany(image, chapter);
                }

                if (chapter.Steps[at].Ready)
                {
                    chapter.Steps[at].Ready();
                }

                GlobalLog()->GiveSeatNumbers();
                // (A join to a full force is sent all the same: the host refuses it too.)
                const bool full = steps[at].Orders.size() == 1 && steps[at].Orders.front().Op == MCCoopOp::JoinForce &&
                                  !guest[at].Said.empty() && guest[at].Company.empty();

                for (const MCCoopOrder& order : steps[at].Orders)
                {
                    CHECK(MCCoopOrders::Apply(order) == (full ? MCCoopAnswer::Refused : MCCoopAnswer::Done));
                }

                CHECK_EQ(MCTestGame::BooksOf(*GlobalLog()), steps[at].Books);
            }
        }
    }

    session.Hosting = true;
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op guest's deal of more than one order can
/// count (MCStore::MostInADeal: a host refuses to read one of more) goes in as many as it takes, a sale and a buy, and
/// done by the host they come to what the guest shows. The whole deal went in one, which the host never read: nothing
/// was sold, and the guest's planning waited on it.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's deal of more than an order counts goes to the host in several")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    const MCGuestPlanning guest(GuestDealsAddress);
    constexpr int32_t Many = 2 * MCStore::MostInADeal + 1;
    const auto stocked = []
    {
        MCTestGame::StockStore(Many);
        const MCInventoryList& own = *GlobalLog()->ComponentInventory;
        const uint8_t part = GlobalLog()->PurchaseComponents->Items.front()->MasterID;
        const std::shared_ptr<MCLogInventoryItem> spare = own.GetItemInfo(own.GetIndexFromMasterID(part));
        (spare != nullptr ? spare : MCMechBay::AddSpare(part))->Count = Many;
        GlobalLog()->ReIndexInventory();
    };

    for (const bool sale : {true, false})
    {
        const MCTest::Scope scope(sale ? "sold" : "bought");
        guest.HostsSeat(stocked);
        MCLogInventoryItem& part = *GlobalLog()->PurchaseComponents->Items.front();
        const int32_t price = MasterComponentList[part.MasterID].ResourcePoints;
        ResourcePoints = Many * price;
        MCCoopHostSide::MCHostsGame host;
        const auto spares = [&part]
        {
            const MCInventoryList& own = *GlobalLog()->ComponentInventory;
            const std::shared_ptr<MCLogInventoryItem> spare = own.GetItemInfo(own.GetIndexFromMasterID(part.MasterID));
            return spare != nullptr ? spare->Count : 0;
        };

        if (sale)
        {
            const MCInventoryList& own = *GlobalLog()->ComponentInventory;
            REQUIRE(MCPlanningActions::SellParts(*own.GetItemInfo(own.GetIndexFromMasterID(part.MasterID)), Many)
                        .has_value());
            CHECK_EQ(spares(), 0);
        }
        else
        {
            std::shared_ptr<MCLogInventoryItem> spare;
            REQUIRE(MCPlanningActions::BuyParts(part, Many, price, spare).has_value());
            CHECK_EQ(spares(), 2 * Many);
        }

        const std::string shown = MCTestGame::BooksOf(*GlobalLog());
        const std::vector<MCCoopOrder> orders = MCPlanningActions::OrdersOut();
        int32_t dealt = 0;

        for (const MCCoopOrder& order : orders)
        {
            CHECK(order.Op == (sale ? MCCoopOp::SellParts : MCCoopOp::BuyParts));
            CHECK(order.Count <= MCStore::MostInADeal);
            dealt += order.Count;
        }

        CHECK_EQ(dealt, Many);

        // The host does them on its own copy of the seat, and its answers leave this one as it showed them.
        CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Done);
        CHECK_EQ(host.Unread, 0);
        CHECK_EQ(MCTestGame::BooksOf(*GlobalLog()), shown);
        CHECK(!MCPlanningActions::TakeAnswer().has_value());
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): with MoreUnits and a seat of none, both looks'
/// windows go up to 200 units, one more than an order counts: a guest's go in two, each one's units numbered as the host
/// numbers them, so a later order names the same one. They went in one, which no host reads: nothing was bought, and the
/// guest's planning waited on it for good.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's buy of more units than an order counts goes to the host in several")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    const MCGuestPlanning guest(GuestManyUnitsAddress);
    const int moreUnits = std::exchange(GMoreUnits, 1);
    constexpr int32_t Many = MCStore::MostInADeal + 1;
    const auto noUnits = []
    {
        MCLogistics& logistics = *GlobalLog();
        MCTestGame::StockStore(Many);
        logistics.ForceMechList->Clear();
        logistics.MechList->Clear();
        logistics.ForceVehicleList->Vehicles.clear();
        logistics.VehicleList->Vehicles.clear();
    };

    for (const bool mechs : {true, false})
    {
        const MCTest::Scope scope(mechs ? "'Mechs" : "vehicles");
        guest.HostsSeat(noUnits);
        MCLogistics& logistics = *GlobalLog();
        MCPurMech& mech = *logistics.PurMechList->Mechs.front();
        MCPurVehicle& vehicle = *logistics.PurVehicleList->Vehicles.front();
        const int32_t price = mechs ? mech.Variants[static_cast<size_t>(mech.CurVariant)]->Cost : vehicle.Data->Cost;
        ResourcePoints = Many * price;
        REQUIRE_EQ(MaxPurchase(Many), Many);
        MCCoopHostSide::MCHostsGame host;
        REQUIRE((mechs ? MCPlanningActions::BuyMechs(mech, Many, price)
                       : MCPlanningActions::BuyVehicles(vehicle, Many, price))
                    .has_value());
        CHECK_EQ(NumUnits(), Many);
        CHECK_EQ(ResourcePoints, 0);
        const auto numbers = [&logistics]
        {
            std::vector<uint32_t> given;
            std::ranges::transform(logistics.MechList->Mechs, std::back_inserter(given), &MCLogMech::SeatNumber);
            std::ranges::transform(logistics.VehicleList->Vehicles, std::back_inserter(given),
                                   &MCLogVehicle::SeatNumber);
            return given;
        };

        const std::string shown = MCTestGame::BooksOf(logistics);
        const std::vector<uint32_t> numbered = numbers();
        CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Done);
        CHECK_EQ(host.Unread, 0);
        CHECK(!MCPlanningActions::Waiting());
        CHECK_EQ(MCTestGame::BooksOf(logistics), shown);
        CHECK(numbers() == numbered);
        // (What a red run leaves out.)
        static_cast<void>(TakeOrders(*MCCoopSession::Current()));
    }

    GMoreUnits = moreUnits;
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op guest's deal too big for one order, of
/// which the host could do one part and not another: one message says how many weren't bought, and why, by the host's
/// shop. It said the part wasn't bought, with one of them in the spares. The same with a window open as the answers came,
/// where the reason was read off this game's own shop, its points already spent on them: "not enough RP". And one the
/// host's state couldn't be read for gives no reason of this game's own. All refused, it's one message as any other's.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's deal the host did part of says how many it didn't, and why, once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    enum class MCComes : uint8_t
    {
        AtOnce,
        WithAWindowOpen,
        Unread,
    };

    struct MCPartDeal
    {
        std::string_view What;
        /// <summary>How many the host's shop has left as the orders come, and how the answers do.</summary>
        int32_t Left = 0;
        MCComes Comes = MCComes::AtOnce;
        std::string_view Says;
    };

    const MCTestGame::KeepPrefs kept;
    const MCGuestPlanning guest(GuestPartDealAddress);
    constexpr int32_t Many = MCStore::MostInADeal + 1;
    // (More than it buys, so this game's own shop isn't what's short.)
    constexpr int32_t InStock = 2 * Many;
    constexpr std::array Deals = {
        MCPartDeal{"one left", 1, MCComes::AtOnce, "{}: 199 of the 200 weren't bought, not that many left."},
        MCPartDeal{"one left, a window open", 1, MCComes::WithAWindowOpen,
                   "{}: 199 of the 200 weren't bought, none left."},
        MCPartDeal{"none left", 0, MCComes::AtOnce, "{} wasn't bought: none left."},
        MCPartDeal{"none left, a window open", 0, MCComes::WithAWindowOpen, "{} wasn't bought: none left."},
        MCPartDeal{"none left, unread", 0, MCComes::Unread, "{} wasn't bought: the host refused it."},
    };

    for (const MCPartDeal& deal : Deals)
    {
        const MCTest::Scope scope(deal.What);
        guest.HostsSeat([] { MCTestGame::StockStore(InStock); });
        MCLogInventoryItem& part = *GlobalLog()->PurchaseComponents->Items.front();
        const uint8_t masterID = part.MasterID;
        const MCMasterComponent& component = MasterComponentList[masterID];
        ResourcePoints = Many * component.ResourcePoints;
        MCCoopHostSide::MCHostsGame host;
        std::shared_ptr<MCLogInventoryItem> spare;
        REQUIRE(MCPlanningActions::BuyParts(part, Many, component.ResourcePoints, spare).has_value());
        REQUIRE_EQ(ResourcePoints, 0);
        // Another player's purchase, done first.
        host.Change([&deal] { MCTestGame::StockStore(deal.Left); });

        if (deal.Comes == MCComes::WithAWindowOpen)
        {
            MCPlanningActions::Busy();
        }

        static_cast<void>(host.AnswerAll(deal.Comes != MCComes::Unread));

        // (The window closed: what came is taken as a frame ends with nothing held.)
        for (int32_t frame = 0; deal.Comes == MCComes::WithAWindowOpen && frame < 2; ++frame)
        {
            CHECK(!MCPlanningActions::TakeAnswer().has_value());
            MCPlanningActions::Tend();
        }

        // (One whose state couldn't be read is waited for still: this seat isn't the host's.)
        CHECK_EQ(MCPlanningActions::Waiting(), deal.Comes == MCComes::Unread);
        const std::optional<MCPlanningActions::MCAnswered> answered = MCPlanningActions::TakeAnswer();
        REQUIRE(answered.has_value());
        CHECK_EQ(answered->Sentence, std::vformat(deal.Says, std::make_format_args(component.Name)));
        CHECK(!MCPlanningActions::TakeAnswer().has_value());

        if (deal.Comes != MCComes::Unread)
        {
            CHECK_EQ(ResourcePoints, (Many - deal.Left) * component.ResourcePoints);
        }
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op guest's buy the host refused says why,
/// as the host's shop and seat have it. It read "none left" whenever the points were there: with no room for a unit, and
/// with some left but fewer than asked for. And two refused at once are both read in either look: the second took
/// the first's place unread. F7 doesn't wait for the host: a buy refused after it is read in the look it came to.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's refused buy says why it was, and two refused are both read in each look")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    const MCGuestPlanning guest(GuestRefusedAddress);
    constexpr int32_t Two = 2;
    const auto noPoints = [] { ResourcePoints = 0; };
    const auto noneLeft = [] { MCTestGame::StockStore(0); };
    const auto oneLeft = [] { MCTestGame::StockStore(1); };
    const auto full = [] { MCTestGame::OwnUnits(OriginalMaxUnits); };
    const auto buyMechs = []
    {
        MCPurMech& mech = *GlobalLog()->PurMechList->Mechs.front();
        REQUIRE(MCPlanningActions::BuyMechs(mech, Two, mech.Variants[static_cast<size_t>(mech.CurVariant)]->Cost));
    };

    const auto buyVehicles = []
    {
        MCPurVehicle& vehicle = *GlobalLog()->PurVehicleList->Vehicles.front();
        REQUIRE(MCPlanningActions::BuyVehicles(vehicle, Two, vehicle.Data->Cost));
    };

    const auto buyParts = []
    {
        MCLogInventoryItem& part = *GlobalLog()->PurchaseComponents->Items.front();
        std::shared_ptr<MCLogInventoryItem> spare;
        REQUIRE(MCPlanningActions::BuyParts(part, Two, MasterComponentList[part.MasterID].ResourcePoints, spare));
    };

    struct MCRefusedBuy
    {
        std::string_view What;
        std::function<void()> Buy;
        std::function<void()> Changed;
        std::string_view Why;
    };

    const std::vector<MCRefusedBuy> buys = {
        {"'Mechs, no room", buyMechs, full, "no room for more units."},
        {"'Mechs, none left", buyMechs, noneLeft, "none left."},
        {"'Mechs, one left", buyMechs, oneLeft, "not that many left."},
        {"'Mechs, no points", buyMechs, noPoints, "not enough RP."},
        {"vehicles, no room", buyVehicles, full, "no room for more units."},
        {"vehicles, one left", buyVehicles, oneLeft, "not that many left."},
        {"parts, none left", buyParts, noneLeft, "none left."},
        {"parts, one left", buyParts, oneLeft, "not that many left."},
        {"parts, no points", buyParts, noPoints, "not enough RP."},
    };

    for (const MCRefusedBuy& buy : buys)
    {
        const MCTest::Scope scope(buy.What);
        guest.HostsSeat();
        MCCoopHostSide::MCHostsGame host;
        buy.Buy();
        host.Change(buy.Changed);
        CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Refused);
        const std::optional<MCPlanningActions::MCAnswered> answered = MCPlanningActions::TakeAnswer();
        REQUIRE(answered.has_value());
        CHECK(answered->Sentence.ends_with(std::format("wasn't bought: {}", buy.Why)));
    }

    for (const bool classic : {true, false})
    {
        const MCTest::Scope scope(classic ? "CLASSIC" : "MODERN");
        SwitchTo(classic);
        OpenShelf(MCPlanningTab::Purchasing, MCShelf::Mechs);
        guest.HostsSeat();
        std::optional<MCCoopHostSide::MCHostsGame> host(std::in_place);
        buyVehicles();
        buyParts();
        const std::string vehicle = GlobalLog()->PurVehicleList->Vehicles.front()->Data->Name;
        const std::string part = MasterComponentList[GlobalLog()->PurchaseComponents->Items.front()->MasterID].Name;
        host->Change(noneLeft);
        CHECK_EQ(host->AnswerAll(), MCCoopAnswer::Refused);
        Settle();

        // The first refused first, each its own thing's.
        for (const std::string& thing : {vehicle, part})
        {
            CHECK(MCSaid::Words().contains(std::format("{} wasn't bought: none left.", thing)));
            RealKey(SDL_SCANCODE_RETURN);
            Settle();
        }

        CHECK(MCSaid::Words().empty());

        guest.HostsSeat();
        host.emplace();
        buyVehicles();
        SwitchTo(!classic);
        host->Change(noneLeft);
        CHECK_EQ(host->AnswerAll(), MCCoopAnswer::Refused);
        Settle();
        CHECK(MCSaid::Words().contains(vehicle));
        RealKey(SDL_SCANCODE_RETURN);
        Settle();
    }
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): the host's seat state replaces a co-op guest's
/// lists under its planning. It waits for a unit carried on BRIEFING in either look and for a slider held in MODERN's
/// 'MECH BAY, as it did for the other things in hand (the unit was dropped, the slider sprang back). CLASSIC's BRIEFING
/// goes on with the unit its box shows (it emptied), and its PURCHASING with each store 'Mech's own outline (one could
/// show another's, kept by where the 'Mech stood in memory).
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's planning keeps what's held, boxed and pictured when the host's state comes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    const MCGuestPlanning guest(GuestReplacedAddress);
    const auto letGoNow = []
    {
        // (What the last frame held counts for one more.)
        MCTestGame::RunFrame(Frame);
        MCTestGame::RunFrame(Frame);
        return !MCPlanningActions::Holding();
    };

    for (const bool classic : {true, false})
    {
        const MCTest::Scope scope(classic ? "CLASSIC" : "MODERN");
        SwitchTo(classic);
        guest.HostsSeat();
        SwitchScreen().ChooseTab(MCPlanningTab::Briefing);
        SettleSlid();
        CHECK(letGoNow());
        Drag(ReadyCard(0), BriefingMap, false);
        CHECK(MCPlanningActions::Holding());
        MCTestGame::RunFrame(Frame);
        CHECK(MCPlanningActions::Holding());
        LetGo(BriefingMap);
        CHECK(letGoNow());
    }

    // MODERN's slider, pressed and held, the mouse off it.
    guest.HostsSeat(SetUpMechBay);
    SwitchScreen().ChooseTab(MCPlanningTab::MechBay);
    SettleSlid();
    static_cast<void>(WorkOnFirst());
    CHECK(letGoNow());
    const Rml::Vector2f slider = MCRemadeTest::Middle(MCRemadeTest::OnRow(SwitchScreen(), "force0", "#armor"));
    PixelMove(slider.x, slider.y, Frame);
    PixelButton(SDL_BUTTON_LEFT, true, slider.x, slider.y, Frame);
    CHECK(MCPlanningActions::Holding());
    const Rml::Vector2f away = MCRemadeTest::Middle(RemadeAt(Nowhere));
    PixelMove(away.x, away.y, Frame);
    MCTestGame::RunFrame(Frame);
    CHECK(MCPlanningActions::Holding());
    PixelButton(SDL_BUTTON_LEFT, false, away.x, away.y, Frame);
    CHECK(letGoNow());
    static_cast<void>(TakeOrders(*MCCoopSession::Current()));

    // CLASSIC's box.
    SwitchTo(true);
    guest.HostsSeat();
    SwitchScreen().ChooseTab(MCPlanningTab::Briefing);
    SettleSlid();
    Click(ReadyCard(1));
    MCTestGame::RunFrame(Frame);
    const std::shared_ptr<MCLogMech> second = GlobalLog()->ForceMechList->Mechs[1];
    REQUIRE(ClassicPages().BoxUnit() == second);
    guest.HostsSeat();
    MCTestGame::RunFrame(Frame);
    REQUIRE(GlobalLog()->ForceMechList->Mechs[1] != second);
    CHECK(ClassicPages().BoxUnit() == GlobalLog()->ForceMechList->Mechs[1]);

    // CLASSIC's store: each list the host sends made of new 'Mechs, some where another stood.
    OpenShelf(MCPlanningTab::Purchasing, MCShelf::Mechs);
    SettleSlid();
    const auto outlines = []
    {
        std::vector<std::string> shown;
        Rml::Context& context = SwitchScreen().Layer().Context();

        for (int document = 0; document < context.GetNumDocuments(); ++document)
        {
            Rml::ElementList pictures;
            context.GetDocument(document)->GetElementsByTagName(pictures, "img");

            for (const Rml::Element* picture : pictures)
            {
                const auto source = picture->GetAttribute<Rml::String>("src", "");

                if (picture->IsVisible(true) && source.starts_with(MCRmlArt::ClassicDiagramScheme))
                {
                    shown.push_back(source);
                }
            }
        }

        return shown;
    };

    const std::vector<std::string> before = outlines();
    REQUIRE(!before.empty());
    constexpr int32_t States = 8;

    for (int32_t state = 0; state < States; ++state)
    {
        guest.HostsSeat();
        MCTestGame::RunFrame(Frame);
        MCTestGame::RunFrame(Frame);
        CHECK(outlines() == before);
    }
}

/// <summary>
/// Port fix (Redux HD): a co-op host's campaign saved while they drag a weapon off a 'Mech in MODERN's 'MECH BAY: it goes
/// where it's let go. The save numbers a 'Mech's parts anew, and what was held was known by its number: let go, it was
/// taken for another part, and nothing was done or heard (seen in the two looks' script under load, a minute in).
/// </summary>
TEST_CASE_ISOLATED("game: a weapon a co-op host drags off a 'Mech goes where it's let go, its campaign saved meanwhile")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    std::optional<MCTestGame::PinnedSaves> saves;
    MCCoopSession& session = CoopHostOnClassicMechBay(saves, HostSavesAddress);
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), SwitchWindowWidth, SwitchWindowHeight));
    SwitchTo(false);
    StartCompany(StartingCompany(), MCScriptChapter{.SetUp = SetUpMechBay});
    OpenShelf(MCPlanningTab::MechBay, MCShelf::Components);
    SettleSlid();
    MCLogMech& mech = WorkOnFirst();
    // A weapon off and on again, the seat not sent since: its number isn't its place's.
    const MCMechBay::MCFittedCopy first = MCMechBay::FittedCopies(mech).front();
    REQUIRE(MCMechBay::TakeOut(mech, *first.Item, static_cast<uint8_t>(first.Copy->ItemNum)).has_value());
    REQUIRE(MCMechBay::FitSpare(mech, *MCMechBay::AddSpare(first.Item->MasterID)));
    MCDeploy::Changed();
    MCTestGame::RunFrame(Frame);
    const auto fitted = [&mech]
    {
        const std::vector<MCMechBay::MCFittedCopy> copies = MCMechBay::FittedCopies(mech);
        std::vector<int32_t> numbers;
        std::ranges::transform(copies, std::back_inserter(numbers),
                               [](const MCMechBay::MCFittedCopy& copy) { return copy.Copy->ItemNum; });
        return numbers;
    };

    const std::vector<int32_t> before = fitted();
    const MCOnPage weapon = FittedWeapon();
    Drag(weapon, InventoryColumn, false);
    session.OwnSeatChanged();
    REQUIRE(fitted().size() == before.size() && fitted() != before);
    MCTestGame::RunFrame(Frame);
    LetGo(InventoryColumn);
    CHECK_EQ(fitted().size(), before.size() - 1);
}

/// <summary>
/// Port fix (Redux HD): the host's state read in the frame before a co-op guest's press on CLASSIC's pages: the press
/// takes hold. The page let go of what it held as it found its lists new, a slider or a store's 'Mech picked up since
/// among them, and the drag did nothing.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op guest's press on CLASSIC's pages takes hold as the host's state comes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    const MCGuestPlanning guest(GuestPressAddress);
    SwitchTo(true);
    // From a place on the page to another, the state read once the pointer is there.
    const auto dragAsItComes = [&guest](std::pair<int32_t, int32_t> from, std::pair<int32_t, int32_t> to)
    {
        const auto [x, y] = OnStage(from.first, from.second);
        PixelMove(x, y, Frame);
        guest.HostsSeat(SetUpMechBay);
        PixelButton(LeftButton, true, x, y, Frame);
        const auto [endX, endY] = OnStage(to.first, to.second);
        PixelMove(endX, endY, Frame);
        PixelButton(LeftButton, false, endX, endY, Frame);
    };

    guest.HostsSeat(SetUpMechBay);
    SettleSlid();
    static_cast<void>(WorkOnFirst());
    using MCKnob = MCMechBay::MCKnob;
    const auto [top, bottom] = MCClassicTokens::MechBay::KnobRows[static_cast<size_t>(MCKnob::Armor)];
    const std::pair<int32_t, int32_t> knob =
        OnFirstRow(MCMechBay::KnobAt(*GlobalLog()->ForceMechList->Mechs.front(), MCKnob::Armor), (top + bottom) / 2);
    const int32_t points = ResourcePoints;
    dragAsItComes(knob, {MCClassicTokens::MechBay::UnitsLeft + MCMechBay::KnobRight, knob.second});
    CHECK(ResourcePoints < points);
    static_cast<void>(TakeOrders(*MCCoopSession::Current()));

    // A store's 'Mech onto the INVENTORY: the deal's window opens.
    OpenShelf(MCPlanningTab::Purchasing, MCShelf::Mechs);
    SettleSlid();
    dragAsItComes(StoreRow.Stage, InventoryColumn.Stage);
    CHECK(ClassicPages().Purchase().Holds());
}

/// <summary>
/// Port fix (Redux HD): the first press on a row of CLASSIC's 'MECH BAY waits for a drag, and the host's state comes
/// meanwhile, a frame before the mouse moves or none: the drag takes nothing. Its row's list is back at its top, so another
/// weapon may be under the press, or another 'Mech in the row. Red before: whatever was there then was taken off.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a co-op guest's press waiting for a drag in CLASSIC's 'MECH BAY goes as the host's state comes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    const MCGuestPlanning guest(GuestWaitingAddress);
    SwitchTo(true);
    guest.HostsSeat(SetUpMechBay);
    SettleSlid();
    SwitchScreen().ChooseTab(MCPlanningTab::MechBay);
    SettleSlid();
    const MCMechBayClassic& bay = ClassicPages().MechBay();

    for (const bool frameBetween : {true, false})
    {
        const MCTest::Scope way(frameBetween ? "a frame before the mouse moves" : "as the mouse moves");
        // The second picked, so that the press on the first is its row's first.
        Click(ForceUnit(1));
        MCTestGame::RunFrame(Frame);
        REQUIRE(bay.PickedMech() == GlobalLog()->ForceMechList->Mechs[1]);
        const size_t fitted = MCMechBay::FittedCopies(*GlobalLog()->ForceMechList->Mechs.front()).size();
        const auto [x, y] = OnStage(FittedWeapon().Stage.first, FittedWeapon().Stage.second);
        PixelMove(x, y, Frame);
        PixelButton(LeftButton, true, x, y, Frame);
        REQUIRE(bay.PickedMech() == GlobalLog()->ForceMechList->Mechs.front());
        guest.HostsSeat(SetUpMechBay);

        if (frameBetween)
        {
            MCTestGame::RunFrame(Frame);
        }

        const auto [awayX, awayY] = OnStage(Nowhere.Stage.first, Nowhere.Stage.second);
        PixelMove(awayX, awayY, Frame);
        CHECK(!ClassicPages().Holds());
        PixelButton(LeftButton, false, awayX, awayY, Frame);
        CHECK_EQ(MCMechBay::FittedCopies(*GlobalLog()->ForceMechList->Mechs.front()).size(), fitted);
    }
}

/// <summary>
/// Port-only (Redux HD; SPEC-menus.md's INTERFACE STYLE): a store 'Mech's variant picked in CLASSIC is the one MODERN shows
/// after F7, though the shop was read again meanwhile (the host's answer to a purchase): the older pick, MODERN's own, came
/// back, and BUY bought that. One picked in MODERN is there still after a purchase made on another of CLASSIC's pages.
/// </summary>
TEST_CASE_ISOLATED("game: the 'Mech variant picked in CLASSIC is MODERN's after F7, the shop changed meanwhile")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    const MCGuestPlanning guest(GuestVariantAddress);
    constexpr int32_t VariantA = 0;
    constexpr int32_t VariantW = 1;
    constexpr int32_t Stock = 5;
    constexpr int32_t VariantWX = 393;
    constexpr int32_t VariantWY = 32;
    constexpr int32_t EnoughPoints = 100'000;
    guest.HostsSeat(
        []
        {
            MCTestGame::StockStore(Stock);
            ResourcePoints = EnoughPoints;
        });
    MCCoopHostSide::MCHostsGame host;
    const auto shown = [] { return GlobalLog()->PurMechList->Mechs.front()->CurVariant; };
    const auto purchase = [&host]
    {
        MCLogInventoryItem& part = *GlobalLog()->PurchaseComponents->Items.front();
        std::shared_ptr<MCLogInventoryItem> spare;
        REQUIRE(MCPlanningActions::BuyParts(part, 1, MasterComponentList[part.MasterID].ResourcePoints, spare));
        const uint64_t replaced = MCPlanningActions::Replaced();
        CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Done);
        REQUIRE(MCPlanningActions::Replaced() != replaced);
        SettleSlid();
    };

    SwitchTo(false);
    OpenShelf(MCPlanningTab::Purchasing, MCShelf::Mechs);
    SettleSlid();
    REQUIRE_EQ(shown(), VariantA);
    SwitchTo(true);
    StageClick(VariantWX, VariantWY);
    SettleSlid();
    REQUIRE_EQ(shown(), VariantW);
    purchase();
    REQUIRE_EQ(shown(), VariantW);
    SwitchTo(false);
    SettleSlid();
    CHECK_EQ(shown(), VariantW);

    // The purchase on CLASSIC's 'MECH BAY, whose page doesn't show the variants.
    SwitchScreen().Logistics().ChooseVariantOf(0, VariantW);
    SwitchScreen().ChooseTab(MCPlanningTab::MechBay);
    SettleSlid();
    SwitchTo(true);
    purchase();
    SwitchTo(false);
    OpenShelf(MCPlanningTab::Purchasing, MCShelf::Mechs);
    SettleSlid();
    CHECK_EQ(shown(), VariantW);
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a unit refused the drop for its weight says so
/// under its own card in MODERN's BRIEFING. The unit gone (a co-op guest's purchase the host refused), the words go with
/// it: the nearest vehicle left stood there with them.
/// </summary>
TEST_CASE_ISOLATED("game: a refused unit's words on BRIEFING go with it when the host's state takes it away")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    const MCGuestPlanning guest(GuestWhyAddress);
    constexpr int32_t EnoughPoints = 100'000;
    const auto buyAndJoin = []
    {
        MCPurVehicle& bought = *GlobalLog()->PurVehicleList->Vehicles.front();
        REQUIRE(MCPlanningActions::BuyVehicles(bought, 1, bought.Data->Cost).has_value());
        const MCPlanningActions::MCActed<bool> joined =
            MCPlanningActions::JoinForce(*GlobalLog()->VehicleList->Vehicles.back());
        REQUIRE(joined.has_value());
        REQUIRE(*joined);
    };

    SwitchTo(false);
    guest.HostsSeat(
        []
        {
            MCTestGame::StockStore(1);
            GlobalLog()->ForceVehicleList->Vehicles.clear();
            GlobalLog()->VehicleList->Vehicles.clear();
            ResourcePoints = EnoughPoints;
        });
    SwitchScreen().ChooseTab(MCPlanningTab::Briefing);
    SettleSlid();
    MCCoopHostSide::MCHostsGame host;
    // One vehicle the host gives, then another of it, which another player bought first.
    buyAndJoin();
    CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Done);
    REQUIRE_EQ(GlobalLog()->ForceVehicleList->Vehicles.size(), size_t{1});
    MCTestGame::StockStore(1);
    buyAndJoin();
    REQUIRE_EQ(GlobalLog()->ForceVehicleList->Vehicles.size(), size_t{2});
    const auto bought = [](bool last)
    {
        const std::vector<std::shared_ptr<MCLogVehicle>>& vehicles = GlobalLog()->ForceVehicleList->Vehicles;
        return last ? *std::ranges::max_element(vehicles, {}, &MCLogVehicle::SeatNumber)
                    : *std::ranges::min_element(vehicles, {}, &MCLogVehicle::SeatNumber);
    };

    // The units whose cards say why they were refused.
    const auto refused = []
    {
        const std::vector<MCCampaignScreen::MCCard>& cards = SwitchScreen().ReadyCards();
        const std::vector<std::shared_ptr<MCLogPart>> units = MCDeploy::ReadyUnits();
        REQUIRE_EQ(cards.size(), units.size());
        std::vector<std::shared_ptr<MCLogPart>> saying;

        for (size_t card = 0; card < cards.size(); ++card)
        {
            if (cards[card].Refuse)
            {
                saying.push_back(units[card]);
            }
        }

        return saying;
    };

    const auto refuse = [&refused](const std::shared_ptr<MCLogPart>& unit)
    {
        MaxDeployTonnage = 0;
        MCDeploy::Changed();
        MCTestGame::RunFrame(Frame);
        const std::vector<std::shared_ptr<MCLogPart>> units = MCDeploy::ReadyUnits();
        SwitchScreen().SendReady(static_cast<size_t>(std::ranges::find(units, unit) - units.begin()), std::nullopt);
        MCTestGame::RunFrame(Frame);
        REQUIRE((refused() == std::vector{unit}));
    };

    refuse(bought(true));
    host.TakeOrders();
    CHECK_EQ(host.Answer(), MCCoopAnswer::Refused);
    static_cast<void>(host.AnswerAll());
    MCTestGame::RunFrame(Frame);
    REQUIRE_EQ(GlobalLog()->ForceVehicleList->Vehicles.size(), size_t{1});
    CHECK(refused().empty());

    // The one left, refused in its turn, keeps its words over the host's next state (its points changed there meanwhile, so
    // the units are made again of it).
    const std::shared_ptr<MCLogPart> before = bought(false);
    refuse(before);
    MCLogInventoryItem& part = *GlobalLog()->PurchaseComponents->Items.front();
    std::shared_ptr<MCLogInventoryItem> spare;
    REQUIRE(MCPlanningActions::BuyParts(part, 1, MasterComponentList[part.MasterID].ResourcePoints, spare));
    host.Change([] { ResourcePoints++; });
    CHECK_EQ(host.AnswerAll(), MCCoopAnswer::Done);
    MCTestGame::RunFrame(Frame);
    REQUIRE(bought(false) != before);
    CHECK((refused() == std::vector<std::shared_ptr<MCLogPart>>{bought(false)}));
}

/// <summary>
/// Port-only (Redux HD; the WIP 15 review): a line typed in CLASSIC's BRIEFING's chat box and left unsent goes with its
/// room, as the remade pages' does: the next match's box is empty, its TEAM out as CLASSIC's starts. It stood there, a
/// keypress from being sent to other players.
/// </summary>
TEST_CASE_ISOLATED("game: a line left unsent in CLASSIC's BRIEFING isn't in the next match's box")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    Guest cal("CAL", MCMatchRule::Supported);
    const std::unique_ptr<Guest> guest = PlanClassicMatch(UnsentLineAddress, cal);
    constexpr int32_t SayX = 60;
    constexpr int32_t SayY = 310;
    StageClick(SayX, SayY);
    Settle();
    MCTestGuest::RealType("Meet at the bridge");
    Settle();
    const auto typed = []
    {
        const Rml::Element* say = MCRemadeTest::Find(SwitchScreen(), MCCampaignMenu::ClassicSayId);
        REQUIRE(say != nullptr);
        return say->GetAttribute<Rml::String>("value", "");
    };

    REQUIRE_EQ(typed(), std::string("Meet at the bridge"));
    constexpr int32_t TeamX = 13;
    constexpr int32_t TeamY = 310;
    StageClick(TeamX, TeamY);
    Settle();
    REQUIRE(SwitchScreen().ToTeam());
    // Another room's (MCGameJoin::Begin's), the page still up.
    MultiPlayer()->Chat.Clear();
    Settle();
    CHECK(typed().empty());
    CHECK(!SwitchScreen().ToTeam());
    StageClick(SayX, SayY);
    Settle();

    // What's typed next is its own line, sent whole.
    MCTestGuest::RealType("Hello");
    Settle();
    RealKey(SDL_SCANCODE_RETURN);
    REQUIRE(SettleUntil([] { return ChatEndsWith("Hello"); }));
    CHECK(!ChatEndsWith("bridge"));
}

/// <summary>
/// Port fix (Redux HD): as the room's: a line typed on BRIEFING for the team goes to nobody once its player isn't on it,
/// its box emptied, in both looks. Red before: Enter said it to everyone.
/// </summary>
TEST_CASE_ISOLATED("game: a line typed on BRIEFING for the team goes to nobody once its player isn't on it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    Guest cal("CAL", MCMatchRule::Supported);
    const std::unique_ptr<Guest> guest = PlanClassicMatch(TeamGoneAddress, cal);
    guest->Watch(MCMPMessageType::Chat);
    const auto say = [](bool classic) -> Rml::Element&
    { return MCRemadeTest::ElementOf(SwitchScreen(), classic ? MCCampaignMenu::ClassicSayId : "say-brief"); };
    MPMatchState& match = MultiPlayer()->Match;
    const MPMatchState teams = match;
    const std::vector<MCLogChat::HistoryLine>& said = MultiPlayer()->Chat.Lines;

    for (const bool classic : {true, false})
    {
        for (const bool entered : {false, true})
        {
            const MCTest::Scope way(
                std::format("{}, {}", classic ? "CLASSIC" : "MODERN", entered ? "Enter at once" : "seen first"));
            SwitchTo(classic);
            Settle();

            if (!SwitchScreen().ToTeam())
            {
                if (classic)
                {
                    constexpr int32_t TeamX = 13;
                    constexpr int32_t TeamY = 310;
                    StageClick(TeamX, TeamY);
                }
                else
                {
                    MCRemadeTest::ClickOn(*MCRemadeTest::ElementOf(SwitchScreen(), "to-brief").GetChild(0));
                }

                Settle();
            }

            REQUIRE(SwitchScreen().ToTeam());
            say(classic).Focus();
            MCTestGuest::RealType("Lasers on mine");
            Settle();
            REQUIRE_EQ(say(classic).GetAttribute<Rml::String>("value", ""), std::string("Lasers on mine"));
            const size_t lines = said.size();
            std::ranges::replace(match.Team1Players, MultiPlayer()->SessionManager->MyPlayerID, MPMatchState::NoPlayer);

            if (entered)
            {
                RealKey(SDL_SCANCODE_RETURN);
            }

            Settle();
            CHECK_EQ(say(classic).GetAttribute<Rml::String>("value", "unread"), std::string());
            RealKey(SDL_SCANCODE_RETURN);
            Settle();
            CHECK_EQ(said.size(), lines);
            match = teams;
            Settle();
        }
    }

    CHECK(guest->ChatHeard().empty());
}

namespace
{
    constexpr std::string_view RemoveAnnAsks = "Remove ANN from the game? They can't come back for 10 minutes.";

    /// <summary>The middle of player <paramref name="number"/>'s light (P1 first) on CLASSIC's bar, on the stage.</summary>
    std::pair<int32_t, int32_t> LightSpot(int32_t number)
    {
        using namespace MCClassicTokens::Lights;
        return {LightsLeft + (number - 1) * LightWidth + LightWidth / 2, LightHeight / 2};
    }

    /// <summary>The mouse onto that light from under the bar, a frame gone by: what the ticker says.</summary>
    std::string TickerAt(int32_t number)
    {
        const auto [x, y] = LightSpot(number);
        StageMove(x, y + MCClassicTokens::Lights::LightHeight);
        StageMove(x, y);
        MCTestGame::RunFrame(Frame);
        return ClassicPages().TickerLine();
    }

    void RightClickLight(int32_t number)
    {
        const auto [x, y] = LightSpot(number);
        StageRightClick(x, y);
        MCTestGame::RunFrame(Frame);
    }

    /// <summary>The same where the mouse is already, not moved.</summary>
    void StillRightClickLight(int32_t number)
    {
        const auto [x, y] = LightSpot(number);
        const auto [px, py] = MCClassicStage::OnStage(x, y);
        PixelButton(SDL_BUTTON_RIGHT, true, px, py, Frame);
        PixelButton(SDL_BUTTON_RIGHT, false, px, py, Frame);
        MCTestGame::RunFrame(Frame);
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "REMOVE" in a match's planning, CLASSIC: on each page the host's pointer on another player's
/// light has the ticker say "RIGHT-CLICK: REMOVE ANN" (the name alone, as 1998's, where it has no room for both), and a
/// right-click asks in 1998's box: CANCEL keeps them, OK takes them out. Nothing on the host's own light, nor on a
/// guest's game. Shot at --window with --classic-shots.
/// </summary>
TEST_CASE_ISOLATED("game: the host's REMOVE on a player's light in CLASSIC's planning asks first, then takes them out")
{
    using MCTab = MCCampaignScreen::MCTab;

    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Help = "RIGHT-CLICK: REMOVE ANN";
    const MCTestGame::KeepPrefs kept;
    std::unique_ptr<Guest> ann = PlanClassicMatch(RemoveAddress);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t annId = ann->Id();
    SetWindowAndArt();
    Settle();

    for (const auto& [tab, name] : {std::pair{MCTab::Briefing, "briefing"}, std::pair{MCTab::Purchasing, "purchasing"},
                                    std::pair{MCTab::MechBay, "mech bay"}})
    {
        const MCTest::Scope scope(name);
        ShowPage(tab);
        SettleSales();
        CHECK_EQ(TickerAt(1), std::string("COMMANDER"));
        RightClickLight(1);
        CHECK_EQ(ClassicPages().MessageWords(), std::string());

        CHECK_EQ(TickerAt(2), std::string(Help));
        Shoot(std::format("remove {}", name));
        RightClickLight(2);
        CHECK_EQ(ClassicPages().MessageWords(), std::string(RemoveAnnAsks));
        Shoot(std::format("remove {} question", name));
        RealKey(SDL_SCANCODE_ESCAPE);
        MCTestGame::RunFrame(Frame);
        CHECK_EQ(ClassicPages().MessageWords(), std::string());
        CHECK_EQ(ClassicPages().TickerLine(), std::string(Help));
        CHECK(manager.GetPlayer(annId) != nullptr);
    }

    // A name the 4:3 window's ticker has no room for with the words (a wider one's has), and the right-click all the same.
    ShowPage(MCTab::Briefing);
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), 1280, 960));
    SettleSales();
    REQUIRE_EQ(StageExtra(), 0);
    const std::shared_ptr<MCFidpPlayer> player = manager.GetPlayer(annId);

    for (const auto& [name, both] : {std::pair{"WOLFHOUND LEADER", false}, std::pair{"WOLFHOUND SIX", true}})
    {
        const MCTest::Scope scope(name);
        player->Name = name;
        Settle();
        CHECK_EQ(TickerAt(2), both ? std::format("RIGHT-CLICK: REMOVE {}", name) : std::string(name));
        Shoot(std::format("remove {}", name));
        RightClickLight(2);
        CHECK(ClassicPages().MessageWords().starts_with(std::format("Remove {} from the game?", name)));
        Shoot(std::format("remove {} question", name));
        RealKey(SDL_SCANCODE_ESCAPE);
    }

    player->Name = "ANN";
    Settle();

    // A guest's game: the name alone, and nothing asked.
    manager.IsHost = false;
    CHECK_EQ(TickerAt(2), std::string("ANN"));
    RightClickLight(2);
    CHECK_EQ(ClassicPages().MessageWords(), std::string());
    manager.IsHost = true;

    // OK takes ANN out.
    static_cast<void>(TickerAt(2));
    RightClickLight(2);
    CHECK_EQ(ClassicPages().MessageWords(), std::string(RemoveAnnAsks));
    RealKey(SDL_SCANCODE_RETURN);
    CHECK_EQ(ClassicPages().MessageWords(), std::string());
    REQUIRE(SettleUntil([&ann] { return ann->Lost(); }));
    Settle();
    CHECK((ann->RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Removed)}));
    CHECK(manager.GetPlayer(annId) == nullptr);
    CHECK(MCCampaignMenu::Shown());
}

/// <summary>
/// Port fix (Redux HD): the host's chat box on CLASSIC's BRIEFING still has the keys as REMOVE's question comes up: Enter
/// answers the question, with a line half typed or none, and the line stays, said to nobody. Red before: Enter said it to
/// everyone, the player asked about too, and the question stayed.
/// </summary>
TEST_CASE_ISOLATED("game: Enter answers REMOVE's question over CLASSIC's BRIEFING, the chat's box still with the keys")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    struct MCRemoved
    {
        std::reference_wrapper<Guest> Player;
        std::string_view Asks;
        int32_t Light;
        std::string_view HalfTyped;
    };

    const MCTestGame::KeepPrefs kept;
    Guest bob("BOB", MCMatchRule::Supported);
    const std::unique_ptr<Guest> ann = PlanClassicMatch(RemoveTypingAddress, bob);
    const std::vector<MCLogChat::HistoryLine>& said = MultiPlayer()->Chat.Lines;
    const auto say = []() -> Rml::Element&
    { return MCRemadeTest::ElementOf(SwitchScreen(), MCCampaignMenu::ClassicSayId); };
    say().Focus();

    for (const auto& [player, asks, light, halfTyped] :
         {MCRemoved{.Player = bob,
                    .Asks = "Remove BOB from the game? They can't come back for 10 minutes.",
                    .Light = 3,
                    .HalfTyped = {}},
          MCRemoved{.Player = *ann, .Asks = RemoveAnnAsks, .Light = 2, .HalfTyped = "Are you th"}})
    {
        const MCTest::Scope box(halfTyped.empty() ? "nothing typed" : "a line half typed");
        MCTestGuest::RealType(std::string(halfTyped));
        Settle();
        REQUIRE_EQ(say().GetAttribute<Rml::String>("value", ""), std::string(halfTyped));
        static_cast<void>(TickerAt(light));
        RightClickLight(light);
        REQUIRE_EQ(ClassicPages().MessageWords(), std::string(asks));
        const size_t lines = said.size();
        RealKey(SDL_SCANCODE_RETURN);
        CHECK_EQ(ClassicPages().MessageWords(), std::string());
        CHECK_EQ(said.size(), lines);
        CHECK_EQ(say().GetAttribute<Rml::String>("value", ""), std::string(halfTyped));
        CHECK(SettleUntil([&player] { return player.get().Lost(); }));
    }
}

/// <summary>
/// REMOVE's question in CLASSIC's box as the player it's about leaves: gone, nothing left to answer, and the ticker, the
/// pointer still on their light's place, no longer says a right-click removes them.
/// </summary>
TEST_CASE_ISOLATED("game: REMOVE's question over CLASSIC's planning goes as its player leaves")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    const std::unique_ptr<Guest> ann = PlanClassicMatch(RemoveGoneAddress);
    const uint32_t annId = ann->Id();
    CHECK_EQ(TickerAt(2), std::string("RIGHT-CLICK: REMOVE ANN"));
    RightClickLight(2);
    REQUIRE_EQ(ClassicPages().MessageWords(), std::string(RemoveAnnAsks));
    ann->Leave();
    REQUIRE(SettleUntil([annId] { return MultiPlayer()->SessionManager->GetPlayer(annId) == nullptr; }));
    MCTestGame::RunFrame(Frame);
    CHECK_EQ(ClassicPages().MessageWords(), std::string());
    // (The name stays till the pointer moves, as 1998's.)
    CHECK_EQ(ClassicPages().TickerLine(), std::string("ANN"));
    CHECK(MCCampaignMenu::Shown());
}

/// <summary>
/// A player before another in CLASSIC's row of lights leaves, the pointer still: the other's light is under it now, but
/// the ticker names the one who left. The right-click has the ticker say who it is, and only the next one asks.
/// </summary>
TEST_CASE_ISOLATED("game: a right-click on a light in CLASSIC's planning asks about the player the ticker names alone")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    Guest bob("BOB", MCMatchRule::Supported);
    const std::unique_ptr<Guest> ann = PlanClassicMatch(RemoveShiftedAddress, bob);
    const uint32_t annId = ann->Id();
    CHECK_EQ(TickerAt(2), std::string("RIGHT-CLICK: REMOVE ANN"));
    ann->Leave();
    REQUIRE(SettleUntil([annId] { return MultiPlayer()->SessionManager->GetPlayer(annId) == nullptr; }));
    MCTestGame::RunFrame(Frame);
    CHECK_EQ(ClassicPages().TickerLine(), std::string("ANN"));
    StillRightClickLight(2);
    CHECK_EQ(ClassicPages().MessageWords(), std::string());
    CHECK_EQ(ClassicPages().TickerLine(), std::string("RIGHT-CLICK: REMOVE BOB"));
    StillRightClickLight(2);
    CHECK_EQ(ClassicPages().MessageWords(),
             std::string("Remove BOB from the game? They can't come back for 10 minutes."));
}

/// <summary>
/// REMOVE's question in CLASSIC's box as everyone is ready: it goes as the load begins, nothing of it over LOADING.
/// </summary>
TEST_CASE_ISOLATED("game: REMOVE's question over a match's planning goes as the load begins, CLASSIC")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    const std::unique_ptr<Guest> ann = PlanClassicMatch(RemoveLoadAddress);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t annId = ann->Id();
    RightClickLight(2);
    REQUIRE_EQ(ClassicPages().MessageWords(), std::string(RemoveAnnAsks));

    MCMPPlayerCheckInMessage checkIn{};
    checkIn.Header = PlainHeader(MCMPMessageType::ReadyForBattle);
    checkIn.CheckInId = static_cast<int8_t>(manager.GetPlayer(annId)->PlayerNumber);
    ann->SendTo(manager.MyPlayerID, checkIn);
    Settle();
    // ANN ready: still there to answer.
    CHECK_EQ(ClassicPages().MessageWords(), std::string(RemoveAnnAsks));
    MultiPlayer()->SendReadyForBattle();
    REQUIRE(SettleUntil([] { return MCLoadingMenu::Shown(); }));
    CHECK(MCRemadeTest::OnTop<MCLoadingScreen>() != nullptr);
    CHECK(manager.GetPlayer(annId) != nullptr);

    if (const MCOptionalRef<MCCampaignScreen> screen = MCCampaignMenu::Screen();
        screen.has_value() && screen->get().Classic().has_value())
    {
        CHECK_EQ(ClassicPages().MessageWords(), std::string());
    }
}

/// <summary>
/// Port fix (Redux HD): CAL, the player's only team mate, leaves the planning with half a line typed for him: it goes with
/// him, never to ANN, and TEAM can't be picked again, by the mouse or the keys, in both looks. Red before: Enter showed it
/// as said to a team of one, and TEAM stayed on.
/// </summary>
TEST_CASE_ISOLATED("game: a line half typed on BRIEFING for the team goes with its last other player, and TEAM is held")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    Guest cal("CAL", MCMatchRule::Supported);
    const std::unique_ptr<Guest> guest = PlanClassicMatch(LastMateAddress, cal);
    guest->Watch(MCMPMessageType::Chat);
    constexpr int32_t TeamX = 13;
    constexpr int32_t TeamY = 310;
    CHECK(!SwitchScreen().ToTeam());
    StageClick(TeamX, TeamY);
    Settle();
    REQUIRE(SwitchScreen().ToTeam());
    const auto say = [](const char* id) -> Rml::Element& { return MCRemadeTest::ElementOf(SwitchScreen(), id); };
    say(MCCampaignMenu::ClassicSayId).Focus();
    MCTestGuest::RealType("Lasers on");
    Settle();
    REQUIRE_EQ(say(MCCampaignMenu::ClassicSayId).GetAttribute<Rml::String>("value", ""), std::string("Lasers on"));
    const uint32_t calId = cal.Id();
    cal.Leave();
    REQUIRE(SettleUntil([calId] { return MultiPlayer()->SessionManager->GetPlayer(calId) == nullptr; }));
    Settle();
    CHECK_EQ(say(MCCampaignMenu::ClassicSayId).GetAttribute<Rml::String>("value", "unread"), std::string());
    CHECK(!SwitchScreen().ToTeam());
    const size_t lines = MultiPlayer()->Chat.Lines.size();
    RealKey(SDL_SCANCODE_RETURN);
    Settle();
    StageClick(TeamX, TeamY);
    Settle();
    CHECK(!SwitchScreen().ToTeam());

    SwitchTo(false);
    Settle();
    CHECK(!SwitchScreen().ToTeam());
    Rml::Element& to = say("to-brief");
    CHECK(to.GetChild(0)->IsClassSet("held"));
    MCRemadeTest::ClickOn(*to.GetChild(0));
    to.Focus(true);
    RealKey(SDL_SCANCODE_LEFT);
    Settle();
    CHECK(!SwitchScreen().ToTeam());
    CHECK_EQ(MultiPlayer()->Chat.Lines.size(), lines);
    CHECK(std::ranges::none_of(guest->ChatHeard(), [](const std::string& line) { return line.contains("Lasers"); }));
}

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-menus.md, INTERFACE STYLE): who a match's chat line goes to, the team or
/// all, is one choice for both looks: made in either, the other has it after F7, and so has the battle; every match starts
/// to all, in both.
/// </summary>
TEST_CASE_ISOLATED("game: who a line on BRIEFING goes to, chosen in one look, holds in the other")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    Guest cal("CAL", MCMatchRule::Supported);
    const std::unique_ptr<Guest> guest = PlanClassicMatch(ChatTargetAddress, cal);
    // To all, as every match's chat starts.
    CHECK(!SwitchScreen().ToTeam());
    constexpr int32_t TeamX = 13;
    constexpr int32_t TeamY = 310;
    StageClick(TeamX, TeamY);
    Settle();
    CHECK(SwitchScreen().ToTeam());

    SwitchTo(false);
    Settle();
    CHECK(SwitchScreen().ToTeam());
    constexpr int AllChoice = 1;
    Rml::Element& target = MCRemadeTest::ElementOf(SwitchScreen(), "to-brief");
    REQUIRE_EQ(MCRmlKit::Choice(target), 0);
    REQUIRE(target.GetNumChildren() > AllChoice);
    MCRemadeTest::ClickOn(*target.GetChild(AllChoice));
    Settle();
    CHECK(!SwitchScreen().ToTeam());

    SwitchTo(true);
    Settle();
    CHECK(!SwitchScreen().ToTeam());

    // To the team again, and another match starts (MCLogistics::InitializeMultiplayer): to all, in both looks.
    for (const bool classic : {true, false})
    {
        const MCTest::Scope look(classic ? "CLASSIC" : "MODERN");
        SwitchTo(classic);
        Settle();
        SwitchScreen().ChooseWhoReads(true);
        REQUIRE(MultiPlayer()->Chat.ToTeam);
        MultiPlayer()->Chat.StartMatch();
        Settle();
        CHECK(!SwitchScreen().ToTeam());
    }
}

/// <summary>
/// 1998's BEGIN MISSION sounded as it sent the player's units off (interface sound 0x3a): it does in both looks (CLASSIC
/// was silent). One look a test: a mission begun leaves the planning.
/// </summary>
TEST_CASE_ISOLATED("game: BEGIN MISSION is heard in CLASSIC as the mission begins")
{
    CheckBeginSound(MCInterfaceStyle::Classic);
}

TEST_CASE_ISOLATED("game: BEGIN MISSION is heard in MODERN as the mission begins")
{
    CheckBeginSound(MCInterfaceStyle::Modern);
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
    const std::vector<uint8_t> carried = session.SeatImages()[*own];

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
    constexpr std::array<std::pair<std::string_view, MCRmlArt::MCRetailPage>, 9> RetailPages = {
        {{"logart/lsbbk00", MCClassicTokens::Campaign::RetailPicture},
         {"logart/lspbk00", MCClassicTokens::InventoryList::PurchaseRetailPicture},
         {"logart/lsrbk00", MCClassicTokens::InventoryList::MechBayRetailPicture},
         {"ses_bk00", MCClassicTokens::Room::RetailPicture},
         {"logart/lsciim", MCClassicTokens::Inventory::RetailInfoPictures[0]},
         {"logart/lsciip", MCClassicTokens::Inventory::RetailInfoPictures[1]},
         {"logart/lsciic", MCClassicTokens::Inventory::RetailInfoPictures[2]},
         {"logart/lsciiv", MCClassicTokens::Inventory::RetailInfoPictures[3]},
         {"logart/lsbdw04", MCClassicTokens::Campaign::ChatFrameRetailPicture}}};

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
    // A header whose metal goes on to the page's frame.
    const MCPainter::MCBand metal = bandAt(88);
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
    // The metal's in every set and the campaign's pack too, though only today's is to go on to the frame.
    const int metalWidth = MCPainter::PieceWidth(metal);
    const int metalRows = metal.Bottom - metal.Top;
    WriteFilledPng(ui / metal.Piece, metalWidth, metalRows, PixelGrey);
    WriteFilledPng(ui / MCRmlArt::EarlierHdPath(metal.Piece), metalWidth * HdScale, metalRows * HdScale, EarlierGrey);
    WriteFilledPng(ui / MCRmlArt::HdPath(metal.Piece), metalWidth * HdScale, metalRows * HdScale, AppGrey);
    WriteFilledPng(ui / MCRmlArt::OwnPiecePath(ownHash, metal.Top), metalWidth, metalRows, OwnPixelRust);
    MCTestArchive::WriteBytes(pieces / (MCHdArt::PictureName(MCHdArt::PieceHash(ownHash, metal.Top)) + ".hdf"),
                              FilledHdf(metalWidth, metalRows, PackScale, OwnRust));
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

        // An HD piece's: a row in from its top, whose own is the page's to show.
        const MCUiTexture& texture = *loaded->Texture;
        const size_t row = static_cast<size_t>(texture.Width) * PixelBytes;
        const bool hdPiece = texture.Height > loaded->Height;
        REQUIRE(texture.Pixels.size() >= row * (hdPiece ? 3 : 1));
        const std::span<const uint8_t> in = std::span(texture.Pixels).subspan(hdPiece ? row : 0);
        return std::tuple{SDL_Color{in[0], in[1], in[2], in[3]}, texture.Width, texture.Height, loaded->Width,
                          loaded->Height};
    };

    // Whether a piece's first and last rows are clear, the page's own shown there.
    const auto edgesClear = [](const std::expected<MCRmlRecorder::MCLoaded, std::string>& loaded)
    {
        REQUIRE(loaded.has_value());
        const std::span<const uint8_t> pixels = loaded->Texture->Pixels;
        REQUIRE(pixels.size() >= PixelBytes);
        return pixels[PixelBytes - 1] == 0 && pixels.back() == 0;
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
    // Today's HD page's header on to its frame, over that page alone.
    const auto toFrame =
        std::ranges::find_if(drawn,
                             [&](const MCDrawn& one)
                             {
                                 const std::optional<MCRmlArt::MCWide> wide = MCRmlArt::WideOf(one.Source);
                                 return wide.has_value() && wide->TodaysHdAlone && wide->Top == metal.Top;
                             });
    REQUIRE(toFrame != drawn.end());
    CHECK_EQ(toFrame->X, metal.Through + Extra);
    CHECK_EQ(toFrame->CutWidth, metal.Frame - metal.Through);
    const std::string framePiece = toFrame->Source;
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
                const std::array sources = {headerPiece, framePiece};
                read = MCRmlArt::ReadAhead(sources, hd, files);
            }

            const auto [colour, width, height, shownWidth, shownHeight] = first(MCRmlArt::Load(headerPiece, hd, files));
            CHECK_EQ(colour.a != 0, shown.has_value());
            CHECK(!shown.has_value() || near(colour, *shown));
            CHECK_EQ(edgesClear(MCRmlArt::Load(headerPiece, hd, files)), !shown.has_value() || height > shownHeight);
            const SDL_Color atFrame = std::get<0>(first(MCRmlArt::Load(framePiece, hd, files)));
            CHECK_EQ(atFrame.a != 0, hd && folder == currentPack);
            CHECK(atFrame.a == 0 || near(atFrame, AppGrey));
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
            const std::array sources = {headerPiece, panePiece, framePiece};
            read = MCRmlArt::ReadAhead(sources, true, files);
        }

        const auto [colour, width, height, shownWidth, shownHeight] = first(MCRmlArt::Load(headerPiece, true, files));
        CHECK(near(colour, OwnRust));
        CHECK(edgesClear(MCRmlArt::Load(headerPiece, true, files)));
        CHECK_EQ(width, pieceWidth * PackScale);
        CHECK_EQ(height, rows * PackScale);
        CHECK_EQ(shownWidth, pieceWidth);
        const auto [ending, endWidth, endHeight, endShown, endRows] = first(MCRmlArt::Load(headerEnd, true, files));
        CHECK(near(ending, OwnRust));
        CHECK_EQ(endShown, MCPainter::EndFeather);
        CHECK_EQ(std::get<0>(first(MCRmlArt::Load(framePiece, true, files))).a, 0);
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
            const std::array sources = {headerPiece, panePiece, framePiece};
            read = MCRmlArt::ReadAhead(sources, false, files);
        }

        CHECK(near(std::get<0>(first(MCRmlArt::Load(headerPiece, false, files))), OwnPixelRust));
        CHECK_EQ(std::get<0>(first(MCRmlArt::Load(panePiece, false, files))).a, 0);
        CHECK_EQ(std::get<0>(first(MCRmlArt::Load(framePiece, false, files))).a, 0);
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
    /// A strip of a wide page's left column one material runs along: its rows and columns on 1998's 640x480 screen, clear
    /// of words, bars and corners (its right end moves by the column's extra width). A header's metal is its band's, as
    /// far as the page's frame; a pane's stone is its border's.
    /// </summary>
    struct MCWideStrip
    {
        double Top = 0;
        double Bottom = 0;
        int Left = 0;
        int Right = 0;
        bool Metal = false;
    };

    constexpr MCWideStrip HeaderStrip(const MCPainter::MCBand& band)
    {
        constexpr double EdgeRows = 1.5;
        constexpr int WordsPast = 4;
        return {.Top = band.Top + EdgeRows,
                .Bottom = band.Bottom - EdgeRows,
                .Left = band.SliceLeft + WordsPast,
                .Right = MCClassicTokens::Screen::HeaderFrame,
                .Metal = true};
    }

    constexpr std::array<MCWideStrip, 6> BriefingStrips = {{HeaderStrip(MCClassicTokens::Campaign::Bands[2]),
                                                            {103.2, 106, 150, 190},
                                                            {327.2, 329.5, 150, 186},
                                                            HeaderStrip(MCClassicTokens::Campaign::Bands[4]),
                                                            {346.5, 349.5, 150, 190},
                                                            {475, 478, 150, 190}}};
    constexpr std::array<MCWideStrip, 6> InventoryStrips = {{HeaderStrip(MCClassicTokens::InventoryList::PageBands[1]),
                                                             {103.2, 106, 150, 190},
                                                             {377.5, 380, 150, 190},
                                                             HeaderStrip(MCClassicTokens::InventoryList::PageBands[3]),
                                                             {396.5, 399.5, 150, 205},
                                                             {440, 476, 150, 205}}};
    constexpr std::array<MCWideStrip, 4> RoomStrips = {{HeaderStrip(MCClassicTokens::Room::Bands[2]),
                                                        {66, 69, 160, 200},
                                                        {328, 331, 160, 196},
                                                        HeaderStrip(MCClassicTokens::Room::Bands[4])}};

    /// <summary>A strip's grey levels, row after row.</summary>
    struct MCStripPixels
    {
        int Width = 0;
        int Height = 0;
        std::vector<float> Levels;

        std::span<const float> Row(int y) const
        {
            return std::span(Levels).subspan(static_cast<size_t>(y) * static_cast<size_t>(Width),
                                             static_cast<size_t>(Width));
        }
    };

    /// <summary>
    /// A join between two materials: the largest share of the strip's rows that step at one column, the mean of
    /// <paramref name="reach"/> pixels on its right another level than on its left. A brushed metal's own streaks start and
    /// end each on a row of its own.
    /// </summary>
    double WorstJoin(const MCStripPixels& strip, int reach)
    {
        constexpr float Step = 6.0f;
        double worst = 0;

        for (int x = reach; x + reach <= strip.Width; ++x)
        {
            int stepping = 0;

            for (int y = 0; y < strip.Height; ++y)
            {
                const std::span<const float> row = strip.Row(y);
                const auto mean = [&](int from)
                {
                    const std::span<const float> part =
                        row.subspan(static_cast<size_t>(from), static_cast<size_t>(reach));
                    return std::accumulate(part.begin(), part.end(), 0.0f) / static_cast<float>(reach);
                };

                stepping += std::abs(mean(x) - mean(x - reach)) > Step ? 1 : 0;
            }

            worst = std::max(worst, static_cast<double>(stepping) / strip.Height);
        }

        return worst;
    }

    /// <summary>
    /// A repeat: how alike (their correlation, 1 the same) a stretch of the strip <paramref name="width"/> pixels wide and
    /// any other place of it are, the most of a few stretches along it, each with any texture to tell by.
    /// </summary>
    double WorstRepeat(const MCStripPixels& strip, int width)
    {
        constexpr int Stretches = 5;
        constexpr int MostRows = 8;
        constexpr double LeastTexture = 1.5;
        const int rows = std::min(strip.Height, MostRows);
        const int places = strip.Width - width;
        REQUIRE(places > 0);

        // Rows evenly down the strip, a stretch's levels less each row's mean, and the root of their squares' sum.
        const auto stretch = [&](int left, std::vector<double>& levels)
        {
            levels.clear();
            double squares = 0;

            for (int i = 0; i < rows; ++i)
            {
                const std::span<const float> part =
                    strip.Row(i * strip.Height / rows).subspan(static_cast<size_t>(left), static_cast<size_t>(width));
                const double mean = std::accumulate(part.begin(), part.end(), 0.0) / width;

                for (const float level : part)
                {
                    levels.push_back(level - mean);
                    squares += levels.back() * levels.back();
                }
            }

            return std::sqrt(squares);
        };

        double worst = 0;
        bool told = false;
        std::vector<double> one;
        std::vector<double> other;

        for (int i = 0; i < Stretches; ++i)
        {
            const int left = places * i / (Stretches - 1);
            const double size = stretch(left, one);

            if (size < LeastTexture * std::sqrt(static_cast<double>(one.size())))
            {
                continue;
            }

            told = true;

            for (int at = 0; at <= places; ++at)
            {
                // (A stretch is like itself a few pixels along.)
                if (std::abs(at - left) < width / 4)
                {
                    continue;
                }

                const double otherSize = stretch(at, other);
                worst = std::max(worst, std::transform_reduce(one.begin(), one.end(), other.begin(), 0.0) /
                                            (size * std::max(otherSize, 1.0)));
            }
        }

        CHECK(told);
        return worst;
    }

    /// <summary>
    /// Every strip of a page's left column as the window shows it, the column <paramref name="extra"/> wider than
    /// 1998's: no join in a header's metal, and no stretch of any strip seen again along it.
    /// </summary>
    void CheckWideStrips(std::span<const MCWideStrip> strips, int extra, bool hd)
    {
        // The unmended joins stepped in 0.71 to 0.85 of the rows, today's metal in 0.27 at most; a slice repeated is
        // 1.00 alike, today's strips 0.85 at most (1998's thinnest). 1998's own pixels step together anywhere.
        constexpr double MostStepping = 0.45;
        constexpr double MostAlike = 0.93;
        constexpr double JoinReach = 1.5;
        constexpr int LeastReach = 3;
        constexpr int StretchWidth = 40;
        const auto window = MCInput::Display()->ReadWindow();
        REQUIRE(window.has_value());
        const float scale = MCRmlClassic::PixelsAStagePixel({window->Width, window->Height},
                                                            MCRmlClassic::FillingWidth(window->Width, window->Height));

        for (const MCWideStrip& strip : strips)
        {
            const MCTest::Scope scope(std::format("the strip at row {}", strip.Top));
            const SDL_Rect box = {static_cast<int>(std::ceil(static_cast<float>(strip.Left) * scale)),
                                  static_cast<int>(std::ceil(strip.Top * scale)),
                                  static_cast<int>(static_cast<float>(strip.Right + extra - strip.Left) * scale) - 2,
                                  static_cast<int>((strip.Bottom - strip.Top) * scale)};
            REQUIRE(box.w > 0 && box.x + box.w <= window->Width);
            REQUIRE(box.h > 0 && box.y + box.h <= window->Height);
            MCStripPixels pixels{.Width = box.w, .Height = box.h};

            for (int y = box.y; y < box.y + box.h; ++y)
            {
                for (int x = box.x; x < box.x + box.w; ++x)
                {
                    const SDL_Color pixel = window->Pixels[static_cast<size_t>(y) * static_cast<size_t>(window->Width) +
                                                           static_cast<size_t>(x)];
                    pixels.Levels.push_back(static_cast<float>(pixel.r + pixel.g + pixel.b) / 3.0f);
                }
            }

            const double alike = WorstRepeat(pixels, static_cast<int>(StretchWidth * scale));
            const double stepping = WorstJoin(pixels, std::max(static_cast<int>(JoinReach * scale), LeastReach));
            const MCTest::Scope found(std::format("alike {:.2f}, stepping {:.2f}", alike, stepping));
            CHECK(alike <= MostAlike);
            CHECK(!hd || !strip.Metal || stepping <= MostStepping);
        }
    }

    /// <summary>
    /// Each band's edges as the window shows them: every row of the window about an edge is as bright right of where the
    /// band's piece starts as left of it, where the page's own picture is.
    /// </summary>
    void CheckBandEdges(std::span<const MCPainter::MCBand> bands, int extra)
    {
        // 1998's lines differ by 38 along an edge; a line a window's pixel thicker past a piece's start, by 120 and more.
        constexpr double MostApart = 60;
        constexpr int Reach = 36;
        constexpr int Past = 5;
        const auto window = MCInput::Display()->ReadWindow();
        REQUIRE(window.has_value());
        const float scale = MCRmlClassic::PixelsAStagePixel({window->Width, window->Height},
                                                            MCRmlClassic::FillingWidth(window->Width, window->Height));
        const auto level = [&](int row, int from, int to)
        {
            const int left = static_cast<int>(static_cast<float>(from) * scale);
            const int right = static_cast<int>(static_cast<float>(to) * scale);
            double sum = 0;

            for (int x = left; x < right; ++x)
            {
                const SDL_Color pixel = window->Pixels[static_cast<size_t>(row) * static_cast<size_t>(window->Width) +
                                                       static_cast<size_t>(x)];
                sum += (pixel.r + pixel.g + pixel.b) / 3.0;
            }

            return sum / (right - left);
        };

        for (const MCPainter::MCBand& band : bands)
        {
            for (const int edge : {band.Top, band.Bottom})
            {
                const int first = std::max(static_cast<int>(static_cast<float>(edge - 1) * scale), 0);
                const int last = std::min(static_cast<int>(static_cast<float>(edge + 1) * scale), window->Height - 1);

                for (int row = first; row <= last; ++row)
                {
                    const double before = level(row, band.SliceLeft - Reach, band.SliceLeft);
                    const double after =
                        level(row, band.SliceLeft + Past, band.SliceLeft + Past + std::min(extra, Reach));
                    const MCTest::Scope scope(
                        std::format("the edge at {}, the window's row {}: {:.0f}, {:.0f}", edge, row, before, after));
                    CHECK(std::abs(before - after) <= MostApart);
                }
            }
        }
    }

    /// <summary>
    /// A page looked at (<paramref name="check"/>, given whether HD art is on) in windows of the players' shapes, the
    /// 3:2 Mac's to 32:9, in 1998's pixels and then, with --hd-pack, in the pack's HD art; --shots saves each.
    /// </summary>
    void AtEachWideWindow(std::string_view name, const std::function<void()>& settle,
                          const std::function<void(bool hd)>& check)
    {
        constexpr std::array<std::pair<int, int>, 5> WideWindows = {
            {{1728, 1084}, {1920, 1200}, {1920, 1080}, {2560, 1080}, {3840, 1080}}};
        MCDisplay& display = *MCInput::Display();
        std::vector<bool> arts = {false};

        if (const std::optional<std::string_view> pack = MCTest::Option("hd-pack"); pack.has_value())
        {
            MCHdArt::SetPackFolder(std::filesystem::absolute(std::filesystem::path(*pack)));
            GlobalLog()->AttachHdArt();
            arts.push_back(true);
        }

        MCRmlArt::SetReadsAtOnce(true);

        for (const bool hd : arts)
        {
            GHdArt = hd ? 1 : 0;
            MCRmlFlow::Menus();

            for (const auto& [width, height] : WideWindows)
            {
                const MCTest::Scope scope(std::format("{} {}x{}{}", name, width, height, hd ? ", HD" : ""));
                REQUIRE(MCMenusPictures::SetWindowPixels(display, width, height));
                settle();
                MCMenusPictures::WindowNow(display, std::format("{}{}", name, hd ? " hd" : ""));
                check(hd);
            }
        }
    }
}

/// <summary>
/// Port-only (the user's, 29 Dec: "can we have a test for the mismatched texture for the metal bar? feels like it keeps
/// coming back / as well as the excessive repeat when we stretch a texture for ultrawide"): CLASSIC's wide campaign pages as
/// the window shows them, at the players' shapes: each header's metal is one from its words to the frame, and no material
/// shows a stretch of itself again. Before it, only the pieces' files were checked, and a join lies between two.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's wide campaign pages show no join in their metal and nothing repeated")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCTab = MCCampaignScreen::MCTab;
    const MCTestGame::KeepPrefs kept;
    const MCWidePiecesRestore restore;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    std::optional<MCTestGame::PinnedSaves> saves;
    REQUIRE(MCTestGame::StartLogistics([&saves] { saves.emplace(); }));
    SettleSales();
    NewCampaign();

    for (const auto& [tab, name] :
         {std::pair{MCTab::Briefing, "wide briefing"}, std::pair{MCTab::Purchasing, "wide purchasing"},
          std::pair{MCTab::MechBay, "wide mech bay"}})
    {
        ShowPage(tab);
        AtEachWideWindow(name, SettleSales,
                         [tab](bool hd)
                         {
                             const std::span<const MCWideStrip> strips =
                                 tab == MCTab::Briefing ? std::span<const MCWideStrip>(BriefingStrips)
                                                        : std::span<const MCWideStrip>(InventoryStrips);
                             const int extra = MCCampaignMenu::Screen()->get().Classic()->get().LeftExtra();
                             CheckWideStrips(strips, extra, hd);
                             CheckBandEdges(tab == MCTab::Briefing
                                                ? std::span<const MCPainter::MCBand>(MCClassicTokens::Campaign::Bands)
                                                : MCClassicTokens::InventoryList::PageBands,
                                            extra);
                         });
    }
}

/// <summary>The same of CLASSIC's room.</summary>
TEST_CASE_ISOLATED("game: CLASSIC's wide room shows no join in its metal and nothing repeated")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs kept;
    const MCWidePiecesRestore restore;
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    REQUIRE(MultiPlayer() != nullptr);
    MultiPlayer()->SessionManager->ConnectTcp(WideRoomAddress);
    MCTestGuest::HostOnLan("Commander", "Test game", 6);
    REQUIRE(SettleUntil([] { return RoomScreenShown(); }));
    AtEachWideWindow("wide room", SettleSales,
                     [](bool hd)
                     {
                         const auto [width, height] = WindowPixels();
                         const int extra = MCRmlClassic::FillingWidth(width, height) - MCRmlClassic::ScreenWidth;
                         CheckWideStrips(RoomStrips, extra, hd);
                         CheckBandEdges(MCClassicTokens::Room::Bands, extra);
                     });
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
