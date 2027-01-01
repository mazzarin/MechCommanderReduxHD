#include "stdafx.h"
#include "ClassicStage.h"
#include "MCTest.h"
#include "MCInternetSpots.h"
#include "MCMenusPictures.h"
#include "MCMissionModules.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "platform/MCManualClock.h"
#include "gui/MCGuiPort.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCScreenChange.h"
#include "gui/MCScreenFlow.h"
#include "lib/MCFile.h"
#include "lib/MCFitIniFile.h"
#include "logistics/MCBriefingText.h"
#include "logistics/MCCampaignClassic.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCClassicParts.h"
#include "logistics/MCChatView.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCIdleCheck.h"
#include "logistics/MCLoadingMenu.h"
#include "logistics/MCLogChat.h"
#include "logistics/MCLogisticsTabs.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCMissionNames.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCOperationVideo.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurVehicleList.h"
#include "logistics/MCRoomScreen.h"
#include "logistics/MCSavesMenu.h"
#include "logistics/MCStore.h"
#include "logistics/MCUnitLimits.h"
#include "gui/MCUpdateDisplay.h"
#include "main/MCForceMessages.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCGameSession.h"
#include "main/MCGameStrings.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogPart.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "lib/MCFatal.h"
#include "main/MCMissionGlobals.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "ui/MCMenusStyle.h"
#include "mission/MCMission.h"
#include "mission/MCResultsMenu.h"
#include "mission/MCScenario.h"
#include "mission/MCScenarioObjectives.h"
#include "linkup/MCFidpMessage.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCLinkupMessages.h"
#include "linkup/MCSessionManager.h"
#include "main/MCMPPlayerLights.h"
#include "network/MCGameDataHash.h"
#include "network/MCMPGameConfiguration.h"
#include "network/MCMultiPlayer.h"
#include "network/MCMultiPlayerHandlers.h"
#include "network/MCRoomEnd.h"
#include "platform/MCDirectPlay.h"
#include "platform/MCRenderer.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "platform/MCUploadSlots.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlChecks.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlKit.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlSystem.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/ElementUtilities.h>
#include "object/MCMasterComponent.h"
#include "object/MCMover.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "logistics/MCMenuDialog.h"
#include "main/MCLogisticsShared.h"

// Port-only (SPEC-menus.md's stage 8): the campaign's screens remade (logistics/MCCampaignMenu), BRIEFING with 1998's
// DEPLOYMENT folded in (round 15), its drop's rules the 1998 briefing's own (logistics/MCDeploy).

namespace
{
    using MCRemadeTest::ClickOn;
    using MCRemadeTest::DragTo;
    using MCRemadeTest::ElementOf;
    using MCRemadeTest::Middle;
    using MCRemadeTest::OnRow;
    constexpr float FlowFrame = MCRemadeTest::MouseFrame;
    constexpr int32_t MostChangeFrames = 600;
    /// <summary>RmlUi's clock moved on before a picture: past every motion (the ramp's fill, a refusal's reason).</summary>
    constexpr double SettleSeconds = 3.0;
    /// <summary>The pictures' resource points (the first mission gives none; enough for the buy window's).</summary>
    constexpr int32_t ShotPoints = 48600;
    /// <summary>BRIEFING's "%s has entered the mission." and the buffer it is cut to (MCDeploy's ReadyString).</summary>
    constexpr uint32_t EnteredString = 0x379;
    constexpr int EnteredLength = 199;
    /// <summary>A line to all's text colour, as the 1998 chat box sends it (MCLogChatInput).</summary>
    constexpr int32_t AllTextColour = 6;

    /// <summary>As brf0101.txt writes it: its codes, a title, objectives carried on a line, the fire support, warnings.</summary>
    constexpr std::string_view FirstBriefing = "%fm%fc1%c****CLASSIFIED****%n\r\n"
                                               "%fs%fc4%cFEDCOM:BEACHHEAD/01PRDN01%n\r\n"
                                               "%fc5%c----------%n\r\n"
                                               "%fc6%c***LIBERATE WORK CAMPS***%n\r\n"
                                               "%fc21-Destroy Camp \"Alpha\" HQ and%n\r\n"
                                               "%t9Natural Gas Tower%n\r\n"
                                               "2-Destroy all three Garrison Buildings at%n\r\n"
                                               "%t9the Garrison Base%n%n\r\n"
                                               "%fc6FIRE SUPPORT:%n\r\n"
                                               "%fc2%t12ARTILLERY: 4 Small  1 Large%n\r\n"
                                               "%t12SENSOR PROBE: 0%n\r\n"
                                               "%t12CAMERA DRONE: 2%n\r\n"
                                               "%fc5%c----------%n\r\n"
                                               "%fc4The Smoke Jaguars have been putting dissidents into camps.%n%n\r\n"
                                               "At %fc2\"Alpha\"%fc4, destroy  the Camp HQ.%n%n\r\n"
                                               "%fc1%fm%c**TACTICAL WARNING**%n\r\n"
                                               "%fc2%fs*Automated turret defenses reported in%n\r\n"
                                               "%t9area.%n\r\n"
                                               "%fc2*Clan ULLER OmniMech reported in area.%n%n\r\n"
                                               "%fc6<<<<END DISPATCH\r\n";

    /// <summary>MCTestGame::RunWhileChanging, at these tests' frames.</summary>
    void RunWhileChanging()
    {
        MCTestGame::RunWhileChanging(FlowFrame);
    }

    /// <summary>The remade screen, which must show.</summary>
    MCCampaignScreen& Shown()
    {
        REQUIRE(MCCampaignMenu::Screen().has_value());
        REQUIRE(MCCampaignMenu::Shown());
        return MCCampaignMenu::Screen()->get();
    }

    /// <summary>The store's first good in stock (its parts: the first mission's store has some sold out).</summary>
    size_t FirstInStore(const MCLogisticsTabs& tabs)
    {
        const auto inStore =
            std::ranges::find_if(tabs.StoreGoods(), [](const MCLogisticsTabs::MCGood& good) { return !good.Off; });
        REQUIRE(inStore != tabs.StoreGoods().end());
        return static_cast<size_t>(inStore - tabs.StoreGoods().begin());
    }

    /// <summary>
    /// Moves the game's clock on to the next day's <paramref name="sinceNoon"/> nanoseconds past noon (the manual clock
    /// starts at noon), so the bar's clock shows the same however many frames came before.
    /// </summary>
    void SetTimeOfDay(uint64_t sinceNoon)
    {
        constexpr uint64_t Day = 24ull * 60 * 60 * 1'000'000'000;
        auto& clock = dynamic_cast<MCManualClock&>(MCGameContext::Current().Clock());
        clock.Advance(Day - clock.Nanoseconds() % Day + sinceNoon);
    }

    /// <summary>A new campaign's first briefing with the remade screens, logistics up.</summary>
    void StartFirstBriefing()
    {
        // As long after noon as the start takes on an idle machine, when the pictures' hashes were recorded.
        constexpr uint64_t BriefingShown = 1'133'333'356;
        REQUIRE(MCTestGame::StartLogistics());
        RunWhileChanging();
        NewCampaign();
        RunWhileChanging();
        // The screens' changes take as many frames as their pictures take to be read: more on a busy machine.
        SetTimeOfDay(BriefingShown);
    }

    /// <summary>
    /// The window's picture once settled, its hash named by <paramref name="what"/> and its size ("deploy 640x480:
    /// 0x..."), saved with <c>--shots</c>.
    /// </summary>
    std::string DrawnWindow(std::string_view what)
    {
        constexpr int32_t SettleFrames = 4;
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        REQUIRE(display != nullptr);

        for (int32_t frame = 0; frame < SettleFrames; frame++)
        {
            MCTestGame::RunFrame(FlowFrame);
        }

        const auto window = display->ReadWindow();
        REQUIRE(window.has_value());

        if (const std::optional<std::filesystem::path> path =
                MCMenusPictures::ShotPath(std::format("campaign_{}_{}x{}", what, window->Width, window->Height));
            path.has_value())
        {
            REQUIRE(display->SaveWindowScreenshot(*path).has_value());
        }

        return std::format("{} {}x{}: {:#010x}", what, window->Width, window->Height,
                           MCMenusPictures::PictureHash(*window));
    }

    /// <summary>The frames' window sizes' hashes of a picture (640x480, 1280x720, 1280x1024).</summary>
    using MCFrameHashes = std::array<uint32_t, MCMenusPictures::FrameWindows.size()>;

    /// <summary>
    /// The window drawn as <paramref name="what"/> at each of the frames' sizes, RmlUi's clock moved past every motion
    /// first, checked against <paramref name="hashes"/>.
    /// </summary>
    void DrawnEach(MCDisplay& display, double& clock, std::string_view what, const MCFrameHashes& hashes)
    {
        for (size_t i = 0; i < MCMenusPictures::FrameWindows.size(); i++)
        {
            const MCMenusPictures::MCWindowSize& size = MCMenusPictures::FrameWindows[i];
            REQUIRE(MCMenusPictures::SetWindowPixels(display, size.Width, size.Height));
            clock += SettleSeconds;
            CHECK_EQ(DrawnWindow(what), std::format("{} {}x{}: {:#010x}", what, size.Width, size.Height, hashes[i]));
        }
    }

    /// <summary>
    /// At every window the players' reports name: every element inside the window, no two siblings overlapping, no text
    /// spilling or cut (MCRmlChecks::BoxProblems); every text at least 8 units high, at its contrast (Illegible).
    /// </summary>
    void CheckLaidOut(MCRmlMenus& menus, std::string_view what)
    {
        for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
        {
            menus.SetWindow(window.Width, window.Height);
            menus.Frame();
            // The screen's frame at this size (a card carried by the keys follows the focus), laid out again.
            menus.Menus().Tend();
            menus.Frame();
            const float unit = MCRmlMenus::MenusUnit(window.Width, window.Height);
            const std::string where = std::format("{} {}x{}: ", what, window.Width, window.Height);
            CHECK_EQ(where + MCRmlChecks::BoxProblems(menus.Menus().Context()), where);
            CHECK_EQ(where + MCRmlChecks::Illegible(menus.Menus().Context(), unit), where);
            CHECK_EQ(where + MCRmlChecks::RhythmProblems(menus.Menus().Context(), unit), where);
        }
    }

    /// <summary>
    /// At every window the players' reports name, each time limit BRIEFING shows (the mission's beside OBJECTIVES, an
    /// objective's beside its words) on one line, its right edge at its row's: what fault has crept back where not, as
    /// "<window>: <words> <lines high>, <units off the right>; " (WIP 5 wrapped "MISSION TIME / LIMIT 15:00").
    /// </summary>
    void CheckTimeLimitsOneLine(MCRmlMenus& menus, const MCCampaignScreen& screen, std::string_view what, size_t limits)
    {
        constexpr float MostLines = 1.5f;
        constexpr float EdgeSlack = 0.5f;
        REQUIRE(screen.Document().has_value());

        for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
        {
            menus.SetWindow(window.Width, window.Height);
            menus.Frame();
            Rml::ElementList shown;
            screen.Document()->get().QuerySelectorAll(shown, ".time-limit");
            std::erase_if(shown, [](Rml::Element* limit) { return !limit->IsVisible(true); });
            const std::string where = std::format("{} {}x{}: ", what, window.Width, window.Height);
            CHECK_EQ(where + std::to_string(shown.size()), where + std::to_string(limits));
            std::string faults;

            for (Rml::Element* limit : shown)
            {
                const float lines = limit->GetBox().GetSize(Rml::BoxArea::Content).y / limit->GetLineHeight();
                Rml::Element& row = *limit->GetParentNode();
                const float rowRight =
                    row.GetAbsoluteOffset(Rml::BoxArea::Content).x + row.GetBox().GetSize(Rml::BoxArea::Content).x;
                const float right =
                    limit->GetAbsoluteOffset(Rml::BoxArea::Border).x + limit->GetBox().GetSize(Rml::BoxArea::Border).x;

                if (lines > MostLines || std::abs(rowRight - right) > EdgeSlack)
                {
                    faults += std::format("{} {:.1f}, {:.1f}; ", limit->GetInnerRML(), lines, rowRight - right);
                }
            }

            CHECK_EQ(where + faults, where);
        }
    }

    /// <summary>The window's picture saved (with --shots) as <paramref name="name"/> at its size.</summary>
    void Shot(std::string_view name)
    {
        // The hash isn't checked here: the tests that check it draw on the software renderer.
        static_cast<void>(DrawnWindow(name));
    }

    /// <summary>The window's picture saved (with --shots) as <paramref name="name"/> at 640x480 and 1920x1080.</summary>
    void ShotWide(std::string_view name)
    {
        constexpr MCMenusPictures::MCWindowSize Wide{1920, 1080};
        Shot(name);
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        REQUIRE(display != nullptr);
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, Wide.Width, Wide.Height));
        Shot(name);
    }

    /// <summary>
    /// READY AREA's first unit carried by the mouse over drop slot <paramref name="slot"/> with one ton too few free:
    /// refused there, as deploy_b_heavy's frame.
    /// </summary>
    void HoldTooHeavy(const MCCampaignScreen& screen, size_t slot)
    {
        const std::shared_ptr<MCLogPart> held = MCDeploy::ReadyUnits()[0];
        MaxDeployTonnage = CurDeployTonnage + static_cast<int32_t>(held->CurTonnage) - 1;
        DragTo(ElementOf(screen, "ready0"), ElementOf(screen, std::format("slot{}", slot)), false);
        REQUIRE(screen.Carried() == held);
    }

    /// <summary>
    /// The first briefing's operation video opened by V, run until it has shown <paramref name="frames"/> frames
    /// (Betty's line first); the window.
    /// </summary>
    /// <summary>
    /// The elements of <paramref name="screen"/> shown with a ground (a background colour) past <paramref name="inside"/>'s
    /// box, by more than <paramref name="slack"/> units: their tags and ids, or nothing.
    /// </summary>
    std::string GroundsOutside(const MCRmlScreen& screen, Rml::Element& inside, float slack)
    {
        REQUIRE(screen.Document().has_value());
        const Rml::Vector2f low = inside.GetAbsoluteOffset(Rml::BoxArea::Border);
        const Rml::Vector2f high = low + inside.GetBox().GetSize(Rml::BoxArea::Border);
        std::vector<Rml::Element*> left = {&screen.Document()->get()};
        std::string outside;

        while (!left.empty())
        {
            Rml::Element* element = left.back();
            left.pop_back();

            for (int child = 0; child < element->GetNumChildren(); child++)
            {
                left.push_back(element->GetChild(child));
            }

            if (!element->IsVisible(true) || element->GetComputedValues().background_color().alpha == 0)
            {
                continue;
            }

            const Rml::Vector2f at = element->GetAbsoluteOffset(Rml::BoxArea::Border);
            const Rml::Vector2f end = at + element->GetBox().GetSize(Rml::BoxArea::Border);

            if (at.x < low.x - slack || at.y < low.y - slack || end.x > high.x + slack || end.y > high.y + slack)
            {
                outside += std::format(" {}#{}", element->GetTagName(), element->GetId());
            }
        }

        return outside;
    }

    MCOperationVideoWindow& PlayVideoTo(uint32_t frames)
    {
        constexpr int32_t MostFrames = 2400;
        MCScreenInput::RealKey(SDL_SCANCODE_V);
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(MCVideoMenu::Shown());
        MCOperationVideoWindow& window = MCVideoMenu::Window()->get();
        REQUIRE(window.Video().has_value());

        for (int32_t frame = 0; frame < MostFrames && window.Video()->get().Shown() < frames; frame++)
        {
            MCTestGame::RunFrame(FlowFrame);
        }

        REQUIRE(window.Video().has_value());
        REQUIRE_EQ(window.Video()->get().Shown(), frames);
        return window;
    }

    /// <summary>The drop zone tags BRIEFING's map shows, in the document's order (F1 to F3).</summary>
    std::vector<Rml::Element*> ZoneTagsShown(const MCCampaignScreen& screen)
    {
        REQUIRE(screen.Document().has_value());
        Rml::ElementList tags;
        screen.Document()->get().QuerySelectorAll(tags, "#bf-map .zone-tag");
        std::erase_if(tags, [](Rml::Element* tag) { return !tag->IsVisible(true); });
        return tags;
    }

    /// <summary>
    /// The screen's BRIEFING showing the campaign's briefing <paramref name="file"/> (a file in the game's missions) for
    /// its <paramref name="mission"/>.
    /// </summary>
    void ShowBriefing(MCCampaignScreen& screen, std::string_view file, std::string_view mission)
    {
        GlobalLog()->BriefingTextPath = GamePath(MissionPath, file);
        // Its own mission the campaign's current, as in play: the BRIEFING shows that battle's objectives, time limit
        // and fire support (MCBriefingText::UseBattle).
        Mission()->Scenarios.at(static_cast<size_t>(Mission()->CurrentScenario)) = mission;
        screen.SetUp(MCCampaignScreen::MCTab::Briefing);
        MCTestGame::RunFrame(FlowFrame);
    }

    /// <summary>
    /// The mission begun, past its start-up until units move (as MCTestGame::StartMission waits): the world's part of
    /// the screen (clear of the interface: the panels at the left, the mech bar at the bottom), in palette indices, shows
    /// the mission's ground, no one colour over half of it and the dark round the map (index 16, the game's black: all
    /// a camera scrolled off the map shows) a tenth at most.
    /// </summary>
    void CheckWorldShown(std::string_view what)
    {
        constexpr int32_t StartedTurn = 30;
        constexpr int32_t MostStartFrames = 3000;
        constexpr uint8_t Dark = 0x10;
        constexpr size_t DarkMostShare = 10;

        for (int32_t frame = 0; frame < MostStartFrames && Turn <= StartedTurn; frame++)
        {
            MCTestGame::RunFrame(1.0f / 15.0f);
        }

        REQUIRE(Turn > StartedTurn);
        const MCWindow& screen = ScreenPort()->Bitmap();
        const int32_t width = screen.XMax + 1;
        const int32_t height = screen.YMax + 1;
        const std::vector<uint8_t> shown = MCScreenInput::ShownScreen();
        REQUIRE_EQ(shown.size(), static_cast<size_t>(width) * static_cast<size_t>(height));
        std::array<size_t, 256> counts{};
        size_t pixels = 0;

        for (int32_t y = height / 4; y < height - height / 8; y++)
        {
            for (int32_t x = width / 3; x < width; x++)
            {
                counts[shown[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]]++;
                pixels++;
            }
        }

        const auto commonest = std::ranges::max_element(counts);
        std::cout << std::format("  {}: of the world's {} pixels, {} index {} (the commonest), {} the dark\n", what,
                                 pixels, *commonest, commonest - counts.begin(), counts[Dark]);
        MCScreenInput::SaveShot(std::format("campaign_world_{}", what), MCScreenInput::ScreenHash());
        CHECK(*commonest * 2 < pixels);
        CHECK(counts[Dark] * DarkMostShare < pixels);
    }
}

/// <summary>
/// Two 1998 objectives whose words read as a slip, "Destroy 12 of 12 Ordnance Trucks" (Linchpin 2) and "Capture 7 of 7
/// Salvage Rigs" (Gorgon 2), say "all" in the briefing (BRIEFING's and the loading screen's read) and in the battle (the
/// mission file's names, the tactical map's and the results'), the rest of the briefing's line kept: the app's table
/// (ui/missions.json) matches 1998's own files (you, 28 Nov: "sure"). The other objectives as written.
/// </summary>
TEST_CASE_ISOLATED("game: Linchpin 2's and Gorgon 2's objectives say all 12 and all 7, in the briefing and the battle")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Booted first: the missions' files lie in the game's archives.
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCMissionNames::Load(MCMissionNames::AppFile()).has_value());

    struct MCAllOf
    {
        std::string_view Mission;
        std::string_view Briefing;
        int32_t Number = 0;
        std::string_view Briefed;
        std::string_view Named;
        std::string_view FirstNamed;
    };

    const std::shared_ptr<MCMission> mission = Mission();
    REQUIRE(mission != nullptr);
    const std::vector<std::string> scenarios = mission->Scenarios;
    const int32_t current = mission->CurrentScenario;

    for (const MCAllOf& one :
         {MCAllOf{"mis0402", "brf0402.txt", 2, "Destroy all 12 Ordnance Trucks for additional Resource Points",
                  "Destroy all 12 Ordnance Trucks", "Destroy 7 of 12 Ordnance Trucks"},
          MCAllOf{"mcx0202", "xbrf0202.txt", 3, "Capture all 7 Salvage Rigs", "Capture all 7 Salvage Rigs",
                  "Capture 4 of 7 Salvage Rigs"}})
    {
        const MCTest::Scope scope{std::string(one.Mission)};
        const auto at = static_cast<size_t>(one.Number - 1);
        GlobalLog()->BriefingTextPath = GamePath(MissionPath, one.Briefing);
        // The BRIEFING's objectives line up with its battle's (MCBriefingText::UseBattle): its own words, the battle's
        // secondary (its "(secondary)" left to the tag). Its mission the campaign's current.
        mission->Scenarios = {std::string(one.Mission)};
        mission->CurrentScenario = 0;
        const MCCampaignMenu::MCMissionRead read = MCCampaignMenu::ReadMission();
        mission->Scenarios = scenarios;
        mission->CurrentScenario = current;
        REQUIRE(read.Briefing.Objectives.size() > at);
        CHECK_EQ(read.Briefing.Objectives[at].Text, std::string(one.Briefed));
        CHECK(read.Briefing.Objectives[at].Secondary);
        CHECK_EQ(read.Briefing.Objectives[0].Text, std::string(one.FirstNamed));

        MCFitIniFile file;
        REQUIRE_EQ(file.Open(GamePath(MissionPath, one.Mission, ".fit")), 0);
        REQUIRE_EQ(file.SeekBlock("Objectives"), 0);
        uint32_t count = 0;
        REQUIRE_EQ(file.ReadIdULong("NumObjectives", count), 0);
        MCObjectiveList objectives;
        REQUIRE(objectives.Load(file, count).has_value());
        objectives.NameAsMenus(one.Briefing);
        REQUIRE(objectives.Count() > one.Number - 1);
        CHECK_EQ(objectives[one.Number - 1].Name, std::string(one.Named));
        CHECK_EQ(objectives[0].Name, std::string(one.FirstNamed));
    }
}

/// <summary>
/// Port-only (Redux HD's fan campaigns, 4 Dec, the user's call): the remade BRIEFING shows its battle's objectives, time
/// limit and fire support in place of its text's (45 fan missions' briefings listed other objectives than their battles,
/// 56 timers went unmentioned); the fire support when the text has its lines or the battle gives any.
/// </summary>
TEST_CASE("logistics: a briefing shows its battle's objectives, time limit and fire support in place of its text's")
{
    using MCBriefingText::MCObjective;
    constexpr std::string_view Raid = "%fc6%c***Raid***%n%fc21-Raid the depot%n%n%fc5%c-----%n%fc4Go.%n";
    MCBriefingText::MCRead read = MCBriefingText::Read(Raid);
    const MCBriefingText::MCBattle battle{
        .Objectives = {{.Text = "Destroy Depot"}, {.Text = "Capture Crates", .TimeLimit = "4:00", .Secondary = true}},
        .TimeLimit = "25:00",
        .FireSupport = {.SensorProbes = 1}};
    MCBriefingText::UseBattle(read, battle);
    CHECK((read.Objectives == battle.Objectives));
    CHECK_EQ(read.TimeLimit, std::string("25:00"));
    REQUIRE(read.FireSupport.has_value());
    CHECK((*read.FireSupport == MCBriefingText::MCFireSupport{.SensorProbes = 1}));
    CHECK_EQ(read.Orders, std::vector<std::string>{"Go."});

    // A list that lines up with the battle's keeps its words: the battle's time limit and secondary, the note dropped.
    MCBriefingText::MCRead noted =
        MCBriefingText::Read("%fc6%c***Raid***%n%fc21-Capture the crates (secondary)%n%n%fc5%c-----%n%fc4Go.%n");
    MCBriefingText::UseBattle(noted, MCBriefingText::MCBattle{.Objectives = {battle.Objectives[1]}});
    CHECK((noted.Objectives ==
           std::vector<MCObjective>{{.Text = "Capture the crates", .TimeLimit = "4:00", .Secondary = true}}));

    MCBriefingText::MCRead plain = MCBriefingText::Read(Raid);
    MCBriefingText::UseBattle(plain, MCBriefingText::MCBattle{});
    CHECK(plain.Objectives.empty());
    CHECK(!plain.FireSupport.has_value());
    CHECK_EQ(MCBriefingText::Clock(90), std::string("1:30"));
}

/// <summary>
/// Port-only (Redux HD, 4 Dec): a mission's battle as its file sets it (MCLogistics::BattleOf): Skyhook 4's one
/// objective, its 15-minute limit and its fire support, as its 1998 briefing gives them.
/// </summary>
TEST_CASE_ISOLATED("game: Skyhook 4's battle has the objective, time limit and fire support its briefing gives")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Booted first: the missions' files lie in the game's archives.
    REQUIRE(MCTestGame::StartLogistics());
    const std::optional<MCBriefingText::MCBattle> battle = MCLogistics::BattleOf("mis0204");
    REQUIRE(battle.has_value());
    REQUIRE_EQ(battle->Objectives.size(), size_t{1});
    CHECK(!battle->Objectives[0].Secondary);
    CHECK_EQ(battle->TimeLimit, std::string("15:00"));
    CHECK((battle->FireSupport == MCBriefingText::MCFireSupport{.SmallArtillery = 2, .SensorProbes = 1}));
    CHECK(!MCLogistics::BattleOf("no such mission").has_value());
}

TEST_CASE("logistics: a briefing's text is read into its objectives, fire support, orders and warnings")
{
    const MCBriefingText::MCRead read = MCBriefingText::Read(FirstBriefing);
    REQUIRE_EQ(read.Objectives.size(), size_t{2});
    CHECK_EQ(read.Objectives[0].Text, std::string("Destroy Camp \"Alpha\" HQ and Natural Gas Tower"));
    CHECK_EQ(read.Objectives[1].Text, std::string("Destroy all three Garrison Buildings at the Garrison Base"));
    CHECK(read.TimeLimit.empty());
    REQUIRE(read.FireSupport.has_value());
    CHECK((*read.FireSupport ==
           MCBriefingText::MCFireSupport{.SmallArtillery = 4, .LargeArtillery = 1, .CameraDrones = 2}));
    const std::vector<std::string> fireLines{"4 small artillery", "1 large artillery", "2 camera drones"};
    CHECK_EQ(MCBriefingText::FireSupportLines(*read.FireSupport), fireLines);
    CHECK_EQ(MCBriefingText::FireSupportLines({}), std::vector<std::string>{"None"});
    REQUIRE_EQ(read.Orders.size(), size_t{2});
    CHECK_EQ(read.Orders[0], std::string("The Smoke Jaguars have been putting dissidents into camps."));
    CHECK_EQ(read.Orders[1], std::string("At \"Alpha\", destroy the Camp HQ."));
    CHECK_EQ(read.WarningsHead, std::string("TACTICAL WARNING"));
    REQUIRE_EQ(read.Warnings.size(), size_t{2});
    CHECK_EQ(read.Warnings[0], std::string("Automated turret defenses reported in area."));
    CHECK_EQ(read.Warnings[1], std::string("Clan ULLER OmniMech reported in area."));

    // A match's side: no fire support, nothing after the dispatch's end.
    const MCBriefingText::MCRead side = MCBriefingText::Read(
        "%fc6%c*** CAPTURE ENEMY BASE ***%n%fc21-Capture Enemy Headquarters%n%n"
        "%fc5%c----------%n%fc4Your team must capture the base.%n%n%fc6<<<<END DISPATCH%nNot read");
    CHECK((side.Objectives == std::vector<MCBriefingText::MCObjective>{{.Text = "Capture Enemy Headquarters"}}));
    CHECK(!side.FireSupport.has_value());
    CHECK_EQ(side.Orders, std::vector<std::string>{"Your team must capture the base."});
    CHECK(side.Warnings.empty());
}

/// <summary>
/// A briefing without the stock sections (a fan campaign's or map's plain lines, no ***TITLE***) shows its text as its
/// orders, a paragraph to each run of lines, as 1998's pane drew the file whole (WIP 14 showed nothing). A stock
/// briefing's head stays out of its orders.
/// </summary>
TEST_CASE("logistics: a briefing without the stock sections shows its text as the orders")
{
    const MCBriefingText::MCRead plain =
        MCBriefingText::Read("Hold the bridge.%nExtract when the convoy clears.%n%n%fc4Watch the river.%n");
    CHECK(plain.Objectives.empty());
    CHECK_EQ(plain.Orders,
             (std::vector<std::string>{"Hold the bridge. Extract when the convoy clears.", "Watch the river."}));

    const MCBriefingText::MCRead stock = MCBriefingText::Read(FirstBriefing);
    CHECK(std::ranges::none_of(stock.Orders,
                               [](const std::string& order) { return order.find("CLASSIFIED") != std::string::npos; }));
}

/// <summary>
/// A centred line of briefing text too long for 1998's briefing pane reads whole, its last character once: the remade
/// BRIEFING lays the words out itself, from MCBriefingText's parts. 1998's pane wrote such a line from its left edge and
/// drew the character that overflowed twice (MCSmuti's OB-070, gone from the briefing with the 1998 screens).
/// </summary>
TEST_CASE("logistics: an over-long centred line of briefing text reads whole, its last character once")
{
    constexpr std::string_view Long = "Your lance must capture the enemy base before the Clan reinforcements reach the "
                                      "landing zone at dawn, holding the headquarters until the DropShip lands.";
    const MCBriefingText::MCRead read =
        MCBriefingText::Read(std::format("%fc6%c*** CAPTURE ENEMY BASE ***%n%fc21-Capture Enemy Headquarters%n%n"
                                         "%fc5%c----------%n%fc4%c{}%n%n%fc6<<<<END DISPATCH%n",
                                         Long));
    CHECK_EQ(read.Orders, std::vector<std::string>{std::string(Long)});
}

/// <summary>
/// A briefing's time limits read apart from its objectives' words, in each way the campaigns write them (every briefing
/// surveyed, 25 Nov): the mission's under the objectives (brf0204's "MISSION TIME LIMIT- 15:00") or after the fire
/// support (xbrf0201's "TIME LIMIT: 25 MINUTES", xbrf0303's "***25 MINUTE TIME LIMIT***"), an objective's own under it
/// (brf0206's "OBJECTIVE TIME LIMIT- 06:00"). An order that speaks of the time limit stays an order. In WIP 5 the
/// mission's was read as the objective's last words and wrapped with them ("MISSION TIME / LIMIT- 15:00").
/// </summary>
TEST_CASE("logistics: a briefing's time limits read apart from its objectives, as each campaign writes them")
{
    using MCBriefingText::MCObjective;
    constexpr std::string_view Head =
        "%fm%fc1%c****CLASSIFIED****%n%fc5%c----------%n%fc6%c***DESTROY ENEMY ASSETS***%n";
    constexpr std::string_view Fire = "%fc6FIRE SUPPORT:%n%fc2%t12ARTILLERY: 2 Small  0 Large%n%t12SENSOR PROBE: 1%n";
    constexpr std::string_view Orders = "%fc5%c----------%n%fc4Destroy them before the time limit expires.%n%n"
                                        "%fc6<<<<END DISPATCH%n";

    const MCBriefingText::MCRead mission = MCBriefingText::Read(
        std::format("{}%fc21-Destroy Smoke Jaguar Hyperpulse%n%t9Generators%nMISSION TIME LIMIT- 15:00%n%n{}{}", Head,
                    Fire, Orders));
    CHECK((mission.Objectives == std::vector<MCObjective>{{.Text = "Destroy Smoke Jaguar Hyperpulse Generators"}}));
    CHECK_EQ(mission.TimeLimit, std::string("15:00"));
    CHECK_EQ(mission.Orders, std::vector<std::string>{"Destroy them before the time limit expires."});

    const MCBriefingText::MCRead objective = MCBriefingText::Read(std::format(
        "{}%fc21-Capture Enemy Base HQ%n%t9OBJECTIVE TIME LIMIT- 06:00%n%fc22-Defend Captured Base HQ%n%n{}{}", Head,
        Fire, Orders));
    CHECK((objective.Objectives == std::vector<MCObjective>{{.Text = "Capture Enemy Base HQ", .TimeLimit = "6:00"},
                                                            {.Text = "Defend Captured Base HQ"}}));
    CHECK(objective.TimeLimit.empty());

    const MCBriefingText::MCRead minutes = MCBriefingText::Read(
        std::format("{}%fc21-Destroy the Convoy%n%n{}%n%fm%fc1%cTIME LIMIT: 25 MINUTES%n{}", Head, Fire, Orders));
    CHECK_EQ(minutes.TimeLimit, std::string("25:00"));
    CHECK((minutes.Objectives == std::vector<MCObjective>{{.Text = "Destroy the Convoy"}}));

    const MCBriefingText::MCRead starred = MCBriefingText::Read(
        std::format("{}%fc21-Destroy the Convoy%n%n{}%fc5%c----------%n%fm%fc1%c***25 MINUTE TIME LIMIT***%n{}", Head,
                    Fire, Orders));
    CHECK_EQ(starred.TimeLimit, std::string("25:00"));
    CHECK_EQ(starred.Orders, std::vector<std::string>{"Destroy them before the time limit expires."});
}

/// <summary>
/// Port-only (Redux HD's fan campaigns, 4 Dec): a fan campaign's briefing reads into the same parts in its own layout
/// (the five campaigns' 400 briefings surveyed): its objectives numbered "1.", "1.)", "1)" or the next number alone,
/// after a blank line or a heading of their own; rules of five dashes or more; a heading between stars after the orders
/// another section of them, or the objectives'; its dispatch ended by its own arrows. The remade BRIEFING showed 199 of
/// them with no objectives and 150 headings as warnings. 1998's briefings read as before (the tests above).
/// </summary>
TEST_CASE("logistics: a fan campaign's briefing reads its objectives, orders and warnings in its own layout")
{
    using MCBriefingText::MCObjective;
    const MCBriefingText::MCRead read = MCBriefingText::Read(
        "%fm%fc1%c****CLASSIFIED****%n%fs%fc4%cOP7COM:X-RAY/02PRDN16%n%fc5%c---------------%n"
        "%fc6%c***HOLD THE PASS***%n%n%fc6MISSION OBJECTIVES:%n%fc21. Destroy the bridge%n%n2.) Hold the pass%n"
        "%t9until dawn%n3) Get to the Extraction Point%n%n"
        "%fc6FIRE SUPPORT:%n%fc2%t12ARTILLERY: 1 Small  0 Large%n%n"
        "%fc5%c-------%n%fc4Hold them off.%n%n%fc5%c----------%fs%fc6%c**OPS7 CONFIDENTIAL ORDERS**%n%fc4Trust no "
        "one.%n%n"
        "%fc6**TACTICAL WARNING**%n*Turrets reported.%n** Mines reported.%n* %n%n%fc6****INCOMING****%n"
        "%fc4The convoy is early.%n%n"
        "%fc6<<END DISPATCH>>%nNot read");
    CHECK((read.Objectives == std::vector<MCObjective>{{.Text = "Destroy the bridge"},
                                                       {.Text = "Hold the pass until dawn"},
                                                       {.Text = "Get to the Extraction Point"}}));
    REQUIRE(read.FireSupport.has_value());
    CHECK_EQ(read.FireSupport->SmallArtillery, 1);
    CHECK_EQ(read.Orders, (std::vector<std::string>{"Hold them off.", "OPS7 CONFIDENTIAL ORDERS", "Trust no one.",
                                                    "INCOMING", "The convoy is early."}));
    CHECK_EQ(read.WarningsHead, std::string("TACTICAL WARNING"));
    CHECK_EQ(read.Warnings, (std::vector<std::string>{"Turrets reported.", "Mines reported."}));

    // The number alone only when it is the next objective's: a count under the title stays out of them. The objectives
    // as a heading of their own after the orders; the dispatch ended by arrows alone.
    const MCBriefingText::MCRead plain = MCBriefingText::Read(
        "%fc6%c***RAID THE DEPOT***%n%n%fc412 tanks guard it.%n1 Destroy the depot%n2 Escape%n%n"
        "%fc5%c----------%n%fc4Strike at night.%n%n%fc6%c***MISSION OBJECTIVES***%n%fc23- Spare the town%n%n"
        "%fc6<<<%nNot read");
    CHECK((plain.Objectives ==
           std::vector<MCObjective>{{.Text = "Destroy the depot"}, {.Text = "Escape"}, {.Text = "Spare the town"}}));
    CHECK_EQ(plain.Orders, std::vector<std::string>{"Strike at night."});

    // A starred banner over the head isn't the title; headings among the objectives aren't their words.
    const MCBriefingText::MCRead bannered =
        MCBriefingText::Read("%fm%fc1%c***OPS7 OPERATIONS***%n%fs%fc4%cOP7COM:X-RAY/02PRDN09%n%fs%fc5%c----------%n"
                             "%fc6%c***Smash and Grab***%n%fc2Primary:%n1-Capture the depot%n2-Get out within 25 min.%n"
                             "Secondary:%n1-Capture any crates.%n%n%fc5%c----------%n%fc4Go.%n<<<<END DISPATCH%n");
    CHECK((bannered.Objectives == std::vector<MCObjective>{{.Text = "Capture the depot"},
                                                           {.Text = "Get out within 25 min."},
                                                           {.Text = "Capture any crates."}}));
    CHECK_EQ(bannered.Orders, std::vector<std::string>{"Go."});

    // A rule between the title and its numbered objectives; a lone objective unnumbered.
    const MCBriefingText::MCRead ruled = MCBriefingText::Read(
        "%fc6%c***Midnight***%n%fs%fc5%c----------%n%n%n%fc21. Primary: Defend the HQ%n2. Secondary: Capture the "
        "depot%n%n%fc5%c----------%n%fc4Hold.%n<<<<END DISPATCH%n");
    CHECK((ruled.Objectives ==
           std::vector<MCObjective>{{.Text = "Primary: Defend the HQ"}, {.Text = "Secondary: Capture the depot"}}));
    CHECK_EQ(ruled.Orders, std::vector<std::string>{"Hold."});
    const MCBriefingText::MCRead lone =
        MCBriefingText::Read("%fc6%c***Contract***%n%fc2Primary--Destroy the enemy "
                             "Binary.%n%n%fc5%c----------%n%fc4Go.%n<<<<END DISPATCH%n");
    CHECK((lone.Objectives == std::vector<MCObjective>{{.Text = "Primary--Destroy the enemy Binary."}}));
    const MCBriefingText::MCRead unnumbered = MCBriefingText::Read(
        "%fc6%c***Hit and Fade***%n%fc2Destroy Hangars%nDestroy Fuel Tanks%n%t9and Pumps%n%n%fc5%c----------%n"
        "%fc4Go.%n<<<<END DISPATCH%n");
    CHECK((unnumbered.Objectives ==
           std::vector<MCObjective>{{.Text = "Destroy Hangars"}, {.Text = "Destroy Fuel Tanks and Pumps"}}));
    const MCBriefingText::MCRead introduced = MCBriefingText::Read(
        "%fc6%c***Blindsided***%n%fc2Hurt their fuel production!%n1. Capture the office%n%n%fc2PRIMARY%n2 Escape%n%n"
        "%fc5%c----------%n%fc4Go.%n<<<<END DISPATCH%n");
    CHECK((introduced.Objectives == std::vector<MCObjective>{{.Text = "Capture the office"}, {.Text = "Escape"}}));
    const MCBriefingText::MCRead headed = MCBriefingText::Read(
        "%fc1%c***CLANCOM:ELISSA IX/01PRDN30***%n%n%fc6MISSION OBJECTIVES:%n%fc2(Primary) - Defend the base%n%n"
        "%fc5%c----------%n%fc4Go.%n<<<<END DISPATCH%n");
    CHECK((headed.Objectives == std::vector<MCObjective>{{.Text = "(Primary) - Defend the base"}}));

    // Numbers in brackets, as 1998's own match maps write them. In the orders a short heading, a label and a bullet
    // each start a paragraph, as the pane showed them on lines of their own; a line carried on with a tab still joins.
    const MCBriefingText::MCRead lesson = MCBriefingText::Read(
        "%fc6%c***Assault***%n%fc2(1) Destroy the base%n(2) Escape%n%n%fc5%c----------%n%fc4Waypoints%nClick to set "
        "one.%nSpeed: 3 m/s%n*Mines reported.%n- Turrets%n- Tanks%nHold the%n%t9ridge.%n<<<<END DISPATCH%n");
    CHECK((lesson.Objectives == std::vector<MCObjective>{{.Text = "Destroy the base"}, {.Text = "Escape"}}));
    const std::vector<std::string> paragraphs{"Waypoints", "Click to set one.", "Speed: 3 m/s",   "*Mines reported.",
                                              "- Turrets", "- Tanks",           "Hold the ridge."};
    CHECK_EQ(lesson.Orders, paragraphs);

    // A bullet under the objectives is a note, read as an order (1998's brf0102.txt); a time limit's name on a line of
    // its own takes its time from the next (DH 4.2's Strange Bedfellows).
    const MCBriefingText::MCRead noted = MCBriefingText::Read(
        "%fc6%c***Rescue***%n%fc21-Free the pilots%n2-Escort the APC to%n%t9pickup%n*Capture the HQ vehicle to "
        "reveal%n%t9the prison%n3. Capture the HQ%n%fs%fc1%c**Objective Time Limit**%n%fm%c4 Minutes%n%n"
        "%fc5%c----------%n%fc4Go.%n<<<<END DISPATCH%n");
    CHECK((noted.Objectives == std::vector<MCObjective>{{.Text = "Free the pilots"},
                                                        {.Text = "Escort the APC to pickup"},
                                                        {.Text = "Capture the HQ", .TimeLimit = "4:00"}}));
    const std::vector<std::string> notedOrders{"*Capture the HQ vehicle to reveal the prison", "Go."};
    CHECK_EQ(noted.Orders, notedOrders);

    // Other ends of the dispatch: ">>>>END DATA", "<<<<< END DISPATCH". A time is never an objective's number.
    for (const std::string_view end : {">>>>END DATA", "<<<<< END DISPATCH"})
    {
        const MCBriefingText::MCRead ended = MCBriefingText::Read(
            std::format("%fc6%c***HOLD***%n%fc21. Hold%n12:00 Dawn%n%n%fc5%c-----%n%fc4Hold.%n%n{}%nNot read", end));
        CHECK((ended.Objectives == std::vector<MCObjective>{{.Text = "Hold 12:00 Dawn"}}));
        CHECK_EQ(ended.Orders, std::vector<std::string>{"Hold."});
    }
}

/// <summary>
/// Port-only (Redux HD, 4 Dec): a briefing whose title is between two stars, none between three (1998's brf0105.txt,
/// "**DEFEND FARMS FROM ATTACK**", and DH 4.2's copy), reads its objectives under it; the remade BRIEFING showed none,
/// and its head as its orders. One with a title between three stars keeps the two-star lines out of it.
/// </summary>
TEST_CASE("logistics: a briefing titled between two stars reads its objectives under it, as 1998's brf0105 writes it")
{
    using MCBriefingText::MCObjective;
    const MCBriefingText::MCRead farms = MCBriefingText::Read(
        "%fm%fc1%c****CLASSIFIED****%n%fs%fc4%cFEDCOM:BEACHHEAD/01PRDN05%n%fc5%c----------%n"
        "%fc6%c**DEFEND FARMS FROM ATTACK**%n%fc21-Defend both farms%n%n%fc5%c----------%n%fc4Hold them off.%n"
        "%fc5%c----------%n%fm%fc6%c**TACTICAL NOTICE**%n%fs%fc2*Mines delay the enemy.%n<<<<END DISPATCH%n");
    CHECK((farms.Objectives == std::vector<MCObjective>{{.Text = "Defend both farms"}}));
    CHECK_EQ(farms.Orders, std::vector<std::string>{"Hold them off."});
    CHECK_EQ(farms.WarningsHead, std::string("TACTICAL NOTICE"));
    CHECK_EQ(farms.Warnings, std::vector<std::string>{"Mines delay the enemy."});

    const MCBriefingText::MCRead banner = MCBriefingText::Read(
        "%fc1%c**Section 7 OPERATIONS**%n%fc5%c----------%n%fc6%c***HOLD***%n%fc21-Hold%n%n%fc5%c----------%n"
        "%fc4Hold.%n<<<<END DISPATCH%n");
    CHECK((banner.Objectives == std::vector<MCObjective>{{.Text = "Hold"}}));
    CHECK_EQ(banner.Orders, std::vector<std::string>{"Hold."});
}

/// <summary>
/// A match's drop zone tag (tools/upscale/zone_tags.py's pictures, 39 by 19 map pixels) hangs its tail's tip on its
/// zone: from the bottom right, as 1998's flags, wherever that keeps it on the map's picture; near the left edge from
/// the bottom left, near the top from the top right, in the top left corner from the top left; hard by the right edge,
/// where none fits, still the bottom right (the least outside). Its picture is its group's in its tail's corner.
/// </summary>
TEST_CASE("logistics: a match's drop zone tag hangs its tail on its zone, mirrored at the map's edges")
{
    using MCCampaignMenu::MCTail;
    using MCCampaignMenu::MCZoneTag;
    constexpr float Side = 283.0f;

    struct MCCase
    {
        std::string_view Name;
        float X;
        float Y;
        MCTail Tail;
        std::string_view Source;
    };

    constexpr std::array<MCCase, 6> Cases = {{
        {"the middle", 140.0f, 140.0f, MCTail::BottomRight, "art/zone_tag_F1_br.png"},
        {"the left edge", 10.0f, 140.0f, MCTail::BottomLeft, "art/zone_tag_F1_bl.png"},
        {"the top edge", 140.0f, 6.0f, MCTail::TopRight, "art/zone_tag_F1_tr.png"},
        {"the top left corner", 10.0f, 6.0f, MCTail::TopLeft, "art/zone_tag_F1_tl.png"},
        {"the bottom edge", 140.0f, 281.0f, MCTail::BottomRight, "art/zone_tag_F1_br.png"},
        {"hard by the right edge", 282.5f, 140.0f, MCTail::BottomRight, "art/zone_tag_F1_br.png"},
    }};

    for (const MCCase& each : Cases)
    {
        const MCTest::Scope scope{std::string(each.Name)};
        const MCZoneTag tag = MCCampaignMenu::ZoneTag(1, each.X, each.Y, Side, Side);
        CHECK(tag.Tail == each.Tail);
        CHECK_EQ(MCCampaignMenu::ZoneTagSource(tag), std::string(each.Source));
        CHECK_EQ(tag.Group, 1);
        CHECK_EQ(tag.X, each.X);
        CHECK_EQ(tag.Y, each.Y);
        CHECK_EQ(tag.Width, 39.0f);
        CHECK_EQ(tag.Height, 19.0f);

        // Inside the picture wherever a corner fits.
        if (each.Name != Cases.back().Name)
        {
            CHECK(tag.Left >= 0.0f && tag.Top >= 0.0f && tag.Left + tag.Width <= Side && tag.Top + tag.Height <= Side);
        }
    }

    // The tip: the bottom right's at its picture's (37.25, 17.25), the top left's at (0.5, 0.25).
    const MCZoneTag middle = MCCampaignMenu::ZoneTag(2, 140.0f, 140.0f, Side, Side);
    CHECK_EQ(middle.Left, 140.0f - 37.25f);
    CHECK_EQ(middle.Top, 140.0f - 17.25f);
    CHECK_EQ(MCCampaignMenu::ZoneTagSource(middle), std::string("art/zone_tag_F2_br.png"));
    const MCZoneTag corner = MCCampaignMenu::ZoneTag(3, 10.0f, 6.0f, Side, Side);
    CHECK_EQ(corner.Left, 10.0f - 0.5f);
    CHECK_EQ(corner.Top, 6.0f - 0.25f);
    CHECK_EQ(MCCampaignMenu::ZoneTagSource(corner), std::string("art/zone_tag_F3_tl.png"));
}

/// <summary>
/// A new campaign's first briefing shows the remade BRIEFING: the mission's operation and number over its title, its
/// objectives, fire support, orders, warnings and map, read from its briefing; Q and E change tabs; Escape goes to the main menu. With
/// <c>--shots</c> each tab is saved at the three windows the frames are recorded at.
/// </summary>
TEST_CASE_ISOLATED("game: a new campaign's briefing shows the remade BRIEFING, read from the mission's briefing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    MCCampaignScreen& screen = Shown();
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK_EQ(MCScreenFlow::StackText(), std::string("main > campaign"));
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Briefing);
    CHECK_EQ(screen.Eyebrow(), std::string("Beachhead · Mission 1"));
    CHECK_EQ(screen.Title(), std::string("Liberate work camps"));
    REQUIRE_EQ(screen.Objectives().size(), size_t{3});
    CHECK_EQ(screen.Objectives()[0].Text, std::string("Destroy Camp \"Alpha\" HQ and Natural Gas Tower"));
    CHECK_EQ(screen.Objectives()[2].Number, 3);
    REQUIRE_EQ(screen.FireSupport().size(), size_t{1});
    CHECK_EQ(screen.FireSupport()[0].Text, std::string("None"));
    CHECK_EQ(screen.Orders().size(), size_t{5});
    CHECK_EQ(screen.Warnings().size(), size_t{2});
    CHECK_EQ(screen.MapSource(), std::string("map:mis0101"));
    // The campaign's map has its own F1 painted: no drop zone tags over it.
    CHECK(screen.ZoneMap().Tags.empty());
    CHECK(screen.ZonesShown().empty());
    CHECK(ZoneTagsShown(screen).empty());

    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);

    for (const MCMenusPictures::MCWindowSize& size : MCMenusPictures::FrameWindows)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, size.Width, size.Height));
        Shot("briefing");
    }

    // 1998's DEPLOYMENT folded in (round 15): READY AREA and the drop's three groups.
    CHECK_EQ(screen.ReadyCards().size(), MCDeploy::ReadyUnits().size());
    CHECK_EQ(screen.Groups().size(), MCDeploy::Groups);

    // Q: the MECH BAY (round from the first tab to the last); E: BRIEFING again.
    MCScreenInput::RealKey(SDL_SCANCODE_Q);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::MechBay);
    MCScreenInput::RealKey(SDL_SCANCODE_E);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Briefing);

    // E: PURCHASING, the same screen (no change of screens).
    MCScreenInput::RealKey(SDL_SCANCODE_E);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(MCCampaignMenu::Shown());
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Purchasing);
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK_EQ(MCScreenFlow::StackText(), std::string("main > campaign"));
    MCLogisticsTabs& tabs = screen.Logistics();
    CHECK_EQ(tabs.ForceCards().size(),
             logistics->ForceMechList->Mechs.size() + logistics->ForceVehicleList->Vehicles.size());
    CHECK_EQ(tabs.StoreGoods().size(), logistics->PurMechList->Mechs.size());
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(tabs.StoreGoods().front().Picked);

    for (const MCMenusPictures::MCWindowSize& size : MCMenusPictures::FrameWindows)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, size.Width, size.Height));
        Shot("purchase");
    }

    tabs.ChooseKind(MCLogisticsTabs::MCKind::Components);
    ResourcePoints = ShotPoints;
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, FirstInStore(tabs));
    MCTestGame::RunFrame(FlowFrame);
    Shot("purchase_parts");
    tabs.PressDeal();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(tabs.DealOpen());
    Shot("purchase_buy");
    tabs.DealCancel();
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);

    // E: the 'MECH BAY, on the force's first 'Mech.
    MCScreenInput::RealKey(SDL_SCANCODE_E);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::MechBay);
    CHECK(tabs.LabUnit() == logistics->ForceMechList->Mechs.front());
    CHECK(!tabs.Rows().empty() && tabs.Rows().front().Picked);

    for (const MCMenusPictures::MCWindowSize& size : MCMenusPictures::FrameWindows)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, size.Width, size.Height));
        Shot("mechbay");
    }

    // From BRIEFING, Q: the 'MECH BAY; Q again, PURCHASING.
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCScreenInput::RealKey(SDL_SCANCODE_Q);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::MechBay);
    MCScreenInput::RealKey(SDL_SCANCODE_Q);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Purchasing);

    // Escape: the main menu.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    RunWhileChanging();
    CHECK(!MCCampaignMenu::Shown());
    CHECK(MCMenuScreens::Top() == MCMenuScreens::Main());
    CHECK_EQ(MCScreenFlow::StackText(), std::string("main"));
}

/// <summary>
/// BRIEFING shows the drop's limit (the user, 15 Nov: "players weren't knowin their drop limit until they go to deploy";
/// round 15, 29 Nov: under the map, 1998's DEPLOYMENT's read): "85 tons" for the first mission, the limit the weight
/// gauge's free tons start from; "None" with no limit. The mission's time limit beside OBJECTIVES, on one line at the
/// head's right at every window the players' reports name (brf0204's 15 minutes, mis0204's 400 tons).
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING shows the drop's limit under its map, the time limit beside OBJECTIVES")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t FirstMissionTons = 85;
    constexpr int32_t TimedMissionTons = 400;
    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    REQUIRE_EQ(MaxDeployTonnage, FirstMissionTons);
    CHECK_EQ(screen.DropWeight(), std::string("85 tons"));
    Rml::Element& weight = ElementOf(screen, "drop-weight");
    CHECK(weight.IsVisible(true));
    CHECK(ElementOf(screen, "bf-mapcol").Contains(&weight));
    CHECK_EQ(weight.GetInnerRML(), std::string("85 tons"));
    CHECK_EQ(screen.WeightFree(), std::string("85 tons free"));

    // With the mission's time limit: beside OBJECTIVES; the drop's limit under the map still.
    MaxDeployTonnage = TimedMissionTons;
    ShowBriefing(screen, "brf0204.txt", "mis0204");
    REQUIRE_EQ(screen.TimeLimit(), std::string("15:00"));
    CHECK_EQ(screen.DropWeight(), std::string("400 tons"));
    menus.Frame();
    CHECK_EQ(ElementOf(screen, "drop-weight").GetInnerRML(), std::string("400 tons"));
    CHECK(ElementOf(screen, "time-limit").GetParentNode()->IsClassSet("objectives-head"));
    CheckTimeLimitsOneLine(menus, screen, "briefing brf0204", 1);

    // No limit: "None".
    MaxDeployTonnage = 0;
    MCTestGame::RunFrame(FlowFrame);
    menus.Frame();
    CHECK(screen.DropWeight().empty());
    CHECK_EQ(ElementOf(screen, "drop-weight").GetInnerRML(), std::string("None"));
}

/// <summary>
/// The planning bar's CLASSIC button stands on the right, just before RP and the clock (the user's, 13 Dec: "closer to
/// the rp/time"), MAIN MENU alone before the tabs on the left. A match's and a co-op campaign's bar is the same document.
/// </summary>
TEST_CASE_ISOLATED("game: the planning bar's CLASSIC button stands just before RP and the clock")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    const auto left = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).x; };
    const auto right = [&left](Rml::Element& element)
    { return left(element) + element.GetBox().GetSize(Rml::BoxArea::Border).x; };
    Rml::Element& button = ElementOf(screen, MCMenusStyle::ButtonId);
    Rml::Element& tabs = ElementOf(screen, "tabs");
    Rml::Element* status = ElementOf(screen, "topbar").QuerySelector(".status");
    REQUIRE(status != nullptr);
    // The tabs straight after MAIN MENU; CLASSIC after the tabs, its gap to RP no wider than it.
    CHECK(right(ElementOf(screen, "mainmenu")) < left(tabs));
    CHECK(right(tabs) < left(button));
    const float gap = left(*status) - right(button);
    CHECK(gap > 0.0f);
    CHECK(gap < button.GetBox().GetSize(Rml::BoxArea::Border).x);
    ShotWide("planning_bar");
}

/// <summary>
/// A vehicle's card in READY AREA shows its condition as a 'Mech's does, measured as CLASSIC's bar measures it (its
/// firepower and armour left): full when whole (the user's, 13 Dec: J. EDGAR's and PEGASUS's bars stood empty), less
/// with an armour plate half gone.
/// </summary>
TEST_CASE_ISOLATED("game: a vehicle's card in READY AREA shows its condition")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCLogistics& logistics = *GlobalLog();
    REQUIRE(logistics.PurVehicleList != nullptr);
    REQUIRE(!logistics.PurVehicleList->Vehicles.empty());
    const std::shared_ptr<MCLogVehicle> vehicle =
        logistics.VehicleList->AddVehicle(logistics.PurVehicleList->Vehicles.front()->Data->FileName, true, true, true);
    REQUIRE(vehicle != nullptr);
    vehicle->Assigned = true;
    logistics.ReorderVehicles();
    MCCampaignScreen& screen = Shown();
    // BRIEFING's cards made again from the units as they stand, as coming back from the 'MECH BAY makes them.
    const auto refill = [&screen]
    {
        screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
        MCTestGame::RunFrame(FlowFrame);
        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        MCTestGame::RunFrame(FlowFrame);
    };

    refill();
    const auto card = [&screen]
    {
        const std::vector<MCCampaignScreen::MCCard>& cards = screen.ReadyCards();
        const auto found = std::ranges::find_if(cards, [](const MCCampaignScreen::MCCard& c) { return c.Vehicle; });
        REQUIRE(found != cards.end());
        return *found;
    };

    constexpr int Whole = 100;
    CHECK_EQ(card().Condition, Whole);
    CHECK(!card().Shade.empty());
    ShotWide("ready_vehicle");

    // Its front plate half gone: less, as CLASSIC's bar.
    vehicle->CurArmorPoints[0] = static_cast<uint8_t>(vehicle->MaxArmorPoints[0] / 2);
    refill();
    const int expected = static_cast<int>(std::lround(vehicle->CalcStatus() * Whole));
    CHECK(expected < Whole);
    CHECK_EQ(card().Condition, expected);
}

namespace
{
    /// <summary>
    /// The six health <paramref name="pips"/>: whole pixels, alike, evenly stepped, inside <paramref name="box"/> (the
    /// portrait's, or the column as wide) and centred in it within a pixel; <paramref name="where"/> names them.
    /// </summary>
    void CheckPipsOver(const std::string& where, const Rml::ElementList& pips, Rml::Element& box)
    {
        constexpr float Pixel = 1.0f;
        const auto left = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).x; };
        const auto width = [](Rml::Element& element) { return element.GetBox().GetSize(Rml::BoxArea::Border).x; };
        REQUIRE_EQ(pips.size(), size_t{6});
        const float first = left(*pips.front());
        const float side = width(*pips.front());
        const float last = left(*pips.back()) + side;
        const float step = left(*pips[1]) - first;
        CHECK_EQ(where + std::format(" side whole {}", side == std::round(side)), where + " side whole true");

        for (size_t i = 1; i < pips.size(); ++i)
        {
            CHECK_EQ(where + std::format(" {} side {}", i, width(*pips[i])),
                     where + std::format(" {} side {}", i, side));
            CHECK_EQ(where + std::format(" {} step {}", i, left(*pips[i]) - left(*pips[i - 1])),
                     where + std::format(" {} step {}", i, step));
        }

        CHECK_EQ(where + std::format(" inside {}", first >= left(box) && last <= left(box) + width(box)),
                 where + " inside true");
        CHECK_EQ(where + std::format(" centred {}",
                                     std::abs((first + last) / 2.0f - (left(box) + width(box) / 2.0f)) <= Pixel),
                 where + " centred true");
    }
}

/// <summary>
/// The health pips sit centred over the pilot's portrait, inside it, six alike in whole pixels with even gaps (the
/// user's, 13 Dec: they ran past the portrait and looked sloppy, on READY AREA's cards and the picked unit's row under
/// them), at every frame window and 1920x1080.
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING's health pips sit centred over the portrait, alike")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    std::vector<MCMenusPictures::MCWindowSize> windows(MCMenusPictures::FrameWindows.begin(),
                                                       MCMenusPictures::FrameWindows.end());
    windows.push_back({1920, 1080});

    for (const MCMenusPictures::MCWindowSize& window : windows)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, window.Width, window.Height));
        MCTestGame::RunFrame(FlowFrame);
        const std::string where = std::format("{}x{}", window.Width, window.Height);

        // READY AREA's first card: over its portrait's half.
        Rml::ElementList pips;
        ElementOf(screen, "ready0").QuerySelectorAll(pips, ".mc-gauges .pip");
        Rml::Element* half = ElementOf(screen, "ready0").QuerySelector(".mc-half");
        REQUIRE(half != nullptr);
        CheckPipsOver(where + " card", pips, *half);

        // The picked unit's row: over its portrait.
        Rml::ElementList footPips;
        ElementOf(screen, "bf-foot").QuerySelectorAll(footPips, ".u-pilot .health .pip");
        Rml::Element* portrait = ElementOf(screen, "bf-foot").QuerySelector(".u-pilot .portrait");
        REQUIRE(portrait != nullptr);
        CheckPipsOver(where + " foot", footPips, *portrait);
    }

    ShotWide("ready_pips");
}

/// <summary>
/// BRIEFING moves units by 1998's rules (MCDeploy): the right button sends a READY AREA card into the first open slot and
/// a slot's unit back; a left drag puts one in the slot it's dropped on, swapping with the one there; held over a slot
/// with too few tons free it's refused, the slot and its card red with the reason, and let go it goes back; BEGIN
/// MISSION is dark until a unit is in the drop.
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING's drop sends, carries and refuses units as the 1998 briefing does")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(logistics->LocalDropSlot[0]);
    REQUIRE(screen.ReadyCards().size() >= 2);
    CHECK(!screen.CanBegin());
    const int32_t startTons = CurDeployTonnage;
    const int32_t limit = MaxDeployTonnage;
    const std::shared_ptr<MCLogPart> first = MCDeploy::ReadyUnits()[0];
    const auto firstTons = static_cast<int32_t>(first->CurTonnage);

    // The right button: into the first open slot, and back.
    ClickOn(ElementOf(screen, "ready0"), SDL_BUTTON_RIGHT);
    CHECK(MCDeploy::SlotUnit(0) == first);
    CHECK_EQ(CurDeployTonnage, startTons + firstTons);
    CHECK(screen.CanBegin());
    CHECK_EQ(screen.WeightNow(), std::to_string(startTons + firstTons));
    ClickOn(ElementOf(screen, "slot0"), SDL_BUTTON_RIGHT);
    CHECK(MCDeploy::SlotUnit(0) == nullptr);
    CHECK_EQ(CurDeployTonnage, startTons);
    CHECK(first->Deployed == 0);

    // A left drag into slot 1 (open in the first mission's first group).
    REQUIRE(MCDeploy::Open(1));
    DragTo(ElementOf(screen, "ready0"), ElementOf(screen, "slot1"));
    CHECK(MCDeploy::SlotUnit(1) == first);
    CHECK(first->Deployed != 0);
    CHECK(screen.Carried() == nullptr);

    // Too heavy: held over slot 0, it's refused with the reason; let go, it goes back.
    const std::shared_ptr<MCLogPart> second = MCDeploy::ReadyUnits()[0];
    HoldTooHeavy(screen, 0);
    REQUIRE(!screen.Groups().empty());
    CHECK(screen.Groups()[0].Cards[0].Refuse);
    CHECK_EQ(screen.WeightFree(), std::string("1 ton over"));
    Shot("deploy_heavy");
    const Rml::Vector2f slot0 = Middle(ElementOf(screen, "slot0"));
    MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, slot0.x, slot0.y, FlowFrame);
    CHECK(screen.Carried() == nullptr);
    CHECK(MCDeploy::SlotUnit(0) == nullptr);
    CHECK(second->Deployed == 0);

    // The keys: SPACE picks READY AREA's first card up; RIGHT takes it to the drop's first open slot, DOWN to the next
    // open one in its group and UP back (the focus with it, the slot marked); SPACE puts it down there.
    MaxDeployTonnage = limit;
    REQUIRE(MCRmlMenus::Running().has_value());
    Rml::Context& context = MCRmlMenus::Running()->get().Menus().Context();
    const auto focused = [&context]
    { return context.GetFocusElement() != nullptr ? context.GetFocusElement()->GetId() : std::string(); };
    ElementOf(screen, "ready0").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_SPACE);
    MCTestGame::RunFrame(FlowFrame);
    const std::shared_ptr<MCLogPart> keyed = screen.Carried();
    REQUIRE(keyed == second);
    MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(focused(), std::string("slot0"));
    CHECK(screen.Groups()[0].Cards[0].Target);
    MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(focused(), std::string("slot1"));
    CHECK(!screen.Groups()[0].Cards[0].Target);
    MCScreenInput::RealKey(SDL_SCANCODE_UP);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(focused(), std::string("slot0"));
    MCScreenInput::RealKey(SDL_SCANCODE_SPACE);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.Carried() == nullptr);
    CHECK(MCDeploy::SlotUnit(0) == keyed);
    CHECK(MCDeploy::SlotUnit(1) == first);
}

/// <summary>
/// BRIEFING's 1, 2 and 3 as a player presses them, SDL's key events through the menus. Held while the right button
/// clicks a READY AREA card (the hint line's way), that card goes to the key's group, the card with the focus (its ring
/// hidden: the mouse in use) staying where it was. With the ring showing (the keys in use: Shift+Tab moved it), the
/// card it shows goes to the group pressed, once however long the key is held (WIP 13's menus passed no digit on: the
/// keys did nothing and the held right-click sent to the first open slot).
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING's 1, 2 and 3 send a unit to their group, pressed or held with the right button")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    // Every group open, the drop's limit out of the way.
    constexpr int32_t RoomyTons = 10000;
    GlobalLog()->LocalDropSlot.fill(true);
    MaxDeployTonnage = RoomyTons;
    MCDeploy::Changed();
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(screen.ReadyCards().size() >= 3);
    const std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
    const auto groupSlot = [](size_t group) { return std::optional(group * MCDeploy::GroupSlots); };

    // The mouse's way: the focus on READY AREA's first card unringed, the pointer over the second, 2 held while the
    // right button clicks it.
    ElementOf(screen, "ready0").Focus();
    const Rml::Vector2f at = Middle(ElementOf(screen, "ready1"));
    MCScreenInput::PixelMove(at.x, at.y, FlowFrame);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_2, true, SDL_KMOD_NONE);
    CHECK(ready[0]->Deployed == 0);
    MCScreenInput::PixelButton(SDL_BUTTON_RIGHT, true, at.x, at.y, FlowFrame);
    MCScreenInput::PixelButton(SDL_BUTTON_RIGHT, false, at.x, at.y, FlowFrame);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_2, false, SDL_KMOD_NONE);
    CHECK(MCDeploy::SlotOf(*ready[1]) == groupSlot(1));
    CHECK(ready[0]->Deployed == 0);

    // Let go, the right button sends to the first open slot again.
    ClickOn(ElementOf(screen, "ready0"), SDL_BUTTON_RIGHT);
    CHECK(MCDeploy::SlotOf(*ready[0]) == groupSlot(0));

    // The keys' way, the second card back in READY AREA: Shift+Tab rings READY AREA's first card (from the second, the
    // focus goes back onto it), 3 held (its repeats too): that card alone to group 3.
    REQUIRE(MCDeploy::TakeOut(*groupSlot(1)));
    MCTestGame::RunFrame(FlowFrame);
    const std::vector<std::shared_ptr<MCLogPart>> left = MCDeploy::ReadyUnits();
    REQUIRE(left.size() >= 2);
    ElementOf(screen, "ready1").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_TAB, SDL_KMOD_LSHIFT);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCRmlMenus::Running().has_value());
    const Rml::Element* focus = MCRmlMenus::Running()->get().Menus().Context().GetFocusElement();
    REQUIRE(focus != nullptr);
    REQUIRE_EQ(focus->GetId(), std::string("ready0"));
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_3, true, SDL_KMOD_NONE);
    SDL_Event repeat{};
    repeat.type = SDL_EVENT_KEY_DOWN;
    repeat.key.windowID = SDL_GetWindowID(&MCInput::Display()->Window());
    repeat.key.scancode = SDL_SCANCODE_3;
    repeat.key.key = SDLK_3;
    repeat.key.down = true;
    repeat.key.repeat = true;
    MCInput::HandleEvent(repeat);
    MCTestGame::RunFrame(FlowFrame);
    MCScreenInput::RealKeyEvent(SDL_SCANCODE_3, false, SDL_KMOD_NONE);
    CHECK(MCDeploy::SlotOf(*left[0]) == groupSlot(2));
    CHECK(left[1]->Deployed == 0);
}

/// <summary>
/// Port-only (0.9.5): a press with a unit in the keys' hand puts that unit back first, which fills its slot and moves
/// READY AREA's cards up: the press is still for the unit clicked, by either button (the one after it was sent into the
/// drop). A refused send's words are its unit's: the card that takes its place, once it's sent, has none.
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING presses the unit clicked with another in the keys' hand, a refusal its own unit's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    // Every group open, the drop's limit out of the way.
    constexpr int32_t RoomyTons = 10000;
    GlobalLog()->LocalDropSlot.fill(true);
    MaxDeployTonnage = RoomyTons;
    MCDeploy::Changed();
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    const std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
    REQUIRE(ready.size() >= 3);
    const auto carryFirst = [&screen, &ready]
    {
        ElementOf(screen, "slot0").Focus();
        MCScreenInput::RealKey(SDL_SCANCODE_SPACE);
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(screen.Carried() == ready[0]);
    };

    // The first in slot 0, picked up again by Space: dimmed before the others in READY AREA. The second right-clicked.
    ClickOn(ElementOf(screen, "ready0"), SDL_BUTTON_RIGHT);
    REQUIRE(MCDeploy::SlotUnit(0) == ready[0]);
    carryFirst();
    ClickOn(ElementOf(screen, "ready1"), SDL_BUTTON_RIGHT);
    CHECK(MCDeploy::SlotUnit(0) == ready[0]);
    CHECK(MCDeploy::SlotUnit(1) == ready[1]);
    CHECK(ready[2]->Deployed == 0);

    // The same with the left button: the unit clicked is the one the mouse carries.
    REQUIRE(MCDeploy::SlotUnit(1) != nullptr);
    REQUIRE(MCDeploy::TakeOut(1));
    MCTestGame::RunFrame(FlowFrame);
    carryFirst();
    const Rml::Vector2f at = Middle(ElementOf(screen, "ready1"));
    MCScreenInput::PixelMove(at.x, at.y, FlowFrame);
    MCScreenInput::PixelButton(SDL_BUTTON_LEFT, true, at.x, at.y, FlowFrame);
    CHECK(MCDeploy::SlotUnit(0) == ready[0]);
    CHECK(screen.Carried() == ready[1]);
    MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, at.x, at.y, FlowFrame);
    REQUIRE(screen.Carried() == nullptr);

    // Its own slot clicked, empty with it in the hand: put back, and nothing more.
    carryFirst();
    ClickOn(ElementOf(screen, "slot0"), SDL_BUTTON_RIGHT);
    CHECK(MCDeploy::SlotUnit(0) == ready[0]);

    // The second refused for its weight, then sent: the third's card in its place says nothing.
    MaxDeployTonnage = CurDeployTonnage;
    ClickOn(ElementOf(screen, "ready0"), SDL_BUTTON_RIGHT);
    REQUIRE(ready[1]->Deployed == 0);
    REQUIRE(screen.ReadyCards()[0].Refuse);
    MaxDeployTonnage = RoomyTons;
    ClickOn(ElementOf(screen, "ready0"), SDL_BUTTON_RIGHT);
    REQUIRE(ready[1]->Deployed != 0);
    REQUIRE(!screen.ReadyCards().empty());
    CHECK(!screen.ReadyCards()[0].Refuse);
    CHECK_EQ(screen.ReadyCards()[0].Why, std::string());
}

/// <summary>
/// BRIEFING, with a unit in the drop, and with a unit held too heavy over a slot, on the software
/// renderer, the whole window at 640x480, 1280x720 and 1280x1024 (the 1998 briefing map and the units' 1998 outlines and
/// pilots among it), the hashes recorded: the Mac's and Windows' alike with the game's data. With <c>--shots</c> each is
/// saved.
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING draws the same on every machine")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    StartFirstBriefing();
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    MCCampaignScreen& screen = Shown();
    REQUIRE(MCRmlMenus::Running().has_value());
    double clock = 0.0;
    MCRmlMenus::Running()->get().SetClock([&clock] { return clock; });

    struct MCDrawn
    {
        std::string_view What;
        MCFrameHashes Hashes;
    };

    constexpr std::array<MCDrawn, 3> Drawn = {{
        {"briefing", {0xb881c2a7, 0xdc4477c7, 0x8e16964c}},
        {"deploy", {0xb23fdd56, 0x23d3abf0, 0x1c14914f}},
        {"deploy_heavy", {0x0ad2e9a0, 0x9b2149b4, 0x5a5ac52a}},
    }};

    const auto drawEach = [&display, &clock](const MCDrawn& drawn)
    { DrawnEach(*display, clock, drawn.What, drawn.Hashes); };

    drawEach(Drawn[0]);
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    screen.SendReady(0, std::nullopt);
    REQUIRE(MCDeploy::SlotUnit(0) != nullptr);
    drawEach(Drawn[1]);

    // Held: the carried card's place follows the window, so it's picked up again at each size.
    for (size_t i = 0; i < MCMenusPictures::FrameWindows.size(); i++)
    {
        const MCMenusPictures::MCWindowSize& size = MCMenusPictures::FrameWindows[i];
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, size.Width, size.Height));
        MCTestGame::RunFrame(FlowFrame);
        HoldTooHeavy(screen, 1);
        clock += SettleSeconds;
        CHECK_EQ(DrawnWindow(Drawn[2].What),
                 std::format("{} {}x{}: {:#010x}", Drawn[2].What, size.Width, size.Height, Drawn[2].Hashes[i]));
        screen.PutBack();
        MCTestGame::RunFrame(FlowFrame);
    }
}

/// <summary>
/// BRIEFING at every window the players' reports name, with the campaigns' fullest briefings (the expansion's
/// six objectives and all four kinds of fire support, xbrf0302; its six warnings, xbrf0103) and with a unit held
/// too heavy: every element inside the window, no two siblings overlapping, no text spilling or cut
/// (MCRmlChecks::BoxProblems); every text at least 8 units high, at its contrast (MCRmlChecks::Illegible).
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING lays out and reads at every window the players' reports name")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();

    const auto checkEach = [&menus](std::string_view what) { CheckLaidOut(menus, what); };

    ShowBriefing(screen, "xbrf0302.txt", "MCX0302");
    REQUIRE_EQ(screen.Objectives().size(), size_t{6});
    // The fire support a line each, so no line breaks inside one.
    const std::vector<std::string> fire = [&screen]
    {
        std::vector<std::string> lines;

        for (const MCCampaignScreen::MCLine& line : screen.FireSupport())
        {
            lines.push_back(line.Text);
        }

        return lines;
    }();
    const std::vector<std::string> fireLines{"4 small artillery", "2 large artillery", "3 sensor probes",
                                             "2 camera drones"};
    CHECK_EQ(fire, fireLines);
    checkEach("briefing xbrf0302");
    ShowBriefing(screen, "xbrf0103.txt", "MCX0103");
    CHECK_EQ(screen.Warnings().size(), size_t{6});
    checkEach("briefing xbrf0103");

    // The time limits: the mission's (brf0204's 15 minutes) and an objective's (brf0206's first, 6 minutes).
    ShowBriefing(screen, "brf0204.txt", "mis0204");
    CHECK_EQ(screen.TimeLimit(), std::string("15:00"));
    CheckTimeLimitsOneLine(menus, screen, "briefing brf0204", 1);
    checkEach("briefing brf0204");
    ShowBriefing(screen, "brf0206.txt", "mis0206");
    REQUIRE(!screen.Objectives().empty());
    CHECK_EQ(screen.Objectives()[0].Limit, std::string("6:00"));
    CheckTimeLimitsOneLine(menus, screen, "briefing brf0206", 1);
    checkEach("briefing brf0206");

    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    screen.SendReady(0, std::nullopt);
    MCTestGame::RunFrame(FlowFrame);
    checkEach("deploy");

    // Held by the keys over slot 1 with a ton too few free.
    const std::shared_ptr<MCLogPart> held = MCDeploy::ReadyUnits()[0];
    MaxDeployTonnage = CurDeployTonnage + static_cast<int32_t>(held->CurTonnage) - 1;
    screen.PickUpReady(0, true);
    // A frame: the open slots take the focus now (the keys' carry).
    MCTestGame::RunFrame(FlowFrame);
    ElementOf(screen, "slot1").Focus();
    screen.HoldOver(1);
    REQUIRE(screen.Carried() == held);
    REQUIRE(!screen.Groups().empty());
    CHECK(screen.Groups()[0].Cards[1].Refuse);
    checkEach("deploy held");
    screen.PutBack();
}

namespace
{
    /// <summary>What the hint line says <paramref name="key"/> does (empty: it isn't named).</summary>
    std::string KeyDoes(const MCCampaignScreen& screen, const std::string& key)
    {
        const auto hint = std::ranges::find(screen.Keys, key, &MCRmlKeyHint::Key);
        return hint != screen.Keys.end() ? hint->Does : std::string();
    }
}

/// <summary>
/// BEGIN MISSION: dark and refused with no unit in the drop (Betty's line, nothing else); with one, the loading screen
/// as designed comes up in the briefing's place, which never shows under it: the mission's operation and number, its
/// name, objectives and the orders' first two paragraphs, its meter filling as the load goes; it's gone before the
/// battlefield, and the mission plays with logistics gone.
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING's BEGIN MISSION goes to the loading screen and the mission")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!screen.CanBegin());
    ClickOn(ElementOf(screen, "begin"));
    RunWhileChanging();
    CHECK(MCCampaignMenu::Shown());
    CHECK(!LoadingScreenUp);

    // Enter on READY AREA's first card: into the first open slot (ENTER as the right button).
    Rml::Element& first = ElementOf(screen, "ready0");
    first.Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCDeploy::SlotUnit(0) != nullptr);
    CHECK(screen.CanBegin());

    constexpr int32_t MostFrames = 600;
    const auto playing = [] { return Scenario() != nullptr && Mission()->State == MCMissionState::Scenario; };
    ClickOn(ElementOf(screen, "begin"));
    bool loadingSeen = false;
    bool shownUnderLoading = false;
    bool remadeLoading = false;
    int mostPercent = 0;

    for (int32_t frame = 0; frame < MostFrames && !playing(); frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
        loadingSeen = loadingSeen || LoadingScreenUp;
        shownUnderLoading = shownUnderLoading || (LoadingScreenUp && MCCampaignMenu::Shown());

        if (MCLoadingMenu::Shown())
        {
            remadeLoading = true;
            mostPercent = std::max(mostPercent, MCLoadingMenu::Screen()->get().Percent());
        }
    }

    CHECK(loadingSeen);
    CHECK(!shownUnderLoading);
    CHECK(remadeLoading);
    CHECK(mostPercent > 0);
    REQUIRE(playing());
    CHECK(!MCCampaignMenu::Shown());
    CHECK(!MCLoadingMenu::Shown());
    CHECK(GlobalLog() == nullptr);
    REQUIRE(MCLoadingMenu::Screen().has_value());
    const MCLoadingScreen& loading = MCLoadingMenu::Screen()->get();
    CHECK_EQ(loading.Eyebrow(), std::string("Operation 1 · Beachhead · Mission 1"));
    CHECK_EQ(loading.Title(), std::string("Liberate work camps"));
    CHECK_EQ(loading.Objectives().size(), size_t{3});
    CHECK_EQ(loading.Orders().size(), MCLoadingMenu::OrdersShown);
    CHECK_EQ(loading.MapSource(), std::string("image(map:mis0101 contain center top)"));
}

namespace
{
    /// <summary>
    /// The rows of the screen as shown that are 1998's loading static: every pixel one of the static's 32 indices, many
    /// of them (a row of noise has nearly all 32; a plain row, one or two).
    /// </summary>
    size_t StaticRows()
    {
        constexpr uint8_t StaticIndices = 0x20;
        constexpr size_t NoiseLeast = 16;
        const MCWindow& screen = ScreenPort()->Bitmap();
        const auto width = static_cast<size_t>(screen.XMax + 1);
        const std::vector<uint8_t> shown = MCScreenInput::ShownScreen();
        size_t rows = 0;

        for (size_t start = 0; start + width <= shown.size(); start += width)
        {
            const std::span<const uint8_t> row(shown.data() + start, width);
            std::array<bool, StaticIndices> seen{};
            bool noise = true;

            for (const uint8_t pixel : row)
            {
                if (pixel >= StaticIndices)
                {
                    noise = false;
                    break;
                }

                seen[pixel] = true;
            }

            rows += noise && static_cast<size_t>(std::ranges::count(seen, true)) >= NoiseLeast ? 1 : 0;
        }

        return rows;
    }
}

/// <summary>
/// A load with no menus before it (-mission's game segment, as -benchmark, the staged battle, the trailer's recorder and
/// the tests' StartMission begin): the loading screen as designed shows over every frame of the load, read from the
/// mission's own files with no logistics (the operation and number, the name, objectives, orders and map), its meter
/// filling; 1998's static, connect shape and bar aren't drawn under it; it's gone before the battlefield.
/// </summary>
TEST_CASE_ISOLATED("game: a mission begun with no menus shows the loading screen as designed, without 1998's static")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    size_t loadFrames = 0;
    size_t shownFrames = 0;
    size_t staticRows = 0;
    int mostPercent = 0;
    MCTestGame::OnPresent = [&]
    {
        if (!LoadingScreenUp)
        {
            return;
        }

        loadFrames++;
        staticRows += StaticRows();

        if (MCLoadingMenu::Shown())
        {
            shownFrames++;
            mostPercent = std::max(mostPercent, MCLoadingMenu::Screen()->get().Percent());
        }
    };

    const bool started = MCTestGame::StartMission(1);
    MCTestGame::OnPresent = {};
    REQUIRE(started);
    CHECK(loadFrames > 0);
    CHECK_EQ(shownFrames, loadFrames);
    CHECK_EQ(staticRows, size_t{0});
    CHECK(mostPercent > 0);
    CHECK(!LoadingScreenUp);
    CHECK(!MCLoadingMenu::Shown());
    CHECK(GlobalLog() == nullptr);
    REQUIRE(MCLoadingMenu::Screen().has_value());
    const MCLoadingScreen& loading = MCLoadingMenu::Screen()->get();
    CHECK_EQ(loading.Eyebrow(), std::string("Operation 1 · Beachhead · Mission 1"));
    CHECK_EQ(loading.Title(), std::string("Liberate work camps"));
    CHECK_EQ(loading.Objectives().size(), size_t{3});
    CHECK_EQ(loading.Orders().size(), MCLoadingMenu::OrdersShown);
    CHECK_EQ(loading.MapSource(), std::string("image(map:mis0101 contain center top)"));
}

/// <summary>
/// The loading screen as designed, shown from the first briefing with its meter at 62%: on the software renderer, the
/// whole window at 640x480, 1280x720 and 1280x1024, the hashes recorded; at every window the players' reports name,
/// laid out and legible (MCRmlChecks). With <c>--shots</c> each picture is saved.
/// </summary>
TEST_CASE_ISOLATED("game: the loading screen draws the same on every machine and lays out at every window")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int ShownPercent = 62;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    StartFirstBriefing();
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    MCCampaignMenu::Hide();
    MCLoadingMenu::Show();
    REQUIRE(MCLoadingMenu::Shown());
    MCLoadingMenu::Progress(ShownPercent);
    CHECK_EQ(MCLoadingMenu::Screen()->get().Percent(), ShownPercent);
    constexpr std::array<uint32_t, MCMenusPictures::FrameWindows.size()> Hashes = {0xd35d9d11, 0x80788fa2, 0x29579c32};

    for (size_t i = 0; i < MCMenusPictures::FrameWindows.size(); i++)
    {
        const MCMenusPictures::MCWindowSize& size = MCMenusPictures::FrameWindows[i];
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, size.Width, size.Height));
        CHECK_EQ(DrawnWindow("loading"), std::format("loading {}x{}: {:#010x}", size.Width, size.Height, Hashes[i]));
    }

    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();

    for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
    {
        menus.SetWindow(window.Width, window.Height);
        menus.Frame();
        const float unit = MCRmlMenus::MenusUnit(window.Width, window.Height);
        const std::string where = std::format("loading {}x{}: ", window.Width, window.Height);
        CHECK_EQ(where + MCRmlChecks::BoxProblems(menus.Menus().Context()), where);
        CHECK_EQ(where + MCRmlChecks::Illegible(menus.Menus().Context(), unit), where);
    }

    MCLoadingMenu::Hide();
}

/// <summary>
/// BRIEFING's operation video (a campaign mission's, OPVID1 here: 176x128, 732 frames at 15 a second): V opens it (Space
/// carries a unit on the round 15 BRIEFING) over the briefing, after Betty's "incoming transmission"; its frames come as the clock reaches them, how far along
/// beside it; Space holds it (no frame comes, its time stays) and lets it go on; Escape closes it, back to BRIEFING as it
/// was; the mouse's CLOSE does the same. No button plays it (the user's, 27 Nov: "just the keyboard command is fine"):
/// the keys' line names V. Docked at the orders' foot, not over the briefing (the user's, 26 Nov): the briefing's
/// own keys and mouse reach it as it plays, E or a click on a tab going to another, which closes it.
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING's V opens the operation's video, Space holds it and Escape closes it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t FramesPlayed = 30;
    constexpr int32_t HeldFrames = 60;
    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    REQUIRE(screen.HasVideo());
    CHECK(screen.Document()->get().GetElementById("play") == nullptr);
    CHECK_EQ(KeyDoes(screen, "V"), std::string("Play operation briefing video"));
    // Before its first frame (Betty's line), the operation's picture (held there, saved with --shots).
    screen.PlayVideo();
    REQUIRE(MCVideoMenu::Shown());
    MCVideoMenu::Window()->get().TogglePause();
    Shot("video_incoming");
    REQUIRE(MCVideoMenu::Window()->get().Video().has_value());
    CHECK_EQ(MCVideoMenu::Window()->get().Video()->get().Shown(), 0u);
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!MCVideoMenu::Shown());
    MCOperationVideoWindow& window = PlayVideoTo(FramesPlayed);
    const MCOperationVideo& video = window.Video()->get();
    CHECK_EQ(video.Width(), 176);
    CHECK_EQ(video.Height(), 128);
    CHECK_EQ(video.Frames(), 732u);
    CHECK(!video.Incoming());
    CHECK(video.Picture() != nullptr);
    CHECK_EQ(window.TimeText(), std::string("0:01 of 0:49"));
    CHECK_EQ(window.Percent(), 4);

    // Space holds it, and lets it go on.
    MCScreenInput::RealKey(SDL_SCANCODE_SPACE);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(video.Paused());
    const uint32_t held = video.Shown();

    for (int32_t frame = 0; frame < HeldFrames; frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
    }

    CHECK_EQ(video.Shown(), held);
    MCScreenInput::RealKey(SDL_SCANCODE_SPACE);

    for (int32_t frame = 0; frame < HeldFrames; frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
    }

    CHECK(!video.Paused());
    CHECK(video.Shown() > held);

    // Escape closes it: BRIEFING as it was, and Escape there still the way to the main menu.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!MCVideoMenu::Shown());
    CHECK(!window.Video().has_value());
    CHECK(MCCampaignMenu::Shown());
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Briefing);
    CHECK_EQ(MCScreenFlow::StackText(), std::string("main > campaign"));

    // V, then the mouse's CLOSE.
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCVideoMenu::Shown());
    ClickOn(ElementOf(MCVideoMenu::Window()->get(), "close"));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!MCVideoMenu::Shown());
    CHECK(MCCampaignMenu::Shown());

    // The briefing's keys under it: E to PURCHASING, the video gone with BRIEFING; and its mouse: PURCHASING's tab.
    for (const bool keys : {true, false})
    {
        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        MCTestGame::RunFrame(FlowFrame);
        MCScreenInput::RealKey(SDL_SCANCODE_V);
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(MCVideoMenu::Shown());

        if (keys)
        {
            MCScreenInput::RealKey(SDL_SCANCODE_E);
        }
        else
        {
            Rml::Element* tab =
                ElementOf(screen, "tabs").GetChild(static_cast<int>(MCCampaignScreen::MCTab::Purchasing));
            REQUIRE(tab != nullptr);
            ClickOn(*tab);
        }

        MCTestGame::RunFrame(FlowFrame);
        MCTestGame::RunFrame(FlowFrame);
        CHECK(screen.Tab() == MCCampaignScreen::MCTab::Purchasing);
        CHECK(!MCVideoMenu::Shown());
    }
}

/// <summary>
/// Port-only (the WIP 14 review): BRIEFING's operation video is opened ahead on a menus' reader while the briefing
/// prepares (the change into it waits for it), so V plays it without opening its file in a frame of the game's;
/// and again once it has played, for the next Space. WIP 14 opened it as Space played it (and with the HD art pack
/// waited there for its first frame, however long).
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING's operation video is opened ahead, not as V plays it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Plays = 2;
    // Longer than a reader takes to open the movie however loaded the machine.
    constexpr auto MostWait = std::chrono::seconds(10);
    const uint64_t inPlace = MCVideoMenu::OpenedInPlace();
    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    REQUIRE(screen.HasVideo());
    CHECK(MCVideoMenu::Prepared());

    for (int32_t play = 0; play < Plays; play++)
    {
        MCTest::Scope scope(std::format("play {}", play));
        const auto until = std::chrono::steady_clock::now() + MostWait;

        while (!MCVideoMenu::Prepared() && std::chrono::steady_clock::now() < until)
        {
            MCTestGame::RunFrame(FlowFrame);
        }

        REQUIRE(MCVideoMenu::Prepared());
        MCScreenInput::RealKey(SDL_SCANCODE_V);
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(MCVideoMenu::Shown());
        CHECK_EQ(MCVideoMenu::OpenedInPlace(), inPlace);
        ClickOn(ElementOf(MCVideoMenu::Window()->get(), "close"));
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(!MCVideoMenu::Shown());
    }
}

/// <summary>
/// OB-191 on the remade BRIEFING: the operation's video asked for again at once, as Space reaching BRIEFING while its
/// AutoPlay starts it would (MCCampaignScreen::PlayVideo), plays once, from its start, and on: asked for while the
/// window shows, at once and once its frames come, it leaves the video as it is; CLOSE at once leaves BRIEFING with
/// nothing to start later. 1998's operation tab armed a
/// start for each click, the later one stopping the movie the first had started, and the mission tab clicked just after
/// left a start waiting, which flipped back to the movie (OB-191, fixed on the 1998 briefing and gone with it).
/// </summary>
TEST_CASE_ISOLATED(
    "game: BRIEFING's operation video asked for again at once plays once, from its start, and on (OB-191)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t FramesPlayed = 30;
    constexpr int32_t MostFrames = 2400;
    constexpr int32_t PlayOnFrames = 30;
    constexpr int32_t LaterFrames = 180;
    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    REQUIRE(screen.HasVideo());
    const auto playing = []() -> const MCOperationVideo*
    {
        const MCOptionalRef<MCOperationVideoWindow> window = MCVideoMenu::Window();

        if (!window.has_value() || !window->get().Shown() || !window->get().Video().has_value())
        {
            return nullptr;
        }

        return &window->get().Video()->get();
    };

    // V, then asked for again at once: one video, from its start.
    MCScreenInput::RealKey(SDL_SCANCODE_V);
    MCTestGame::RunFrame(FlowFrame);
    const MCOperationVideo* const video = playing();
    REQUIRE(video != nullptr);
    screen.PlayVideo();
    REQUIRE_EQ(playing(), video);
    CHECK(!video->Paused());

    // Asked for again at once: the same video, not started again.
    const uint32_t started = video->Shown();
    screen.PlayVideo();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(playing(), video);
    CHECK(video->Shown() >= started);

    // Its frames come; asked for while they do: it plays on, none shown again.
    for (int32_t frame = 0; frame < MostFrames && video->Shown() < FramesPlayed; frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
    }

    REQUIRE_EQ(video->Shown(), FramesPlayed);
    screen.PlayVideo();

    for (int32_t frame = 0; frame < PlayOnFrames; frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
    }

    REQUIRE_EQ(playing(), video);
    CHECK(video->Shown() > FramesPlayed);
    CHECK(!video->Paused());

    // CLOSE, then asked for and Escape at once: BRIEFING, and nothing starts later.
    ClickOn(ElementOf(MCVideoMenu::Window()->get(), "close"));
    REQUIRE(playing() == nullptr);
    screen.PlayVideo();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(playing() != nullptr);
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);

    for (int32_t frame = 0; frame < LaterFrames; frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
    }

    CHECK(!MCVideoMenu::Shown());
    CHECK(MCCampaignMenu::Shown());
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Briefing);
}

/// <summary>
/// The operation's video held at its sixtieth frame over the briefing: on the software renderer, the whole window at
/// 640x480, 1280x720 and 1280x1024, the hashes recorded; at every window the players' reports name, laid out and
/// legible (MCRmlChecks). With <c>--shots</c> each picture is saved.
/// </summary>
TEST_CASE_ISOLATED("game: the operation's video draws the same on every machine and lays out at every window")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t HeldAt = 60;
    constexpr float Slack = 0.5f;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    StartFirstBriefing();
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    MCCampaignScreen& screen = Shown();
    MCOperationVideoWindow& window = PlayVideoTo(HeldAt);
    window.TogglePause();
    REQUIRE(window.Video()->get().Paused());
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    double clock = 0.0;
    menus.SetClock([&clock] { return clock; });
    constexpr std::array<uint32_t, MCMenusPictures::FrameWindows.size()> Hashes = {0xe2b3e0ab, 0x52c1a514, 0xec8ea82e};

    for (size_t i = 0; i < MCMenusPictures::FrameWindows.size(); i++)
    {
        const MCMenusPictures::MCWindowSize& size = MCMenusPictures::FrameWindows[i];
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, size.Width, size.Height));
        clock += SettleSeconds;
        CHECK_EQ(DrawnWindow("video"), std::format("video {}x{}: {:#010x}", size.Width, size.Height, Hashes[i]));
    }

    for (const MCMenusPictures::MCWindowSize& size : MCMenusPictures::PlayersWindows)
    {
        menus.SetWindow(size.Width, size.Height);
        menus.Frame();
        // The screen's frame at this size (it places the strip at the orders' foot), laid out again.
        menus.Menus().Tend();
        menus.Frame();
        const float unit = MCRmlMenus::MenusUnit(size.Width, size.Height);
        const std::string where = std::format("video {}x{}: ", size.Width, size.Height);
        CHECK_EQ(where + MCRmlChecks::BoxProblems(menus.Menus().Context()), where);
        CHECK_EQ(where + MCRmlChecks::Illegible(menus.Menus().Context(), unit), where);
        CHECK_EQ(where + MCRmlChecks::RhythmProblems(menus.Menus().Context(), unit), where);
        // Docked at the orders' foot: the strip as wide as their column, the orders' box ending above it.
        REQUIRE(screen.Document().has_value());
        Rml::Element* found = screen.Document()->get().QuerySelector("#bf-left > .orders");
        REQUIRE(found != nullptr);
        Rml::Element& orders = *found;
        Rml::Element* box = orders.QuerySelector(".scroll-box");
        Rml::Element& player = ElementOf(window, "player");
        REQUIRE(box != nullptr);
        const Rml::Vector2f ordersAt = orders.GetAbsoluteOffset(Rml::BoxArea::Border);
        const Rml::Vector2f playerAt = player.GetAbsoluteOffset(Rml::BoxArea::Border);
        CHECK_EQ(where + std::format("{:.0f}", playerAt.x), where + std::format("{:.0f}", ordersAt.x));
        CHECK_EQ(where + std::format("{:.0f}", playerAt.x + player.GetBox().GetSize(Rml::BoxArea::Border).x),
                 where + std::format("{:.0f}", ordersAt.x + orders.GetBox().GetSize(Rml::BoxArea::Border).x));
        CHECK(box->GetAbsoluteOffset(Rml::BoxArea::Border).y + box->GetBox().GetSize(Rml::BoxArea::Border).y <=
              playerAt.y + Slack);
        // Nothing of the video's window but its strip draws over the briefing (0.9.1's key line across the window's
        // foot hid BRIEFING's lowest row: the 'Mech's card and its payload).
        CHECK_EQ(where + GroundsOutside(window, player, Slack), where);
    }

    window.Close();
}

/// <summary>
/// 1998's scan lines over the operation's HD video (the user's, 26 Nov: "today's version with the bars over it", the
/// "Strong" of three): 64 over a 512-row frame (OPVID1's 64 lit rows), a bar each 8 rows, as bright on average as the
/// frame without them, a gap at 0.15 of a bar's middle (its darkest pixel row, averaged, 0.46), its blacks black.
/// </summary>
TEST_CASE("game: the operation's HD video under 1998's scan lines, as bright as without them")
{
    constexpr int32_t Height = 512;
    constexpr int32_t Lines = 64;
    constexpr int32_t Period = Height / Lines;
    constexpr float Near = 0.001f;
    const std::vector<float> rows = MCVideoMenu::ScanLines(Height, Lines);
    REQUIRE_EQ(rows.size(), static_cast<size_t>(Height));
    double total = 0.0;

    for (int32_t row = 0; row < Height; row++)
    {
        total += rows[row];

        if (row + Period < Height)
        {
            CHECK(std::abs(rows[row] - rows[row + Period]) < Near);
        }
    }

    CHECK(std::abs(total / Height - 1.0) < Near);
    const auto [darkest, brightest] = std::ranges::minmax(rows);
    // A gap's 0.15 averaged over its pixel row: the darkest row 0.46 of the brightest (the mock's at 1080p, 0.44).
    constexpr float GapRow = 0.458f;
    constexpr float GapRowNear = 0.01f;
    CHECK(std::abs(darkest / brightest - GapRow) < GapRowNear);

    // Over a frame: each row times its brightness, white clipped at white, black kept black.
    constexpr int32_t Width = 2;
    std::vector<uint8_t> rgba(static_cast<size_t>(Width * Height * 4), 0xff);
    std::fill(rgba.begin(), rgba.begin() + Width * 4, uint8_t{0});
    MCVideoMenu::ScanLinesOver(rgba, Width, rows);
    CHECK_EQ(rgba[0], 0);
    CHECK_EQ(rgba[3], 0);
    // A gap's row past the black one: white times its brightness, opaque.
    const size_t dark = static_cast<size_t>(std::ranges::min_element(rows) - rows.begin()) + Period;
    CHECK_EQ(static_cast<int>(rgba[dark * Width * 4]), static_cast<int>(std::lround(255.0f * rows[dark])));
    CHECK_EQ(rgba[dark * Width * 4 + 3], 0xff);
}

/// <summary>
/// A match's briefing (a LAN game's, its name STEEL RAIN): Escape asks "Exit multiplayer?" (1998's string) as
/// dialog_exit_mp has it, the game's name above it, opening on CANCEL; CANCEL keeps the briefing; EXIT leaves the match
/// for the LAN games it came from, MULTIPLAYER ACCESS and the main menu under them (1998 went to the main menu).
/// </summary>
TEST_CASE_ISOLATED("game: a match's briefing asks before leaving, and leaves for the games list it came from")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    auto game = std::make_shared<MCMultiPlayer>();
    MCGameContext::Current().SetMultiPlayer(game);
    REQUIRE_EQ(game->Start(), 0);
    game->SessionManager->CurrentConnection = MCNetProtocol::TcpIp;
    game->SessionName = "STEEL RAIN";

    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCRmlDialogs::Shown());
    const MCGuiHandle<MCRmlDialog> dialog = MCRmlDialogs::Dialog();
    REQUIRE(dialog);
    CHECK_EQ(dialog->Said().Eyebrow, std::string("STEEL RAIN"));
    CHECK_EQ(dialog->Said().Heading, std::string("Exit multiplayer?"));
    CHECK_EQ(dialog->Said().Main, std::string("Exit"));
    CHECK_EQ(dialog->Said().Other, std::string("Cancel"));
    const Rml::Element* focus = dialog->Layer().Context().GetFocusElement();
    REQUIRE(focus != nullptr);
    CHECK_EQ(focus->GetId(), std::string("other"));
    Shot("exit_mp");

    // Escape: its CANCEL, the briefing as it was.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!MCRmlDialogs::Shown());
    CHECK(MCCampaignMenu::Shown());
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Briefing);

    // EXIT: the LAN games.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCRmlDialogs::Shown());
    dialog->PressMain();
    RunWhileChanging();
    CHECK(!MCCampaignMenu::Shown());
    CHECK(MCTestGuest::OnLan());
    CHECK_EQ(MCScreenFlow::StackText(), std::string("main > multiplayer > lan"));
}

namespace
{
    /// <summary>Frames at the mission's rate until its results show (twenty seconds: the scenario's end, their fade).</summary>
    constexpr int32_t MostFramesToResults = 300;
    constexpr float MissionFrame = 1.0f / 15.0f;
    /// <summary>A mission's results: above 3 a win (NEXT MISSION), below a loss (REPLAY MISSION).</summary>
    constexpr uint32_t Won = 5;
    constexpr uint32_t Lost = 2;
    constexpr std::string_view FirstTitle = "Liberate work camps";
    constexpr std::string_view FirstEyebrow = "Beachhead · Mission 1";

    /// <summary>
    /// The remade briefing up on BRIEFING where the campaign stands (<paramref name="eyebrow"/> over
    /// <paramref name="title"/>), the campaign logistics' screen, the main menu under it in the stack.
    /// </summary>
    void CheckRemadeBriefing(std::string_view eyebrow, std::string_view title)
    {
        REQUIRE(MCCampaignMenu::Shown());
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        REQUIRE(logistics != nullptr);
        CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
        CHECK_EQ(MCScreenFlow::StackText(), std::string("main > campaign"));
        CHECK_EQ(Shown().Eyebrow(), std::string(eyebrow));
        CHECK_EQ(Shown().Title(), std::string(title));
    }

    /// <summary>Whether the mission plays (its start done).</summary>
    bool Playing()
    {
        return Scenario() != nullptr && Mission()->State == MCMissionState::Scenario && !Scenario()->StartingUp;
    }

    /// <summary>
    /// BRIEFING's BEGIN MISSION with READY AREA's first card sent into the drop (Enter), run until the mission plays.
    /// </summary>
    void BeginFromDeploy()
    {
        constexpr int32_t MostFrames = 3000;
        MCCampaignScreen& screen = Shown();
        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        MCTestGame::RunFrame(FlowFrame);
        ElementOf(screen, "ready0").Focus();
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(screen.CanBegin());
        ClickOn(ElementOf(screen, "begin"));

        for (int32_t frame = 0; frame < MostFrames && !Playing(); frame++)
        {
            MCTestGame::RunFrame(FlowFrame);
        }

        REQUIRE(Playing());
        CHECK(!MCCampaignMenu::Shown());
        CHECK(!MCLoadingMenu::Shown());
    }

    /// <summary>The mission playing ended as <paramref name="result"/>, and its results closed: the way back done.</summary>
    void EndAndCloseResults(uint32_t result)
    {
        ScenarioResult = result;
        Mission()->EndScenarioRequested = -1;

        for (int32_t frame = 0; frame < MostFramesToResults && Mission()->State != MCMissionState::Results; frame++)
        {
            MCTestGame::RunFrame(MissionFrame);
        }

        REQUIRE(Mission()->State == MCMissionState::Results);
        Mission()->CloseResultsScreen();
        RunWhileChanging();
    }
}

/// <summary>
/// The ways back to the remade briefing between missions (SPEC-menus.md's stage 8 walk): Escape to the main menu and
/// its RETURN TO GAME, SAVE GAME's "Game saved.", LOAD GAME's LOAD; each opens it where the campaign stands.
/// </summary>
TEST_CASE_ISOLATED("game: RETURN TO GAME, SAVE GAME and LOAD GAME go back to the remade briefing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    NewCampaign();
    RunWhileChanging();
    CheckRemadeBriefing(FirstEyebrow, FirstTitle);

    // BRIEFING, Escape: the main menu; its RETURN TO GAME: the briefing again, on BRIEFING (as 1998's went back to the
    // screen left).
    Shown().ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    RunWhileChanging();
    CHECK(!MCCampaignMenu::Shown());
    CHECK(MCMenuScreens::Top() == MCMenuScreens::Main());
    CHECK_EQ(MCScreenFlow::StackText(), std::string("main"));
    MCScreenFlow::Via("return to game", ReturnToGame)();
    RunWhileChanging();
    REQUIRE(MCCampaignMenu::Shown());
    CHECK(Shown().Tab() == MCCampaignScreen::MCTab::Briefing);
    Shown().ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    CheckRemadeBriefing(FirstEyebrow, FirstTitle);

    // SAVE GAME from the main menu, Enter under its default name, "Game saved." and Enter: the briefing.
    MCMenuScreens::LeaveCampaign();
    RunWhileChanging();
    REQUIRE(MCScreenFlow::Open(MCMenuScreens::Save()));
    RunWhileChanging();
    REQUIRE(MCSavesMenu::Screen().has_value());
    MCSavesScreen& saves = MCSavesMenu::Screen()->get();
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    // Its write put on the disk off the game's thread, the message once it's done.
    constexpr int32_t MostWriteFrames = 600;

    for (int32_t frame = 0; frame < MostWriteFrames && saves.Writing(); ++frame)
    {
        MCTestGame::RunFrame(1.0f / 15.0f);
    }

    REQUIRE(!saves.Writing());
    REQUIRE(saves.Dialog());
    REQUIRE(saves.Dialog()->Shown());
    CHECK_EQ(saves.Dialog()->Saying().Question, std::string(MCSavesMenu::SavedText));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    RunWhileChanging();
    CHECK(!saves.Shown());
    CheckRemadeBriefing(FirstEyebrow, FirstTitle);

    // LOAD GAME from the main menu, Enter on the save just made: its briefing.
    MCMenuScreens::LeaveCampaign();
    RunWhileChanging();
    REQUIRE(MCScreenFlow::Open(MCMenuScreens::Load()));
    RunWhileChanging();
    REQUIRE(MCSavesMenu::Screen().has_value());
    MCSavesScreen& load = MCSavesMenu::Screen()->get();
    CHECK(load.Mode() == MCSavesScreen::MCMode::Load);
    REQUIRE_EQ(load.Rows().size(), size_t{1});
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    RunWhileChanging();
    CHECK(!load.Shown());
    CHECK_EQ(GlobalLog()->CurrentMission, 0);
    CheckRemadeBriefing(FirstEyebrow, FirstTitle);
}

/// <summary>
/// The way into a mission and back with the remade screens (SPEC-menus.md's stage 8 walk): the first briefing's BEGIN
/// MISSION, the mission won, its results' NEXT MISSION: the next mission's remade briefing; BEGIN MISSION again, lost,
/// REPLAY MISSION: that mission's briefing again; the third as a quick-start mission's, won: back to SOLO MISSIONS. Each
/// mission's start takes the menus' way back down (the stack cleared), and each landing makes it again (the main menu
/// under the briefing, or under SOLO MISSIONS). The second mission's pilots join the lance in its first frames: its end
/// came in the mech bar's dance, which crashed the way back.
/// </summary>
TEST_CASE_ISOLATED("game: the results' NEXT MISSION and REPLAY MISSION go back to the remade briefing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    StartFirstBriefing();
    CheckRemadeBriefing(FirstEyebrow, FirstTitle);
    BeginFromDeploy();
    CHECK(MCScreenFlow::Stack().empty());

    EndAndCloseResults(Won);
    REQUIRE(GlobalLog() != nullptr);
    CHECK_EQ(GlobalLog()->CurrentMission, 1);
    constexpr std::string_view SecondEyebrow = "Beachhead · Mission 2";
    constexpr std::string_view SecondTitle = "Rescue captured pilots";
    CheckRemadeBriefing(SecondEyebrow, SecondTitle);

    BeginFromDeploy();
    EndAndCloseResults(Lost);
    REQUIRE(GlobalLog() != nullptr);
    CHECK_EQ(GlobalLog()->CurrentMission, 1);
    CheckRemadeBriefing(SecondEyebrow, SecondTitle);

    // As a quick-start mission's end (BriefingTests' EndToResultsAndBack): the remade SOLO MISSIONS, the main menu
    // under it.
    BeginFromDeploy();
    Solo = true;
    EndAndCloseResults(Won);
    CHECK(!Solo);
    CHECK(!MCCampaignMenu::Shown());
    CHECK(MCTestGuest::OnSolo());
    CHECK_EQ(MCScreenFlow::StackText(), std::string("main > solo missions"));
}

/// <summary>
/// OB-287 (fixed): a mission's required units are required again as it is played again after a loss (REPLAY MISSION reads
/// the mission's start file, as RETRY does), and from a save of that briefing; the next mission, this one won, doesn't
/// require them. Red before: the start file left the flag out.
/// </summary>
TEST_CASE_ISOLATED("game: a mission played again still requires its required units, the next doesn't (OB-287)")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    StartFirstBriefing();
    const auto required = []
    {
        const MCLogistics& logistics = *GlobalLog();
        const auto count = [](const auto& units)
        { return static_cast<size_t>(std::ranges::count_if(units, [](const auto& unit) { return unit->Required; })); };
        const size_t mechs = count(logistics.MechList->Mechs) + count(logistics.ForceMechList->Mechs);
        const size_t vehicles = count(logistics.VehicleList->Vehicles) + count(logistics.ForceVehicleList->Vehicles);
        return std::pair{mechs, vehicles};
    };

    // A 'Mech of the company's and a vehicle waiting in it, both required by the mission.
    MCLogistics& logistics = *GlobalLog();
    REQUIRE(logistics.PurVehicleList != nullptr);
    REQUIRE(!logistics.PurVehicleList->Vehicles.empty());
    const std::shared_ptr<MCLogVehicle> vehicle =
        logistics.VehicleList->AddVehicle(logistics.PurVehicleList->Vehicles.front()->Data->FileName, true, true, true);
    REQUIRE(vehicle != nullptr);
    vehicle->Assigned = true;
    logistics.ReorderVehicles();
    REQUIRE(!logistics.ForceMechList->Mechs.empty());
    logistics.ForceMechList->Mechs.front()->Required = true;
    const std::pair<size_t, size_t> both{1, 1};
    CHECK(required() == both);

    // The required units dropped, and the mission begun.
    const auto begin = []
    {
        MCCampaignScreen& screen = Shown();
        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        MCTestGame::RunFrame(FlowFrame);
        CHECK(!GlobalLog()->RequiredAssigned());
        CHECK(!screen.CanBegin());
        size_t placed = 0;

        for (const std::shared_ptr<MCLogPart>& part : MCDeploy::ReadyUnits())
        {
            if (part->Required)
            {
                REQUIRE(MCDeploy::Lift(*part) == MCDeploy::MCRefusal::None);
                REQUIRE(MCDeploy::Place(*part, placed) == MCDeploy::MCRefusal::None);
                placed++;
            }
        }

        REQUIRE_EQ(placed, size_t{2});
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(screen.CanBegin());
        ClickOn(ElementOf(screen, "begin"));

        for (int32_t frame = 0; frame < MostFramesToResults * 10 && !Playing(); frame++)
        {
            MCTestGame::RunFrame(FlowFrame);
        }

        REQUIRE(Playing());
    };

    begin();
    EndAndCloseResults(Lost);
    REQUIRE(GlobalLog() != nullptr);
    CHECK_EQ(GlobalLog()->CurrentMission, 0);
    CHECK(required() == both);
    // The way back at once (CloseResultsScreen) puts the drop back too, the required units in it.
    CHECK(GlobalLog()->RequiredAssigned());

    constexpr std::string_view Saved = "n12drequired";
    REQUIRE_EQ(MCLogistics::SaveCampaign(Saved), 0);
    REQUIRE_EQ(GlobalLog()->LoadCampaign(Saved, ".sav", false, true), 0);
    CHECK(required() == both);

    begin();
    EndAndCloseResults(Won);
    REQUIRE(GlobalLog() != nullptr);
    CHECK_EQ(GlobalLog()->CurrentMission, 1);
    // (The mission may give a vehicle of its own to take.)
    CHECK_EQ(required().first, size_t{0});
}

namespace
{
    /// <summary>A part's type: a 'Mech (MCLogPart::PartType).</summary>
    constexpr int32_t MechPart = 1;

    /// <summary>A 'Mech's name with its pilot's ("Commando · Lt. Ace"), as the campaign has them.</summary>
    std::string WithPilot(const MCLogistics& logistics, const MCLogMech& mech)
    {
        std::shared_ptr<MCLogWarrior> pilot;
        logistics.AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, pilot);
        return std::format("{} · {}", mech.FileName, pilot != nullptr ? pilot->Name : std::string("no pilot"));
    }

    /// <summary>
    /// The drop as BRIEFING holds it, slot by slot, group by group: each unit's name (a 'Mech's with its pilot's), "-" for
    /// an empty slot, a unit not marked in the drop said so.
    /// </summary>
    std::vector<std::string> DropNow()
    {
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        REQUIRE(logistics != nullptr);
        std::vector<std::string> drop;

        for (size_t slot = 0; slot < MCDeploy::Slots; slot++)
        {
            const std::shared_ptr<MCLogPart> part = MCDeploy::SlotUnit(slot);

            if (part == nullptr)
            {
                drop.emplace_back("-");
                continue;
            }

            const std::string unit = part->PartType == MechPart
                                         ? WithPilot(*logistics, static_cast<const MCLogMech&>(*part))
                                         : part->FileName;
            drop.push_back(part->Deployed ? unit : unit + " (not in the drop)");
        }

        return drop;
    }

    /// <summary>
    /// What a mission's start puts back: the RP, the force's 'Mechs with their pilots and its vehicles (in no order: a
    /// load puts each unit it reads at its list's front).
    /// </summary>
    std::string CampaignNow()
    {
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        REQUIRE(logistics != nullptr);
        std::vector<std::string> units;

        for (const std::shared_ptr<MCLogMech>& mech : logistics->ForceMechList->Mechs)
        {
            units.push_back(WithPilot(*logistics, *mech));
        }

        for (const std::shared_ptr<MCLogVehicle>& vehicle : logistics->ForceVehicleList->Vehicles)
        {
            units.push_back(vehicle->FileName);
        }

        std::ranges::sort(units);
        std::string campaign = std::format("{} RP", ResourcePoints);

        for (const std::string& unit : units)
        {
            campaign += "; " + unit;
        }

        return campaign;
    }

    /// <summary>
    /// The campaign saved as it stands, at mission <paramref name="mission"/>, as <paramref name="name"/>, and that save
    /// loaded from the main menu's LOAD GAME: the mission's briefing.
    /// </summary>
    void SaveAtAndLoad(int32_t mission, std::string_view name)
    {
        GlobalLog()->CurrentMission = mission;
        REQUIRE_EQ(MCLogistics::SaveCampaign(name), 0);
        MCMenuScreens::LeaveCampaign();
        RunWhileChanging();
        REQUIRE(MCScreenFlow::Open(MCMenuScreens::Load()));
        RunWhileChanging();
        REQUIRE(MCSavesMenu::Screen().has_value());
        MCSavesScreen& load = MCSavesMenu::Screen()->get();
        const auto saved = std::ranges::find(load.Saves(), std::string(name));
        REQUIRE(saved != load.Saves().end());
        load.Pick(static_cast<int>(saved - load.Saves().begin()));
        load.PressMain();
        RunWhileChanging();
        REQUIRE(MCCampaignMenu::Shown());
        REQUIRE_EQ(GlobalLog()->CurrentMission, mission);
    }

    /// <summary>The mission playing lost (the player's ABORT MISSION), run until its results are up.</summary>
    MCResultsScreen& LoseToResults()
    {
        ScenarioResult = Lost;
        Mission()->EndScenarioRequested = -1;

        for (int32_t frame = 0; frame < MostFramesToResults && Mission()->State != MCMissionState::Results; frame++)
        {
            MCTestGame::RunFrame(MissionFrame);
        }

        REQUIRE(Mission()->State == MCMissionState::Results);
        REQUIRE(MCResultsMenu::Screen().has_value());
        // Enter while they count finishes the count alone (MCResultsScreen::OnKey): the results stay, for the next press.
        MCResultsScreen& results = MCResultsMenu::Screen()->get();
        REQUIRE(!results.Finished());
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        MCTestGame::RunFrame(MissionFrame);
        REQUIRE(results.Finished());
        CHECK(results.Shown());
        CHECK(!MCScreenChange::Running());
        CHECK(Mission()->State == MCMissionState::Results);
        return results;
    }
}

/// <summary>
/// A lost mission's RETRY SAME FORCE (the user's, 26 Nov: "a replay button just to quickstart back with the same load
/// out"): beside CHANGE FORCE, Left from it and Enter. The campaign goes back as CHANGE FORCE puts it (the mission's start: its RP,
/// its force), the same drop goes back in its slots (the same 'Mechs with the same pilots and the same vehicle, in the
/// same groups and places, the gaps kept), and the mission loads behind the loading screen with no briefing or tab
/// showing between. The drop spans the three groups of the campaign's fifth mission, out of order, and its vehicle is the
/// force's first while the second waits: the load of the mission's start file gives the force back in another order
/// (each unit it reads at its list's front), so the drop goes back by its units, not their places. Lost again, CHANGE
/// FORCE: its briefing, the campaign as RETRY SAME FORCE put it back, the same drop in its slots to change.
/// </summary>
TEST_CASE_ISOLATED("game: a lost mission's RETRY drops the same force straight back into it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // The campaign's fifth mission: its drop opens all three groups (ten slots, 240 tons).
    constexpr int32_t ThreeGroups = 4;
    constexpr std::string_view SaveName = "n26bretry";
    constexpr size_t Vehicles = 2;
    // READY AREA's three 'Mechs and the force's first vehicle, each into its slot: group 3's second, group 2's first,
    // group 1's third, group 2's third.
    constexpr std::array<size_t, 4> Places = {9, 4, 2, 6};
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    NewCampaign();
    RunWhileChanging();
    SaveAtAndLoad(ThreeGroups, SaveName);

    // Two vehicles from the store join the force (bought and joined, as the store and the MECH BAY do).
    MCLogistics& logistics = *GlobalLog();
    REQUIRE(logistics.PurVehicleList != nullptr);
    REQUIRE(logistics.PurVehicleList->Vehicles.size() >= Vehicles);

    for (size_t i = 0; i < Vehicles; i++)
    {
        const std::shared_ptr<MCLogVehicle> vehicle =
            logistics.VehicleList->AddVehicle(logistics.PurVehicleList->Vehicles[i]->Data->FileName, false, true, true);
        REQUIRE(vehicle != nullptr);
        vehicle->Assigned = true;
    }

    logistics.ReorderVehicles();
    REQUIRE_EQ(logistics.ForceVehicleList->Vehicles.size(), Vehicles);
    const std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
    REQUIRE(ready.size() > Places.size());

    for (size_t i = 0; i < Places.size(); i++)
    {
        REQUIRE(MCDeploy::Lift(*ready[i]) == MCDeploy::MCRefusal::None);
        REQUIRE(MCDeploy::Place(*ready[i], Places[i]) == MCDeploy::MCRefusal::None);
    }

    REQUIRE(ready[Places.size() - 1].get() == logistics.ForceVehicleList->Vehicles.front().get());
    const std::vector<std::string> drop = DropNow();
    MCCampaignScreen& screen = Shown();
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(screen.CanBegin());
    ClickOn(ElementOf(screen, "begin"));

    for (int32_t frame = 0; frame < MostFramesToResults * 10 && !Playing(); frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
    }

    REQUIRE(Playing());

    // Lost: RETRY SAME FORCE beside CHANGE FORCE, Left from it.
    MCResultsScreen& results = LoseToResults();
    CHECK(results.RetryShown());
    CHECK_EQ(results.MoveOnWord(), std::string(MCResultsMenu::ChangeForceWord));
    Rml::Context& context = MCRmlMenus::Running()->get().Mission().Context();
    const auto focused = [&context]
    { return context.GetFocusElement() != nullptr ? context.GetFocusElement()->GetId() : std::string(); };
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(focused(), std::string("move-on"));
    MCScreenInput::RealKey(SDL_SCANCODE_LEFT);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(focused(), std::string("retry"));

    // Enter: dark, the campaign put back, the drop with it; the loading screen, then the mission. Neither the briefing
    // nor a tab shows on the way.
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    std::vector<std::string> dropAgain;
    std::string campaignAgain;
    bool briefingSeen = false;

    for (int32_t frame = 0; frame < MostFramesToResults * 10 && !Playing(); frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
        briefingSeen = briefingSeen || (MCCampaignMenu::Shown() && !MCScreenChange::Dark());

        if (GlobalLog() != nullptr && MCLoadingMenu::Shown())
        {
            dropAgain = DropNow();
            campaignAgain = CampaignNow();
            CHECK(!GlobalLog()->AutoPlayMovie);
        }
    }

    REQUIRE(Playing());
    CHECK(!briefingSeen);
    CHECK_EQ(Mission()->CurrentScenario, ThreeGroups);
    CHECK(dropAgain == drop);
    REQUIRE(!campaignAgain.empty());

    // Lost again, CHANGE FORCE: the briefing, the campaign as RETRY SAME FORCE put it back, the same drop with it.
    MCResultsScreen& again = LoseToResults();
    CHECK(again.RetryShown());
    MCTestGame::RunFrame(FlowFrame);
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    RunWhileChanging();
    REQUIRE(MCCampaignMenu::Shown());
    CHECK_EQ(GlobalLog()->CurrentMission, ThreeGroups);
    CHECK_EQ(CampaignNow(), campaignAgain);
    CHECK(DropNow() == drop);
    CHECK(Shown().CanBegin());
}

namespace
{
    /// <summary>The battle's units, every side's: each one's kind and name, sorted.</summary>
    std::vector<std::string> BattleUnitsNow()
    {
        std::vector<std::string> units;

        for (const std::shared_ptr<MCBaseObject>& object : ObjectList()->DefaultList())
        {
            if (const auto mover = std::dynamic_pointer_cast<MCMover>(object); mover != nullptr)
            {
                units.push_back(std::format("{} {}", static_cast<int32_t>(mover->ObjectClass), mover->GetIfaceName()));
            }
        }

        std::ranges::sort(units);
        return units;
    }

    /// <summary>
    /// Campaign mission <paramref name="mission"/> (<paramref name="file"/>, "mis0103") started with the first of READY
    /// AREA's units that fit its drop, up to <paramref name="units"/>, the store's vehicles among them; lost, then RETRY
    /// pressed: in the mission again with no briefing on the way, the same units in the same slots, the battle's the same.
    /// </summary>
    void CheckRetryOf(int32_t mission, std::string_view file, size_t units, std::string_view save)
    {
        NewCampaign();
        RunWhileChanging();
        SaveAtAndLoad(mission, save);
        MCLogistics& logistics = *GlobalLog();
        REQUIRE(logistics.PurVehicleList != nullptr);

        for (const std::shared_ptr<MCPurVehicle>& sold : logistics.PurVehicleList->Vehicles)
        {
            const std::shared_ptr<MCLogVehicle> vehicle =
                logistics.VehicleList->AddVehicle(sold->Data->FileName, false, true, true);
            REQUIRE(vehicle != nullptr);
            vehicle->Assigned = true;
        }

        logistics.ReorderVehicles();
        size_t placed = 0;

        for (const std::shared_ptr<MCLogPart>& part : MCDeploy::ReadyUnits())
        {
            if (placed == units || !MCDeploy::Fits(*part))
            {
                continue;
            }

            REQUIRE(MCDeploy::Lift(*part) == MCDeploy::MCRefusal::None);
            REQUIRE(MCDeploy::Place(*part, placed) == MCDeploy::MCRefusal::None);
            placed++;
        }

        REQUIRE_EQ(placed, units);
        const std::vector<std::string> drop = DropNow();
        const auto untilPlaying = [](const std::function<void()>& watch)
        {
            for (int32_t frame = 0; frame < MostFramesToResults * 10 && !Playing(); frame++)
            {
                MCTestGame::RunFrame(FlowFrame);
                watch();
            }

            REQUIRE(Playing());
        };

        MCCampaignScreen& screen = Shown();
        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(screen.CanBegin());
        ClickOn(ElementOf(screen, "begin"));
        untilPlaying([] {});
        MCCheckLoadedAsListed(file, MCMissionStart::Mission);
        const std::vector<std::string> battle = BattleUnitsNow();

        CHECK(LoseToResults().RetryShown());
        MCTestGame::RunFrame(FlowFrame);
        MCScreenInput::RealKey(SDL_SCANCODE_LEFT);
        MCTestGame::RunFrame(FlowFrame);
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        std::vector<std::string> dropAgain;
        bool briefingSeen = false;
        untilPlaying(
            [&]
            {
                briefingSeen = briefingSeen || (MCCampaignMenu::Shown() && !MCScreenChange::Dark());
                REQUIRE(!briefingSeen);

                if (GlobalLog() != nullptr && MCLoadingMenu::Shown())
                {
                    dropAgain = DropNow();
                }
            });
        CHECK_EQ(Mission()->CurrentScenario, mission);
        CHECK(dropAgain == drop);
        CHECK(BattleUnitsNow() == battle);
    }
}

/// <summary>
/// A mission with units of its own on the player's side (1-3's 'Mech; 4-1's 'Mech and vehicle) is retried as any other.
/// They join the force's lists at the front as the mission starts, and the drop was kept after that: a slot's number then
/// told the mission's unit, which the start file leaves out, so RETRY found no such unit and showed the briefing (the
/// user's, 12 Dec, Darkest Hours' third mission).
/// </summary>
TEST_CASE_ISOLATED("game: RETRY drops the same force again into a mission that has a 'Mech of its own")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    CheckRetryOf(2, "mis0103", 2, "n12dretry13");
}

TEST_CASE_ISOLATED("game: RETRY drops the same force again into a mission that has a 'Mech and a vehicle of its own")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    CheckRetryOf(18, "mis0401", 1, "n12dretry41");
}

/// <summary>
/// The operation's video plays by itself on each operation's first briefing, as 1998's did (the campaign file's
/// AutoPlay; the user's, 26 Nov: "I just finished Op2 and loaded up Op3Mis1, and no briefing video played"). A new
/// campaign's first briefing: none while its change runs, then OPVID1 once BRIEFING shows whole; closed, BRIEFING shown
/// again (another tab, RETURN TO GAME) plays nothing. The user's way: a save made before the third operation (at the
/// second's last mission) loaded, its briefing with no video (AutoPlay is the operation's first mission's), its mission
/// won, NEXT MISSION: the third operation's first briefing, OPVID3 playing by itself.
/// </summary>
TEST_CASE_ISOLATED("game: an operation's first briefing plays its video by itself, from a save made before it too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // The second operation's last mission, the third's first (the campaign's 12th and 13th, from 0).
    constexpr int32_t SecondOperationLast = 11;
    constexpr int32_t ThirdOperationFirst = 12;
    constexpr int32_t ThirdOperation = 3;
    constexpr std::string_view SaveName = "n26bbeforeop3";
    MCCampaignMenu::AutoPlaysVideo = true;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    NewCampaign();

    for (int32_t frame = 0; frame < MostChangeFrames && MCScreenChange::Running(); frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
        CHECK(!MCVideoMenu::Shown());
    }

    RunWhileChanging();
    CheckRemadeBriefing(FirstEyebrow, FirstTitle);
    REQUIRE(MCVideoMenu::Shown());
    CHECK(!GlobalLog()->AutoPlayMovie);
    CHECK_EQ(GlobalLog()->Operation, 1);
    REQUIRE(MCVideoMenu::Window().has_value());
    CHECK(MCVideoMenu::Window()->get().Video().has_value());

    // Closed: BRIEFING again plays nothing, from another tab or the main menu's RETURN TO GAME.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!MCVideoMenu::Shown());
    Shown().ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    Shown().ChooseTab(MCCampaignScreen::MCTab::Briefing);
    RunWhileChanging();
    CHECK(!MCVideoMenu::Shown());
    MCMenuScreens::LeaveCampaign();
    RunWhileChanging();
    MCScreenFlow::Via("return to game", ReturnToGame)();
    RunWhileChanging();
    CheckRemadeBriefing(FirstEyebrow, FirstTitle);
    CHECK(!MCVideoMenu::Shown());

    // A save made before the third operation, at the second's last mission, loaded from LOAD GAME: no video there.
    SaveAtAndLoad(SecondOperationLast, SaveName);
    CHECK(!MCVideoMenu::Shown());

    // Its mission won, NEXT MISSION: the third operation's first briefing, its video by itself.
    BeginFromDeploy();
    EndAndCloseResults(Won);
    REQUIRE(MCCampaignMenu::Shown());
    CHECK_EQ(GlobalLog()->CurrentMission, ThirdOperationFirst);
    CHECK_EQ(GlobalLog()->Operation, ThirdOperation);
    CHECK(Shown().Tab() == MCCampaignScreen::MCTab::Briefing);
    CHECK(MCVideoMenu::Shown());
    CHECK(!GlobalLog()->AutoPlayMovie);
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!MCVideoMenu::Shown());
}

/// <summary>
/// A solo mission's PLAY (SOLO MISSIONS' first, picked as it opens) opens its remade briefing: its name (its
/// briefing's STARCOM line, as two of the expansion's solo missions write it), no force yet (BEGIN MISSION dark), the
/// tons that drop and the RP to buy them; the same four tabs as a campaign's.
/// (Its win's way back to SOLO MISSIONS: the results' test.)
/// </summary>
TEST_CASE_ISOLATED("game: a solo mission's PLAY opens its remade briefing, its force to buy")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    MCTestGuest::ClickOn(MCMainPanel::Main, "solo");
    RunWhileChanging();
    REQUIRE(MCTestGuest::OnSolo());
    const MCSoloScreen& solos = MCTestGuest::SoloScreen();
    REQUIRE(!solos.Rows().empty());
    REQUIRE_EQ(solos.Rows().front().Mission, std::string("Destroy All Aces"));
    REQUIRE_EQ(solos.Picked(), 0);
    MCTestGuest::ClickSolo("main");
    RunWhileChanging();
    REQUIRE(MCCampaignMenu::Shown());
    CHECK(Solo);
    MCCampaignScreen& screen = Shown();
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK_EQ(MCScreenFlow::StackText(), std::string("main > campaign"));
    CHECK_EQ(screen.Eyebrow(), std::string("Solo"));
    CHECK_EQ(screen.Title(), std::string("Destroy All Aces"));
    CHECK_EQ(screen.Objectives().size(), size_t{5});
    CHECK(ResourcePoints > 0);

    // BRIEFING: nothing ready, BEGIN MISSION dark, the drop's tons all free.
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.ReadyCards().empty());
    CHECK(!screen.CanBegin());
    CHECK_EQ(screen.WeightNow(), std::string("0"));
    CHECK_EQ(screen.WeightFree(), std::format("{} tons free", MaxDeployTonnage));
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);

    // E: PURCHASING, the same screen: no force yet, the store's 'Mechs to buy with the mission's RP; Q back.
    MCScreenInput::RealKey(SDL_SCANCODE_E);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCCampaignMenu::Shown());
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Purchasing);
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    MCLogisticsTabs& tabs = screen.Logistics();
    CHECK(tabs.ForceCards().empty());
    CHECK(!tabs.StoreGoods().empty());
    MCScreenInput::RealKey(SDL_SCANCODE_Q);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Briefing);
    CHECK(Solo);
}

namespace
{
    /// <summary>Each match test's port, its own so the tests run beside each other and the others (--jobs).</summary>
    constexpr std::string_view BriefingMatchPort = "28985";
    constexpr std::string_view GuestLoadingPort = "28987";
    constexpr std::string_view HostLoadingPort = "28989";
    constexpr std::string_view LostLoadingPort = "28993";
    constexpr std::string_view LogisticsMatchPort = "28997";
    constexpr std::string_view ReadyOncePort = "28945";
    constexpr std::string_view LauncherLeavePort = "28947";
    constexpr std::string_view LauncherMixedPort = "29443";
    /// <summary>What a launcher's game says it has (MCOwnFeatures).</summary>
    constexpr uint32_t LaunchersFeatures = MCMatchFeature::Supported & ~MCMatchFeature::FromMenus;
    constexpr std::string_view InnerSphereZonesPort = "28937";
    constexpr std::string_view ClanZonesPort = "28939";
    constexpr std::string_view DropShareMatchPort = "29837";
    /// <summary>The port of the match whose other team leaves, and of the one whose guest goes back to its room.</summary>
    constexpr std::string_view EmptyTeamMatchPort = "29421";
    constexpr std::string_view EmptyTeamGuestPort = "29422";
    /// <summary>The ports of the no-team player's match and of the ones a launcher set up.</summary>
    constexpr std::string_view NoTeamMatchPort = "29502";
    constexpr std::string_view LaunchersMatchPort = "29508";
    constexpr std::string_view LaunchersSeatedPort = "29521";
    /// <summary>The ports of the matches with a guest moved twice as they start, and of a guest's own.</summary>
    constexpr std::string_view MovedBeforePort = "28123";
    constexpr std::string_view MovedAfterPort = "28125";
    constexpr std::string_view GuestSharesPort = "28127";
    /// <summary>The ports of a match whose guest has loaded before its host, and of a launcher's guest's host lost.</summary>
    constexpr std::string_view SlowHostPort = "28129";
    constexpr std::string_view LauncherLostLoadingPort = "28131";
    constexpr std::string_view GroundRefusedPort = "28143";
    /// <summary>The port of a launcher's match a player leaves as the others are still asked for its mission.</summary>
    constexpr std::string_view LaunchersLeaverPort = "28139";
    /// <summary>The port of a launcher's match whose start names a player already gone.</summary>
    constexpr std::string_view LaunchersGonePort = "28141";
    /// <summary>The port of a launcher's match on a map whose scripts have a mistake.</summary>
    constexpr std::string_view LaunchersMistakePort = "28145";
    /// <summary>The ports of the matches whose last player not ready leaves: a guest, the host.</summary>
    constexpr std::string_view LastUnreadyPort = "29432";
    constexpr std::string_view UnreadyHostPort = "29433";
    constexpr std::string_view UnlistedVehiclePort = "29497";
    constexpr std::string_view TeammateDeployPort = "29847";
    /// <summary>The room's teams (MCRoomModel::AssignPlayer's): the first plays the Inner Sphere's side, home team 0.</summary>
    constexpr int32_t InnerSphereTeam = 1;
    constexpr int32_t ClanTeam = 2;
    /// <summary>A drop's weight for BEGIN MISSION to go (any above none).</summary>
    constexpr int32_t DroppedTons = 35;
    /// <summary>1998's "has left the game" that ends a launcher's game (MCLogistics::HandleLostPlayer), and its length.</summary>
    constexpr uint32_t LauncherLeftString = 0x365;
    constexpr int32_t LeftStringLength = 0xfe;
    constexpr std::string_view MatchMission = "ARENA";
    /// <summary>What 0.9.4's game says it has (MCMatchFeature's bits then).</summary>
    constexpr uint32_t EarlierHostHas = 131071u;
    /// <summary>A message said over the briefing, in the 1998 dialog's capitals.</summary>
    constexpr std::string_view BriefingMessage = "THE GAME SAYS SOMETHING.";
    /// <summary>A player's light once they've pressed BEGIN MISSION (MCMPPlayerLights' status 2).</summary>
    constexpr int32_t ReadyLight = 2;
    /// <summary>The chat's switch: TEAM, then ALL.</summary>
    constexpr int TeamChoice = 0;
    constexpr int AllChoice = 1;

    /// <summary>
    /// A LAN match hosted as COMMANDER (on <paramref name="myTeam"/>, team 1 unless said) on <paramref name="port"/>
    /// with <paramref name="ann"/> (the tests' player, on the other team) and, if given, <paramref name="mate"/> on
    /// COMMANDER's, its mission's file theirs too, and the room's BEGIN PLANNING pressed: the match's remade briefing.
    /// <paramref name="inRoom"/> runs before the press, <paramref name="onTheWay"/> after it, the briefing yet to show.
    /// </summary>
    MCCampaignScreen& PlanMatch(MCTestGuest::Guest& ann, std::string_view port, int32_t myTeam = InnerSphereTeam,
                                MCOptionalRef<MCTestGuest::Guest> mate = std::nullopt,
                                const std::function<void(MCRoomScreen&)>& inRoom = {},
                                const std::function<void()>& onTheWay = {})
    {
        REQUIRE(MCTestGame::StartLogistics());
        MCTestGuest::OpenLan();
        const std::string address = std::format("127.0.0.1:{}", port);
        MCTestGuest::HostFromLan(address, "COMMANDER", "COMMANDER'S GAME", 4);
        MCTestGuest::Settle();
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        std::vector<MCTestGuest::MCRoomPlace> guests{
            {.Player = ann, .Team = myTeam == InnerSphereTeam ? ClanTeam : InnerSphereTeam}};

        if (mate.has_value())
        {
            guests.push_back({.Player = *mate, .Team = myTeam, .Slot = 1});
        }

        for (const MCTestGuest::MCRoomPlace& place : guests)
        {
            MCTestGuest::Guest& guest = place.Player;
            REQUIRE(guest.Join(*manager.DirectPlay, address));
            REQUIRE(MCTestGuest::SettleUntil(
                [&] { return MCTestGuest::RoomShows(guest.Id()) && guest.SessionScreens() == 1; }));
            REQUIRE(manager.AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, guest.Id()));
        }

        MCTestGuest::PlanFromRoom(myTeam, guests, MatchMission, inRoom, onTheWay);
        RunWhileChanging();
        return Shown();
    }

    /// <summary>
    /// The bar's clock out of the pictures: the game's clock moves a frame at a time, and the network's waits take
    /// however many frames they take (hidden in place, its digits' widths moved RP beside it).
    /// </summary>
    void HideClock(const MCCampaignScreen& screen)
    {
        REQUIRE(screen.Document().has_value());
        Rml::ElementList money;
        screen.Document()->get().QuerySelectorAll(money, ".tabs-row .money");
        REQUIRE(!money.empty());
        money.back()->SetProperty("display", "none");
    }

    /// <summary>Whether REPAIR FORCE shows at the FORCE's foot.</summary>
    bool RepairForceShown(const MCCampaignScreen& screen)
    {
        REQUIRE(screen.Document().has_value());
        const Rml::Element* button = screen.Document()->get().GetElementById("repair-force");
        return button != nullptr && button->IsVisible(true);
    }

    /// <summary>
    /// A LAN match planned on <paramref name="port"/> (<see cref="PlanMatch"/>) and every player's BEGIN MISSION sent
    /// (this game's as the 1998 button sends it, then <paramref name="ann"/>'s): the load behind the loading screen,
    /// until this game's load is done, the battlefield entered behind it and the match waiting for her game. Her player
    /// number.
    /// </summary>
    int32_t LoadToTheWait(MCTestGuest::Guest& ann, std::string_view port)
    {
        PlanMatch(ann, port);
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        const std::shared_ptr<MCFidpPlayer> her = manager.GetPlayer(ann.Id());
        REQUIRE(her != nullptr);
        MultiPlayer()->SendReadyForBattle();
        SendCheckIn(ann, manager.MyPlayerID, MCMPMessageType::ReadyForBattle, her->PlayerNumber);
        REQUIRE(MCTestGuest::SettleUntil([] { return MCLoadingMenu::Shown(); }));
        REQUIRE(MCLoadingMenu::Screen().has_value());
        const MCLoadingScreen& loading = MCLoadingMenu::Screen()->get();
        REQUIRE(MCTestGuest::SettleUntil([&loading] { return loading.What() != MCLoadingMenu::LoadingText; }));
        MCTestGame::RunFrame(FlowFrame);
        return her->PlayerNumber;
    }

    /// <summary>The system's word that this game's session is lost (DPSYS_SESSIONLOST), as the session manager gives it.</summary>
    void LoseSession()
    {
        DPMSG_GENERIC lost{.dwType = DPSYS_SESSIONLOST};
        MCFidpMessage message(0, sizeof(lost));
        message.SetMessageBuffer(LinkupBytes(lost));
        MultiPlayerSystemCallback(message);
    }

    /// <summary>
    /// A match's BRIEFING's drop zone tags, planned by <see cref="PlanMatch"/> on ARENA (its zones away from its map's
    /// edges): the team's three of the mission's six from <paramref name="firstZone"/> (1998's MarkedZone), F1 to F3,
    /// each zone where 1998's briefing marked it (MCCampaignMenu::MapPointOf) in the picture it stretched over its
    /// map area, each tag inside the picture with its tail at the bottom right; at every window the players' reports
    /// name and the frames' (4:3 to 21:9) each tail's tip within a pixel of its zone on the map as drawn (the picture
    /// fitted to its box at its left and top), each tag at the picture's scale; the screen laid out with no problems.
    /// Saved with --shots as <paramref name="what"/> at the frames' windows, 1920x1080 and 3440x1440.
    /// </summary>
    void CheckZoneTags(MCCampaignScreen& screen, int32_t firstZone, std::string_view what)
    {
        constexpr size_t Zones = 3;
        constexpr float Pixel = 1.0f;
        constexpr float Exact = 1e-3f;
        constexpr std::array<MCMenusPictures::MCWindowSize, 2> MoreShots = {{{1920, 1080}, {3440, 1440}}};
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        REQUIRE(logistics != nullptr);
        // 1998's marks, as its briefing worked them out from the match's map (MCLogistics::ZoneMarks).
        const MCLogistics::MCZoneMarks& marks = logistics->ZoneMarks;
        REQUIRE_EQ(marks.Zone, firstZone);
        REQUIRE(marks.Scale > 0.0f);
        // The match map's own briefing picture, its size the one the marks were worked out on.
        const std::optional<MCLogistics::MCPicturePixels> picture =
            MCLogistics::MapPictureAt(GamePath(TerrainPath, logistics->MissionFileName, ".log.tga"));
        REQUIRE(picture.has_value());
        CHECK_EQ(marks.MapWidth, picture->Width);
        CHECK_EQ(marks.MapHeight, picture->Height);
        const MCCampaignMenu::MCZoneMap& map = screen.ZoneMap();
        CHECK_EQ(map.Width, static_cast<float>(picture->Width));
        CHECK_EQ(map.Height, static_cast<float>(picture->Height));
        REQUIRE_EQ(map.Tags.size(), Zones);
        // 1998 stretched the picture over its map area, its first to its last pixel each way.
        const float areaWidth = static_cast<float>(MCCampaignMenu::MapRight - MCCampaignMenu::MapLeft + 1);
        const float areaHeight = static_cast<float>(MCCampaignMenu::MapBottom - MCCampaignMenu::MapTop + 1);

        for (size_t i = 0; i < Zones; ++i)
        {
            const MCTest::Scope scope{std::format("{} F{}", what, i + 1)};
            const MCCampaignMenu::MCZoneTag& tag = map.Tags[i];
            const MCLogistics::DropZonePosition& zone =
                logistics->DropZonePositions[static_cast<size_t>(firstZone) + i];
            const SDL_FPoint marked = MCCampaignMenu::MapPointOf(zone.X, zone.Y, marks.Scale);
            CHECK_EQ(tag.Group, static_cast<int>(i + 1));
            CHECK(std::abs(tag.X - (marked.x - MCCampaignMenu::MapLeft) / areaWidth * map.Width) < Exact);
            CHECK(std::abs(tag.Y - (marked.y - MCCampaignMenu::MapTop) / areaHeight * map.Height) < Exact);
            CHECK(tag.Tail == MCCampaignMenu::MCTail::BottomRight);
            CHECK(tag.Left >= 0.0f && tag.Top >= 0.0f && tag.Left + tag.Width <= map.Width &&
                  tag.Top + tag.Height <= map.Height);
        }

        REQUIRE(MCRmlMenus::Running().has_value());
        MCRmlMenus& menus = MCRmlMenus::Running()->get();
        Rml::Element& mapElement = ElementOf(screen, "bf-map");
        std::vector<MCMenusPictures::MCWindowSize> windows(MCMenusPictures::PlayersWindows.begin(),
                                                           MCMenusPictures::PlayersWindows.end());
        windows.insert(windows.end(), MCMenusPictures::FrameWindows.begin(), MCMenusPictures::FrameWindows.end());

        for (const MCMenusPictures::MCWindowSize& window : windows)
        {
            // The window's frame, the screen's frame at its size (the tags follow the map's box), laid out again.
            menus.SetWindow(window.Width, window.Height);
            menus.Frame();
            menus.Menus().Tend();
            menus.Frame();
            const MCTest::Scope scope{std::format("{} {}x{}", what, window.Width, window.Height)};
            const Rml::Vector2f origin = mapElement.GetAbsoluteOffset(Rml::BoxArea::Content);
            const Rml::Vector2f box = mapElement.GetBox().GetSize(Rml::BoxArea::Content);
            const float scale = std::min(box.x / map.Width, box.y / map.Height);
            const std::vector<Rml::Element*> tags = ZoneTagsShown(screen);
            REQUIRE_EQ(tags.size(), Zones);
            REQUIRE_EQ(screen.ZonesShown().size(), Zones);

            for (size_t i = 0; i < Zones; ++i)
            {
                const MCCampaignMenu::MCZoneTag& tag = map.Tags[i];
                const Rml::Vector2f at = tags[i]->GetAbsoluteOffset(Rml::BoxArea::Border);
                const Rml::Vector2f size = tags[i]->GetBox().GetSize(Rml::BoxArea::Border);
                // The tail's tip where its picture has it, at the size drawn.
                const float tipX = at.x + (tag.X - tag.Left) / tag.Width * size.x;
                const float tipY = at.y + (tag.Y - tag.Top) / tag.Height * size.y;
                CHECK(std::abs(tipX - (origin.x + tag.X * scale)) <= Pixel);
                CHECK(std::abs(tipY - (origin.y + tag.Y * scale)) <= Pixel);
                CHECK(std::abs(size.x - tag.Width * scale) <= Pixel);
                CHECK(std::abs(size.y - tag.Height * scale) <= Pixel);
                CHECK_EQ(screen.ZonesShown()[i].Picture, std::format("image({})", MCCampaignMenu::ZoneTagSource(tag)));
            }
        }

        CheckLaidOut(menus, what);
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        REQUIRE(display != nullptr);
        std::vector<MCMenusPictures::MCWindowSize> shots(MCMenusPictures::FrameWindows.begin(),
                                                         MCMenusPictures::FrameWindows.end());
        shots.insert(shots.end(), MoreShots.begin(), MoreShots.end());

        for (const MCMenusPictures::MCWindowSize& size : shots)
        {
            REQUIRE(MCMenusPictures::SetWindowPixels(*display, size.Width, size.Height));
            Shot(what);
        }
    }

    /// <summary>A line typed in the chat's box <paramref name="box"/> and sent with Enter, as a player does.</summary>
    void TypeLine(const MCCampaignScreen& screen, const std::string& box, std::string_view line)
    {
        ElementOf(screen, box).Focus();
        MCTestGuest::RealType(line);
        MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
        MCTestGame::RunFrame(FlowFrame);
    }
}

/// <summary>
/// A match's remade briefing (briefing_b_mp, deploy_b_mp): the players in the bar's second row by team, this game's
/// first, each a light and the name in the player's colour, and how many are ready of how many; the chat under the
/// orders, each line its sayer's name in their colour, a team's line marked; a line typed and
/// sent with Enter goes to all, as every match's chat starts (Redux HD), the box emptied; TEAM is held, nobody else being
/// on the player's team. The same on every machine at the frames' sizes, and laid out at every window the players' reports name. A
/// player leaving goes from the bar, the chat saying so as the room's does, no dialog over it.
/// </summary>
TEST_CASE_ISOLATED("game: a match's remade briefing shows its players by team with their lights, and its chat")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, BriefingMatchPort);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const std::shared_ptr<MCFidpPlayer> me = manager.GetPlayer(manager.MyPlayerID);
    const std::shared_ptr<MCFidpPlayer> her = manager.GetPlayer(ann.Id());
    REQUIRE(me != nullptr);
    REQUIRE(her != nullptr);
    const std::string myColour = MCChatView::ColourOf(me->PlayerNumber);
    const std::string herColour = MCChatView::ColourOf(her->PlayerNumber);

    // Its title the side briefing's (isbrf0703.txt's "*** ARENA COMBAT ***"), in sentence case.
    CHECK_EQ(screen.Title(), std::string("Arena combat"));

    // The bar: COMMANDER's team, then ANN's, nobody ready; no video (a match has none).
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Briefing);
    CHECK(!screen.HasVideo());
    CHECK_EQ(screen.OurTeam(), (std::vector<MCCampaignScreen::MCBarPlayer>{{.Name = "COMMANDER", .Colour = myColour}}));
    // (ANN, whom the host can remove.)
    const auto annRemoves = static_cast<int>(ann.Id());
    CHECK_EQ(screen.OtherTeam(),
             (std::vector<MCCampaignScreen::MCBarPlayer>{{.Name = "ANN", .Colour = herColour, .Remove = annRemoves}}));
    CHECK_EQ(screen.ReadyCount(), std::string("0"));
    CHECK_EQ(screen.PlayerCount(), std::string("2"));

    // ANN's BEGIN MISSION (her light green): one of two ready.
    GlobalLog()->PlayerLights->SetPlayerStatus(ann.Id(), ReadyLight);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(screen.OtherTeam(), (std::vector<MCCampaignScreen::MCBarPlayer>{
                                     {.Name = "ANN", .Colour = herColour, .Ready = true, .Remove = annRemoves}}));
    CHECK_EQ(screen.ReadyCount(), std::string("1"));

    // ANN's lines as the chat holds them (MCLogChat::ProcessChatString's): to all, then to her team.
    const int32_t herChat = MCLogChat::PlayerColours[static_cast<size_t>(her->PlayerNumber)];
    MultiPlayer()->Chat.AddLine(std::format("%fc{}ANN: %fc6Same map again?", herChat));
    MultiPlayer()->Chat.AddLine(std::format("%fc{}ANN: %fc4Jump jets on mine.", herChat));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(screen.ChatLines().size() >= 2);
    const MCChatView::MCLine& toAll = screen.ChatLines()[screen.ChatLines().size() - 2];
    CHECK_EQ(toAll, (MCChatView::MCLine{.Name = "ANN", .Colour = herColour, .Text = "Same map again?"}));
    CHECK(screen.ChatLines().back().Team);

    // The menus on the test's clock from here: the box's caret blinks on it.
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    double clock = 0.0;
    menus.SetClock([&clock] { return clock; });

    // Typed under the orders and sent with Enter: to all, the box emptied.
    CHECK(!screen.ToTeam());
    TypeLine(screen, "say-brief", "On my way");
    REQUIRE(!screen.ChatLines().empty());
    CHECK_EQ(screen.ChatLines().back(),
             (MCChatView::MCLine{.Name = "COMMANDER", .Colour = myColour, .Text = "On my way"}));
    CHECK_EQ(ElementOf(screen, "say-brief").GetAttribute<Rml::String>("value", "unread"), std::string());

    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    HideClock(screen);
    // The window as the match had it again after the drawings and layouts, so the clicks land where it shows them.
    int width = 0;
    int height = 0;
    REQUIRE(SDL_GetWindowSizeInPixels(&display->Window(), &width, &height));
    DrawnEach(*display, clock, "briefing_mp", {0x3a4263e1, 0x56852582, 0x54e26b67});
    CheckLaidOut(menus, "briefing mp");
    REQUIRE(MCMenusPictures::SetWindowPixels(*display, width, height));
    menus.SetWindow(width, height);
    menus.Frame();
    MCTestGame::RunFrame(FlowFrame);

    // TEAM can't be chosen, by a click or Left onto it, with nobody else on the player's team; so it is on PURCHASING and
    // the MECH BAY too (round 15: one chat a screen).
    Rml::Element& toBrief = ElementOf(screen, "to-brief");
    REQUIRE(toBrief.GetNumChildren() > AllChoice);
    ClickOn(*toBrief.GetChild(TeamChoice));
    toBrief.Focus(true);
    MCScreenInput::RealKey(SDL_SCANCODE_LEFT);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!screen.ToTeam());

    for (const std::string id : {"to-brief", "to-lg"})
    {
        Rml::Element& to = ElementOf(screen, id);
        CHECK_EQ(MCRmlKit::Choice(to), AllChoice);
        CHECK(to.GetChild(TeamChoice)->IsClassSet("held"));
    }

    TypeLine(screen, "say-brief", "Good luck, all.");
    REQUIRE(!screen.ChatLines().empty());
    CHECK_EQ(screen.ChatLines().back(),
             (MCChatView::MCLine{.Name = "COMMANDER", .Colour = myColour, .Text = "Good luck, all."}));
    TypeLine(screen, "say-brief", "Meet me at F1.");
    REQUIRE(!screen.ChatLines().empty());
    CHECK_EQ(screen.ChatLines().back().Text, std::string("Meet me at F1."));

    // LESS: the chat two lines small under the orders (round 15's brief-12-3mp-chatB-min); MORE opens it again.
    ClickOn(ElementOf(screen, "chat-less-brief"));
    MCTestGame::RunFrame(FlowFrame);
    DrawnEach(*display, clock, "briefing_mp_min", {0x2c7ab44c, 0x2563004e, 0xbaba1c1f});
    CheckLaidOut(menus, "briefing mp min");
    ClickOn(ElementOf(screen, "chat-more-brief"));
    MCTestGame::RunFrame(FlowFrame);

    // ANN leaves: gone from the bar, the chat saying so as the room's does (the host's line,
    // MCMultiPlayer::PlayerLeftGame, the game's own: no sender's name); no dialog (the 1998 one's "Returning you to the
    // Main Menu" returned nowhere).
    ann.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&screen] { return screen.OtherTeam().empty(); }));
    MCTestGuest::Settle();
    CHECK_EQ(screen.PlayerCount(), std::string("1"));
    REQUIRE(!screen.ChatLines().empty());
    CHECK_EQ(screen.ChatLines().back(),
             (MCChatView::MCLine{.Game = true, .Colour = "grey", .Text = "ANN has left the game."}));
    CHECK(MCTestGuest::DialogText().empty());

    // BRIEFING's ready line, which each game sends under its own player's name (MCDeploy): the game's line too.
    const std::string entered = MCFormatPrintf(LoadGameString(EnteredString, EnteredLength).c_str(), "COMMANDER");
    MultiPlayer()->Chat.ProcessChatString(MultiPlayer()->SessionManager->MyPlayer()->Id, entered, AllTextColour);
    CHECK_EQ(MCChatView::Read(MultiPlayer()->Chat).back(),
             (MCChatView::MCLine{.Game = true, .Colour = "grey", .Text = entered}));
    CHECK(MCCampaignMenu::Shown());

    // Port-only (the WIP 15 review): a line typed and not sent stays in the boxes, and goes with its match, or its room
    // for another (MCGameJoin::Begin), as the room's own box's does: the next match's start empty.
    ElementOf(screen, "say-brief").Focus();
    MCTestGuest::RealType("Hold the ridge");
    MCTestGame::RunFrame(FlowFrame);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(ElementOf(screen, "say-brief").GetAttribute<Rml::String>("value", ""), std::string("Hold the ridge"));
    MultiPlayer()->Chat.Clear();
    MCTestGame::RunFrame(FlowFrame);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(ElementOf(screen, "say-brief").GetAttribute<Rml::String>("value", "unread"), std::string());
    CHECK(!screen.ToTeam());
}

namespace
{
    /// <summary>What's typed in <paramref name="screen"/>'s chat box <paramref name="say"/>.</summary>
    std::string TypedIn(const MCRmlScreen& screen, const char* say)
    {
        const Rml::Element* box = MCTestGuest::ElementOf(screen, say);
        REQUIRE(box != nullptr);
        return box->GetAttribute<Rml::String>("value", "");
    }
}

/// <summary>
/// Port fix (Redux HD): TEAM chosen on BRIEFING holds on PURCHASING and the MECH BAY too, and its line is CAL's alone. A
/// player on no team (one an older build's room started so) has TEAM held, the switch back on ALL, and is heard by
/// everyone. Red before: TEAM stayed on, and Enter said its line to everyone.
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING's TEAM is for the player's team alone, and held for a player on none")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest cal("CAL", MCMatchRule::Supported);
    ann.Watch(MCMPMessageType::Chat);
    cal.Watch(MCMPMessageType::Chat);
    MCCampaignScreen& screen = PlanMatch(ann, NoTeamMatchPort, InnerSphereTeam, cal);
    CHECK(!screen.ToTeam());
    MCTestGuest::RealClickOn(*ElementOf(screen, "to-brief").GetChild(TeamChoice));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.ToTeam());

    for (const std::string id : {"to-brief", "to-lg"})
    {
        CHECK_EQ(MCRmlKit::Choice(ElementOf(screen, id)), TeamChoice);
    }

    TypeLine(screen, "say-brief", "Lasers on mine.");
    REQUIRE(!screen.ChatLines().empty());
    CHECK(screen.ChatLines().back().Team);
    // The match's teams, without this player.
    std::ranges::replace(MultiPlayer()->Match.Team1Players, MultiPlayer()->SessionManager->MyPlayerID,
                         MPMatchState::NoPlayer);
    // A frame before it's typed: in the one a player leaves their team in, a line with TEAM on is that team's
    // (MCChatView::TeamLeft).
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!screen.ToTeam());
    CHECK(ElementOf(screen, "to-brief").GetChild(TeamChoice)->IsClassSet("held"));
    MCTestGuest::RealClickOn(*ElementOf(screen, "to-brief").GetChild(TeamChoice));
    CHECK(!screen.ToTeam());
    TypeLine(screen, "say-brief", "Which team?");
    REQUIRE(MCTestGuest::SettleUntil([&] { return !ann.ChatHeard().empty() && cal.ChatHeard().size() >= 2; }));
    MCTestGuest::Settle();
    CHECK_EQ(ann.ChatHeard(), std::vector<std::string>{"Which team?"});
    CHECK_EQ(cal.ChatHeard(), (std::vector<std::string>{"Lasers on mine.", "Which team?"}));
    CHECK(TypedIn(screen, "say-brief").empty());
}

namespace
{
    /// <summary>
    /// A match its host's launcher set up (-matchmap, -slot) hosted on <paramref name="port"/>, COMMANDER (this game) and
    /// BOB against ANN: it starts once both are in. The address they join.
    /// </summary>
    std::string HostLaunchersMatch(std::string_view port)
    {
        // After the boot, which takes a match without -host for no launcher's.
        REQUIRE(MCTestGame::StartLogistics());
        GameConfiguration.Active = true;
        GameConfiguration.Mission = MatchMission;
        GameConfiguration.Roster = {{.Name = "COMMANDER", .Team = InnerSphereTeam, .Slot = 0},
                                    {.Name = "BOB", .Team = InnerSphereTeam, .Slot = 1},
                                    {.Name = "ANN", .Team = ClanTeam, .Slot = 0}};
        MCTestGuest::OpenLan();
        std::string address = std::format("127.0.0.1:{}", port);
        MCTestGuest::HostFromLan(address, "COMMANDER", "COMMANDER'S GAME", 4);
        MCTestGuest::Settle();
        MultiPlayer()->HashSharedDataNow();
        return address;
    }

    /// <summary>
    /// <see cref="HostLaunchersMatch"/>'s on <paramref name="port"/>: ANN joins first, <paramref name="whileWaiting"/> is
    /// done in the room, if any (this game's and ANN's ids its), and the match starts as BOB joins, each asked about the
    /// mission's file though in none of the session's groups yet (red before: a player who had just joined was never
    /// asked, and the match waited for the answer in vain). A line said on its BRIEFING with TEAM on,
    /// and one to all: BOB is sent both, ANN the one to all alone.
    /// </summary>
    void TalkOnLaunchersBriefing(std::string_view port,
                                 const std::function<void(uint32_t, uint32_t)>& whileWaiting = {})
    {
        const std::string address = HostLaunchersMatch(port);
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
        MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);

        for (MCTestGuest::Guest& guest : std::array{std::ref(ann), std::ref(bob)})
        {
            guest.Watch(MCMPMessageType::Chat);
            guest.AnswerFiles(MCMissionDataHash(GamePath(SavePath, MatchMission, ".mpk")));
            REQUIRE(guest.Join(*manager.DirectPlay, address));
            REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayer(guest.Id()) != nullptr; }));

            if (&guest == &ann && whileWaiting)
            {
                REQUIRE(MCTestGuest::SettleUntil([&ann] { return MCTestGuest::RoomShows(ann.Id()); }));
                whileWaiting(manager.MyPlayerID, ann.Id());
                MCTestGuest::Settle();
            }
        }

        // The host gives its guests 15 seconds to say they have the map's files, its own look at them first.
        REQUIRE(MCTestGuest::SettleAsPlayed([] { return MCCampaignMenu::Shown(); }));
        RunWhileChanging();
        MCCampaignScreen& screen = Shown();
        CHECK(!screen.ToTeam());
        MCTestGuest::RealClickOn(*ElementOf(screen, "to-brief").GetChild(TeamChoice));
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(screen.ToTeam());
        TypeLine(screen, "say-brief", "Lasers on mine.");
        REQUIRE(!screen.ChatLines().empty());
        CHECK(screen.ChatLines().back().Team);
        MCChatView::Say("Good luck.", false);
        REQUIRE(MCTestGuest::SettleUntil([&] { return bob.ChatHeard().size() >= 2 && !ann.ChatHeard().empty(); }));
        MCTestGuest::Settle();
        CHECK_EQ(bob.ChatHeard(), (std::vector<std::string>{"Lasers on mine.", "Good luck."}));
        CHECK_EQ(ann.ChatHeard(), std::vector<std::string>{"Good luck."});

        // Each team its own players, and the team's points shared between its two.
        const std::set<uint32_t> ours = {manager.MyPlayerID, bob.Id()};
        CHECK(MCTestGuest::TeamsAre(ours, {ann.Id()}));
        CHECK_EQ(ResourcePoints, MultiPlayer()->Match.Team1Points / static_cast<int32_t>(ours.size()));

        // BRIEFING names BOB as this player's team, and ANN as the other's. Red before: it named those with a name on the
        // room, and one who had just joined had none.
        const std::vector<MCCampaignMenu::MCMatchPlayer> named = MCCampaignMenu::MatchPlayers();
        REQUIRE_EQ(named.size(), ours.size() + 1);

        for (const MCCampaignMenu::MCMatchPlayer& player : named)
        {
            CHECK_EQ(player.Ours, ours.contains(player.Id));
        }

        // Who it started with is known, as in a room's match: a side they have all left loses the battle
        // (MCMultiPlayer::EmptySideResult). Red before: nobody was, and the battle went on.
        CHECK(MultiPlayer()->NamesAtStart ==
              (std::map<int32_t, std::string>{{0, "COMMANDER"}, {1, "ANN"}, {2, "BOB"}}));
    }
}

/// <summary>
/// Port fix (Redux HD): a match its host's launcher set up (-matchmap, -slot) starts with nobody on the room's teams, for
/// nobody picked them there: a line said on its BRIEFING with TEAM on, as MODERN's starts, goes to the player's team
/// alone all the same. Red before: it went to everyone, the other team too.
/// </summary>
TEST_CASE_ISOLATED("game: a line to the team on a launcher's match's BRIEFING never reaches the other team")
{
    if (MCTestGame::Available())
    {
        TalkOnLaunchersBriefing(LaunchersMatchPort);
    }
}

/// <summary>
/// Port fix (Redux HD): the teams a launcher named are the match's, whatever the room had while it waited for the last
/// player: ANN put on COMMANDER's side there, and COMMANDER on hers after. Red before: each stayed on the room's team as
/// well as the match's, so ANN was sent what COMMANDER said to the team, and the points were shared among three.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's match's teams are its own, though its players sat on others in the room")
{
    if (MCTestGame::Available())
    {
        TalkOnLaunchersBriefing(LaunchersSeatedPort,
                                [](uint32_t me, uint32_t ann)
                                {
                                    GlobalLog()->Room.JoinTeam(ann, InnerSphereTeam);
                                    GlobalLog()->Room.JoinTeam(me, ClanTeam);
                                });
    }
}

/// <summary>
/// Port fix (Redux HD): ANN has said she has a launcher's match's mission, and leaves while BOB's game still looks at his:
/// the match isn't started without her, and the room is left to its host. Red before: it was started for all three, and
/// every other game refused a start with a player who had gone in it.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's match isn't started without a player who has left since they were asked")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = HostLaunchersMatch(LaunchersLeaverPort);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);

    for (MCTestGuest::Guest& guest : std::array{std::ref(ann), std::ref(bob)})
    {
        REQUIRE(guest.Join(*manager.DirectPlay, address));
        REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayer(guest.Id()) != nullptr; }));
    }

    // (At once: the wait for their answers is by the game's clock, which runs fast here.)
    REQUIRE(MCTestGuest::SettleUntil([] { return MPConfiguredMatchWaiting(); }));
    const std::string file = GamePath(SavePath, MatchMission, ".mpk");
    MPConfiguredMatchFileReport(ann.Id(), MCFileCheck::Same, file);
    ann.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&manager] { return manager.GetPlayers(nullptr).size() == 2; }));
    MPConfiguredMatchFileReport(bob.Id(), MCFileCheck::Same, file);
    MCTestGuest::Settle();
    RunWhileChanging();
    CHECK(!MPConfiguredMatchWaiting());
    CHECK(!MCCampaignMenu::Shown());
    CHECK(MCMenuScreens::Top() == MCMenuScreens::Room());
    CHECK(MCTestGuest::RoomShows(bob.Id()));
}

/// <summary>
/// Port-only (Redux HD): a launcher's match on a map whose script has a mistake isn't started, and the room is left to its
/// host, whose map line says why once it's chosen. Red before: every player's game ended as the match loaded.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's match isn't started on a map whose script has a mistake")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = HostLaunchersMatch(LaunchersMistakePort);
    // The players' units' own, which every match loads.
    MCFileSystem::PutImage(GamePath(WarriorPath, "pbrain", ".abl"),
                           []
                           {
                               constexpr std::string_view Text = "module Wrong : integer;\r\ncode\r\nendmodle.\r\n";
                               return std::optional(std::vector<uint8_t>(Text.begin(), Text.end()));
                           });
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);

    for (MCTestGuest::Guest& guest : std::array{std::ref(ann), std::ref(bob)})
    {
        REQUIRE(guest.Join(*manager.DirectPlay, address));
        REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayer(guest.Id()) != nullptr; }));
    }

    MCTestGuest::Settle();
    RunWhileChanging();
    CHECK(!MPConfiguredMatchWaiting());
    CHECK(!MCCampaignMenu::Shown());
    REQUIRE(MCMenuScreens::Top() == MCMenuScreens::Room());
    MCRoomModel& room = GlobalLog()->Room;
    room.LoadMission(MatchMission);
    CHECK(room.MapHeldLine().starts_with("This map's script pbrain.abl has a mistake on line "));
    MCFileSystem::ClearPutImages();
    room.LoadMission(MatchMission);
    CHECK_EQ(room.MapHeldLine(), "");
}

namespace
{
    /// <summary>The planned match's mission's own drop limit, read from its file.</summary>
    int32_t MatchMissionTons()
    {
        MCFitIniFile file;
        REQUIRE_EQ(file.Open(GamePath(MissionPath, GlobalLog()->MpMissionName, ".fit")), 0);
        REQUIRE_EQ(file.SeekBlock("Campaign"), 0);
        const MCFitResult<int32_t> tons = file.Read<int32_t>("MaxTonnage");
        REQUIRE(tons.has_value());
        return *tons;
    }
}

/// <summary>
/// A match's BRIEFING shows the player's share of the drop's limit, as BRIEFING weighs it: COMMANDER and BOB on one team
/// against ANN, each of the two has half the mission's tons (1998's equal share, MCLogistics::GetCurrentMission), on
/// BRIEFING beside OBJECTIVES and as BRIEFING's free tons.
/// </summary>
TEST_CASE_ISOLATED("game: a match's BRIEFING shows the player's share of the drop's limit, as its drop weighs it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, DropShareMatchPort, InnerSphereTeam, bob);
    REQUIRE_EQ(MultiPlayer()->HomeTeamShares(), 2);

    const int32_t share = MatchMissionTons() / 2;
    REQUIRE(share > 0);

    CHECK_EQ(MaxDeployTonnage, share);
    CHECK_EQ(screen.DropWeight(), MCCampaignMenu::TonsText(share));
    CHECK(ElementOf(screen, "drop-weight").IsVisible(true));
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(screen.WeightFree(), std::format(MCCampaignMenu::FreeFormat, MCCampaignMenu::TonsText(share)));
}

namespace
{
    /// <summary>
    /// COMMANDER's match on <paramref name="port"/>, alone against ANN and CAL, whose game is 0.9.4's: it answers each word
    /// of its host's of his team by leaving the session's one group and joining the other itself. The host puts him on
    /// COMMANDER's team and back in one moment, his game held back: his answers come after, the first before START
    /// (<paramref name="firstBeforeStart"/>) or both after it. The teams, the points and the drop's weight are the room's
    /// all along.
    /// </summary>
    void StartWithLateAnswers(std::string_view port, bool firstBeforeStart)
    {
        MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
        MCTestGuest::Guest cal("CAL", MCMatchRule::Supported);
        const auto answer = [&cal](uint32_t left, uint32_t joined)
        {
            cal.PutInGroup(left, cal.Id(), false);
            cal.PutInGroup(joined, cal.Id(), true);
            MCTestGuest::Settle();
            MCTestGuest::Settle();
        };

        PlanMatch(ann, port, ClanTeam, cal,
                  [&](MCRoomScreen&)
                  {
                      MCRoomModel& room = GlobalLog()->Room;
                      room.AssignPlayer(cal.Id(), InnerSphereTeam, 1, false);
                      MCTestGuest::Settle();
                      room.AssignPlayer(cal.Id(), ClanTeam, 1, false);
                      room.AssignPlayer(cal.Id(), InnerSphereTeam, 1, false);

                      if (firstBeforeStart)
                      {
                          answer(MultiPlayer()->InnerSphereGroupID, MultiPlayer()->ClanGroupID);
                      }
                  });
        const MCMultiPlayer& game = *MultiPlayer();
        const uint32_t me = game.SessionManager->MyPlayerID;
        CHECK_EQ(ResourcePoints, game.Match.Team2Points);
        CHECK_EQ(MaxDeployTonnage, MatchMissionTons());
        const auto check = [&]
        {
            CHECK_EQ(game.HomeTeamShares(), 1);
            CHECK(!game.IsMyTeammate(cal.Id()));
            CHECK(MCTestGuest::TeamsAre({ann.Id(), cal.Id()}, {me}));
        };

        check();

        if (!firstBeforeStart)
        {
            answer(game.InnerSphereGroupID, game.ClanGroupID);
            check();
        }

        answer(game.ClanGroupID, game.InnerSphereGroupID);
        check();
    }
}

/// <summary>
/// Port fix (Redux HD): a guest moved to the other team and back in a hurry counts on the team the room shows, whatever
/// their game's late answers do to the session's groups as the match starts. Red before: CAL counted on COMMANDER's team,
/// who got half its points and half its drop's weight.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a guest moved twice in a hurry counts on the room's team as the match starts, his game's first "
    "answer just in")
{
    if (MCTestGame::Available())
    {
        StartWithLateAnswers(MovedBeforePort, true);
    }
}

/// <summary>Port fix (Redux HD): the same, both of his game's answers coming after START.</summary>
TEST_CASE_ISOLATED("game: a guest moved twice in a hurry counts on the room's team, his game's answers after the start")
{
    if (MCTestGame::Available())
    {
        StartWithLateAnswers(MovedAfterPort, false);
    }
}

namespace
{
    /// <summary>A launcher's host's start (StartMatch), as <paramref name="host"/>'s game sends it to <paramref name="to"/>.</summary>
    void SendLaunchersStart(MCTestGuest::Host& host, uint32_t to, std::initializer_list<MCMPMatchPlayer> players)
    {
        constexpr int32_t Team1Points = 12000;
        constexpr int32_t Team2Points = 9000;

        struct Start
        {
            MCMPStartMatchMessage Header{};
            std::array<char, MCTestGuest::Host::MaxMissionName> Mission{};
        } start;

        start.Header.Header = PlainHeader(MCMPMessageType::StartMatch);
        start.Header.Team1Points = Team1Points;
        start.Header.Team2Points = Team2Points;

        for (const MCMPMatchPlayer& player : players)
        {
            start.Header.Players[start.Header.NumPlayers++] = player;
        }

        std::ranges::copy(MatchMission, start.Mission.begin());
        host.SendTo(to, start);
    }
}

/// <summary>
/// Port fix (Redux HD): a launcher's match whose start names a player gone by the time ANN's game, BOB's guest, hears it:
/// she goes in with those left, the points hers alone. Red before: her game dropped the start, and she stayed in the room
/// while BOB planned. Her game knows who it started with, for a side they all leave (it may be the server by then); red
/// before: it knew nobody.
/// </summary>
TEST_CASE_ISOLATED("game: a guest goes into a launcher's match whose start names a player who has just left")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    MCTestGuest::Host bob;
    bob.MakesGroups();
    REQUIRE(bob.Open(LaunchersGonePort, "BOB", "BOB'S GAME"));
    MCTestGuest::JoinFromLan(LaunchersGonePort, "ANN");
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t ann = game.SessionManager->MyPlayerID;
    MCTestGuest::Guest cal("CAL", MCMatchRule::Supported);
    MCDirectPlay noHostHere;
    REQUIRE(cal.Join(noHostHere, std::format("127.0.0.1:{}", LaunchersGonePort)));
    const uint32_t gone = cal.Id();
    REQUIRE(MCTestGuest::SettleUntil([&] { return game.SessionManager->GetPlayer(gone) != nullptr; }));
    bob.SendNumbers(ann, {bob.Id(), ann, gone});
    REQUIRE(MCTestGuest::SettleUntil([&] { return game.SessionManager->HasPlayerNumber; }));
    bob.SendSetup(ann);
    REQUIRE(MCTestGuest::SettleUntil([&] { return game.ClanGroupID != 0; }));
    game.LearnFeatures(bob.Id(), MCMatchFeature::Supported, "the test");

    cal.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&] { return game.SessionManager->GetPlayer(gone) == nullptr; }));
    SendLaunchersStart(bob, ann, {{ann, InnerSphereTeam, 0}, {gone, InnerSphereTeam, 1}, {bob.Id(), ClanTeam, 0}});
    REQUIRE(MCTestGuest::SettleUntil([] { return MCCampaignMenu::Shown(); }));
    CHECK_EQ(game.HomeTeamShares(), 1);
    CHECK_EQ(ResourcePoints, game.Match.Team1Points);
    CHECK(game.NamesAtStart == (std::map<int32_t, std::string>{{0, "BOB"}, {1, "ANN"}}));
}

/// <summary>
/// Port fix (Redux HD): ANN's own game, BOB's guest, alone against BOB and CAL, whom BOB's session has on her team too (as
/// a late answer of his leaves him there). She counts the points and the drop's weight by the match's teams, as BOB's game
/// does; under a 0.9.4 host's, which counts by the session's groups, by those, so both games share out the same; and
/// under either CAL never hears what she says to her team. The start a room's or a launcher's. Red before: under this
/// build's host she got half; a launcher's start took CAL out of her own game's group alone, so under a 0.9.4 host she had
/// twice what the host counted for her; and CAL was sent her team's line.
/// </summary>
TEST_CASE_ISOLATED("game: a guest shares its team's points and weight as its host does, a player on both teams of the "
                   "session")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string address = std::format("127.0.0.1:{}", GuestSharesPort);
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();

    for (const bool launchers : {false, true})
    {
        for (const uint32_t hostHas : {MCMatchFeature::Supported, EarlierHostHas})
        {
            const MCTest::Scope scope(std::format("{} start, {} host", launchers ? "a launcher's" : "a room's",
                                                  hostHas == EarlierHostHas ? "a 0.9.4" : "this build's"));
            MCTestGuest::Host bob;
            bob.MakesGroups();
            REQUIRE(bob.Open(GuestSharesPort, "BOB", "BOB'S GAME"));
            MCTestGuest::JoinFromLan(GuestSharesPort, "ANN");
            MCMultiPlayer& game = *MultiPlayer();
            MCSessionManager& manager = *game.SessionManager;
            const uint32_t ann = manager.MyPlayerID;
            MCTestGuest::Guest cal("CAL", MCMatchRule::Supported);
            cal.Watch(MCMPMessageType::Chat);
            MCDirectPlay noHostHere;
            REQUIRE(cal.Join(noHostHere, address));
            REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayer(cal.Id()) != nullptr; }));
            bob.SendNumbers(ann, {bob.Id(), ann, cal.Id()});
            REQUIRE(MCTestGuest::SettleUntil([&] { return manager.HasPlayerNumber; }));
            bob.SendSetup(ann);
            REQUIRE(MCTestGuest::SettleUntil([&] { return game.ClanGroupID != 0; }));
            game.LearnFeatures(bob.Id(), hostHas, "the test");

            // BOB's game's word of each player's team, as a host's: the session's group, then the room's slot.
            bob.PutInGroup(game.ClanGroupID, bob.Id(), true);
            bob.PutInGroup(game.ClanGroupID, cal.Id(), true);
            bob.PutInGroup(game.InnerSphereGroupID, ann, true);
            bob.PutInGroup(game.InnerSphereGroupID, cal.Id(), true);
            REQUIRE(
                MCTestGuest::SettleUntil([&] { return MCTestGuest::TeamsAre({ann, cal.Id()}, {bob.Id(), cal.Id()}); }));

            if (launchers)
            {
                SendLaunchersStart(bob, ann,
                                   {{ann, InnerSphereTeam, 0}, {bob.Id(), ClanTeam, 0}, {cal.Id(), ClanTeam, 1}});
            }
            else
            {
                bob.SendJoinTeam(ann, bob.Id(), ClanTeam, 0);
                bob.SendJoinTeam(ann, cal.Id(), ClanTeam, 1);
                bob.SendJoinTeam(ann, ann, InnerSphereTeam, 0);
                bob.SendLoadMission(ann, GamePath(SavePath, MatchMission, ".mpk"));
                MCTestGuest::Settle();
                bob.SendStart(ann, MatchMission);
            }

            REQUIRE(MCTestGuest::SettleUntil([] { return MCCampaignMenu::Shown(); }));
            RunWhileChanging();
            const int32_t shares = hostHas == EarlierHostHas ? 2 : 1;
            CHECK_EQ(game.HomeTeamShares(), shares);
            CHECK(game.Match.Team1Points > 0);
            CHECK_EQ(ResourcePoints, game.Match.Team1Points / shares);
            CHECK_EQ(MaxDeployTonnage, MatchMissionTons() / shares);
            CHECK(!game.IsMyTeammate(cal.Id()));

            CHECK(game.SayInChat("Hold the ridge.", true) == MCMultiPlayer::MCSent::Nobody);
            CHECK(game.SayInChat("Good luck.", false) == MCMultiPlayer::MCSent::Everyone);
            REQUIRE(MCTestGuest::SettleUntil([&cal] { return !cal.ChatHeard().empty(); }));
            MCTestGuest::Settle();
            CHECK_EQ(cal.ChatHeard(), std::vector<std::string>{"Good luck."});

            cal.Leave();
            bob.Close();
            REQUIRE(
                MCTestGuest::SettleUntil([] { return MCTestGuest::OnLan() && !MCTestGuest::DialogText().empty(); }));
            RunWhileChanging();
        }
    }
}

namespace
{
    /// <summary>Half a line, typed in a chat box and never sent.</summary>
    constexpr std::string_view HalfLine = "Hold the";

    /// <summary>
    /// <see cref="HalfLine"/> typed in <paramref name="screen"/>'s chat box <paramref name="say"/>, for the readers
    /// <paramref name="choice"/> picks at <paramref name="to"/>.
    /// </summary>
    void TypeHalf(const MCRmlScreen& screen, const char* say, const char* to, int choice)
    {
        Rml::Element* readers = MCTestGuest::ElementOf(screen, to);
        Rml::Element* box = MCTestGuest::ElementOf(screen, say);
        REQUIRE(readers != nullptr);
        REQUIRE(box != nullptr);
        MCRmlKit::SetChoice(*readers, choice);
        box->Focus();
        MCTestGuest::RealType(HalfLine);
        MCTestGuest::Settle();
        REQUIRE_EQ(TypedIn(screen, say), std::string(HalfLine));
        REQUIRE_EQ(MCRmlKit::Choice(*readers), choice);
    }
}

/// <summary>
/// A match whose other team has left by the time everyone left presses BEGIN MISSION doesn't start: every game goes back
/// to the room in the same session, with the host's picks (its map, its teams' slots), and the chat says why. Port-only
/// (Redux HD): what was said carries on into the room and its next planning; a line half typed in either goes as the match
/// starts, whomever it was for (red before: it stayed in the room's box, its TEAM on).
/// </summary>
TEST_CASE_ISOLATED("game: a match whose other team left in its planning goes back to the room, not into battle")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    bob.Watch(MCMPMessageType::PrepareScenario);
    bob.Watch(MCMPMessageType::Chat);
    constexpr std::string_view RoomLine = "Lasers only.";
    MCCampaignScreen& screen = PlanMatch(ann, EmptyTeamMatchPort, InnerSphereTeam, bob,
                                         [RoomLine](MCRoomScreen& room)
                                         {
                                             room.Say(RoomLine, false);
                                             TypeHalf(room, "say", "to", TeamChoice);
                                         });
    const auto said = [](std::string_view line)
    { return std::ranges::contains(MCChatView::Read(MultiPlayer()->Chat), line, &MCChatView::MCLine::Text); };
    CHECK(said(RoomLine));
    CHECK(TypedIn(screen, "say-brief").empty());
    TypeHalf(screen, "say-brief", "to-brief", AllChoice);
    const uint32_t bobId = bob.Id();
    const uint32_t myId = MultiPlayer()->SessionManager->MyPlayerID;
    ann.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&screen] { return screen.OtherTeam().empty(); }));
    MCTestGuest::Settle();
    CHECK(MCCampaignMenu::Shown());
    CHECK(!MultiPlayer()->BothTeamsHavePlayers());

    const int32_t rooms = bob.SessionScreens();
    MultiPlayer()->SendReadyForBattle();
    SendCheckIn(bob, myId, MCMPMessageType::ReadyForBattle,
                MultiPlayer()->SessionManager->GetPlayer(bobId)->PlayerNumber);
    REQUIRE(MCTestGuest::SettleUntil([] { return MCMenuScreens::Top() == MCMenuScreens::Room(); }));
    REQUIRE(MCTestGuest::SettleUntil([&] { return bob.SessionScreens() == rooms + 1; }));
    MCTestGuest::Settle();

    // The room as it was picked, in the same session, open to a new player; no battle asked of anyone.
    CHECK(bob.Watched(MCMPMessageType::PrepareScenario).empty());
    CHECK(!MultiPlayer()->PrepareScenarioReceived);
    CHECK(!MultiPlayer()->InLogistics);
    CHECK_EQ(MultiPlayer()->SessionManager->GetPlayers(nullptr).size(), size_t{2});
    const MCRoomPicks picks = GlobalLog()->Room.Picks();
    CHECK_EQ(picks.Team1[0], myId);
    CHECK_EQ(picks.Team1[1], bobId);
    CHECK(picks.Mission.contains(MatchMission));
    CHECK(said(MCRoomEnd::NoOpponentsText));
    CHECK(said(RoomLine));
    const MCGuiHandle<MCRoomScreen> room = RoomScreen();
    REQUIRE(room);
    CHECK(TypedIn(*room, "say").empty());
    CHECK_EQ(MCRmlKit::Choice(*MCTestGuest::ElementOf(*room, "to")), AllChoice);

    // A new opponent joins the same session, and the match is planned and started from its room again.
    MCTestGuest::Guest eve("EVE", MCMatchRule::Supported);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    REQUIRE(eve.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", EmptyTeamMatchPort)));
    REQUIRE(MCTestGuest::SettleUntil([&] { return MCTestGuest::RoomShows(eve.Id()); }));
    REQUIRE(manager.AddPlayerToGroup(MultiPlayer()->AllPlayerGroupID, eve.Id()));
    eve.AnswerFiles(MCMissionDataHash(GamePath(SavePath, MatchMission, ".mpk")));
    GlobalLog()->Room.AssignPlayer(eve.Id(), ClanTeam, 0, false);
    REQUIRE(MCTestGuest::SettleUntil([&room] { return room->Seen().CanBegin; }));
    TypeHalf(*room, "say", "to", TeamChoice);
    room->PressBegin();
    REQUIRE(MCTestGuest::SettleUntil([] { return MCCampaignMenu::Shown(); }));
    RunWhileChanging();
    CHECK(MultiPlayer()->BothTeamsHavePlayers());

    // The next planning: the talk still there, its box empty and to all; no half line ever sent.
    CHECK(said(RoomLine));
    CHECK(TypedIn(Shown(), "say-brief").empty());
    CHECK(!Shown().ToTeam());
    CHECK(std::ranges::none_of(
        bob.Watched(MCMPMessageType::Chat),
        [](const std::vector<uint8_t>& message)
        {
            return std::string_view(reinterpret_cast<const char*>(message.data()), message.size()).contains(HalfLine);
        }));
}

/// <summary>
/// The last player not ready leaving a match's planning (the scan's multiplayer 2, co-op 5): the others, ready, their
/// drops locked, go on into the battle. Red before: only a ready message was looked at, and nobody had one left to send.
/// </summary>
TEST_CASE_ISOLATED("game: a match whose last player not ready leaves its planning starts for the others")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    ann.Watch(MCMPMessageType::PrepareScenario);
    MCCampaignScreen& screen = PlanMatch(ann, LastUnreadyPort, InnerSphereTeam, bob);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    MultiPlayer()->SendReadyForBattle();
    SendCheckIn(ann, manager.MyPlayerID, MCMPMessageType::ReadyForBattle, manager.GetPlayer(ann.Id())->PlayerNumber);
    REQUIRE(MCTestGuest::SettleUntil([&screen] { return screen.ReadyCount() == "2"; }));
    MCTestGuest::Settle();
    CHECK(ann.Watched(MCMPMessageType::PrepareScenario).empty());
    bob.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&ann] { return !ann.Watched(MCMPMessageType::PrepareScenario).empty(); }));
    CHECK(MultiPlayer()->PrepareScenarioReceived);
}

namespace
{
    /// <summary>The REMOVE and away tests' matches' ports, their own so they run beside the others (--jobs).</summary>
    constexpr std::string_view RemovePort = "29901";
    constexpr std::string_view RemoveLastPort = "29903";
    constexpr std::string_view RemoveEnemyPort = "29905";
    constexpr std::string_view RemoveLoadPort = "29907";
    constexpr std::string_view RemoveRowPort = "29909";
    constexpr std::string_view RemoveReadyPort = "28621";
    constexpr std::string_view RemovedGuestPort = "28623";
    constexpr std::string_view RemoveNewHostPort = "28625";
    constexpr std::string_view AwayPort = "29911";
    constexpr std::string_view AwayLauncherPort = "29913";
    constexpr std::string_view AwayReadyPort = "29915";
    constexpr std::string_view RemoveAnnAsks = "Remove ANN from the game? They can't come back for 10 minutes.";
    constexpr const char* MouseHint = "remove-mouse";
    constexpr const char* KeysHint = "remove-keys";

    /// <summary>The bar's players as the document shows them: each one's light and name.</summary>
    std::vector<Rml::Element*> BarPlayers(const MCCampaignScreen& screen)
    {
        REQUIRE(screen.Document().has_value());
        Rml::ElementList players;
        screen.Document()->get().QuerySelectorAll(players, ".players .player");
        // (The hidden element that the list's rows are made from is among them.)
        std::erase_if(players, [](Rml::Element* player) { return !player->IsVisible(true); });
        return players;
    }

    /// <summary>The bar's player <paramref name="name"/>.</summary>
    Rml::Element& BarPlayer(const MCCampaignScreen& screen, std::string_view name)
    {
        const std::vector<Rml::Element*> players = BarPlayers(screen);
        const auto found = std::ranges::find_if(players, [name](Rml::Element* player)
                                                { return player->QuerySelector("span")->GetInnerRML() == name; });
        REQUIRE(found != players.end());
        return **found;
    }

    /// <summary>The mouse moved onto <paramref name="element"/> as a player's, a frame gone by.</summary>
    void PointAt(const Rml::Element& element)
    {
        const Rml::Vector2f at = Middle(element);
        MCScreenInput::PixelMove(at.x, at.y, FlowFrame);
        MCTestGame::RunFrame(FlowFrame);
    }

    /// <summary>Where the first of its words stand (below, with the head's rule's test).</summary>
    float BaselineOf(Rml::Element& element);

    /// <summary>Whether the bar says "2 of 3 ready" now.</summary>
    bool CountShown(const MCCampaignScreen& screen)
    {
        return screen.Document()->get().QuerySelector(".players .count")->IsVisible(true);
    }

    /// <summary>--shots: the game's window as it is, <paramref name="name"/>.</summary>
    void WindowShot(const std::string& name)
    {
        if (MCTest::Option("shots").has_value())
        {
            MCScreenInput::SaveWindowShot(name);
        }
    }
}

/// <summary>
/// SPEC-mco-hosting.md's "REMOVE" in a match's planning, MODERN: on each of its screens the host's pointer on another
/// player's name in the bar shows "Remove" after the names, and a right-click asks, as the room's card does; the keys on
/// the name the same with Enter. CANCEL keeps them, REMOVE takes them out. The question goes as its player leaves.
/// Nothing on the host's own name, nor on a guest's game. Drawn at 1280x720 with --shots.
/// </summary>
TEST_CASE_ISOLATED(
    "game: the host's REMOVE on a name in a match's planning asks first, by a right-click or Enter, then "
    "takes the player out")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr MCMenusPictures::MCWindowSize Window{1280, 720};
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, RemovePort, InnerSphereTeam, bob);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t annId = ann.Id();
    const uint32_t bobId = bob.Id();
    REQUIRE(MCMenusPictures::SetWindowPixels(*MCInput::Display(), Window.Width, Window.Height));
    RunWhileChanging();
    // The host ready, as one held up is.
    GlobalLog()->PlayerLights->SetPlayerStatus(manager.MyPlayerID, ReadyLight);
    MCTestGame::RunFrame(FlowFrame);

    for (const auto& [tab, name] : {std::pair{MCCampaignScreen::MCTab::Briefing, "briefing"},
                                    std::pair{MCCampaignScreen::MCTab::Purchasing, "purchasing"},
                                    std::pair{MCCampaignScreen::MCTab::MechBay, "mech bay"}})
    {
        const MCTest::Scope scope(name);
        screen.ChooseTab(tab);
        RunWhileChanging();
        MCTestGame::RunFrame(FlowFrame);
        PointAt(ElementOf(screen, "mainmenu"));
        CHECK(!MCRemadeTest::Visible(screen, MouseHint));

        // The host's own name: nothing to say, nothing asked.
        PointAt(BarPlayer(screen, "COMMANDER"));
        CHECK(!MCRemadeTest::Visible(screen, MouseHint));
        ClickOn(BarPlayer(screen, "COMMANDER"), SDL_BUTTON_RIGHT);
        CHECK_EQ(MCRemadeTest::Asked(), std::string());

        // ANN's: said, the count still there; a left click asks nothing.
        PointAt(BarPlayer(screen, "ANN"));
        CHECK(MCRemadeTest::Visible(screen, MouseHint));
        CHECK(!MCRemadeTest::Visible(screen, KeysHint));
        CHECK(CountShown(screen));
        WindowShot(std::format("planning remove {} 1280x720", name));
        ClickOn(BarPlayer(screen, "ANN"));
        CHECK_EQ(MCRemadeTest::Asked(), std::string());
        ClickOn(BarPlayer(screen, "ANN"), SDL_BUTTON_RIGHT);
        CHECK_EQ(MCRemadeTest::Asked(), std::string(RemoveAnnAsks));
        MCTestGuest::Settle();
        WindowShot(std::format("planning remove {} question 1280x720", name));
        MCRemadeTest::Answer(false);
        MCTestGame::RunFrame(FlowFrame);
        CHECK_EQ(MCRemadeTest::Asked(), std::string());
        CHECK(manager.GetPlayer(annId) != nullptr);
    }

    // A guest's game: ANN's name says nothing, and a right-click asks nothing.
    manager.IsHost = false;
    MCTestGame::RunFrame(FlowFrame);
    PointAt(BarPlayer(screen, "ANN"));
    CHECK(!MCRemadeTest::Visible(screen, MouseHint));
    ClickOn(BarPlayer(screen, "ANN"), SDL_BUTTON_RIGHT);
    CHECK_EQ(MCRemadeTest::Asked(), std::string());
    manager.IsHost = true;
    MCTestGame::RunFrame(FlowFrame);

    // The question about BOB goes as he leaves.
    ClickOn(BarPlayer(screen, "BOB"), SDL_BUTTON_RIGHT);
    CHECK_EQ(MCRemadeTest::Asked(), std::string("Remove BOB from the game? They can't come back for 10 minutes."));
    bob.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayer(bobId) == nullptr; }));
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(MCRemadeTest::Asked(), std::string());

    // Tab from the bar's CLASSIC brings the keys to ANN's name, past the host's own: Enter asks, and REMOVE takes her
    // out.
    ElementOf(screen, "style-button").Focus(true);
    MCScreenInput::RealKey(SDL_SCANCODE_TAB);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(BarPlayer(screen, "ANN").IsPseudoClassSet("focus-visible"));
    CHECK(MCRemadeTest::Visible(screen, KeysHint));
    CHECK(!MCRemadeTest::Visible(screen, MouseHint));
    WindowShot("planning remove keys 1280x720");
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    CHECK_EQ(MCRemadeTest::Asked(), std::string(RemoveAnnAsks));
    MCRemadeTest::Answer(true);
    REQUIRE(MCTestGuest::SettleUntil([&ann] { return ann.Lost(); }));
    MCTestGuest::Settle();
    CHECK((ann.RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Removed)}));
    CHECK(manager.GetPlayer(annId) == nullptr);
    CHECK_EQ(BarPlayers(screen).size(), size_t{1});
    CHECK(MCCampaignMenu::Shown());
}

/// <summary>
/// The last player not ready taken out of a match's planning by REMOVE, their game frozen (it answers nothing): out
/// within the moment a goodbye waits (MCRoomEnd::LeaveWait), and the match starts for the others.
/// </summary>
TEST_CASE_ISOLATED("game: REMOVE on the last player not ready, their game frozen, starts the match for the others")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // Past the goodbye's wait: the frames it is seen on.
    constexpr auto Most = MCRoomEnd::LeaveWait + std::chrono::seconds(1);
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    ann.Watch(MCMPMessageType::PrepareScenario);
    MCCampaignScreen& screen = PlanMatch(ann, RemoveLastPort, InnerSphereTeam, bob);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    MultiPlayer()->SendReadyForBattle();
    SendCheckIn(ann, manager.MyPlayerID, MCMPMessageType::ReadyForBattle, manager.GetPlayer(ann.Id())->PlayerNumber);
    REQUIRE(MCTestGuest::SettleUntil([&screen] { return screen.ReadyCount() == "2"; }));
    CHECK(!MultiPlayer()->PrepareScenarioReceived);
    bob.Hold(true);
    ClickOn(BarPlayer(screen, "BOB"), SDL_BUTTON_RIGHT);
    MCRemadeTest::Answer(true);
    const auto since = std::chrono::steady_clock::now();
    REQUIRE(MCTestGuest::SettleUntil([] { return MultiPlayer()->PrepareScenarioReceived; }));
    CHECK(std::chrono::steady_clock::now() - since < Most);
    REQUIRE(MCTestGuest::SettleUntil([&ann] { return !ann.Watched(MCMPMessageType::PrepareScenario).empty(); }));
}

/// <summary>The only player on the other team taken out by REMOVE: BEGIN MISSION goes back to the room, open again.</summary>
TEST_CASE_ISOLATED(
    "game: REMOVE on the only player of the other team takes the match back to its room, not into battle")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, RemoveEnemyPort);
    ClickOn(BarPlayer(screen, "ANN"), SDL_BUTTON_RIGHT);
    MCRemadeTest::Answer(true);
    REQUIRE(MCTestGuest::SettleUntil([&screen] { return screen.OtherTeam().empty(); }));
    MCTestGuest::Settle();
    CHECK(MCCampaignMenu::Shown());
    MultiPlayer()->SendReadyForBattle();
    REQUIRE(MCTestGuest::SettleUntil([] { return MCMenuScreens::Top() == MCMenuScreens::Room(); }));
    MCTestGuest::Settle();
    CHECK(!MultiPlayer()->PrepareScenarioReceived);
    CHECK(std::ranges::contains(MCChatView::Read(MultiPlayer()->Chat), std::string(MCRoomEnd::NoOpponentsText),
                                &MCChatView::MCLine::Text));
}

/// <summary>
/// REMOVE on a player who was ready, everyone else ready before their game has left (it takes MCRoomEnd::LeaveWait where
/// it doesn't answer, the host's clock held here till then): the battle loads without them, never with a player on the way
/// out, their number gone already or not (a link given up meanwhile takes it).
/// </summary>
TEST_CASE_ISOLATED("game: a ready player the host REMOVEs is out before the battle loads")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(bob, RemoveReadyPort, InnerSphereTeam, ann);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t annId = ann.Id();
    const std::shared_ptr<MCFidpPlayer> removed = manager.GetPlayer(annId);
    const int32_t bobNumber = manager.GetPlayer(bob.Id())->PlayerNumber;
    SendCheckIn(ann, manager.MyPlayerID, MCMPMessageType::ReadyForBattle, removed->PlayerNumber);
    REQUIRE(MCTestGuest::SettleUntil([&screen] { return screen.ReadyCount() == "1"; }));
    ann.Hold(true);
    const auto now = std::make_shared<uint64_t>(SDL_GetTicks());
    manager.DirectPlay->SetClockForTests([now] { return *now; });
    ClickOn(BarPlayer(screen, "ANN"), SDL_BUTTON_RIGHT);
    MCRemadeTest::Answer(true);
    MultiPlayer()->SendReadyForBattle();

    for (const bool numbered : {true, false})
    {
        const MCTest::Scope scope(numbered ? "numbered" : "number gone");
        removed->HasPlayerNumber = numbered;
        MultiPlayer()->PlayerCheckedIn[bobNumber] = 0;
        SendCheckIn(bob, manager.MyPlayerID, MCMPMessageType::ReadyForBattle, bobNumber);
        REQUIRE(MCTestGuest::SettleUntil([bobNumber] { return MultiPlayer()->PlayerCheckedIn[bobNumber] != 0; }));
        MCTestGuest::Settle();
        CHECK(!MultiPlayer()->PrepareScenarioReceived);
        CHECK(!MCLoadingMenu::Shown());
        CHECK(manager.GetPlayer(annId) != nullptr);
    }

    *now += MCRoomEnd::LeaveWait.count();
    REQUIRE(MCTestGuest::SettleUntil([] { return MCLoadingMenu::Shown(); }));
    CHECK(manager.GetPlayer(annId) == nullptr);
    CHECK(manager.GetPlayer(bob.Id()) != nullptr);
}

/// <summary>REMOVE's question still up as everyone is ready: it goes as the load begins, nothing of it over LOADING.</summary>
TEST_CASE_ISOLATED("game: REMOVE's question over a match's planning goes as the load begins, MODERN")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, RemoveLoadPort);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    const uint32_t annId = ann.Id();
    ClickOn(BarPlayer(screen, "ANN"), SDL_BUTTON_RIGHT);
    REQUIRE_EQ(MCRemadeTest::Asked(), std::string(RemoveAnnAsks));
    MultiPlayer()->SendReadyForBattle();
    SendCheckIn(ann, manager.MyPlayerID, MCMPMessageType::ReadyForBattle, manager.GetPlayer(annId)->PlayerNumber);
    REQUIRE(MCTestGuest::SettleUntil([] { return MCLoadingMenu::Shown(); }));
    CHECK_EQ(MCRemadeTest::Asked(), std::string());
    CHECK(MCRemadeTest::OnTop<MCLoadingScreen>() != nullptr);
    CHECK(manager.GetPlayer(annId) != nullptr);
}

/// <summary>
/// "Remove" in the planning's row of six players, by the pointer and by the keys: whole at every window the players'
/// reports name, the names where they were, in the count's place where the row has no room for both; not shown where the
/// names run past that place themselves (it lay over them), a right-click asking there all the same. Nobody pointed at,
/// the row is as it was.
/// </summary>
TEST_CASE_ISOLATED("game: REMOVE's words stand whole in the planning's row of six players, and never over a name")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr size_t PlayersATeam = 3;
    // RmlUi's layout is floats.
    constexpr float Slack = 0.5f;
    // A lit name's ground goes this far past its letters (campaign.rcss), in the menus' units.
    constexpr float LitPast = 6.0f;
    using MCNames = std::array<std::string_view, 2 * PlayersATeam>;
    // Nine letters each, and up to a name's most (16).
    constexpr std::array<MCNames, 2> Rows = {{
        {"COMMANDER", "BANDICOOT", "FIRESTORM", "ANNABELLE", "WOLFHOUND", "ROADBLOCK"},
        {"COMMANDER HUNTER", "BANDICOOT SEVEN", "FIRESTORM ALPHA", "ANNABELLE FOSTER", "WOLFHOUND LEADER",
         "ROADBLOCK BRAVO"},
    }};
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, RemoveRowPort);
    Rml::ElementDocument& document = screen.Document()->get();
    Rml::ElementList teams;
    document.QuerySelectorAll(teams, ".players .team");
    REQUIRE_EQ(teams.size(), size_t{2});

    for (Rml::Element* team : teams)
    {
        for (size_t player = 1; player < PlayersATeam; ++player)
        {
            team->AppendChild(team->QuerySelector(".player")->Clone());
        }
    }

    Rml::Context& context = MCMenusPictures::GameMenus().Menus().Context();
    const auto left = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).x; };
    const auto right = [&left](Rml::Element& element)
    { return left(element) + element.GetBox().GetSize(Rml::BoxArea::Border).x; };
    Rml::Element& row = *document.QuerySelector(".players");
    Rml::Element& count = *document.QuerySelector(".players .count");
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    std::vector<MCMenusPictures::MCWindowSize> windows{{1280, 720}};
    windows.insert(windows.end(), MCMenusPictures::PlayersWindows.begin(), MCMenusPictures::PlayersWindows.end());

    for (const MCNames& names : Rows)
    {
        manager.GetPlayer(manager.MyPlayerID)->Name = names.front();
        manager.GetPlayer(ann.Id())->Name = names[PlayersATeam];
        PointAt(ElementOf(screen, "mainmenu"));
        const std::vector<Rml::Element*> players = BarPlayers(screen);
        REQUIRE_EQ(players.size(), names.size());

        for (size_t player = 0; player < names.size(); ++player)
        {
            players[player]->QuerySelector("span")->SetInnerRML(std::string(names[player]));
        }

        for (const MCMenusPictures::MCWindowSize& window : windows)
        {
            const MCTest::Scope scope(std::format("{} {}x{}", names.back(), window.Width, window.Height));
            // The names laid out before the pointer finds what it's on.
            MCMenusPictures::MenusAt(window);
            context.ProcessMouseMove(0, 0, 0);
            screen.OnFrame();
            MCMenusPictures::MenusAt(window);
            CHECK(!MCRemadeTest::Visible(screen, MouseHint));
            CHECK(!MCRemadeTest::Visible(screen, KeysHint));
            CHECK(count.IsVisible(true));
            const float unit = MCRmlMenus::MenusUnit(window.Width, window.Height);
            const std::string before = MCRmlChecks::BoxProblems(context) + MCRmlChecks::Illegible(context, unit);
            std::vector<float> places;
            std::ranges::transform(players, std::back_inserter(places),
                                   [&](Rml::Element* player) { return left(*player->QuerySelector("span")); });
            Rml::Element& pointed = *players[PlayersATeam];

            for (const char* by : {MouseHint, KeysHint})
            {
                const MCTest::Scope way(by);
                Rml::Element& hint = ElementOf(screen, by);

                if (by == MouseHint)
                {
                    const Rml::Vector2f at = Middle(pointed);
                    context.ProcessMouseMove(static_cast<int>(at.x), static_cast<int>(at.y), 0);
                }
                else
                {
                    pointed.Focus(true);
                }

                screen.OnFrame();
                MCMenusPictures::MenusDrawnAt(
                    window, std::format("planning {} six {} {}x{}", by, names.back(), window.Width, window.Height));
                const float namesEnd = right(*players.back()->QuerySelector("span")) + LitPast * unit;
                const float width = hint.GetBox().GetSize(Rml::BoxArea::Border).x;
                CHECK_EQ(MCRmlChecks::BoxProblems(context) + MCRmlChecks::Illegible(context, unit),
                         count.IsVisible(true) ? before : std::string());

                for (size_t player = 0; player < names.size(); ++player)
                {
                    CHECK(std::abs(left(*players[player]->QuerySelector("span")) - places[player]) <= Slack);
                    // On one line, the host's own and those lit under the pointer.
                    CHECK(std::abs(BaselineOf(*players[player]) - BaselineOf(*players.front())) <= Slack);
                }

                if (!hint.IsVisible(true))
                {
                    CHECK(namesEnd + width > right(row) - Slack);
                    CHECK(count.IsVisible(true));
                    context.ProcessMouseButtonDown(1, 0);
                    context.ProcessMouseButtonUp(1, 0);
                    CHECK(MCRemadeTest::Asked().starts_with(std::format("Remove {} from", names[PlayersATeam])));
                    MCRemadeTest::Answer(false);
                    continue;
                }

                CHECK(hint.GetScrollWidth() <= hint.GetClientWidth() + Slack);
                CHECK(left(hint) >= namesEnd - Slack);
                CHECK(right(hint) <= right(row) + Slack);
                CHECK((!count.IsVisible(true) || right(hint) <= left(count) + Slack));
            }

            // The keys elsewhere: the ring off the names.
            ElementOf(screen, "mainmenu").Focus();
        }
    }
}

/// <summary>
/// A player away from an internet match's planning, the others waiting for their BEGIN MISSION: asked STILL THERE? after
/// 10 minutes without input, and a minute without an answer has them leave it as its EXIT does, told why over INTERNET.
/// Never on the LAN, nor in co-op.
/// </summary>
TEST_CASE_ISOLATED("game: a player away from an internet match's planning is asked STILL THERE?, and leaves without an "
                   "answer")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    auto now = std::chrono::steady_clock::now();
    MCIdleCheck::SetClock([&now] { return now; });
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    PlanMatch(ann, AwayPort);
    MCMultiPlayer& game = *MultiPlayer();
    const auto awayAsks = [&now]
    {
        MCIdleCheck::Input();
        now += MCIdleCheck::AwayTime;
        MCTestGuest::Settle();
        return MCIdleCheck::Asking();
    };

    CHECK(!awayAsks());
    REQUIRE(game.SessionManager->BeginInternet(true, {}, false));
    REQUIRE(MCTestGuest::SettleUntil([&service] { return service.Room().has_value(); }));

    // Co-op's planning, by what every game in it agreed.
    const auto features = game.Played.Features;
    game.Played.Features |= MCMatchFeature::Coop;
    CHECK(!awayAsks());
    game.Played.Features = features;

    // Asked; any input keeps the player in.
    CHECK(awayAsks());
    CHECK_EQ(MCTestGuest::DialogText(), std::string("Are you still there?"));
    MCIdleCheck::Input();
    MCTestGuest::Settle();
    CHECK(!MCIdleCheck::Asking());
    CHECK_EQ(MCTestGuest::DialogText(), std::string());
    CHECK(MCCampaignMenu::Shown());

    // Asked again, and no answer: at INTERNET, told why, ANN's game going on without this one.
    REQUIRE(awayAsks());
    now += MCIdleCheck::AnswerTime;
    REQUIRE(MCTestGuest::SettleUntil([] { return MCTestGuest::OnInternet() && !MCTestGuest::DialogText().empty(); }));
    CHECK_EQ(MCTestGuest::DialogText(), std::string("You were away too long and were taken out of the game."));
    CHECK(!MCTestGuest::InSession());
    CHECK(!MCIdleCheck::Asking());
    CHECK(MCTestGuest::SettleUntil([&ann] { return ann.Hosts(); }));
    MCIdleCheck::SetClock({});
}

/// <summary>A launcher's player away from an internet match's planning, no answer given: their game ends, as at EXIT.</summary>
TEST_CASE_ISOLATED("game: a launcher's player away from an internet match's planning has their game end")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    auto now = std::chrono::steady_clock::now();
    MCIdleCheck::SetClock([&now] { return now; });
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    PlanMatch(ann, AwayLauncherPort);
    REQUIRE(MultiPlayer()->SessionManager->BeginInternet(true, {}, false));
    REQUIRE(MCTestGuest::SettleUntil([&service] { return service.Room().has_value(); }));
    // As a launcher's command line sets it (here once the match is planned, the way in being LAN's).
    LaunchedFromLobby = true;
    now += MCIdleCheck::AwayTime;
    REQUIRE(MCTestGuest::SettleUntil([] { return MCIdleCheck::Asking(); }));
    now += MCIdleCheck::AnswerTime;
    bool ended = false;

    try
    {
        MCTestGuest::Settle();
    }
    catch (const MCGameQuit& quit)
    {
        ended = quit.ExitCode == 0;
    }

    CHECK(ended);
    MCIdleCheck::SetClock({});
}

/// <summary>A player who has pressed BEGIN MISSION in an internet match's planning holds nobody up: never asked.</summary>
TEST_CASE_ISOLATED("game: a player ready in an internet match's planning is never asked STILL THERE?")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCServiceScript::ListScript list;
    MCFakeGames::MCFakeGamesService service;
    const MCInternetSpots::MCServicesScope scope(list, service);
    MCInternetSpots::LinksOnLoopback();
    auto now = std::chrono::steady_clock::now();
    MCIdleCheck::SetClock([&now] { return now; });
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, AwayReadyPort);
    REQUIRE(MultiPlayer()->SessionManager->BeginInternet(true, {}, false));
    REQUIRE(MCTestGuest::SettleUntil([&service] { return service.Room().has_value(); }));
    CurDeployTonnage = DroppedTons;
    REQUIRE(MCDeploy::CanBegin());
    screen.PressBegin();
    REQUIRE(MCDeploy::Locked());
    now += MCIdleCheck::AwayTime;
    MCTestGuest::Settle();
    CHECK(!MCIdleCheck::Asking());
    MCIdleCheck::SetClock({});
}

namespace
{
    /// <summary>
    /// Player <paramref name="ann"/> (this game, <paramref name="bob"/>'s guest) into the planning of his match, each of
    /// <paramref name="enemies"/> on the other team.
    /// </summary>
    void PlanAsGuest(MCTestGuest::Host& bob, uint32_t ann, std::initializer_list<uint32_t> enemies = {})
    {
        bob.SendJoinTeam(ann, ann, InnerSphereTeam, 0);
        int32_t slot = 0;

        for (const uint32_t enemy : enemies)
        {
            bob.SendJoinTeam(ann, enemy, ClanTeam, slot++);
        }

        bob.SendLoadMission(ann, GamePath(SavePath, MatchMission, ".mpk"));
        MCTestGuest::Settle();
        bob.SendStart(ann, MatchMission);
        REQUIRE(MCTestGuest::SettleUntil([] { return MCCampaignMenu::Shown(); }));
        RunWhileChanging();
        MultiPlayer()->InLogistics = true;
    }
}

/// <summary>A guest in the planning is offered nobody's REMOVE, and removed by the host, reads who did it.</summary>
TEST_CASE_ISOLATED("game: a guest the host REMOVEs in the planning goes back to the LAN games, told by whom")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    MCTestGuest::Host bob;
    REQUIRE(bob.Open(RemovedGuestPort, "BOB", "BOB'S GAME"));
    MCTestGuest::JoinFromLan(RemovedGuestPort, "ANN");
    const uint32_t ann = MultiPlayer()->SessionManager->MyPlayerID;
    PlanAsGuest(bob, ann, {bob.Id()});
    MCCampaignScreen& screen = Shown();
    PointAt(BarPlayer(screen, "BOB"));
    CHECK(!MCRemadeTest::Visible(screen, MouseHint));
    ClickOn(BarPlayer(screen, "BOB"), SDL_BUTTON_RIGHT);
    CHECK_EQ(MCRemadeTest::Asked(), std::string());
    bob.SendRoomEnds(ann, std::to_underlying(MCRoomEnd::MCHow::Removed));
    REQUIRE(MCTestGuest::SettleUntil([] { return !MCTestGuest::InSession(); }));
    MCTestGuest::Settle();
    CHECK(MCTestGuest::OnLan());
    CHECK_EQ(MCTestGuest::DialogText(), std::string("BOB removed you from the game."));
    bob.Close();
}

/// <summary>
/// The planning's host gone, the session this game's: its REMOVE is on the names from then on, on a player whose own game
/// isn't back from the host's going too, who is out once it is.
/// </summary>
TEST_CASE_ISOLATED("game: a guest who becomes the planning's host can REMOVE, a player still on the way back too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    auto bob = std::make_unique<MCTestGuest::Host>();
    REQUIRE(bob->Open(RemoveNewHostPort, "BOB", "BOB'S GAME", DPSESSION_KEEPALIVE | DPSESSION_MIGRATEHOST));
    MCTestGuest::JoinFromLan(RemoveNewHostPort, "ANN");
    MCMultiPlayer& game = *MultiPlayer();
    MCSessionManager& manager = *game.SessionManager;
    MCTestGuest::Guest cat("CAT", MCMatchRule::Supported);
    REQUIRE(cat.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", RemoveNewHostPort)));
    const uint32_t catId = cat.Id();
    REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayer(catId) != nullptr; }));
    int32_t number = 0;

    for (const uint32_t id : {bob->Id(), manager.MyPlayerID, catId})
    {
        const std::shared_ptr<MCFidpPlayer> player = manager.GetPlayer(id);
        REQUIRE(player != nullptr);
        player->HasPlayerNumber = true;
        player->PlayerNumber = number++;
    }

    manager.ServerID = bob->Id();
    game.ServerID = bob->Id();
    game.HostID = bob->Id();
    PlanAsGuest(*bob, manager.MyPlayerID, {bob->Id(), catId});
    MCCampaignScreen& screen = Shown();
    PointAt(BarPlayer(screen, "CAT"));
    CHECK(!MCRemadeTest::Visible(screen, MouseHint));
    cat.Hold(true);
    bob.reset();
    REQUIRE(MCTestGuest::SettleUntil([&] { return game.IsHost && manager.DirectPlay->ComingBack(catId); }));
    MCTestGame::RunFrame(FlowFrame);
    PointAt(BarPlayer(screen, "CAT"));
    CHECK(MCRemadeTest::Visible(screen, MouseHint));
    ClickOn(BarPlayer(screen, "CAT"), SDL_BUTTON_RIGHT);
    CHECK_EQ(MCRemadeTest::Asked(), std::string("Remove CAT from the game? They can't come back for 10 minutes."));
    MCRemadeTest::Answer(true);
    MCTestGuest::Settle();
    CHECK(manager.GetPlayer(catId) != nullptr);
    cat.Hold(false);
    REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayer(catId) == nullptr && cat.Lost(); }));
    CHECK((cat.RoomEnds() == std::vector<int32_t>{std::to_underlying(MCRoomEnd::MCHow::Removed)}));
    MCTestGuest::Settle();
    CHECK(MCCampaignMenu::Shown());
    CHECK_EQ(BarPlayers(screen).size(), size_t{1});
}

/// <summary>
/// The last player not ready leaving, and it is the planning's host, the session this game's: it knew who was ready all
/// along (a ready message reaches every game), so the match starts. BOB is made the match's host to this game, its
/// session's all the same, so his leaving makes it the host as a session rolled over does. Red before: only the host
/// counted who was ready, and the new one started at nobody.
/// </summary>
TEST_CASE_ISOLATED("game: a match whose host leaves its planning, not ready, starts for the others from the new host")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    ann.Watch(MCMPMessageType::PrepareScenario);
    MCCampaignScreen& screen = PlanMatch(ann, UnreadyHostPort, InnerSphereTeam, bob);
    MCMultiPlayer& game = *MultiPlayer();
    MCSessionManager& manager = *game.SessionManager;
    game.HostID = bob.Id();
    game.ServerID = bob.Id();
    game.IsHost = false;
    game.IsServer = false;
    game.SendReadyForBattle();
    SendCheckIn(ann, manager.MyPlayerID, MCMPMessageType::ReadyForBattle, manager.GetPlayer(ann.Id())->PlayerNumber);
    REQUIRE(MCTestGuest::SettleUntil([&screen] { return screen.ReadyCount() == "2"; }));
    bob.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&ann] { return !ann.Watched(MCMPMessageType::PrepareScenario).empty(); }));
    CHECK(game.IsHost);
    CHECK(game.PrepareScenarioReceived);
}

/// <summary>
/// The guest's side of it: its host's word to show the room (SwitchScreen, as the host's game sends it going back) takes
/// it there from the planning, the match's state gone; an earlier build's host's start with nobody on the other team
/// makes it leave the match, saying why, rather than load a battle against no one. BOB's session has no team groups, as
/// an earlier build's guest on no team had none of its own: the drop's limit and the team's points are then this
/// player's alone. Red before: they were shared among the size of a list that isn't there (the memory checker stops the
/// game at it).
/// </summary>
TEST_CASE_ISOLATED(
    "game: a guest's planning goes back to its room with its host's, and never loads a match against no one")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    MCTestGuest::Host bob;
    REQUIRE(bob.Open(EmptyTeamGuestPort, "BOB", "BOB'S GAME"));
    MCTestGuest::JoinFromLan(EmptyTeamGuestPort, "ANN");
    const uint32_t ann = MultiPlayer()->SessionManager->MyPlayerID;
    PlanAsGuest(bob, ann);
    CHECK_EQ(MultiPlayer()->HomeTeamShares(), 1);
    CHECK_EQ(MaxDeployTonnage, MatchMissionTons());
    CHECK(ResourcePoints > 0);
    CHECK_EQ(ResourcePoints, MultiPlayer()->Match.Team1Points);
    bob.SendRoomAgain(ann);
    REQUIRE(MCTestGuest::SettleUntil([] { return MCMenuScreens::Top() == MCMenuScreens::Room(); }));
    MCTestGuest::Settle();
    CHECK(!MultiPlayer()->InLogistics);
    CHECK(MCTestGuest::InSession());

    PlanAsGuest(bob, ann);
    REQUIRE(!MultiPlayer()->BothTeamsHavePlayers());
    bob.SendPrepareScenario(ann);
    REQUIRE(MCTestGuest::SettleUntil([] { return !MCTestGuest::InSession(); }));
    MCTestGuest::Settle();
    CHECK(Scenario() == nullptr);
    CHECK(MCTestGuest::OnLan());
    CHECK_EQ(MCTestGuest::DialogText(), std::string(MCRoomEnd::NoOpponentsText));
    bob.Close();
}

namespace
{
    /// <summary>The ports of the matches that lose a player at START, their own so they run beside the others.</summary>
    constexpr std::string_view LostAtStartPort = "29201";
    constexpr std::string_view LostAtStartClassicPort = "29203";
    constexpr std::string_view TeamLostAtStartPort = "29205";
    constexpr std::string_view LostAtStartGuestPort = "29207";
    constexpr std::string_view LostAtStartGuestClassicPort = "29209";
    constexpr std::string_view HostLostAtStartPort = "29215";

    /// <summary>
    /// A match hosted on <paramref name="port"/> in INTERFACE STYLE <paramref name="style"/> with BOB on this game's team
    /// and ANN on the other, and BOB's game gone at START.
    /// </summary>
    void HostLosesPlayerAtStart(MCInterfaceStyle style, std::string_view port)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        MCTestGame::BootOptions.MenusStyle = style;
        MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
        MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
        ann.Watch(MCMPMessageType::Chat);
        ann.Watch(MCMPMessageType::PrepareScenario);
        MCCampaignScreen& screen =
            PlanMatch(ann, port, InnerSphereTeam, bob, {}, [&bob] { MCTestGuest::GoneBeforeBriefing(bob); });
        REQUIRE_EQ(screen.Classic().has_value(), style == MCInterfaceStyle::Classic);
        MCTestGuest::PlanningGoesOn();

        // Said once in the chat, here and to ANN.
        constexpr std::string_view Left = "BOB has left the game.";
        CHECK_EQ(std::ranges::count(MCChatView::Read(MultiPlayer()->Chat), Left, &MCChatView::MCLine::Text), 1);
        CHECK_EQ(std::ranges::count(ann.ChatHeard(), Left), 1);

        // BOB off his team, and off MODERN's bar; both players left ready, the battle starts, BOB waited for no more.
        MCSessionManager& manager = *MultiPlayer()->SessionManager;
        CHECK_EQ(MultiPlayer()->HomeTeamShares(), 1);
        CHECK(style == MCInterfaceStyle::Classic || screen.PlayerCount() == "2");
        MultiPlayer()->SendReadyForBattle();
        SendCheckIn(ann, manager.MyPlayerID, MCMPMessageType::ReadyForBattle,
                    manager.GetPlayer(ann.Id())->PlayerNumber);
        REQUIRE(MCTestGuest::SettleUntil([&ann] { return !ann.Watched(MCMPMessageType::PrepareScenario).empty(); }));
        CHECK(MultiPlayer()->PrepareScenarioReceived);
    }

    /// <summary>
    /// <paramref name="bob"/>'s match, just opened on <paramref name="port"/>, joined by this game as ANN and by
    /// <paramref name="cat"/>, on his team, and started by his game: this one is on its way to the briefing.
    /// </summary>
    void StartWithCat(MCTestGuest::Host& bob, MCTestGuest::Guest& cat, std::string_view port)
    {
        MCTestGuest::JoinFromLan(port, "ANN");
        const MCMultiPlayer& game = *MultiPlayer();
        MCSessionManager& manager = *game.SessionManager;
        const uint32_t ann = manager.MyPlayerID;
        REQUIRE(cat.Join(*manager.DirectPlay, std::format("127.0.0.1:{}", port)));
        REQUIRE(MCTestGuest::SettleUntil([&] { return manager.GetPlayer(cat.Id()) != nullptr; }));
        bob.SendNumbers(ann, {bob.Id(), ann, cat.Id()});
        REQUIRE(MCTestGuest::SettleUntil([&] { return manager.HasPlayerNumber; }));
        bob.SendSetup(ann);
        REQUIRE(MCTestGuest::SettleUntil([&] { return game.ClanGroupID != 0; }));
        bob.SendJoinTeam(ann, bob.Id(), ClanTeam, 0);
        bob.SendJoinTeam(ann, ann, InnerSphereTeam, 0);
        bob.SendJoinTeam(ann, cat.Id(), ClanTeam, 1);
        REQUIRE(MCTestGuest::SettleUntil([&] { return game.TeamShares(ClanTeam) == 2; }));
        bob.SendLoadMission(ann, GamePath(SavePath, MatchMission, ".mpk"));
        MCTestGuest::Settle();
        bob.SendStart(ann, MatchMission);
        REQUIRE(MCTestGuest::SettleUntil([&] { return game.InLogistics; }));
    }

    /// <summary>
    /// BOB's match on <paramref name="port"/> in INTERFACE STYLE <paramref name="style"/>, this game ANN's, his guest,
    /// and CAT's game gone at START.
    /// </summary>
    void GuestLosesPlayerAtStart(MCInterfaceStyle style, std::string_view port)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        MCTestGame::BootOptions.MenusStyle = style;
        REQUIRE(MCTestGame::StartLogistics());
        MCTestGuest::OpenLan();
        MCTestGuest::Host bob;
        bob.MakesGroups();
        REQUIRE(bob.Open(port, "BOB", "BOB'S GAME"));
        MCTestGuest::Guest cat("CAT", MCMatchRule::Supported);
        StartWithCat(bob, cat, port);
        MCTestGuest::GoneBeforeBriefing(cat);
        REQUIRE(MCTestGuest::SettleUntil([] { return MCCampaignMenu::Shown(); }));
        RunWhileChanging();
        REQUIRE_EQ(Shown().Classic().has_value(), style == MCInterfaceStyle::Classic);
        MCTestGuest::PlanningGoesOn();
        CHECK_EQ(MultiPlayer()->SessionManager->GetPlayers(nullptr).size(), size_t{2});
        bob.Close();
    }
}

/// <summary>
/// Port fix (Redux HD): a player whose game goes as START is pressed, before the briefing shows: the match goes on for the
/// others, the chat saying who left. Red before: "Returning you to the Main Menu" stood over their briefing, and took them
/// out of the match at its OK or after five seconds.
/// </summary>
TEST_CASE_ISOLATED("game: a match goes on when a player's game goes as its host presses START")
{
    HostLosesPlayerAtStart(MCInterfaceStyle::Modern, LostAtStartPort);
}

/// <summary>The same through CLASSIC's pages.</summary>
TEST_CASE_ISOLATED("game: a match goes on when a player's game goes as its host presses START, in CLASSIC")
{
    HostLosesPlayerAtStart(MCInterfaceStyle::Classic, LostAtStartClassicPort);
}

/// <summary>The guests' side of it: the match goes on there too. Red before, as the host's.</summary>
TEST_CASE_ISOLATED("game: a guest's match goes on when another player's game goes at START")
{
    GuestLosesPlayerAtStart(MCInterfaceStyle::Modern, LostAtStartGuestPort);
}

/// <summary>The same through CLASSIC's pages.</summary>
TEST_CASE_ISOLATED("game: a guest's match goes on when another player's game goes at START, in CLASSIC")
{
    GuestLosesPlayerAtStart(MCInterfaceStyle::Classic, LostAtStartGuestClassicPort);
}

/// <summary>
/// The host's own game gone at START: the match is this game's to host, and goes on against CAT into the battle. Red
/// before: as with another player's, everyone left was taken out of it.
/// </summary>
TEST_CASE_ISOLATED("game: a match goes on under its next host when its host's game goes at START")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();
    MCTestGuest::Host bob;
    bob.MakesGroups();
    REQUIRE(bob.Open(HostLostAtStartPort, "BOB", "BOB'S GAME", DPSESSION_KEEPALIVE | DPSESSION_MIGRATEHOST));
    MCTestGuest::Guest cat("CAT", MCMatchRule::Supported);
    StartWithCat(bob, cat, HostLostAtStartPort);
    MCMultiPlayer& game = *MultiPlayer();
    MCTestGuest::GoneBeforeBriefing(bob);
    REQUIRE(MCTestGuest::SettleUntil([] { return MCCampaignMenu::Shown(); }));
    RunWhileChanging();
    MCTestGuest::PlanningGoesOn();
    CHECK(game.IsHost);
    CHECK_EQ(std::ranges::count(MCChatView::Read(game.Chat), std::string_view("BOB has left the game."),
                                &MCChatView::MCLine::Text),
             1);
    CHECK(game.BothTeamsHavePlayers());
    game.SendReadyForBattle();
    SendCheckIn(cat, game.SessionManager->MyPlayerID, MCMPMessageType::ReadyForBattle,
                game.SessionManager->GetPlayer(cat.Id())->PlayerNumber);
    CHECK(MCTestGuest::SettleUntil([&game] { return game.PrepareScenarioReceived; }));
}

/// <summary>
/// The other team's only player gone at START: as once the briefing is up, the chat says it, and BEGIN MISSION takes
/// everyone left back to the room. Red before: they were taken out of the match.
/// </summary>
TEST_CASE_ISOLATED("game: a match whose other team is gone at START goes back to the room from its briefing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    PlanMatch(ann, TeamLostAtStartPort, InnerSphereTeam, bob, {}, [&ann] { MCTestGuest::GoneBeforeBriefing(ann); });
    MCTestGuest::PlanningGoesOn();
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    MultiPlayer()->SendReadyForBattle();
    SendCheckIn(bob, manager.MyPlayerID, MCMPMessageType::ReadyForBattle, manager.GetPlayer(bob.Id())->PlayerNumber);
    REQUIRE(MCTestGuest::SettleUntil([] { return MCMenuScreens::Top() == MCMenuScreens::Room(); }));
    CHECK(!MultiPlayer()->InLogistics);
    CHECK_EQ(std::ranges::count(MCChatView::Read(MultiPlayer()->Chat), MCRoomEnd::NoOpponentsText,
                                &MCChatView::MCLine::Text),
             1);
}

/// <summary>
/// Port-only (Redux HD): a match's host starts the battle and leaves, both read in one pass of its guest's (its window held
/// meanwhile, say), or the second as the guest's planning goes: the guest loads the battle, then goes back to the LAN
/// games, saying so, as when its host leaves later in the load. Red before: the guest's game crashed on the planning's way
/// out.
/// </summary>
TEST_CASE_ISOLATED("game: a match whose host leaves right after its start goes back to the LAN games once loaded")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29795";
    constexpr uint32_t BothOnTheirWayMs = 200;
    REQUIRE(MCTestGame::StartLogistics());
    MCTestGuest::OpenLan();

    for (const int32_t framesBetween : {0, 5})
    {
        MCTestGuest::Host bob;
        bob.MakesGroups();
        REQUIRE(bob.Open(Port, "BOB", "BOB'S GAME"));
        MCTestGuest::JoinFromLan(Port, "ANN");
        MCMultiPlayer& game = *MultiPlayer();
        const uint32_t ann = game.SessionManager->MyPlayerID;
        bob.SendNumbers(ann, {bob.Id(), ann});
        REQUIRE(MCTestGuest::SettleUntil([&] { return game.SessionManager->HasPlayerNumber; }));
        bob.SendSetup(ann);
        REQUIRE(MCTestGuest::SettleUntil([&] { return game.ClanGroupID != 0; }));
        bob.SendJoinTeam(ann, bob.Id(), ClanTeam, 0);
        bob.SendJoinTeam(ann, ann, InnerSphereTeam, 0);
        REQUIRE(MCTestGuest::SettleUntil([&] { return game.BothTeamsHavePlayers(); }));
        bob.SendLoadMission(ann, GamePath(SavePath, MatchMission, ".mpk"));
        MCTestGuest::Settle();
        bob.SendStart(ann, MatchMission);
        REQUIRE(MCTestGuest::SettleUntil([] { return MCCampaignMenu::Shown(); }));
        RunWhileChanging();
        game.InLogistics = true;

        bob.SendPrepareScenario(ann);

        if (framesBetween > 0)
        {
            REQUIRE(MCTestGuest::SettleUntil([&] { return game.PrepareScenarioReceived; }));

            for (int32_t frame = 0; frame < framesBetween; frame++)
            {
                MCTestGame::RunFrame(FlowFrame);
            }
        }

        bob.Close();
        SDL_Delay(BothOnTheirWayMs);
        REQUIRE(Scenario() == nullptr);
        REQUIRE(MCTestGuest::SettleUntil([] { return MCTestGuest::OnLan() && !MCTestGuest::DialogText().empty(); }));
        RunWhileChanging();
        CHECK(!MCLoadingMenu::Shown());
        CHECK(Scenario() == nullptr);
        CHECK(Mission()->State == MCMissionState::Logistics);
        CHECK_EQ(MCTestGuest::DialogText(), std::string("Lost the connection to BOB's game."));
    }
}

namespace
{
    /// <summary>A name as long as the LAN and INTERNET name boxes take (16 letters).</summary>
    constexpr std::string_view LongestPlayerName = "WOLFHOUND LEADER";
    /// <summary>The teammate's MechWarrior in netwars.rsp's list (not the store's first, COMMANDER's own).</summary>
    constexpr uint8_t MatePilot = 5;
}

/// <summary>
/// A match's BRIEFING (deploy_b_mp_mate) with COMMANDER and BOB on one team against ANN: BOB's 'Mech, put in his share of
/// the drop (his game's deploy message), shows in its slot as COMMANDER's own would, its MechWarrior, chassis and tons,
/// marked his: his name in his colour, as the bar and the chat name him, the card dim. A click on it, or Space, shows its
/// loadout along the foot, as CLASSIC's box does, once COMMANDER is ready too. It isn't COMMANDER's to move: a click or a
/// drag picks nothing up, the right button sends nothing back, a unit dropped on it goes back to READY AREA, and a unit
/// carried by the keys passes it by. The groups' tons and the drop's stay COMMANDER's own, as 1998's MpCalcTonnages counts them;
/// BOB's empty slots stay striped. Laid out at every window the players' reports name; with --shots, each frame saved.
/// </summary>
TEST_CASE_ISOLATED("game: a match's BRIEFING shows a teammate's unit in their slot, theirs to move")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, TeammateDeployPort, InnerSphereTeam, bob);
    const std::shared_ptr<MCFidpPlayer> him = MultiPlayer()->SessionManager->GetPlayer(bob.Id());
    REQUIRE(him != nullptr);
    MCRemadeTest::FieldMechs(screen, 2);
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    const auto slotId = [](size_t slot) { return std::format("slot{}", slot); };
    const auto cardOf = [&screen](size_t slot) -> const MCCampaignScreen::MCCard&
    {
        REQUIRE_EQ(screen.Groups().size(), MCDeploy::Groups);
        return screen.Groups()[slot / MCDeploy::GroupSlots].Cards[slot % MCDeploy::GroupSlots];
    };

    // BOB's share: the slots COMMANDER can't fill (two on a team, six each).
    std::vector<size_t> his;
    std::vector<size_t> mine;

    for (size_t slot = 0; slot < MCDeploy::Slots; ++slot)
    {
        (MCDeploy::Open(slot) ? mine : his).push_back(slot);
    }

    REQUIRE_EQ(his.size(), MCDeploy::Slots / 2);
    const size_t his0 = his.front();

    // COMMANDER's own 'Mech in the drop first (the right button's send): the tons are his.
    REQUIRE(screen.ReadyCards().size() >= 2);
    const std::shared_ptr<MCLogPart> own = MCDeploy::ReadyUnits()[0];
    REQUIRE(own->PartType == 1);
    ClickOn(ElementOf(screen, "ready0"), SDL_BUTTON_RIGHT);
    REQUIRE(MCDeploy::SlotOf(*own) == mine.front());
    const int32_t tons = CurDeployTonnage;
    std::vector<std::string> groupTons;

    for (const MCCampaignScreen::MCGroup& group : screen.Groups())
    {
        groupTons.push_back(group.Tons);
    }

    // BOB's 'Mech as his game sends it (MCLogistics::SendAddMechMessage): a 'Mech of the side's, COMMANDER's own made
    // over, with its components, in the first slot of BOB's share.
    const auto& model = static_cast<const MCLogMech&>(*own);
    MCDeployForce force = MCTestGuest::DeployForceOf(model, InnerSphereTeam, his0, MatePilot);

    // (BOB took one of its weapons out.)
    const auto out =
        std::ranges::find_if(force.Items, [](uint8_t item) { return IsWeapon(MasterComponentList[item].Form); });
    REQUIRE(out != force.Items.end());
    const uint8_t takenOut = *out;
    force.Items.erase(out);
    GlobalLog()->HandleDeployForceMessage(bob.Id(), PackDeployForce(force));
    MCTestGame::RunFrame(FlowFrame);
    const std::shared_ptr<MCLogPart> mate = MCDeploy::SlotUnit(his0);
    REQUIRE(mate != nullptr);
    REQUIRE(mate->LocalPart == 0);
    REQUIRE(mate->PartType == 1);
    const std::shared_ptr<MCLogWarrior> pilot = static_cast<const MCLogMech&>(*mate).NetworkPilot.lock();
    REQUIRE(pilot != nullptr);

    // Its figures are its own as he outfitted it, not its variant's: the payload's weight and the rating without the
    // weapon he took out, and what its MechWarrior takes off that.
    const auto& mateMech = static_cast<const MCLogMech&>(*mate);
    const MCMasterComponent& weapon = MasterComponentList[takenOut];
    constexpr float Hundredth = 0.01f;
    constexpr int32_t RatingPerRank = 0x400;
    CHECK(std::abs(mateMech.WeaponTonnage - (model.WeaponTonnage - weapon.Tonnage)) < Hundredth);
    CHECK(std::abs(mateMech.UsedTonnage - (model.UsedTonnage - weapon.Tonnage)) < Hundredth);
    CHECK_EQ(mateMech.BattleRating, model.BattleRating - static_cast<int32_t>(weapon.BattleRating));
    CHECK_EQ(mateMech.PilotModifier, std::min((pilot->Rank - LogWeightClass(mateMech.CurTonnage)) * RatingPerRank, 0));

    // His card: his MechWarrior, the chassis and its tons, as COMMANDER's own card says them, marked BOB's.
    const MCCampaignScreen::MCCard& card = cardOf(his0);
    const MCCampaignScreen::MCCard& ownCard = cardOf(mine.front());
    CHECK_EQ(card.Kind, static_cast<int>(MCCampaignScreen::MCCardKind::Unit));
    CHECK(card.Mate);
    CHECK(!ownCard.Mate);
    CHECK_EQ(card.Owner, std::string("BOB"));
    CHECK_EQ(card.OwnerColour, MCChatView::ColourOf(him->PlayerNumber));
    CHECK_EQ(card.Who, pilot->Callsign);
    CHECK_EQ(card.What, ownCard.What);
    CHECK_EQ(card.Tons, ownCard.Tons);
    CHECK(card.Piloted);
    CHECK(!card.Target);

    Rml::Element& his0Card = ElementOf(screen, slotId(his0));
    CHECK(his0Card.QuerySelector(".mcard") != nullptr);
    CHECK(his0Card.IsClassSet("mate"));
    CHECK(!ElementOf(screen, slotId(mine.front())).IsClassSet("mate"));
    CHECK_EQ(his0Card.GetAttribute<Rml::String>("data-hint", "unread"), std::string());
    CHECK_EQ(his0Card.GetAttribute<Rml::String>("data-hint-right", "unread"), std::string());
    CHECK(his0Card.GetComputedValues().tab_index() == Rml::Style::TabIndex::Auto);

    // BOB's empty slots stay striped, saying nothing; COMMANDER's tons his own (MpCalcTonnages).
    for (const size_t slot : his | std::views::drop(1))
    {
        CHECK_EQ(cardOf(slot).Kind, static_cast<int>(MCCampaignScreen::MCCardKind::Closed));
    }

    CHECK_EQ(CurDeployTonnage, tons);

    for (size_t group = 0; group < MCDeploy::Groups; ++group)
    {
        CHECK_EQ(screen.Groups()[group].Tons, groupTons[group]);
    }

    // Laid out at every window the players' reports name (BOB's name within his card), and the frames saved: the
    // pointer in the window's corner, over no card (a READY AREA card's hints are wider than a match's hint line at
    // 4:3, which isn't this test's).
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    MCScreenInput::PixelMove(1.0f, 1.0f, FlowFrame);
    HideClock(screen);
    CheckLaidOut(menus, "deploy mp mate");
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);

    for (const MCMenusPictures::MCWindowSize& size : MCMenusPictures::FrameWindows)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, size.Width, size.Height));
        Shot("deploy_mp_mate");
    }

    // A name as long as the name boxes take: cut at his card's edge where the room left is shorter (the bar names him
    // whole), laid out at every window all the same.
    him->Name = std::string(LongestPlayerName);
    MCDeploy::Changed();
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(cardOf(his0).Owner, std::string(LongestPlayerName));
    CheckLaidOut(menus, "deploy mp mate long");

    for (const MCMenusPictures::MCWindowSize& size : MCMenusPictures::FrameWindows)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, size.Width, size.Height));
        Shot("deploy_mp_mate_long");
    }

    // Not COMMANDER's to move: a click picks nothing up, a drag carries nothing to his own empty slot, the right button
    // sends nothing back.
    const size_t myEmpty = mine.back();
    REQUIRE(MCDeploy::SlotUnit(myEmpty) == nullptr);
    ClickOn(his0Card);
    CHECK(screen.Carried() == nullptr);

    // The click shows its loadout: his MechWarrior and his 'Mech's parts, nothing on it to mend.
    const auto showsHis = [&]
    {
        REQUIRE_EQ(screen.FootRow().size(), size_t{1});
        const MCCampaignScreen::MCUnitRow& row = screen.FootRow().front();
        CHECK(screen.PickedUnit() == mate);
        CHECK(cardOf(his0).Picked);
        CHECK(!cardOf(mine.front()).Picked);
        CHECK_EQ(row.Call, pilot->Callsign);
        CHECK(!row.Groups.empty());
        CHECK_EQ(row.PayNow, std::format("{:.1f}", mateMech.WeaponTonnage));
        CHECK(!row.Buttons);
        CHECK(!row.CanRefit);
        CHECK(!row.CanRepair);
    };

    const auto showOwn = [&]
    {
        ClickOn(ElementOf(screen, slotId(mine.front())));
        CHECK(screen.PickedUnit() == own);
        CHECK(!cardOf(his0).Picked);
    };

    showsHis();
    Shot("deploy_mp_mate_loadout");
    showOwn();
    his0Card.Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_SPACE);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.Carried() == nullptr);
    showsHis();

    // Once COMMANDER is ready, his own are shown so too.
    MCDeploy::SetLocked(true);
    REQUIRE(MCDeploy::Locked());
    showOwn();
    ClickOn(his0Card);
    showsHis();
    MCDeploy::SetLocked(false);
    REQUIRE(MCDeploy::SlotOf(*own) == mine.front());

    DragTo(his0Card, ElementOf(screen, slotId(myEmpty)));
    CHECK(screen.Carried() == nullptr);
    CHECK(MCDeploy::SlotUnit(myEmpty) == nullptr);
    ClickOn(his0Card, SDL_BUTTON_RIGHT);
    CHECK(MCDeploy::SlotUnit(his0) == mate);

    // A unit of COMMANDER's dropped on it goes back to READY AREA; BOB's stays.
    const std::shared_ptr<MCLogPart> second = MCDeploy::ReadyUnits()[0];
    DragTo(ElementOf(screen, "ready0"), his0Card);
    CHECK(screen.Carried() == nullptr);
    CHECK(MCDeploy::SlotUnit(his0) == mate);
    CHECK(second->Deployed == 0);
    CHECK_EQ(CurDeployTonnage, tons);

    // The keys: a card carried by them goes over COMMANDER's slots only, his share passed by.
    Rml::Context& context = menus.Menus().Context();
    const auto focused = [&context]
    { return context.GetFocusElement() != nullptr ? context.GetFocusElement()->GetId() : std::string(); };
    ElementOf(screen, "ready0").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_SPACE);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(screen.Carried() == second);

    for (const SDL_Scancode key : {SDL_SCANCODE_RIGHT, SDL_SCANCODE_DOWN, SDL_SCANCODE_DOWN, SDL_SCANCODE_DOWN,
                                   SDL_SCANCODE_DOWN, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_UP,
                                   SDL_SCANCODE_LEFT, SDL_SCANCODE_DOWN, SDL_SCANCODE_RIGHT, SDL_SCANCODE_DOWN})
    {
        MCScreenInput::RealKey(key);
        MCTestGame::RunFrame(FlowFrame);
        const std::string at = focused();
        CHECK(std::ranges::none_of(his, [&](size_t slot) { return at == slotId(slot); }));
    }

    MCScreenInput::RealKey(SDL_SCANCODE_SPACE);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.Carried() == nullptr);
    CHECK(MCDeploy::SlotUnit(his0) == mate);

    // BOB's vehicle in his next slot: a press lists its weapon too, as CLASSIC's box does (at 16:9: a window of 3:2 or
    // narrower has no payload in the foot).
    constexpr MCMenusPictures::MCWindowSize Wide{1280, 720};
    REQUIRE(MCMenusPictures::SetWindowPixels(*display, Wide.Width, Wide.Height));
    const size_t his1 = his[1];
    const MCDeployForce vehicle{.IsMech = false,
                                .ClanSide = force.ClanSide,
                                .Lance = static_cast<uint8_t>(his1 / MCDeploy::GroupSlots),
                                .Slot = static_cast<uint8_t>(his1 % MCDeploy::GroupSlots),
                                .Items = {takenOut}};
    GlobalLog()->HandleDeployForceMessage(bob.Id(), PackDeployForce(vehicle));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCDeploy::SlotUnit(his1) != nullptr);
    ClickOn(ElementOf(screen, slotId(his1)));
    CHECK(screen.PickedUnit() == MCDeploy::SlotUnit(his1));
    REQUIRE_EQ(screen.FootRow().size(), size_t{1});
    const MCCampaignScreen::MCUnitRow& row = screen.FootRow().front();
    CHECK(!row.Mech);
    REQUIRE_EQ(row.Groups.size(), size_t{1});
    REQUIRE_EQ(row.Groups.front().Lines.size(), size_t{1});
    CHECK_EQ(row.Groups.front().Lines.front().Name, std::string(weapon.Name));
    Rml::Element& foot = ElementOf(screen, "bf-foot");
    const auto shown = [&foot](const char* selector)
    {
        Rml::ElementList found;
        foot.QuerySelectorAll(found, selector);
        return std::ranges::count_if(found, [](const Rml::Element* element) { return element->IsVisible(true); });
    };

    CHECK_EQ(shown(".u-payload .pline .name"), 1);
    CHECK_EQ(shown(".u-payload .meter"), 0);
    CheckLaidOut(menus, "deploy mp mate vehicle");

    for (const MCMenusPictures::MCWindowSize& size : MCMenusPictures::FrameWindows)
    {
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, size.Width, size.Height));
        Shot("deploy_mp_mate_vehicle");
    }
}

/// <summary>
/// A match's BRIEFING (briefing_b_mp_zones_hdtags) on the Inner Sphere's side (the room's team 1, home team 0): its
/// map tags the side's drop zones, the mission's first three, F1 to F3 as the HD briefing maps tag 1998's flags, each
/// tail on its zone at every window (<see cref="CheckZoneTags"/>); BRIEFING again shows the same.
/// </summary>
TEST_CASE_ISOLATED("game: a match's BRIEFING tags the Inner Sphere's three drop zones on its map")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, InnerSphereZonesPort);
    REQUIRE_EQ(MultiPlayer()->HomeTeam, 0);
    CheckZoneTags(screen, 0, "briefing_mp_zones");

    const std::vector<MCCampaignScreen::MCZoneShown> placed = screen.ZonesShown();
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(ZoneTagsShown(screen).size(), size_t{3});
    CHECK(screen.ZonesShown() == placed);
}

/// <summary>
/// The same match's BRIEFING on the Clans' side (the room's team 2, home team 1): its map tags the mission's last three
/// drop zones, F1 to F3 (<see cref="CheckZoneTags"/>), none where the other side's are.
/// </summary>
TEST_CASE_ISOLATED("game: a match's BRIEFING tags the Clans' three drop zones on its map")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t ClanZones = 3;
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, ClanZonesPort, ClanTeam);
    REQUIRE_EQ(MultiPlayer()->HomeTeam, 1);
    CheckZoneTags(screen, ClanZones, "briefing_mp_zones_clan");

    // The other side's zones aren't these.
    const std::vector<MCCampaignMenu::MCZoneTag>& tags = screen.ZoneMap().Tags;

    for (size_t zone = 0; zone < tags.size(); ++zone)
    {
        const MCLogistics::DropZonePosition& theirs = GlobalLog()->DropZonePositions[zone];
        const MCLogistics::DropZonePosition& ours =
            GlobalLog()->DropZonePositions[static_cast<size_t>(ClanZones) + zone];
        CHECK(theirs.X != ours.X || theirs.Y != ours.Y);
    }
}

/// <summary>
/// A match's BEGIN MISSION once pressed is said once: the ready word and its line in the chat go out once, and the
/// button is dark from then on, however often it is pressed again (1998's stayed down).
/// </summary>
TEST_CASE_ISOLATED("game: a match's BEGIN MISSION is said once, the button dark after it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, ReadyOncePort);
    // A drop with weight in it (a match's units are bought first; the press is what's tried here).
    CurDeployTonnage = DroppedTons;
    REQUIRE(MCDeploy::CanBegin());
    // Ann hears its line ("COMMANDER is ready") once.
    ann.Watch(MCMPMessageType::Chat);
    screen.PressBegin();
    REQUIRE(MCTestGuest::SettleUntil([&ann] { return !ann.Watched(MCMPMessageType::Chat).empty(); }));
    MCTestGuest::Settle();
    CHECK(MCDeploy::Locked());
    CHECK(!screen.CanBegin());
    CHECK_EQ(ann.Watched(MCMPMessageType::Chat).size(), size_t{1});

    screen.PressBegin();
    MCTestGuest::Settle();
    CHECK_EQ(ann.Watched(MCMPMessageType::Chat).size(), size_t{1});
    CHECK(MCCampaignMenu::Shown());
}

/// <summary>
/// Port-only (Redux HD): a launcher's match goes on when a player leaves it at the remade briefing, every player's game a
/// launcher's, while each team has a player: the chat says it, and the last player not ready gone, no dialog ends this
/// game (red before: 1998 closed every launcher's game as anyone left). It ends as 1998's did as one of its teams
/// empties: the dialog says the words that end it over the briefing, and its answer ends the game (LostPlayerHandler,
/// CancelBool's KillTheGame).
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's match goes on when a player leaves its remade briefing, and ends as one of its "
                   "teams empties")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // ANN alone on the other team, BOB on this game's.
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    ann.SayItHas(LaunchersFeatures);
    bob.SayItHas(LaunchersFeatures);
    PlanMatch(ann, LauncherLeavePort, InnerSphereTeam, bob);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    // As a launcher's command line sets it (here once the match is planned, the way in being LAN's).
    LaunchedFromLobby = true;
    bob.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&manager] { return manager.GetPlayers(nullptr).size() == 2; }));
    MCTestGuest::Settle();
    CHECK_EQ(MCTestGuest::DialogText(), std::string());
    CHECK(MCCampaignMenu::Shown());
    ann.Leave();
    REQUIRE(MCTestGuest::SettleUntil([] { return !MCTestGuest::DialogText().empty(); }));
    CHECK(MCRmlDialogs::Shown());
    CHECK_EQ(MCTestGuest::DialogText(),
             MCRmlDialogs::AsSentence(std::format("ANN {}", LoadGameString(LauncherLeftString, LeftStringLength))));
    bool ended = false;

    try
    {
        MCRmlDialogs::Dialog()->PressMain();
        MCTestGuest::Settle();
    }
    catch (const MCGameQuit& quit)
    {
        ended = quit.ExitCode == 0;
    }

    CHECK(ended);
}

/// <summary>
/// Port-only (Redux HD): a launcher's match with players from the menus in it goes on as theirs does when one leaves its
/// planning: the chat says it and no dialog ends this game, until the last of them goes, launchers' players alone left.
/// Red before: the launcher's players' games closed as anyone left, the menus' went on.
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's match with players from the menus in it goes on when one leaves its planning")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    ann.SayItHas(LaunchersFeatures);
    bob.SayItHas(MCMatchFeature::Supported);
    PlanMatch(ann, LauncherMixedPort, InnerSphereTeam, bob);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    // As a launcher's command line sets it (here once the match is planned, the way in being LAN's).
    LaunchedFromLobby = true;
    ann.Leave();
    REQUIRE(MCTestGuest::SettleUntil([&manager] { return manager.GetPlayers(nullptr).size() == 2; }));
    MCTestGuest::Settle();
    CHECK_EQ(MCTestGuest::DialogText(), std::string());
    CHECK(MCCampaignMenu::Shown());
    bob.Leave();
    REQUIRE(MCTestGuest::SettleUntil([] { return !MCTestGuest::DialogText().empty(); }));
    CHECK_EQ(MCTestGuest::DialogText(),
             MCRmlDialogs::AsSentence(std::format("BOB {}", LoadGameString(LauncherLeftString, LeftStringLength))));
    LaunchedFromLobby = false;
}

/// <summary>
/// A match's PURCHASING and 'MECH BAY (purchase_mp, mechbay_mp): the side's store as many of each as wanted (no count,
/// nothing sold out), a part sold back for the full price it cost (1998's in a match), the chat's newest lines and the
/// line being typed under the middle and right columns, a line sent there with Enter, Z and C in it letters (not the
/// list's keys); the 'MECH BAY's lab with no repairs, and no REPAIR FORCE (a match has none). Both the same on every machine at the frames' sizes, and laid out at every window the
/// players' reports name.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a match's PURCHASING and MECH BAY stand on the chat, the store unlimited, a sale the full price")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, LogisticsMatchPort);
    MCLogisticsTabs& tabs = screen.Logistics();
    // The menus on the test's clock: the chat box's caret blinks on it.
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    double clock = 0.0;
    menus.SetClock([&clock] { return clock; });
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    HideClock(screen);
    const auto unlimited = [](const MCLogisticsTabs::MCGood& good) { return good.Note.empty() && !good.Off; };

    // PURCHASING: the side's 'Mechs and parts, no counts.
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!tabs.StoreGoods().empty());
    CHECK(std::ranges::all_of(tabs.StoreGoods(), unlimited));
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Components);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!tabs.StoreGoods().empty());
    CHECK(std::ranges::all_of(tabs.StoreGoods(), unlimited));

    // A part bought, then sold back from the INVENTORY (the left column with COMPONENTS): all its price back.
    const int32_t points = ResourcePoints;
    const size_t owned = tabs.StockGoods().size();
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    tabs.DealConfirm();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(ResourcePoints < points);
    REQUIRE(!tabs.StockGoods().empty());
    CHECK(tabs.StockGoods().size() >= owned);
    tabs.Drop(MCLogisticsTabs::MCPlace::Stock, 0, MCLogisticsTabs::MCPlace::Store);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.DealOpen());
    CHECK_EQ(tabs.DealTitle(), std::string("Sell"));
    tabs.DealConfirm();
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(ResourcePoints, points);

    // The chat under the store and the details: a line typed there goes to all, as every match's chat starts.
    TypeLine(screen, "say-lg", "Lasers for everyone");
    REQUIRE(!screen.ChatLines().empty());
    CHECK_EQ(screen.ChatLines().back().Text, std::string("Lasers for everyone"));
    CHECK(!screen.ChatLines().back().Team);
    CHECK_EQ(ElementOf(screen, "say-lg").GetAttribute<Rml::String>("value", "unread"), std::string());
    DrawnEach(*display, clock, "purchase_mp", {0x30c25c00, 0xeebbb5e5, 0xe466bef6});
    CheckLaidOut(menus, "purchase mp");

    // Z and C pressed in the chat's box are its letters, not the list's keys.
    ElementOf(screen, "say-lg").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_Z);
    MCScreenInput::RealKey(SDL_SCANCODE_C);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(tabs.Kind() == MCLogisticsTabs::MCKind::Components);
    screen.Document()->get().Focus();

    // A 'Mech bought, then sent from the 'MECH BAY's INVENTORY into the force: its lab without repairs.
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    const size_t force = tabs.ForceCards().size();
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    tabs.DealConfirm();
    MCTestGame::RunFrame(FlowFrame);
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!tabs.StoredCards().empty());
    tabs.Drop(MCLogisticsTabs::MCPlace::Stored, 0, MCLogisticsTabs::MCPlace::Force);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(tabs.ForceCards().size(), force + 1);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(tabs.LabUnit() != nullptr);
    CHECK(!tabs.Repairs());
    CHECK(!RepairForceShown(screen));
    DrawnEach(*display, clock, "mechbay_mp", {0x6925a8a3, 0x2133e2a7, 0xf885d84b});
    CheckLaidOut(menus, "mechbay mp");
}

/// <summary>
/// A match's loading screen on a guest's game (SPEC-menus.md, "Into a mission and back"): the match's room over the
/// title, the players under the map, its own lit once its load is done and the foot "Waiting for the others."; the
/// others' loads aren't told to a guest (only the host is), so theirs have no word and there's no count.
/// </summary>
TEST_CASE_ISOLATED("game: a match's loading screen on a guest lights only its own game, once loaded")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    PlanMatch(ann, GuestLoadingPort);
    // This game as a guest's: no game's load is told to it (MCMultiPlayer::SendPlayerCheckIn goes to the host).
    MultiPlayer()->IsServer = false;
    MCLoadingMenu::Show();
    REQUIRE(MCLoadingMenu::Screen().has_value());
    const MCLoadingScreen& loading = MCLoadingMenu::Screen()->get();
    CHECK_EQ(loading.Eyebrow(), std::string("LAN · COMMANDER'S GAME"));
    CHECK_EQ(loading.Title(), std::string("Arena combat"));
    REQUIRE_EQ(loading.Players().size(), size_t{2});
    CHECK_EQ(loading.Players()[0].Name, std::string("COMMANDER"));
    CHECK(!loading.Players()[0].In);
    CHECK(loading.Players()[0].Word.empty());
    CHECK(loading.Count().empty());
    CHECK_EQ(loading.What(), std::string(MCLoadingMenu::LoadingText));

    MCLoadingMenu::Loaded();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(loading.Players()[0].In);
    CHECK_EQ(loading.Players()[0].Word, std::string(MCLoadingMenu::InWord));
    CHECK(!loading.Players()[1].In);
    CHECK(loading.Players()[1].Word.empty());
    CHECK(loading.Count().empty());
    CHECK_EQ(loading.What(), std::string(MCLoadingMenu::WaitingForOthersText));
    MCLoadingMenu::Hide();
    MultiPlayer()->IsServer = true;
}

/// <summary>
/// A match's way in on the host (loading_mp): every player's BEGIN MISSION starts the load behind the loading screen,
/// the match's room over the title, the players under the map; this game in once its load is done ("1/2 in", "Loaded.
/// Waiting for ANN"), the battlefield entered behind it and waiting for ANN's game; the same on every machine at the
/// frames' sizes and laid out at every window. ANN's game in, the match starts behind the loading screen, which fades
/// out to the battle.
/// </summary>
TEST_CASE_ISOLATED("game: a match's loading screen lights each game as it's in, and the match starts behind it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    const int32_t herNumber = LoadToTheWait(ann, HostLoadingPort);
    const uint32_t hostId = MultiPlayer()->SessionManager->MyPlayerID;
    const MCLoadingScreen& loading = MCLoadingMenu::Screen()->get();
    CHECK_EQ(loading.Eyebrow(), std::string("LAN · COMMANDER'S GAME"));
    CHECK_EQ(loading.Title(), std::string("Arena combat"));

    // The load done: this game in, the battlefield entered behind the loading screen, the match waiting for ANN's game.
    CHECK(MCLoadingMenu::Shown());
    CHECK(Scenario() != nullptr);
    CHECK(Mission()->State == MCMissionState::Scenario);
    CHECK(!MultiPlayer()->InMission);
    CHECK(GlobalLog() == nullptr);
    REQUIRE_EQ(loading.Players().size(), size_t{2});
    CHECK_EQ(loading.Players()[0], (MCLoadingScreen::MCPlayerRow{.Name = "COMMANDER",
                                                                 .Colour = loading.Players()[0].Colour,
                                                                 .In = true,
                                                                 .Word = std::string(MCLoadingMenu::InWord)}));
    CHECK_EQ(loading.Players()[1], (MCLoadingScreen::MCPlayerRow{.Name = "ANN",
                                                                 .Colour = loading.Players()[1].Colour,
                                                                 .Word = std::string(MCLoadingMenu::LoadingWord)}));
    CHECK_EQ(loading.Count(), std::string("1/2 in"));
    CHECK_EQ(loading.What(), std::string("Loaded. Waiting for ANN"));

    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    double clock = 0.0;
    menus.SetClock([&clock] { return clock; });
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    DrawnEach(*display, clock, "loading_mp", {0x5b0a11ac, 0xd0882bed, 0xc0cf04a7});
    CheckLaidOut(menus, "loading mp");
    CHECK(MCLoadingMenu::Shown());
    CHECK(!MultiPlayer()->InMission);

    // ANN's game in: the host starts the match, the loading screen fades out, the battle plays.
    SendCheckIn(ann, hostId, MCMPMessageType::PlayerCheckIn, herNumber);
    REQUIRE(MCTestGuest::SettleUntil([] { return MultiPlayer() != nullptr && MultiPlayer()->InMission; }));
    RunWhileChanging();
    CHECK(!MCLoadingMenu::Shown());
    CHECK(!LoadingScreenUp);
    CHECK(Scenario() != nullptr);
    CHECK(Mission()->State == MCMissionState::Scenario);
    CHECK(Turn > 1);
}

/// <summary>
/// Port fix (Redux HD): ANN's game, quicker than its host's, has loaded and says so before the host's own load begins (its
/// title bar held, or a slow computer): the match starts once the host has loaded too. Red before: the host's load forgot
/// who had said so, and everyone waited at LOADING for good.
/// </summary>
TEST_CASE_ISOLATED("game: a match starts though a guest has loaded before its host begins to")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    PlanMatch(ann, SlowHostPort);
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t hostId = game.SessionManager->MyPlayerID;
    const int32_t herNumber = game.SessionManager->GetPlayer(ann.Id())->PlayerNumber;
    game.SendReadyForBattle();
    SendCheckIn(ann, hostId, MCMPMessageType::ReadyForBattle, herNumber);
    REQUIRE(MCTestGuest::SettleUntil([&game] { return game.PrepareScenarioReceived; }));
    SendCheckIn(ann, hostId, MCMPMessageType::PlayerCheckIn, herNumber);
    REQUIRE(MCTestGuest::SettleUntil([&] { return std::ranges::contains(game.PlayerCheckedIn, ann.Id()); }));
    REQUIRE(Scenario() == nullptr);
    CHECK(MCTestGuest::SettleUntil([&game] { return game.InMission; }));
}

/// <summary>
/// A match whose session is lost while its loading screen waits for the others: the scenario's own wait takes the loss
/// (MCScenario::Run, as it did on the battlefield), the loading screen fades out and the game goes back to the LAN
/// games, saying so; no player is left on the loading screen.
/// </summary>
TEST_CASE_ISOLATED("game: a match whose session is lost as its loading screen waits goes back to the LAN games")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    LoadToTheWait(ann, LostLoadingPort);
    REQUIRE(MCLoadingMenu::Shown());
    REQUIRE(!MultiPlayer()->InMission);

    LoseSession();
    REQUIRE(MCTestGuest::SettleUntil([] { return MCTestGuest::OnLan(); }));
    RunWhileChanging();
    CHECK(!MCLoadingMenu::Shown());
    CHECK(!LoadingScreenUp);
    CHECK(Scenario() == nullptr);
    CHECK(Mission()->State == MCMissionState::Logistics);
    CHECK_EQ(MCTestGuest::DialogText(), std::string("Lost the connection to COMMANDER's game."));
}

/// <summary>
/// Port fix (Redux HD): the same in a launcher's guest's game, which has no games screen to go back to: once the loading
/// screen has faded out the box says why, and its OK ends the game. Red before: the change of screen the loss came in
/// took the box with it, and the player was left with a menu that said nothing.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a launcher's guest whose host is lost as the match loads is told so, and its OK ends the game")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    LoadToTheWait(ann, LauncherLostLoadingPort);
    // As a launcher's guest's game has it (here once the match has loaded, the way in being LAN's host's).
    LaunchedFromLobby = true;
    MultiPlayer()->IsHost = false;
    MultiPlayer()->IsServer = false;
    LoseSession();
    REQUIRE(MCTestGuest::SettleUntil([] { return !MCLoadingMenu::Shown() && !MCScreenChange::Running(); }));
    MCTestGuest::Settle();
    CHECK(Scenario() == nullptr);
    REQUIRE(MCRmlDialogs::Shown());
    CHECK_EQ(MCTestGuest::DialogText(), std::string("Lost the connection to COMMANDER's game."));
    bool ended = false;

    try
    {
        MCRmlDialogs::Dialog()->PressMain();
        MCTestGuest::Settle();
    }
    catch (const MCGameQuit&)
    {
        ended = true;
    }

    CHECK(ended);
}

/// <summary>
/// Port-only (Redux HD): a match whose ground the GPU refuses at every try can't play on here: the game leaves its session
/// first, so no player waits for this one, then says why (the box, which a session keeps back: MCShowsStopBox) and ends.
/// </summary>
TEST_CASE_ISOLATED("game: a match whose ground the GPU refuses is left, then the game says why and closes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    struct MCStopped
    {
    };

    constexpr int32_t EveryTry = 1000;
    MCRenderer::RequestGpuDrawing(MCGpuDrawing::On);
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    PlanMatch(ann, GroundRefusedPort);

    if (MCRenderer::Hardware() == nullptr || MCRenderer::GpuDrawing() != MCGpuDrawing::On)
    {
        MCTest::ReportSkip(MCTestGame::NoGpuRenderer);
        return;
    }

    REQUIRE(MCInSession);
    MCMultiPlayer& game = *MultiPlayer();
    const uint32_t hostId = game.SessionManager->MyPlayerID;
    game.SendReadyForBattle();
    SendCheckIn(ann, hostId, MCMPMessageType::ReadyForBattle, game.SessionManager->GetPlayer(ann.Id())->PlayerNumber);
    std::string said;
    bool inSession = true;
    MCFatalHook = [&said, &inSession](std::string_view report)
    {
        said = std::string(report);
        inSession = MCInSession;
        throw MCStopped{};
    };

    MCUploadBatch::RefuseGroundForTests(EveryTry);
    bool stopped = false;

    try
    {
        static_cast<void>(MCTestGuest::SettleUntil([&game] { return game.InMission; }));
    }
    catch (const MCStopped&)
    {
        stopped = true;
    }

    MCFatalHook = nullptr;
    CHECK(stopped);
    CHECK(said.starts_with(MCMission::NoGraphicsMemoryText));
    CHECK(!inSession);
}

/// <summary>
/// A match's guest whose link to the host is lost on the remade briefing goes back to the LAN games it came from,
/// saying so over them, the remade briefing gone (the room's end's way: network/MCRoomEnd.h).
/// </summary>
TEST_CASE_ISOLATED("game: a match's remade briefing whose link is lost goes back to the LAN games, saying so")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    REQUIRE(MCCampaignMenu::Shown());
    auto game = std::make_shared<MCMultiPlayer>();
    MCGameContext::Current().SetMultiPlayer(game);
    REQUIRE_EQ(game->Start(), 0);
    game->SessionManager->CurrentConnection = MCNetProtocol::TcpIp;
    IsMPlayerGame = true;

    LoseSession();
    RunWhileChanging();

    CHECK(!MCCampaignMenu::Shown());
    CHECK(MCTestGuest::OnLan());
    CHECK_EQ(MCTestGuest::DialogText(), std::string("Lost the connection to the host's game."));
    IsMPlayerGame = false;
}

namespace
{
    /// <summary>The store's parts in PURCHASING's order.</summary>
    std::vector<std::shared_ptr<MCLogInventoryItem>> StoreParts()
    {
        return MCStore::ListedParts();
    }

    /// <summary>The spare parts in the INVENTORY's order (1998's rows).</summary>
    std::vector<std::shared_ptr<MCLogInventoryItem>> SpareParts()
    {
        std::vector<std::shared_ptr<MCLogInventoryItem>> parts;

        for (const std::shared_ptr<MCLogInventoryItem>& item : GlobalLog()->ComponentInventory->Items)
        {
            if (item->ListIndex >= 0)
            {
                parts.push_back(item);
            }
        }

        std::ranges::stable_sort(parts, {}, &MCLogInventoryItem::ListIndex);
        return parts;
    }

    /// <summary>The spare part with master id <paramref name="masterID"/>: its row in the INVENTORY.</summary>
    std::optional<size_t> SpareRow(uint8_t masterID)
    {
        const std::vector<std::shared_ptr<MCLogInventoryItem>> parts = SpareParts();
        const auto found = std::ranges::find(parts, masterID, &MCLogInventoryItem::MasterID);
        return found != parts.end() ? std::optional(static_cast<size_t>(found - parts.begin())) : std::nullopt;
    }

    int32_t SpareCount(uint8_t masterID)
    {
        const std::vector<std::shared_ptr<MCLogInventoryItem>> parts = SpareParts();
        const auto found = std::ranges::find(parts, masterID, &MCLogInventoryItem::MasterID);
        return found != parts.end() ? (*found)->Count : 0;
    }

    /// <summary>The key <paramref name="key"/> pressed with the focus on <paramref name="element"/>.</summary>
    void KeyOn(Rml::Element& element, SDL_Scancode key, int32_t times = 1)
    {
        element.Focus(true);

        for (int32_t press = 0; press < times; press++)
        {
            MCScreenInput::RealKey(key);
            MCTestGame::RunFrame(FlowFrame);
        }
    }

    /// <summary>1998's knob place for <paramref name="current"/> points of <paramref name="maximum"/> (61 pixels).</summary>
    int32_t KnobFor(int32_t current, int32_t maximum)
    {
        constexpr double Track = 61.0;
        return MCMechBay::KnobLeft + static_cast<int32_t>(static_cast<double>(current) / maximum * Track);
    }

    /// <summary>
    /// The force 'Mech of the 'MECH BAY's sliders test and pictures as it arrived: 30 armour points short, its engine two
    /// levels down (its knobs' floors there).
    /// </summary>
    constexpr int32_t ArrivedShort = 30;
    constexpr uint8_t ArrivedEngineHits = 2;
    /// <summary>The armour slider's steps in the sliders' test and the repair's picture.</summary>
    constexpr int32_t RepairSteps = 10;

    /// <summary>
    /// <paramref name="mech"/> as if it arrived <see cref="ArrivedShort"/> armour points short (from its first locations
    /// on) and its engine <see cref="ArrivedEngineHits"/> levels down, its knobs placed there (MCMechBay::PlaceKnobs).
    /// </summary>
    void ArriveDamaged(MCLogMech& mech)
    {
        int32_t missing = ArrivedShort;

        for (size_t location = 0; location < mech.Armor.size(); location++)
        {
            MCLogMech::ArmorPoints& armor = mech.Armor[location];
            const auto taken = static_cast<uint8_t>(std::min<int32_t>(armor.CurArmor, missing));
            armor.CurArmor = static_cast<uint8_t>(armor.CurArmor - taken);
            missing -= taken;
            mech.Arrived.Armor[location] = armor.CurArmor;
        }

        REQUIRE_EQ(missing, 0);
        MCMechBay::EngineOf(mech)->Hits = ArrivedEngineHits;
        mech.Arrived.EngineHits = ArrivedEngineHits;
        MCMechBay::PlaceKnobs(mech);
    }
}

/// <summary>
/// PURCHASING buys and sells by 1998's rules (logistics/MCStore): two of a store's part bought from the buy window (the
/// right button, the stepper's Right, Enter), a spare part sold back (dragged onto the store), a store 'Mech bought
/// into the INVENTORY's MECHS and sold for half its worth; one bought again dragged on the 'MECH BAY from the
/// INVENTORY's MECHS into the force (picked there) and out again.
/// </summary>
TEST_CASE_ISOLATED("game: PURCHASING buys and sells by 1998's rules, from the mouse and the keys")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    constexpr int32_t Points = 200000;
    ResourcePoints = Points;
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Components);
    MCTestGame::RunFrame(FlowFrame);

    // Two of a part the store has two or more of.
    const std::vector<std::shared_ptr<MCLogInventoryItem>> store = StoreParts();
    const auto stocked = std::ranges::find_if(store, [](const auto& item) { return item->Count >= 2; });
    REQUIRE(stocked != store.end());
    const std::shared_ptr<MCLogInventoryItem> part = *stocked;
    const int32_t inStore = part->Count;
    const int32_t each = MasterComponentList[part->MasterID].ResourcePoints;
    const int32_t spares = SpareCount(part->MasterID);
    REQUIRE_EQ(tabs.StoreGoods().size(), store.size());
    ClickOn(ElementOf(screen, std::format("store{}", stocked - store.begin())), SDL_BUTTON_RIGHT);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.DealOpen());
    CHECK_EQ(tabs.DealTitle(), std::string("Buy"));
    MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(tabs.DealCountShown(), 2);
    CHECK_EQ(tabs.DealTotal(), std::format("{} RP", MCGroupedPoints(each * 2)));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!tabs.DealOpen());
    CHECK_EQ(ResourcePoints, Points - each * 2);
    CHECK_EQ(part->Count, inStore - 2);
    CHECK_EQ(SpareCount(part->MasterID), spares + 2);

    // One sold back, dragged from the INVENTORY (the left column with COMPONENTS) onto the store: half its price.
    const std::optional<size_t> row = SpareRow(part->MasterID);
    REQUIRE(row.has_value());
    DragTo(ElementOf(screen, std::format("stock{}", *row)), ElementOf(screen, "store0"));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.DealOpen());
    CHECK_EQ(tabs.DealTitle(), std::string("Sell"));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(ResourcePoints, Points - each * 2 + each / 2);
    CHECK_EQ(SpareCount(part->MasterID), spares + 1);

    // A store 'Mech: into the INVENTORY's MECHS for its price; dragged back onto the store, sold for half its worth.
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    const std::shared_ptr<MCPurMech> purMech = logistics->PurMechList->Mechs.front();
    MCPurMechData& data = *purMech->Variants[static_cast<size_t>(purMech->CurVariant)];
    data.NumAvailable = 2;
    const size_t storedBefore = logistics->MechList->Mechs.size();
    const int32_t before = ResourcePoints;
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
    MCTestGame::RunFrame(FlowFrame);
    ClickOn(OnRow(screen, "store0", ".buy"));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.DealOpen());
    ClickOn(ElementOf(screen, "deal-confirm"));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(logistics->MechList->Mechs.size(), storedBefore + 1);
    CHECK_EQ(ResourcePoints, before - data.Cost);
    CHECK_EQ(data.NumAvailable, 1);
    REQUIRE_EQ(tabs.StoredCards().size(), logistics->MechList->Mechs.size());
    MCTestGame::RunFrame(FlowFrame);
    Shot("purchase_stored");

    const std::shared_ptr<MCLogMech> bought = logistics->MechList->Mechs.back();
    bought->CalcMechCost(false);
    const int32_t worth = bought->ResourcePoints;
    const int32_t afterBuy = ResourcePoints;
    DragTo(ElementOf(screen, std::format("stored{}", logistics->MechList->Mechs.size() - 1)),
           ElementOf(screen, "store0"));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.DealOpen());
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(logistics->MechList->Mechs.size(), storedBefore);
    CHECK_EQ(ResourcePoints, afterBuy + worth / 2);

    // Bought again, then on the 'MECH BAY dragged from the INVENTORY's MECHS into the force (picked there) and out
    // again (the right button sends: its own test).
    const size_t force = logistics->ForceMechList->Mechs.size();
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
    tabs.PressDeal();
    tabs.DealConfirm();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(logistics->MechList->Mechs.size(), storedBefore + 1);
    const std::shared_ptr<MCLogMech> again = logistics->MechList->Mechs.back();
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    DragTo(ElementOf(screen, std::format("stored{}", logistics->MechList->Mechs.size() - 1)),
           ElementOf(screen, "force0"));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(logistics->ForceMechList->Mechs.size(), force + 1);
    CHECK_EQ(logistics->MechList->Mechs.size(), storedBefore);
    CHECK(tabs.LabUnit() == again);
    tabs.Drop(MCLogisticsTabs::MCPlace::Force, logistics->ForceMechList->Mechs.size() - 1,
              MCLogisticsTabs::MCPlace::Stored);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(logistics->ForceMechList->Mechs.size(), force);
    CHECK_EQ(logistics->MechList->Mechs.size(), storedBefore + 1);
}

/// <summary>
/// A part's last copy sold, the part still picked: its SELL offers no more (no sale of none, no points for it, the count
/// never below none).
/// </summary>
TEST_CASE_ISOLATED("game: PURCHASING sells a part's last copy, then offers no more")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    constexpr int32_t Points = 200000;
    ResourcePoints = Points;
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Components);
    MCTestGame::RunFrame(FlowFrame);

    // One bought, then every copy owned sold, one at a time.
    const std::vector<std::shared_ptr<MCLogInventoryItem>> store = StoreParts();
    const auto stocked = std::ranges::find_if(store, [](const auto& item) { return item->Count >= 1; });
    REQUIRE(stocked != store.end());
    const uint8_t masterID = (*stocked)->MasterID;
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, static_cast<size_t>(stocked - store.begin()));
    tabs.PressDeal();
    tabs.DealConfirm();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(SpareCount(masterID) >= 1);

    while (SpareCount(masterID) > 0)
    {
        const std::optional<size_t> row = SpareRow(masterID);
        REQUIRE(row.has_value());
        tabs.Pick(MCLogisticsTabs::MCPlace::Stock, *row);
        tabs.Sell();
        REQUIRE(tabs.DealOpen());
        tabs.DealConfirm();
        MCTestGame::RunFrame(FlowFrame);
    }

    // SELL again: nothing to sell.
    const int32_t sold = ResourcePoints;
    tabs.Sell();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!tabs.DealOpen());
    CHECK_EQ(ResourcePoints, sold);
    CHECK_EQ(SpareCount(masterID), 0);
}

/// <summary>
/// PURCHASING fills its lists once for a click, once for a change marked elsewhere (MCDeploy::Changed: a teammate's
/// unit, a cheat, a refit window's answer) and not at all on a frame where nothing changed (WIP 14 filled them again the
/// frame after each click, from a walk of every unit, MechWarrior and part each frame).
/// </summary>
TEST_CASE_ISOLATED("game: PURCHASING fills its lists once a change, not again the next frame")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int SettleFrames = 3;
    const auto settle = []
    {
        for (int frame = 0; frame < SettleFrames; ++frame)
        {
            MCTestGame::RunFrame(FlowFrame);
        }
    };

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Components);
    settle();
    const size_t settled = tabs.Fills();
    settle();
    CHECK_EQ(tabs.Fills(), settled);

    // A click: filled once.
    REQUIRE(!StoreParts().empty());
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
    settle();
    CHECK_EQ(tabs.Fills(), settled + 1);

    // A change marked elsewhere, and the points changed: once each.
    MCDeploy::Changed();
    settle();
    CHECK_EQ(tabs.Fills(), settled + 2);
    ResourcePoints += 1;
    settle();
    CHECK_EQ(tabs.Fills(), settled + 3);
}

/// <summary>
/// PURCHASING's right button on a unit the player owns opens its sale, as on a store card the purchase (1998's): a
/// 'Mech bought into the INVENTORY's MECHS, its card's right button opens the sale window and it stays there; ENTER on
/// the card does the same.
/// </summary>
TEST_CASE_ISOLATED("game: PURCHASING's right button on an INVENTORY 'Mech opens its sale")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    constexpr int32_t Points = 200000;
    ResourcePoints = Points;
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    MCTestGame::RunFrame(FlowFrame);

    // A store 'Mech bought into the INVENTORY's MECHS.
    const std::shared_ptr<MCPurMech> purMech = logistics->PurMechList->Mechs.front();
    purMech->Variants[static_cast<size_t>(purMech->CurVariant)]->NumAvailable = 1;
    const std::vector<std::shared_ptr<MCLogMech>> before = logistics->MechList->Mechs;
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    tabs.DealConfirm();
    MCTestGame::RunFrame(FlowFrame);
    const std::vector<std::shared_ptr<MCLogMech>>& stored = logistics->MechList->Mechs;
    const auto bought =
        std::ranges::find_if(stored, [&before](const auto& mech) { return !std::ranges::contains(before, mech); });
    REQUIRE(bought != stored.end());
    const std::shared_ptr<MCLogMech> mech = *bought;
    const size_t force = logistics->ForceMechList->Mechs.size();
    CHECK_EQ(tabs.Stock(), MCLogisticsTabs::MCStock::Mechs);
    const std::string card = std::format("stored{}", bought - stored.begin());

    // Its card's right button, then ENTER on it: its sale each time; it stays in the INVENTORY.
    for (const bool keys : {false, true})
    {
        const MCTest::Scope scope{std::string(keys ? "enter" : "right button")};

        if (keys)
        {
            KeyOn(ElementOf(screen, card), SDL_SCANCODE_RETURN);
        }
        else
        {
            ClickOn(ElementOf(screen, card), SDL_BUTTON_RIGHT);
        }

        MCTestGame::RunFrame(FlowFrame);
        CHECK(tabs.DealOpen());
        CHECK_EQ(tabs.DealTitle(), std::string("Sell"));
        CHECK_EQ(logistics->ForceMechList->Mechs.size(), force);
        CHECK(std::ranges::contains(logistics->MechList->Mechs, mech));
        tabs.DealCancel();
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(!tabs.DealOpen());
    }
}

namespace
{
    /// <summary>The store's part of master component <paramref name="masterID"/>, or none where it lists none.</summary>
    std::shared_ptr<MCLogInventoryItem> StorePart(uint8_t masterID)
    {
        for (const std::shared_ptr<MCLogInventoryItem>& part : MCStore::ListedParts())
        {
            if (part->MasterID == masterID)
            {
                return part;
            }
        }

        return nullptr;
    }

    /// <summary>No spares of master component <paramref name="masterID"/> in the INVENTORY.</summary>
    void NoSpares(uint8_t masterID)
    {
        for (const std::shared_ptr<MCLogInventoryItem>& spare : GlobalLog()->ComponentInventory->Items)
        {
            if (spare->MasterID == masterID)
            {
                spare->Count = 0;
            }
        }
    }

    /// <summary>None of master component <paramref name="masterID"/> to be had: no spares, the store sold out.</summary>
    void NoneToBeHad(uint8_t masterID)
    {
        NoSpares(masterID);

        if (const std::shared_ptr<MCLogInventoryItem> part = StorePart(masterID); part != nullptr)
        {
            part->Count = 0;
        }
    }

    /// <summary>
    /// <paramref name="mech"/>'s first weapon with a copy (other than master component <paramref name="other"/>) the
    /// store has (<paramref name="sold"/>) or none of; none where it has no such weapon.
    /// </summary>
    std::shared_ptr<MCLogInventoryItem> WeaponOf(const MCLogMech& mech, bool sold, int32_t other = -1)
    {
        for (const std::shared_ptr<MCLogInventoryItem>& item : mech.Inventory->Items)
        {
            if (IsWeapon(ComponentForm(item->MasterID)) && !item->Stats.empty() && item->MasterID != other)
            {
                const std::shared_ptr<MCLogInventoryItem> part = StorePart(item->MasterID);

                if (sold == (part != nullptr && part->Count != 0))
                {
                    return item;
                }
            }
        }

        return nullptr;
    }

    /// <summary>A 'Mech's name as its card's first line says it.</summary>
    std::string CardName(const MCCampaignScreen& screen, const MCLogMech& mech)
    {
        const MCCampaignScreen::MCCard card = screen.UnitCard(mech, -1);
        return card.Who.empty() ? card.What : card.Who;
    }

    /// <summary>1998's refit question's words before and after its parts, and their buffer.</summary>
    constexpr uint32_t RefitHeadString = 0x54;
    constexpr uint32_t RefitFootString = 0x62;
    constexpr int32_t StringBuffer = 0xfe;
}

/// <summary>
/// REFIT ALL works only with a weapon, equipment or jammer damaged, as 1998's button (its CanRepairItems): with none, the
/// 'Mech stays in the drop; with one, it leaves it for the refit, on its window's REFIT where it has one.
/// </summary>
TEST_CASE_ISOLATED("game: the MECH BAY's REFIT ALL does nothing with nothing damaged")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::shared_ptr<MCLogMech> mech = logistics->ForceMechList->Mechs.front();

    // Every ready unit into the drop, the worked 'Mech among them.
    for (const std::shared_ptr<MCLogPart>& unit : MCDeploy::ReadyUnits())
    {
        // A unit too heavy for what is left stays out: only the worked 'Mech must be in.
        static_cast<void>(MCDeploy::Send(*unit, std::nullopt));
    }

    REQUIRE(mech->Deployed != 0);
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);
    REQUIRE(!MCMechBay::ItemsDamaged(*mech));
    tabs.RefitAll();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(mech->Deployed != 0);

    // A weapon damaged: REFIT ALL takes the 'Mech out of the drop to refit it.
    const auto weapon =
        std::ranges::find_if(mech->Inventory->Items, [](const auto& item)
                             { return IsWeapon(ComponentForm(item->MasterID)) && !item->Stats.empty(); });
    REQUIRE(weapon != mech->Inventory->Items.end());
    (*weapon)->Stats.front()->Hits = 1;
    REQUIRE(MCMechBay::ItemsDamaged(*mech));
    // None to be had: its window says it comes off, the 'Mech in the drop until REFIT.
    NoneToBeHad((*weapon)->MasterID);
    tabs.RefitAll();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(mech->Deployed != 0);
    REQUIRE(MCRmlDialogs::Shown());
    MCRmlDialogs::Dialog()->PressMain();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(mech->Deployed == 0);
}

/// <summary>
/// REFIT ALL's mended weapon counts on COMBAT EFFECTIVENESS at once, as a fit's does (1998's repair screen counted the
/// rating at each paint): a damaged weapon with a spare to replace it, refitted, puts the bar back where it stood whole
/// (WIP 14 left it at the damaged value until something else counted it).
/// </summary>
TEST_CASE_ISOLATED("game: the MECH BAY's REFIT ALL counts the mended weapon on COMBAT EFFECTIVENESS at once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogMech> mech = GlobalLog()->ForceMechList->Mechs.front();
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);
    REQUIRE(!MCMechBay::ItemsDamaged(*mech));
    const int32_t whole = mech->CalcBR();
    MCTestGame::RunFrame(FlowFrame);
    // Its row's COMBAT EFFECTIVENESS (the force's first).
    const std::string wholeBar = tabs.Rows().front().Rating;

    // A weapon damaged as a mission leaves it (its rating counted without it), a spare of it in the INVENTORY.
    const std::shared_ptr<MCLogInventoryItem> weapon = WeaponOf(*mech, true);
    REQUIRE(weapon != nullptr);
    REQUIRE(MasterComponentList[weapon->MasterID].BattleRating > 0);
    weapon->Stats.front()->Hits = 1;
    REQUIRE(mech->CalcBR() < whole);
    MCInventoryList& spares = *GlobalLog()->ComponentInventory;
    std::shared_ptr<MCLogInventoryItem> spare = spares.GetItemInfo(spares.GetIndexFromMasterID(weapon->MasterID));

    if (spare == nullptr)
    {
        spare = MCMechBay::AddSpare(weapon->MasterID);
    }

    spare->Count = 1;
    GlobalLog()->ReIndexInventory();
    // Changed here, as the mission's end does.
    MCDeploy::Changed();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.Rows().front().Rating != wholeBar);

    // REFIT ALL from the spare, at once (nothing to buy): the bar whole again.
    tabs.RefitAll();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!MCMechBay::ItemsDamaged(*mech));
    CHECK_EQ(mech->BattleRating, whole);
    CHECK_EQ(tabs.Rows().front().Rating, wholeBar);
}

/// <summary>
/// The 'MECH BAY's sliders repair and undo point by point as 1998's knobs (MCMechBay::MoveKnob, each move undone to where
/// the 'Mech arrived and repaired again to the knob's place): armour ten steps right repairs what ten of 1998's pixels
/// do, ten steps back refunds it all; short of points it stops where they run out; the engine a level a step; REPAIR ALL
/// the rest at 1998's prices.
/// </summary>
TEST_CASE_ISOLATED("game: the MECH BAY's sliders repair and undo point by point as 1998's knobs")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::shared_ptr<MCLogMech> mech = logistics->ForceMechList->Mechs.front();

    // It arrived 30 armour points short and its engine two levels down.
    ArriveDamaged(*mech);
    constexpr int32_t Points = 100000;
    ResourcePoints = Points;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);

    // 1998's knob: from where it arrived, a point each 61/total pixels.
    const int32_t total = MCMechBay::Points(mech->Armor, true);
    const int32_t arrived = MCMechBay::Points(mech->Armor, false);
    const int32_t start = KnobFor(arrived, total);
    const auto scale = static_cast<float>(61.0 / total);
    const auto wanted = static_cast<int32_t>(static_cast<double>(RepairSteps) / static_cast<double>(scale));
    CHECK_EQ(tabs.ArmorRepair().Knob, start);
    KeyOn(ElementOf(screen, "armor"), SDL_SCANCODE_RIGHT, RepairSteps);
    CHECK_EQ(tabs.ArmorRepair().Knob, start + RepairSteps);
    CHECK_EQ(MCMechBay::Points(mech->Armor, false), arrived + wanted);
    CHECK_EQ(ResourcePoints, Points - wanted * logistics->ArmorCost);
    Shot("mechbay_repair");

    // Back to where it arrived: every point refunded.
    KeyOn(ElementOf(screen, "armor"), SDL_SCANCODE_LEFT, RepairSteps);
    CHECK_EQ(MCMechBay::Points(mech->Armor, false), arrived);
    CHECK_EQ(ResourcePoints, Points);
    // Not past where it arrived.
    KeyOn(ElementOf(screen, "armor"), SDL_SCANCODE_LEFT);
    CHECK_EQ(tabs.ArmorRepair().Knob, start);
    CHECK_EQ(ResourcePoints, Points);

    // Short of points: as far as they go, the knob where they ran out.
    constexpr int32_t Affordable = 3;
    ResourcePoints = logistics->ArmorCost * Affordable + 1;
    KeyOn(ElementOf(screen, "armor"), SDL_SCANCODE_RIGHT, RepairSteps);
    CHECK_EQ(MCMechBay::Points(mech->Armor, false), arrived + Affordable);
    CHECK_EQ(ResourcePoints, 1);
    CHECK_EQ(tabs.ArmorRepair().Knob,
             static_cast<int32_t>(static_cast<double>(Affordable) * static_cast<double>(scale) + start));
    KeyOn(ElementOf(screen, "armor"), SDL_SCANCODE_LEFT, RepairSteps);
    CHECK_EQ(ResourcePoints, logistics->ArmorCost * Affordable + 1);

    // The engine: a level a step, each at the engine's cost, and back.
    ResourcePoints = Points;
    KeyOn(ElementOf(screen, "engine"), SDL_SCANCODE_RIGHT);
    CHECK_EQ(MCMechBay::EngineOf(*mech)->Hits, ArrivedEngineHits - 1);
    CHECK_EQ(ResourcePoints, Points - logistics->EngineCost);
    KeyOn(ElementOf(screen, "engine"), SDL_SCANCODE_RIGHT);
    CHECK_EQ(MCMechBay::EngineOf(*mech)->Hits, 0);
    KeyOn(ElementOf(screen, "engine"), SDL_SCANCODE_LEFT, 2);
    CHECK_EQ(MCMechBay::EngineOf(*mech)->Hits, ArrivedEngineHits);
    CHECK_EQ(ResourcePoints, Points);

    // REPAIR ALL: the engine, the structure and the armour whole at their prices.
    ClickOn(OnRow(screen, "force0", ".repair"));
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(MCMechBay::Points(mech->Armor, false), total);
    CHECK_EQ(MCMechBay::EngineOf(*mech)->Hits, 0);
    CHECK_EQ(ResourcePoints, Points - ArrivedShort * logistics->ArmorCost - ArrivedEngineHits * logistics->EngineCost);
}

/// <summary>
/// Port-only (F149, F159): a mission begun lets go of the pictures its planning drew: every state of damage a repair knob
/// passed in the 'MECH BAY, and its map, the briefing's and then the loading screen's. RmlUi kept each until the game
/// quit, about 2 MB a state and 7.5 MB a map in HD, in memory and again on the card.
/// </summary>
TEST_CASE_ISOLATED("game: a mission begun lets go of its map and of every damage state the MECH BAY drew")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    const std::string map = screen.MapSource();
    REQUIRE(!map.empty());
    const std::shared_ptr<MCLogMech> mech = GlobalLog()->ForceMechList->Mechs.front();
    ArriveDamaged(*mech);
    ResourcePoints = MCMechBay::Points(mech->Armor, true) * GlobalLog()->ArmorCost;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    screen.Logistics().Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(screen.Logistics().LabUnit() == mech);
    const MCRmlMenus& menus = MCRmlMenus::Running()->get();
    const size_t before = menus.PicturesKept();
    std::set<std::string> states{MCClassicParts::DiagramSource(*mech)};

    for (int32_t step = 0; step < RepairSteps; ++step)
    {
        KeyOn(ElementOf(screen, "armor"), SDL_SCANCODE_RIGHT);
        states.insert(MCClassicParts::DiagramSource(*mech));
    }

    REQUIRE(states.size() > 1);
    CHECK_EQ(menus.PicturesKept(), before + states.size() - 1);

    // Another 'Mech dropped: the damaged one's engine keeps it home.
    const std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
    const auto fit = std::ranges::find_if(ready, [](const std::shared_ptr<MCLogPart>& unit)
                                          { return MCDeploy::CantDrop(*unit) == MCDeploy::MCRefusal::None; });
    REQUIRE(fit != ready.end());
    REQUIRE(MCDeploy::Lift(**fit) == MCDeploy::MCRefusal::None);
    REQUIRE(MCDeploy::Place(**fit, 0) == MCDeploy::MCRefusal::None);
    Mission()->RequestScenario(Mission()->Scenarios.front());
    REQUIRE(MCTestGame::CampaignScenarioStarts());

    // (RmlUi says whether it had one to let go of.)
    for (const std::string& state : states)
    {
        const MCTest::Scope scope(state);
        CHECK(!Rml::ReleaseTexture(state));
    }

    CHECK(!Rml::ReleaseTexture(map));
}

namespace
{
    /// <summary>The structure points the knobs' test's 'Mech arrived short, and the steps its slider takes each way.</summary>
    constexpr int32_t ArrivedStructureShort = 10;
    constexpr int32_t StructureSteps = 3;

    /// <summary>Where slider <paramref name="id"/> of <paramref name="screen"/> draws its knob: its value.</summary>
    int32_t ShownKnob(const MCCampaignScreen& screen, const std::string& id)
    {
        const std::string value = ElementOf(screen, id).GetAttribute<Rml::String>("value", "");
        REQUIRE(!value.empty());
        return static_cast<int32_t>(std::lround(std::stod(value)));
    }

    /// <summary>
    /// Slider <paramref name="id"/> moved by <paramref name="key"/> <paramref name="steps"/> times, its knob drawn where
    /// the 'MECH BAY's model has it after each (<paramref name="knob"/>).
    /// </summary>
    void StepAndCheckKnob(MCCampaignScreen& screen, const std::string& id, SDL_Scancode key, int32_t steps,
                          const std::function<int32_t()>& knob)
    {
        for (int32_t step = 0; step < steps; ++step)
        {
            KeyOn(ElementOf(screen, id), key);
            const MCTest::Scope scope(
                std::format("{} after {} steps {}", id, step + 1, key == SDL_SCANCODE_LEFT ? "left" : "right"));
            CHECK_EQ(ShownKnob(screen, id), knob());
        }
    }
}

/// <summary>
/// The 'MECH BAY's internal structure and engine sliders draw their knobs where each move leaves them, to the left as to
/// the right: after every step, each slider's value (where RmlUi draws its knob) is the model's knob. 1998's structure
/// and engine knobs, dragged left, were drawn again only after the repair (gone with the 1998 screens).
/// </summary>
TEST_CASE_ISOLATED("game: the MECH BAY's structure and engine sliders draw their knobs where each move leaves them")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogMech> mech = GlobalLog()->ForceMechList->Mechs.front();

    // It arrived damaged as the sliders' test has it, and its internal structure short too (each location keeps a point).
    ArriveDamaged(*mech);
    int32_t missing = ArrivedStructureShort;

    for (size_t location = 0; location < mech->Internals.size(); location++)
    {
        MCLogMech::ArmorPoints& internal = mech->Internals[location];
        const auto taken = static_cast<uint8_t>(std::min<int32_t>(std::max(internal.CurArmor - 1, 0), missing));
        internal.CurArmor = static_cast<uint8_t>(internal.CurArmor - taken);
        missing -= taken;
        mech->Arrived.Internals[location] = internal.CurArmor;
    }

    REQUIRE_EQ(missing, 0);
    MCMechBay::PlaceKnobs(*mech);
    constexpr int32_t Points = 100000;
    ResourcePoints = Points;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);

    // The structure: right, then back left to where it arrived.
    const auto structure = [&tabs] { return tabs.StructureRepair().Knob; };
    const int32_t structureStart = structure();
    CHECK_EQ(ShownKnob(screen, "structure"), structureStart);
    StepAndCheckKnob(screen, "structure", SDL_SCANCODE_RIGHT, StructureSteps, structure);
    CHECK(structure() > structureStart);
    StepAndCheckKnob(screen, "structure", SDL_SCANCODE_LEFT, StructureSteps, structure);
    CHECK_EQ(structure(), structureStart);

    // The engine: a level right each step, then back.
    const auto engine = [&tabs] { return tabs.EngineRepair().Knob; };
    const int32_t engineStart = engine();
    CHECK_EQ(ShownKnob(screen, "engine"), engineStart);
    StepAndCheckKnob(screen, "engine", SDL_SCANCODE_RIGHT, ArrivedEngineHits, engine);
    CHECK_EQ(engine(), engineStart + ArrivedEngineHits);
    StepAndCheckKnob(screen, "engine", SDL_SCANCODE_LEFT, ArrivedEngineHits, engine);
    CHECK_EQ(engine(), engineStart);
    CHECK_EQ(ResourcePoints, Points);
}

/// <summary>
/// Port-only (the Astra review of 0.9.2's menus): a MECH BAY slider moved where the 'Mech can't go (no points, below
/// where it arrived) is drawn back where it stands, though nothing changed (RmlUi left it where it was moved); and one
/// keeping the keys' focus as E goes to BRIEFING, which hides it, repairs nothing by BRIEFING's arrows (it spent points
/// and took the 'Mech out of the drop), the focus going to BRIEFING's own.
/// </summary>
TEST_CASE_ISOLATED("game: a MECH BAY slider refused is drawn back, and one hidden by BRIEFING repairs nothing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogMech> mech = GlobalLog()->ForceMechList->Mechs.front();
    ArriveDamaged(*mech);
    ResourcePoints = 0;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);

    // No points: refused, drawn back. Below where it arrived: the same.
    const int32_t arrived = tabs.ArmorRepair().Knob;
    REQUIRE_EQ(ShownKnob(screen, "armor"), arrived);
    KeyOn(ElementOf(screen, "armor"), SDL_SCANCODE_RIGHT);
    CHECK_EQ(tabs.ArmorRepair().Knob, arrived);
    CHECK_EQ(ShownKnob(screen, "armor"), arrived);
    KeyOn(ElementOf(screen, "armor"), SDL_SCANCODE_LEFT);
    CHECK_EQ(tabs.ArmorRepair().Knob, arrived);
    CHECK_EQ(ShownKnob(screen, "armor"), arrived);

    // Points to spend, the slider keeping the focus, E to BRIEFING, then its arrows.
    constexpr int32_t Points = 100000;
    ResourcePoints = Points;
    const int32_t armorPoints = MCMechBay::Points(mech->Armor, false);
    ElementOf(screen, "armor").Focus(true);
    MCScreenInput::RealKey(SDL_SCANCODE_E);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(screen.Tab() == MCCampaignScreen::MCTab::Briefing);
    CHECK(!tabs.FocusInRows());
    const Rml::Element* focus = screen.Layer().Context().GetFocusElement();
    REQUIRE(focus != nullptr);
    CHECK_EQ(focus->GetId(), std::string("ready0"));

    for (int32_t press = 0; press < RepairSteps; ++press)
    {
        MCScreenInput::RealKey(SDL_SCANCODE_RIGHT);
        MCTestGame::RunFrame(FlowFrame);
    }

    CHECK_EQ(ResourcePoints, Points);
    CHECK_EQ(MCMechBay::Points(mech->Armor, false), armorPoints);
}

/// <summary>
/// A right-click in a 'Mech's payload in MODERN's 'MECH BAY never sends the 'Mech to the INVENTORY, as in CLASSIC and
/// 1998: on a component it takes that one out, the 'Mech picked or not, and beside the components it does nothing. Around
/// the repair bars it does nothing either; the 'Mech's name, rating and picture send it, and the bottom line says which.
/// </summary>
TEST_CASE_ISOLATED("game: a right-click in a 'Mech's payload never sends the 'Mech out of the force, MODERN")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::vector<std::shared_ptr<MCLogMech>>& force = GlobalLog()->ForceMechList->Mechs;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(force.size() >= 2);
    const std::vector<std::shared_ptr<MCLogMech>> before = force;
    REQUIRE(tabs.LabUnit() == before[0]);
    const auto fitted = [](const std::shared_ptr<MCLogMech>& mech) { return MCMechBay::FittedCopies(*mech).size(); };
    const auto rightClick = [&screen](const std::string& row, const std::string& selector)
    {
        ClickOn(OnRow(screen, row, selector), SDL_BUTTON_RIGHT);
        MCTestGame::RunFrame(FlowFrame);
    };

    const auto rightHint = [&screen](const std::string& row, const std::string& selector)
    {
        const Rml::Vector2f at = Middle(OnRow(screen, row, selector));
        MCScreenInput::PixelMove(at.x, at.y, FlowFrame);
        MCTestGame::RunFrame(FlowFrame);
        const Rml::Element* words = screen.Document()->get().QuerySelector(".hints .mouse-hints");
        REQUIRE(words != nullptr);
        return words->GetInnerRML();
    };

    constexpr std::string_view SendsIt = "Into the inventory";
    constexpr std::string_view TakesOut = "Take out";
    // A component's line, its group's heading and the free line having no tons.
    const std::string ComponentLine = ".pline .t";

    // A component on the picked 'Mech, which leaves its payload a free line.
    const size_t worked = fitted(before[0]);
    REQUIRE(worked >= 2);
    CHECK(rightHint("force0", ComponentLine).contains(TakesOut));
    rightClick("force0", ComponentLine);
    CHECK(force == before);
    CHECK_EQ(fitted(before[0]), worked - 1);

    // Beside the components, on the picked 'Mech and on another.
    for (const std::string row : {"force0", "force1"})
    {
        for (const std::string beside :
             {".phead", ".pline.sub", ".pline.open", ".u-payload > .meter", ".u-repairs .uline"})
        {
            const MCTest::Scope scope{row + " " + beside};

            if (ElementOf(screen, row).QuerySelector(beside) == nullptr)
            {
                // A 'Mech with every ton used has no free line.
                CHECK(beside == ".pline.open");
                continue;
            }

            CHECK(!rightHint(row, beside).contains(SendsIt));
            const size_t parts = fitted(before[0]) + fitted(before[1]);
            rightClick(row, beside);
            CHECK(force == before);
            CHECK_EQ(fitted(before[0]) + fitted(before[1]), parts);
            CHECK(tabs.LabUnit() == before[0]);
        }
    }

    // A component on the 'Mech not picked: that one out into the INVENTORY, its 'Mech the one worked on.
    const std::vector<MCMechBay::MCFittedCopy> others = MCMechBay::FittedCopies(*before[1]);
    REQUIRE(others.size() >= 2);
    const uint8_t masterID = others[0].Item->MasterID;
    const int32_t spares = SpareCount(masterID);
    const float used = before[1]->UsedTonnage;
    CHECK(rightHint("force1", ComponentLine).contains(TakesOut));
    rightClick("force1", ComponentLine);
    CHECK(force == before);
    CHECK_EQ(fitted(before[1]), others.size() - 1);
    CHECK_EQ(SpareCount(masterID), spares + 1);
    CHECK(before[1]->UsedTonnage < used);
    CHECK(tabs.LabUnit() == before[1]);
    // And the next, on the 'Mech now picked.
    rightClick("force1", ComponentLine);
    CHECK(force == before);
    CHECK_EQ(fitted(before[1]), others.size() - 2);

    // Its name, its rating and its picture send it, picked or not.
    for (const std::string sends : {".u-name", ".ce-up", ".u-well"})
    {
        const MCTest::Scope scope{sends};
        const std::shared_ptr<MCLogMech> last = force.back();
        const std::string row = std::format("force{}", force.size() - 1);
        CHECK(rightHint(row, sends).contains(SendsIt));
        rightClick(row, sends);
        CHECK(!std::ranges::contains(force, last));
        CHECK(std::ranges::contains(GlobalLog()->MechList->Mechs, last));
    }
}

/// <summary>
/// A drag in MODERN's 'MECH BAY lifts what's under the press, as in CLASSIC: a component off a 'Mech not picked is that
/// component, its 'Mech picked as it lifts; beside a payload's components and around the repair bars nothing lifts, and the
/// press picks the 'Mech as a click does. The 'Mech lifts by its name and its picture.
/// </summary>
TEST_CASE_ISOLATED("game: a component dragged off a 'Mech not picked leaves the 'Mech in the force, MODERN")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::vector<std::shared_ptr<MCLogMech>>& force = GlobalLog()->ForceMechList->Mechs;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(force.size() >= 2);
    const std::vector<std::shared_ptr<MCLogMech>> before = force;
    const auto fitted = [&before] { return MCMechBay::FittedCopies(*before[1]).size(); };
    const size_t parts = fitted();
    REQUIRE(parts >= 2);
    const Rml::Element& inventory = ElementOf(screen, "inventory");
    const auto pickFirst = [&]
    {
        tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(tabs.LabUnit() == before[0]);
    };

    // Beside the components and around the repair bars: nothing in the hand, the 'Mech picked as it's let go.
    for (const std::string beside : {".phead", ".pline.sub", ".u-repairs .uline"})
    {
        const MCTest::Scope scope{beside};
        pickFirst();
        DragTo(OnRow(screen, "force1", beside), inventory, false);
        CHECK(!screen.Document()->get().QuerySelector(".lifted"));
        const Rml::Vector2f end = Middle(inventory);
        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, end.x, end.y, MCRemadeTest::MouseFrame);
        MCTestGame::RunFrame(FlowFrame);
        CHECK(force == before);
        CHECK_EQ(fitted(), parts);
        CHECK(tabs.LabUnit() == before[1]);
    }

    // A component, let go where it goes back: still the 'Mech's, which is picked.
    pickFirst();
    DragTo(OnRow(screen, "force1", ".pline .t"), OnRow(screen, "force1", ".u-name"));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(force == before);
    CHECK_EQ(fitted(), parts);
    CHECK(tabs.LabUnit() == before[1]);

    // And on the INVENTORY: the component goes there, the 'Mech stays.
    pickFirst();
    const uint8_t masterID = MCMechBay::FittedCopies(*before[1])[0].Item->MasterID;
    const int32_t spares = SpareCount(masterID);
    DragTo(OnRow(screen, "force1", ".pline .t"), inventory);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(force == before);
    CHECK_EQ(fitted(), parts - 1);
    CHECK_EQ(SpareCount(masterID), spares + 1);
    CHECK(tabs.LabUnit() == before[1]);

    // The 'Mech itself, by its name.
    DragTo(OnRow(screen, "force1", ".u-name"), inventory);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!std::ranges::contains(force, before[1]));
    CHECK(std::ranges::contains(GlobalLog()->MechList->Mechs, before[1]));
}

/// <summary>
/// The 'MECH BAY moves parts and MechWarriors as 1998's drags: a fitted part taken out by the right button goes to the
/// INVENTORY, its tons freed; ENTER on its INVENTORY card fits it back; a part too heavy is dim with its reason and
/// stays; the MechWarrior out by the right button joins the INVENTORY's MechWarriors and boards again by its card.
/// </summary>
TEST_CASE_ISOLATED("game: the MECH BAY fits and takes out parts and moves MechWarriors as 1998's drags")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::shared_ptr<MCLogMech> mech = logistics->ForceMechList->Mechs.front();
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Components);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);
    REQUIRE(!tabs.FittedRows().empty());

    // The first fitted part out: to the spares, its tons freed.
    const std::string name = tabs.FittedRows()[0].Name;
    const auto item = std::ranges::find(mech->Inventory->Items, name, &MCLogInventoryItem::Name);
    REQUIRE(item != mech->Inventory->Items.end());
    const uint8_t masterID = (*item)->MasterID;
    const int32_t spares = SpareCount(masterID);
    const float used = mech->UsedTonnage;
    const size_t fitted = tabs.FittedRows().size();
    ClickOn(ElementOf(screen, "fit0"), SDL_BUTTON_RIGHT);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(SpareCount(masterID), spares + 1);
    CHECK_EQ(tabs.FittedRows().size(), fitted - 1);
    CHECK(mech->UsedTonnage < used);

    // ENTER on its INVENTORY card fits it back.
    const std::optional<size_t> row = SpareRow(masterID);
    REQUIRE(row.has_value());
    REQUIRE(*row < tabs.StockGoods().size());
    CHECK(!tabs.StockGoods()[*row].Off);
    Rml::ElementList cards;
    screen.Document()->get().GetElementById("inventory")->GetElementsByTagName(cards, "div");
    const auto card = std::ranges::find_if(cards, [&row](const Rml::Element* element)
                                           { return element->GetId() == std::format("stock{}", *row); });
    REQUIRE(card != cards.end());
    KeyOn(**card, SDL_SCANCODE_RETURN);
    CHECK_EQ(SpareCount(masterID), spares);
    CHECK_EQ(tabs.FittedRows().size(), fitted);
    CHECK_EQ(mech->UsedTonnage, used);
    Shot("mechbay_parts");

    // The MechWarrior out: into the INVENTORY's MechWarriors; its card boards the 'Mech again.
    const size_t pilots = logistics->WarriorList->Warriors.size();
    REQUIRE(mech->PilotIndex >= 0);
    ClickOn(OnRow(screen, "force0", ".photo"), SDL_BUTTON_RIGHT);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(mech->PilotIndex < 0);
    // Its card and the lab show no MechWarrior (not the list's first): the card its name over NO PILOT, an empty seat.
    REQUIRE(!tabs.ForceCards().empty());
    CHECK(tabs.ForceCards()[0].Unpiloted);
    CHECK_EQ(tabs.ForceCards()[0].Who + " " + tabs.ForceCards()[0].Letter, mech->FileName);
    CHECK_EQ(tabs.ForceCards()[0].What, std::string("No pilot"));
    REQUIRE_EQ(logistics->WarriorList->Warriors.size(), pilots + 1);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(tabs.StockGoods().size(), pilots + 1);
    CHECK(!tabs.StockGoods()[0].Off);
    Shot("mechbay_pilots");
    tabs.Send(MCLogisticsTabs::MCPlace::Stock, 0);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(mech->PilotIndex >= 0);
    CHECK_EQ(logistics->WarriorList->Warriors.size(), pilots);
}

namespace
{
    /// <summary>Enough resource points for every repair the cards' tests make.</summary>
    constexpr int32_t RepairPoints = 100000;
    /// <summary>A whole 'Mech's condition bar with an unhurt MechWarrior aboard (percent).</summary>
    constexpr int WholeCondition = 100;
    /// <summary>The armour a mission leaves the cards' tests' 'Mech: one part in this many.</summary>
    constexpr uint8_t ArmorLeftShare = 2;

    /// <summary>
    /// <paramref name="mech"/> as a mission might leave it: half its armour in every location (each location's outline
    /// coloured, its condition bar short), as it arrived, its knobs placed there.
    /// </summary>
    void HalveArmor(MCLogMech& mech)
    {
        for (size_t location = 0; location < mech.Armor.size(); location++)
        {
            MCLogMech::ArmorPoints& armor = mech.Armor[location];
            armor.CurArmor = static_cast<uint8_t>(armor.MaxArmor / ArmorLeftShare);
            mech.Arrived.Armor[location] = armor.CurArmor;
        }

        MCMechBay::PlaceKnobs(mech);
    }

    /// <summary>The MechWarrior aboard <paramref name="mech"/>, if any.</summary>
    std::shared_ptr<MCLogWarrior> PilotOf(const MCLogMech& mech)
    {
        std::shared_ptr<MCLogWarrior> warrior;

        if (mech.PilotIndex >= 0)
        {
            GlobalLog()->AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, warrior);
        }

        return warrior;
    }

    /// <summary>The INVENTORY's card of the spare <paramref name="warrior"/> (its MechWarriors shown): its index.</summary>
    size_t WarriorCard(const std::shared_ptr<MCLogWarrior>& warrior)
    {
        const std::vector<std::shared_ptr<MCLogWarrior>>& spares = GlobalLog()->WarriorList->Warriors;
        const auto found = std::ranges::find(spares, warrior);
        REQUIRE(found != spares.end());
        return static_cast<size_t>(found - spares.begin());
    }
}

/// <summary>
/// A 'Mech's card shows its condition as the 'Mech stands (1998's 'MECH BAY worked it out each time its rows drew it):
/// its armour halved, its bar short and yellow once its MechWarrior boards again; REPAIR ALL makes it whole, and its FORCE
/// card's bar whole and green at once, not only once it leaves the force and comes back.
/// </summary>
TEST_CASE_ISOLATED("game: the MECH BAY's REPAIR ALL shows on the 'Mech's card at once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogMech> mech = GlobalLog()->ForceMechList->Mechs.front();
    const std::shared_ptr<MCLogWarrior> pilot = PilotOf(*mech);
    REQUIRE(pilot != nullptr);
    REQUIRE_EQ(pilot->Wounds, 0.0f);
    REQUIRE(!MCMechBay::ItemsDamaged(*mech));
    ResourcePoints = RepairPoints;
    HalveArmor(*mech);
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);

    // Its MechWarrior out (its row's photo) and back in by the right button: the bar as the damage leaves it.
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, 0);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    MCTestGame::RunFrame(FlowFrame);
    tabs.Send(MCLogisticsTabs::MCPlace::Stock, WarriorCard(pilot));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(PilotOf(*mech) == pilot);
    REQUIRE(!tabs.ForceCards().empty());
    CHECK_EQ(tabs.ForceCards()[0].Shade, std::string("worn"));
    CHECK(tabs.ForceCards()[0].Condition < WholeCondition);

    // REPAIR ALL: whole, its card's bar with it.
    ClickOn(OnRow(screen, "force0", ".repair"));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!MCMechBay::StructureDamaged(*mech));
    CHECK_EQ(tabs.ForceCards()[0].Condition, WholeCondition);
    CHECK_EQ(tabs.ForceCards()[0].Shade, std::string("ok"));
}

/// <summary>
/// The keys on a FORCE row's own controls are the controls': Enter and Space on its REPAIR ALL repair the 'Mech, as a
/// click does, and on a slider do nothing; the 'Mech stays in the force. They were the row's: Enter sent the 'Mech to the
/// INVENTORY.
/// </summary>
TEST_CASE_ISOLATED("game: Enter on the MECH BAY's REPAIR ALL repairs the 'Mech, and never sends it out of the force")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::vector<std::shared_ptr<MCLogMech>> force = GlobalLog()->ForceMechList->Mechs;
    const std::shared_ptr<MCLogMech> mech = force.front();
    ResourcePoints = RepairPoints;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);

    for (const SDL_Scancode key : {SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER, SDL_SCANCODE_SPACE})
    {
        const MCTest::Scope scope{SDL_GetScancodeName(key)};
        HalveArmor(*mech);
        MCDeploy::Changed();
        MCTestGame::RunFrame(FlowFrame);
        KeyOn(OnRow(screen, "force0", ".repair"), key);
        CHECK(!MCMechBay::StructureDamaged(*mech));
        REQUIRE(GlobalLog()->ForceMechList->Mechs == force);
        KeyOn(ElementOf(screen, "armor"), key);
        REQUIRE(GlobalLog()->ForceMechList->Mechs == force);
    }

    // The row's own: Enter still sends its 'Mech to the INVENTORY.
    KeyOn(ElementOf(screen, "force0"), SDL_SCANCODE_RETURN);
    CHECK(!std::ranges::contains(GlobalLog()->ForceMechList->Mechs, mech));
}

/// <summary>
/// BRIEFING's picked 'Mech's row as CLASSIC's block (the user's, 14 Dec: "the outline like classic", "the 11m line",
/// "refit all / repair all ... greyed out ... even when its not needed"): 1998's outline in its damage's shades and its
/// height line, butted, inside the well; REFIT ALL and REPAIR ALL always there, greyed with nothing to mend and a click
/// on them nothing; with its armour halved, REPAIR ALL lit and its click repairs the 'Mech shown, as the 'MECH BAY's;
/// laid out at every window the players' reports name.
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING's 'Mech row draws 1998's outline and height line, REFIT ALL and REPAIR ALL greyed")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(screen.FootRow().size(), size_t{1});
    REQUIRE(screen.FootRow().front().Mech);
    CHECK(screen.FootRow().front().Diagram.contains(MCRmlArt::ClassicDiagramScheme));
    CHECK(screen.FootRow().front().Height.contains("lscdsm"));

    // The outline and its height line side by side in the well, the line right of the outline.
    Rml::Element& well = OnRow(screen, "bf-foot", ".u-well");
    Rml::Element& outline = OnRow(screen, "bf-foot", ".u-diagram");
    Rml::Element& height = OnRow(screen, "bf-foot", ".u-height");
    const auto left = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).x; };
    const auto right = [&left](Rml::Element& element)
    { return left(element) + element.GetBox().GetSize(Rml::BoxArea::Border).x; };
    CHECK(right(outline) <= left(height));
    CHECK(left(well) <= left(outline));
    CHECK(right(height) <= right(well));

    // Nothing to mend: both there, greyed, a click nothing.
    const std::vector<std::shared_ptr<MCLogMech>>& force = GlobalLog()->ForceMechList->Mechs;
    REQUIRE(std::ranges::none_of(force, [](const auto& mech) { return MCMechBay::StructureDamaged(*mech); }));
    ResourcePoints = RepairPoints;
    CHECK(OnRow(screen, "bf-foot", ".refit").IsClassSet("dark"));
    CHECK(OnRow(screen, "bf-foot", ".repair").IsClassSet("dark"));
    const std::shared_ptr<MCLogPart> worked = screen.Logistics().LabUnit();
    ClickOn(OnRow(screen, "bf-foot", ".repair"));
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(ResourcePoints, RepairPoints);
    // Nor the 'MECH BAY's pick moved.
    CHECK(screen.Logistics().LabUnit() == worked);

    // Every force 'Mech's armour halved: REPAIR ALL lit, its click the shown 'Mech's alone; REFIT ALL still greyed.
    for (const std::shared_ptr<MCLogMech>& mech : force)
    {
        HalveArmor(*mech);
    }

    MCDeploy::Changed();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(OnRow(screen, "bf-foot", ".refit").IsClassSet("dark"));
    REQUIRE(!OnRow(screen, "bf-foot", ".repair").IsClassSet("dark"));
    ClickOn(OnRow(screen, "bf-foot", ".repair"));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(ResourcePoints < RepairPoints);
    CHECK_EQ(std::ranges::count_if(force, [](const auto& mech) { return MCMechBay::StructureDamaged(*mech); }),
             static_cast<std::ptrdiff_t>(force.size()) - 1);
    CHECK(OnRow(screen, "bf-foot", ".repair").IsClassSet("dark"));
    CheckLaidOut(MCRmlMenus::Running()->get(), "briefing mech row");
    ShotWide("briefing_mech_row");
}

/// <summary>
/// BRIEFING's REPAIR ALL and REFIT ALL mend the 'Mech they mended last after PURCHASING was shown too (one a mission or a
/// part taken off damaged again): lit, their click did nothing, the 'MECH BAY's sliders gone as PURCHASING was filled.
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING's REPAIR ALL and REFIT ALL mend the same 'Mech again after PURCHASING")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    ResourcePoints = RepairPoints;
    const std::vector<std::shared_ptr<MCLogMech>>& force = GlobalLog()->ForceMechList->Mechs;
    const auto shown = std::ranges::find_if(force, [&screen](const auto& in) { return in == screen.PickedUnit(); });
    REQUIRE(shown != force.end());
    const std::shared_ptr<MCLogMech> mech = *shown;
    const auto repair = [&screen, &mech]
    {
        HalveArmor(*mech);
        MCDeploy::Changed();
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(!OnRow(screen, "bf-foot", ".repair").IsClassSet("dark"));
        ClickOn(OnRow(screen, "bf-foot", ".repair"));
        MCTestGame::RunFrame(FlowFrame);
        return !MCMechBay::StructureDamaged(*mech);
    };

    REQUIRE(repair());
    REQUIRE(screen.Logistics().LabUnit() == mech);
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(repair());

    // A weapon damaged with none to be had: REFIT ALL's window says it comes off.
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    const std::shared_ptr<MCLogInventoryItem> weapon = WeaponOf(*mech, true);
    REQUIRE(weapon != nullptr);
    weapon->Stats.front()->Hits = 1;
    NoneToBeHad(weapon->MasterID);
    MCDeploy::Changed();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!OnRow(screen, "bf-foot", ".refit").IsClassSet("dark"));
    ClickOn(OnRow(screen, "bf-foot", ".refit"));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(MCRmlDialogs::Shown());
}

/// <summary>
/// MODERN's PURCHASING and 'MECH BAY draw a 'Mech as 1998's outline, as CLASSIC's do (the user's, 14 Dec: "the outline
/// view on purchasing and mech bay too, just like classic"): a store 'Mech's well's picture, whole, its height line
/// beside it; a force 'Mech's row in its damage's shades. Where CLASSIC draws the filled 'Mech, so does MODERN (the
/// user's, 14 Dec: "When in doubt, just look at classic and replicate its style"): the store's small picture, the buy
/// window's.
/// </summary>
TEST_CASE_ISOLATED("game: MODERN's PURCHASING and MECH BAY draw a 'Mech as 1998's outline")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const auto outline = [](const std::string& picture) { return picture.contains(MCRmlArt::ClassicDiagramScheme); };
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!tabs.StoreGoods().empty());

    for (const MCLogisticsTabs::MCGood& good : tabs.StoreGoods())
    {
        // Its small picture filled (the user's, 14 Dec: "the little icon should be the filled in version").
        CHECK(!outline(good.Picture));
        CHECK(outline(good.Diagram));
        CHECK(good.Height.contains("lscdsm"));
    }

    // The buy window's, on the first 'Mech put in stock (the first mission's are sold out).
    MCPurMech& first = *GlobalLog()->PurMechList->Mechs.front();
    first.Variants[static_cast<size_t>(std::max(first.CurVariant, 0))]->NumAvailable = 1;
    ResourcePoints = ShotPoints;
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, FirstInStore(tabs));
    MCTestGame::RunFrame(FlowFrame);
    tabs.PressDeal();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.DealOpen());
    // Filled, as CLASSIC's buy window draws it.
    CHECK(!outline(tabs.DealPicture()));
    tabs.DealCancel();

    // The 'MECH BAY's force rows.
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!tabs.Rows().empty());
    CHECK(outline(tabs.Rows().front().Diagram));
    CHECK(tabs.Rows().front().Height.contains("lscdsm"));
    ShotWide("mechbay_outline");
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    ShotWide("purchase_outline");
}

/// <summary>
/// BRIEFING's READY AREA shows each unit as the other tabs left it, with no unit moved in the drop: a 'Mech damaged after the
/// screen showed has its card on BRIEFING as on the 'MECH BAY (its outline coloured, its bar short); repaired there by
/// REPAIR ALL, its READY AREA card whole at once.
/// </summary>
TEST_CASE_ISOLATED("game: BRIEFING's READY AREA shows a 'Mech as the MECH BAY left it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogMech> mech = GlobalLog()->ForceMechList->Mechs.front();
    REQUIRE(PilotOf(*mech) != nullptr);
    ResourcePoints = RepairPoints;
    const auto readyCard = [&screen, &mech]
    {
        const std::vector<std::shared_ptr<MCLogPart>> units = MCDeploy::ReadyUnits();
        const auto at = std::ranges::find(units, std::static_pointer_cast<MCLogPart>(mech));
        REQUIRE(at != units.end());
        const auto card = static_cast<size_t>(at - units.begin());
        REQUIRE(card < screen.ReadyCards().size());
        return screen.ReadyCards()[card];
    };

    // Damaged after the screen showed: BRIEFING shows it as the 'MECH BAY does.
    HalveArmor(*mech);
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);
    REQUIRE(!tabs.ForceCards().empty());
    const MCCampaignScreen::MCCard damaged = tabs.ForceCards()[0];
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(readyCard().Outline, damaged.Outline);
    CHECK_EQ(readyCard().Condition, damaged.Condition);

    // REPAIR ALL on the 'MECH BAY: whole in READY AREA at once.
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);
    ClickOn(OnRow(screen, "force0", ".repair"));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!MCMechBay::StructureDamaged(*mech));
    const MCCampaignScreen::MCCard repaired = tabs.ForceCards()[0];
    REQUIRE(repaired.Outline != damaged.Outline);
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(readyCard().Outline, repaired.Outline);
    CHECK_EQ(readyCard().Condition, repaired.Condition);
    CHECK_EQ(readyCard().Shade, repaired.Shade);
}

/// <summary>
/// A MechWarrior boards the 'MECH BAY's 'Mech by their INVENTORY card's right button however the force changed before
/// it: the second 'Mech out to the INVENTORY's MECHS (its MechWarrior to its MECHWARRIORS) and back into the force at
/// its head, picked in the lab; its MechWarrior boards it, every other 'Mech keeps its own, and every MechWarrior taken
/// is aboard a 'Mech.
/// </summary>
TEST_CASE_ISOLATED("game: a MechWarrior boards the MECH BAY's 'Mech after it left the force and came back")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(logistics->ForceMechList->Mechs.size() >= 2);
    const std::shared_ptr<MCLogMech> mech = logistics->ForceMechList->Mechs[1];
    const std::shared_ptr<MCLogWarrior> own = PilotOf(*mech);
    REQUIRE(own != nullptr);
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 1);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);

    // Out to the INVENTORY and back into the force by the right button, its MechWarrior left in the INVENTORY.
    tabs.Send(MCLogisticsTabs::MCPlace::Force, 1);
    MCTestGame::RunFrame(FlowFrame);
    const std::vector<std::shared_ptr<MCLogMech>>& stored = logistics->MechList->Mechs;
    const auto storedMech = std::ranges::find(stored, mech);
    REQUIRE(storedMech != stored.end());
    CHECK(!own->Assigned);
    tabs.Send(MCLogisticsTabs::MCPlace::Stored, static_cast<size_t>(storedMech - stored.begin()));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(std::ranges::contains(logistics->ForceMechList->Mechs, mech));
    REQUIRE(tabs.LabUnit() == mech);
    REQUIRE(PilotOf(*mech) == nullptr);
    std::vector<std::pair<std::shared_ptr<MCLogMech>, std::shared_ptr<MCLogWarrior>>> others;

    for (const std::shared_ptr<MCLogMech>& other : logistics->ForceMechList->Mechs)
    {
        if (other != mech)
        {
            others.emplace_back(other, PilotOf(*other));
        }
    }

    // Its MechWarrior's card's right button: aboard it; the others keep theirs.
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    MCTestGame::RunFrame(FlowFrame);
    tabs.Send(MCLogisticsTabs::MCPlace::Stock, WarriorCard(own));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(PilotOf(*mech) == own);

    for (const auto& [other, pilot] : others)
    {
        const MCTest::Scope scope(other->FileName);
        CHECK(PilotOf(*other) == pilot);
    }

    // None lost: every MechWarrior taken is aboard a force 'Mech.
    for (const std::shared_ptr<MCLogWarrior>& warrior : logistics->AssignedWarriorList->Warriors)
    {
        const MCTest::Scope scope(warrior->Callsign);
        CHECK(std::ranges::any_of(logistics->ForceMechList->Mechs, [&warrior](const std::shared_ptr<MCLogMech>& aboard)
                                  { return PilotOf(*aboard) == warrior; }));
    }
}

namespace
{
    /// <summary>
    /// The card of <paramref name="unit"/> in the FORCE or (<paramref name="place"/> Stored) the INVENTORY's MECHS or
    /// VEHICLES: its index.
    /// </summary>
    size_t UnitCardOf(const MCLogisticsTabs& tabs, MCLogisticsTabs::MCPlace place,
                      const std::shared_ptr<MCLogPart>& unit)
    {
        const size_t cards =
            place == MCLogisticsTabs::MCPlace::Force ? tabs.ForceCards().size() : tabs.StoredCards().size();
        size_t card = 0;

        while (card < cards && tabs.UnitAt(place, card) != unit)
        {
            card++;
        }

        REQUIRE(card < cards);
        return card;
    }

    /// <summary>The card of <paramref name="unit"/> in the INVENTORY's MECHS: its id.</summary>
    std::string StoredCardId(const MCLogisticsTabs& tabs, const std::shared_ptr<MCLogPart>& unit)
    {
        return std::format("stored{}", UnitCardOf(tabs, MCLogisticsTabs::MCPlace::Stored, unit));
    }

    /// <summary>The card of <paramref name="unit"/> in the FORCE: its index.</summary>
    size_t ForceCardOf(const MCLogisticsTabs& tabs, const std::shared_ptr<MCLogPart>& unit)
    {
        return UnitCardOf(tabs, MCLogisticsTabs::MCPlace::Force, unit);
    }

    /// <summary>
    /// 1998's message for a unit sent into a full force (MCLogisticsTabs' ForceFullMessage), and its length.
    /// </summary>
    constexpr uint32_t ForceFullString = 0x285;
    constexpr int32_t ForceFullLength = 0xfe;

    /// <summary>
    /// Where the first line of <paramref name="element"/>'s own words stands (its baseline), in pixels.
    /// </summary>
    /// <summary>The first words in <paramref name="element"/> or under it (a held number's are its digits' places').</summary>
    Rml::ElementText* FirstWords(Rml::Element& element)
    {
        for (int child = 0; child < element.GetNumChildren(); child++)
        {
            if (auto* text = dynamic_cast<Rml::ElementText*>(element.GetChild(child));
                text != nullptr && !text->GetLines().empty())
            {
                return text;
            }

            if (Rml::ElementText* under = FirstWords(*element.GetChild(child)); under != nullptr)
            {
                return under;
            }
        }

        return nullptr;
    }

    float BaselineOf(Rml::Element& element)
    {
        if (Rml::ElementText* text = FirstWords(element); text != nullptr)
        {
            return text->GetAbsoluteOffset(Rml::BoxArea::Border).y + text->GetLines().front().position.y;
        }

        FAIL(std::format("{} has no words", element.GetAddress()));
        return 0.0f;
    }
}

namespace
{
    /// <summary>FORCE card <paramref name="card"/>'s MechWarrior's photo.</summary>
    Rml::Element& PhotoOf(const MCCampaignScreen& screen, size_t card)
    {
        Rml::Element* photo = ElementOf(screen, std::format("force{}", card)).QuerySelector(".photo");
        REQUIRE(photo != nullptr);
        return *photo;
    }

    /// <summary>FORCE card <paramref name="card"/>.</summary>
    Rml::Element& ForceCard(const MCCampaignScreen& screen, size_t card)
    {
        return ElementOf(screen, std::format("force{}", card));
    }

    /// <summary>A drag held over <paramref name="over"/> (<see cref="DragTo"/>'s, not let go) let go there.</summary>
    void LetGo(const Rml::Element& over)
    {
        const Rml::Vector2f at = Middle(over);
        MCScreenInput::PixelButton(SDL_BUTTON_LEFT, false, at.x, at.y, FlowFrame);
        MCTestGame::RunFrame(FlowFrame);
    }

    /// <summary>The key <paramref name="key"/> pressed where the focus is, and a frame for what it changed.</summary>
    void Press(SDL_Scancode key, SDL_Keymod mod = SDL_KMOD_NONE)
    {
        MCScreenInput::RealKey(key, mod);
        MCTestGame::RunFrame(FlowFrame);
    }

    /// <summary>Whether a FORCE card is edged as a held MechWarrior's landing.</summary>
    bool AnyTarget(const MCLogisticsTabs& tabs)
    {
        return std::ranges::any_of(tabs.ForceCards(), &MCCampaignScreen::MCCard::Target);
    }

    /// <summary>What a force 'Mech's REPAIR ALL costs (its label's).</summary>
    int32_t RepairAllCost(const MCLogMech& mech)
    {
        return MCMechBay::RestCost(mech, MCMechBay::MCKnob::Armor) +
               MCMechBay::RestCost(mech, MCMechBay::MCKnob::Internal) +
               MCMechBay::RestCost(mech, MCMechBay::MCKnob::Engine);
    }

    /// <summary>The keys that change the list, named on the key hint line beside Q and E.</summary>
    constexpr std::string_view ListKeys = "Z C";
    /// <summary>Whether <paramref name="tabs"/>' key hint line names Z and C.</summary>
    bool NamesListKeys(const MCLogisticsTabs& tabs)
    {
        return std::ranges::any_of(tabs.Keys(), [](const MCRmlKeyHint& hint) { return hint.Key == ListKeys; });
    }

    /// <summary>The look's class of a button that can't act now.</summary>
    constexpr const char* DarkClass = "dark";
    /// <summary>A FORCE card's photo's hint (the lab's portrait's).</summary>
    constexpr std::string_view PhotoHint = "Drag the MechWarrior";
    /// <summary>Tab presses enough to walk the 'MECH BAY's controls round to any of them.</summary>
    constexpr int32_t MostTabs = 80;
}

namespace
{
    /// <summary>
    /// BRIEFING on, <paramref name="unit"/> (in READY AREA) sent into the drop by its card's right button, the drop's limit
    /// made the tons in it and its own; the slot it went to.
    /// </summary>
    size_t DeployByRightButton(MCCampaignScreen& screen, const std::shared_ptr<MCLogPart>& unit)
    {
        screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
        MCTestGame::RunFrame(FlowFrame);
        const std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
        const auto at = std::ranges::find(ready, unit);
        REQUIRE(at != ready.end());
        MaxDeployTonnage = CurDeployTonnage + static_cast<int32_t>(unit->CurTonnage);
        ClickOn(ElementOf(screen, std::format("ready{}", at - ready.begin())), SDL_BUTTON_RIGHT);
        const std::optional<size_t> slot = MCDeploy::SlotOf(*unit);
        REQUIRE(slot.has_value());
        return *slot;
    }
}

/// <summary>
/// Port-only (Redux HD): MODERN keeps each tab's rows while another shows (each switch made them again before: 20-40 ms of
/// RmlUi's work a click on the Mac's M4 Pro). PURCHASING's store rows and the 'MECH BAY's force rows stay the same
/// elements, hidden, over BRIEFING and the other tab; what changes in them still shows (the store's stock changed while
/// it hides, as PURCHASING shows again; a repair on its force row); the keys' focus leaves a row its tab hides, as it did
/// when the row went, and Enter there acts on nothing.
/// </summary>
TEST_CASE_ISOLATED("game: MODERN's tabs keep their rows across switches, what changes in them shown")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCTab = MCCampaignScreen::MCTab;
    // The frames a tab may wait for its pictures (ChooseTab) at most, and the store's stock of each 'Mech.
    constexpr int32_t MostFrames = 600;
    constexpr int32_t Stock = 3;
    constexpr int32_t Points = 100000;
    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const auto show = [&screen](MCTab tab)
    {
        screen.ChooseTab(tab);

        for (int32_t frame = 0; frame < MostFrames && (screen.Tab() != tab || screen.WantedTab().has_value()); frame++)
        {
            MCTestGame::RunFrame(FlowFrame);
        }

        REQUIRE(screen.Tab() == tab);
        MCTestGame::RunFrame(FlowFrame);
    };

    const auto shown = [&screen](const std::string& row, const std::string& selector)
    { return OnRow(screen, row, selector).GetInnerRML(); };
    const auto focus = [&screen] { return screen.Layer().Context().GetFocusElement(); };

    // Each tab's rows made as it first shows.
    MCTestGame::StockStore(Stock);
    show(MCTab::Purchasing);
    REQUIRE(!tabs.StoreGoods().empty());
    const Rml::ObserverPtr<Rml::Element> storeRow = ElementOf(screen, "store0").GetObserverPtr();
    CHECK_EQ(shown("store0", ".avail .value"), std::to_string(Stock));
    show(MCTab::MechBay);
    REQUIRE(!tabs.Rows().empty());
    const Rml::ObserverPtr<Rml::Element> forceRow = ElementOf(screen, "force0").GetObserverPtr();

    // The store's kept, hidden, over the 'MECH BAY and BRIEFING; the force's over BRIEFING.
    REQUIRE(storeRow);
    CHECK(!storeRow->IsVisible(true));
    show(MCTab::Briefing);
    REQUIRE(storeRow);
    REQUIRE(forceRow);
    CHECK(!storeRow->IsVisible(true));
    CHECK(!forceRow->IsVisible(true));

    // The store's stock changed while it hides (a teammate's buy, say): shown on its row as PURCHASING shows, the same
    // row; the force's kept, hidden.
    MCTestGame::StockStore(Stock - 1);
    show(MCTab::Purchasing);
    REQUIRE(storeRow);
    CHECK(storeRow.get() == &ElementOf(screen, "store0"));
    CHECK(storeRow->IsVisible(true));
    CHECK_EQ(shown("store0", ".avail .value"), std::to_string(Stock - 1));
    REQUIRE(forceRow);
    CHECK(!forceRow->IsVisible(true));

    // The keys on a store row, then the 'MECH BAY: the focus off the hidden row to its list; Enter opens no deal.
    ElementOf(screen, "store0").Focus(true);
    show(MCTab::MechBay);
    REQUIRE(storeRow);
    CHECK(focus() == storeRow->GetParentNode());
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!tabs.DealOpen());
    REQUIRE(forceRow);
    CHECK(forceRow.get() == &ElementOf(screen, "force0"));
    CHECK(forceRow->IsVisible(true));

    // A repair on the force's first 'Mech: its row shows it, the same row.
    const std::shared_ptr<MCLogMech> mech = logistics->ForceMechList->Mechs.front();
    ArriveDamaged(*mech);
    ResourcePoints = Points;
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, ForceCardOf(tabs, mech));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);
    const size_t row = ForceCardOf(tabs, mech);
    const std::string rowId = std::format("force{}", row);
    const std::string damaged = shown(rowId, ".rep .uline .cost");
    CHECK_EQ(damaged, tabs.Rows()[row].ArmorCost);
    tabs.RepairAll();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(tabs.Rows()[row].ArmorCost != damaged);
    CHECK_EQ(shown(rowId, ".rep .uline .cost"), tabs.Rows()[row].ArmorCost);
    REQUIRE(forceRow);
    CHECK(forceRow.get() == &ElementOf(screen, "force0"));

    // The keys on a force row, then PURCHASING: the focus off it to its list.
    ElementOf(screen, "force0").Focus(true);
    show(MCTab::Purchasing);
    REQUIRE(forceRow);
    CHECK(focus() == forceRow->GetParentNode());
    CHECK(!forceRow->IsVisible(true));
    REQUIRE(storeRow);
    CHECK(storeRow.get() == &ElementOf(screen, "store0"));
}

/// <summary>
/// A 'Mech picked in PURCHASING's INVENTORY that the 'MECH BAY then puts back in the force (its MechWarrior aboard again)
/// and BRIEFING in the drop is the force's when DEAL is pressed: no sale opens, and it keeps its slot and the drop its tons
/// (WIP 13 sold it as stored, its slot left naming a 'Mech gone, and the next frame's tons read a null one). The
/// store's own sale (MCStore::Sell, every screen's) refuses a force's 'Mech.
/// </summary>
TEST_CASE_ISOLATED("game: PURCHASING doesn't sell a picked 'Mech the MECH BAY has since put in the drop")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(!logistics->ForceMechList->Mechs.empty());
    const std::shared_ptr<MCLogMech> mech = logistics->ForceMechList->Mechs.front();
    const std::shared_ptr<MCLogWarrior> own = PilotOf(*mech);
    REQUIRE(own != nullptr);

    // Out to the INVENTORY by the 'MECH BAY's right button, its MechWarrior freed; picked there on PURCHASING, where it
    // sells.
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    tabs.Send(MCLogisticsTabs::MCPlace::Force, ForceCardOf(tabs, mech));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(std::ranges::contains(logistics->MechList->Mechs, mech));
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    tabs.Pick(MCLogisticsTabs::MCPlace::Stored, UnitCardOf(tabs, MCLogisticsTabs::MCPlace::Stored, mech));
    MCTestGame::RunFrame(FlowFrame);
    tabs.Sell();
    REQUIRE(tabs.DealOpen());
    tabs.DealCancel();

    // Back into the force by the 'MECH BAY's right button, its MechWarrior aboard again, then into the drop.
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);
    tabs.Send(MCLogisticsTabs::MCPlace::Stored, UnitCardOf(tabs, MCLogisticsTabs::MCPlace::Stored, mech));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(std::ranges::contains(logistics->ForceMechList->Mechs, mech));
    REQUIRE(tabs.LabUnit() == mech);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    MCTestGame::RunFrame(FlowFrame);
    tabs.Send(MCLogisticsTabs::MCPlace::Stock, WarriorCard(own));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(PilotOf(*mech) == own);
    const size_t slot = DeployByRightButton(screen, mech);
    const int32_t tons = CurDeployTonnage;

    // PURCHASING: picked still, a FORCE card now. SELL opens no sale (not confirmed if it did: the sale crashed), and
    // nothing moves.
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    tabs.Sell();
    CHECK(!tabs.DealOpen());

    if (tabs.DealOpen())
    {
        tabs.DealCancel();
    }

    MCTestGame::RunFrame(FlowFrame);
    CHECK(std::ranges::contains(logistics->ForceMechList->Mechs, mech));
    CHECK(MCDeploy::SlotOf(*mech) == std::optional(slot));
    CHECK_EQ(CurDeployTonnage, tons);

    // The store's own sale refuses it too.
    const int32_t points = ResourcePoints;
    CHECK(MCStore::Sell(*mech) == MCStore::MCRefusal::NotSpare);
    CHECK_EQ(ResourcePoints, points);
    CHECK(std::ranges::contains(logistics->ForceMechList->Mechs, mech));
    CHECK(MCDeploy::SlotOf(*mech) == std::optional(slot));
    CHECK(PilotOf(*mech) == own);
}

/// <summary>
/// PURCHASING sells a MechWarrior or a part only from the INVENTORY's spares, as 1998's rows did. A spare MechWarrior
/// picked there whom the 'MECH BAY has since put aboard, and a part picked in the 'MECH BAY's payload, open no sale, SELL
/// dark (WIP 14 fired the MechWarrior while still aboard, their 'Mech left on an empty seat that crashed the game as it
/// left the force; and it sold the fitted part for its RP while the 'Mech kept it). A MechWarrior's sale opened while a
/// spare and confirmed once aboard isn't made either.
/// </summary>
TEST_CASE_ISOLATED("game: PURCHASING sells a MechWarrior or a part only from the INVENTORY's spares")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(!logistics->ForceMechList->Mechs.empty());
    const std::shared_ptr<MCLogMech> mech = logistics->ForceMechList->Mechs.front();
    const std::shared_ptr<MCLogWarrior> own = PilotOf(*mech);
    REQUIRE(own != nullptr);
    const int32_t points = ResourcePoints;
    const auto dealDark = [&screen]
    {
        MCTestGame::RunFrame(FlowFrame);
        const Rml::Element* sell = screen.Document()->get().GetElementById("sell");
        return sell == nullptr || !sell->IsVisible(true) || sell->IsClassSet("dark");
    };

    // Its MechWarrior out to the INVENTORY by its row's photo; picked among PURCHASING's MechWarriors, where they sell.
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, ForceCardOf(tabs, mech));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(PilotOf(*mech) == nullptr);
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::MechWarriors);
    MCTestGame::RunFrame(FlowFrame);
    tabs.Pick(MCLogisticsTabs::MCPlace::Stock, WarriorCard(own));
    CHECK(!dealDark());

    // The sale opened while a spare; aboard again before it's confirmed (as the 'MECH BAY boards them): not made.
    tabs.Sell();
    REQUIRE(tabs.DealOpen());
    MCMechBay::Assign(*own);
    MCMechBay::Board(*own, *mech, mech->SlotIndex);
    logistics->NumberPilots();
    REQUIRE(PilotOf(*mech) == own);
    tabs.DealConfirm();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(PilotOf(*mech) == own);
    CHECK(!own->Sold);
    CHECK_EQ(ResourcePoints, points);

    // Picked still, aboard now: SELL opens no sale, dark or gone.
    CHECK(dealDark());
    tabs.Sell();
    CHECK(!tabs.DealOpen());

    if (tabs.DealOpen())
    {
        tabs.DealConfirm();
    }

    // The 'Mech out of the force and back by the 'MECH BAY's right button, its MechWarrior with it.
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    tabs.Send(MCLogisticsTabs::MCPlace::Force, ForceCardOf(tabs, mech));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(std::ranges::contains(logistics->MechList->Mechs, mech));
    CHECK(std::ranges::contains(logistics->WarriorList->Warriors, own));
    tabs.Send(MCLogisticsTabs::MCPlace::Stored, UnitCardOf(tabs, MCLogisticsTabs::MCPlace::Stored, mech));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(std::ranges::contains(logistics->ForceMechList->Mechs, mech));
    REQUIRE(tabs.LabUnit() == mech);

    // A part picked in the lab's payload: on PURCHASING, no sale, the 'Mech keeping it and the spares as they were.
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Components);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!tabs.FittedRows().empty());
    const std::string name = tabs.FittedRows()[0].Name;
    const auto item = std::ranges::find(mech->Inventory->Items, name, &MCLogInventoryItem::Name);
    REQUIRE(item != mech->Inventory->Items.end());
    const int32_t fitted = (*item)->Count;
    REQUIRE(fitted > 0);
    const int32_t spares = SpareCount((*item)->MasterID);
    const float used = mech->UsedTonnage;
    tabs.Pick(MCLogisticsTabs::MCPlace::Fitted, 0);
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    CHECK(dealDark());
    tabs.Sell();
    CHECK(!tabs.DealOpen());

    if (tabs.DealOpen())
    {
        tabs.DealConfirm();
    }

    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(ResourcePoints, points);
    CHECK_EQ((*item)->Count, fitted);
    CHECK_EQ(SpareCount((*item)->MasterID), spares);
    CHECK_EQ(mech->UsedTonnage, used);
}

/// <summary>
/// A 'Mech the 'MECH BAY takes out of the drop takes its tons with it: REPAIR ALL on the deployed 'Mech, then its
/// MechWarrior out. BRIEFING weighs the drop without it: BEGIN MISSION dark with the drop empty, and the 'Mech fits again
/// under a limit of its own tons (WIP 13 kept its tons: a full drop refused every unit as too heavy, the weight bar
/// counted the 'Mech, and BEGIN MISSION could start with nothing in the drop). BRIEFING also counts the drop from its slots
/// as it shows, as 1998's briefing did each time it showed.
/// </summary>
TEST_CASE_ISOLATED("game: a 'Mech the MECH BAY takes out of the drop takes its tons with it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogMech> mech = GlobalLog()->ForceMechList->Mechs.front();
    REQUIRE(PilotOf(*mech) != nullptr);
    ResourcePoints = RepairPoints;
    // The first briefing's drop starts empty.
    const int32_t before = CurDeployTonnage;
    REQUIRE_EQ(before, 0);
    const auto tonsOf = static_cast<int32_t>(mech->CurTonnage);

    // REPAIR ALL on the deployed 'Mech (its armour halved): out of the drop, its tons with it.
    HalveArmor(*mech);
    DeployByRightButton(screen, mech);
    CHECK_EQ(CurDeployTonnage, before + tonsOf);
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, ForceCardOf(tabs, mech));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);
    ClickOn(OnRow(screen, std::format("force{}", ForceCardOf(tabs, mech)), ".repair"));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!MCMechBay::StructureDamaged(*mech));
    CHECK(!MCDeploy::SlotOf(*mech).has_value());
    CHECK(mech->Deployed == 0);
    CHECK_EQ(CurDeployTonnage, before);
    CHECK(!MCDeploy::CanBegin());

    // On BRIEFING again it fits under a limit of the drop's tons and its own.
    DeployByRightButton(screen, mech);
    CHECK_EQ(CurDeployTonnage, before + tonsOf);

    // Its MechWarrior out by its row's photo's right button: out of the drop too.
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, ForceCardOf(tabs, mech));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(PilotOf(*mech) == nullptr);
    CHECK(!MCDeploy::SlotOf(*mech).has_value());
    CHECK_EQ(CurDeployTonnage, before);

    // BRIEFING counts the drop from its slots as it shows, whatever the count said.
    CurDeployTonnage = before + tonsOf;
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(CurDeployTonnage, before);
}

namespace
{
    /// <summary>The match test's port of its own (deploy_mp_out).</summary>
    constexpr std::string_view DropLeftPort = "29843";
}

/// <summary>
/// A match's other players hear of every unit that leaves COMMANDER's drop. His 'Mech dropped on his own filled slot
/// and refused as too heavy takes the one there out all the same, as 1998's did, and the others are told as it goes
/// (OB-199: 1998 told them nothing, so their games kept it there and wrote it into the match's mission, each from its
/// own slots). A vehicle in the drop taken out of the force on the 'MECH BAY leaves their drop too (OB-198: 1998 told
/// them of a 'Mech alone).
/// </summary>
TEST_CASE_ISOLATED("game: a match's other players hear of every unit that leaves the drop")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, DropLeftPort);
    MCLogisticsTabs& tabs = screen.Logistics();
    ResourcePoints = RepairPoints;
    MCRemadeTest::FieldMechs(screen, 2);
    ann.Watch(MCMPMessageType::RemoveForce);
    const auto removed = [&ann]
    {
        std::vector<int32_t> slots;

        for (const std::vector<uint8_t>& message : ann.Watched(MCMPMessageType::RemoveForce))
        {
            slots.push_back(UnpackRemoveForce(message).value_or(-1));
        }

        return slots;
    };

    // The first 'Mech into the drop; the second dropped on it with a ton too few free for it: refused, the first out
    // all the same, and ANN told its slot is empty.
    const std::shared_ptr<MCLogPart> first = MCDeploy::ReadyUnits()[0];
    const size_t slot = DeployByRightButton(screen, first);
    const std::shared_ptr<MCLogPart> second = MCDeploy::ReadyUnits()[0];
    MaxDeployTonnage = static_cast<int32_t>(second->CurTonnage) - 1;
    DragTo(ElementOf(screen, "ready0"), ElementOf(screen, std::format("slot{}", slot)));
    CHECK(screen.Carried() == nullptr);
    CHECK(MCDeploy::SlotUnit(slot) == nullptr);
    CHECK(first->Deployed == 0);
    CHECK(second->Deployed == 0);
    REQUIRE(MCTestGuest::SettleUntil([&removed] { return !removed().empty(); }));
    MCTestGuest::Settle();
    CHECK(removed() == std::vector{static_cast<int32_t>(slot)});

    // A vehicle bought, sent into the force and into the drop, then out of the force on the 'MECH BAY: ANN told.
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Vehicles);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!tabs.StoreGoods().empty());
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, FirstInStore(tabs));
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    tabs.DealConfirm();
    MCTestGame::RunFrame(FlowFrame);
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Vehicles);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!tabs.StoredCards().empty());
    tabs.Send(MCLogisticsTabs::MCPlace::Stored, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!GlobalLog()->ForceVehicleList->Vehicles.empty());
    const std::shared_ptr<MCLogPart> vehicle = GlobalLog()->ForceVehicleList->Vehicles.front();
    const size_t vehicleSlot = DeployByRightButton(screen, vehicle);
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);
    tabs.Send(MCLogisticsTabs::MCPlace::Force, ForceCardOf(tabs, vehicle));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!std::ranges::contains(GlobalLog()->ForceVehicleList->Vehicles, vehicle));
    CHECK(vehicle->Deployed == 0);
    REQUIRE(MCTestGuest::SettleUntil([&removed] { return removed().size() >= 2; }));
    MCTestGuest::Settle();
    const std::vector both = {static_cast<int32_t>(slot), static_cast<int32_t>(vehicleSlot)};
    CHECK(removed() == both);
}

namespace
{
    /// <summary>The ready lock's test's port of its own (ready_lock).</summary>
    constexpr std::string_view ReadyLockPort = "29813";
}

/// <summary>
/// A match's player who has pressed BEGIN MISSION is ready: PURCHASING and the 'MECH BAY are held, as 1998's briefing
/// held PURCHASE and REPAIR, so nothing there takes a deployed 'Mech out of the drop the others wait on (WIP 14 opened
/// both: a fit, a MechWarrior swapped or the 'Mech sent to the INVENTORY emptied its slot, and the lock kept it out). Their
/// tabs dim, chosen or clicked they refuse, Q and E pass over them; BRIEFING still shows.
/// </summary>
TEST_CASE_ISOLATED("game: a match's ready player can't open PURCHASING or the MECH BAY")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCTab = MCCampaignScreen::MCTab;
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, ReadyLockPort);
    ResourcePoints = RepairPoints;
    MCRemadeTest::FieldMechs(screen, 1);
    const std::shared_ptr<MCLogPart> mech = MCDeploy::ReadyUnits()[0];
    const size_t slot = DeployByRightButton(screen, mech);
    Rml::Element& tabRow = ElementOf(screen, "tabs");
    // (Co-op's TRADE keeps its place, never shown in a match.)
    REQUIRE_EQ(tabRow.GetNumChildren(), 4);
    CHECK(!tabRow.GetChild(static_cast<int>(MCTab::Trade))->IsVisible(true));
    CHECK(!tabRow.GetChild(static_cast<int>(MCTab::MechBay))->IsClassSet("off"));
    REQUIRE(MCDeploy::CanBegin());
    screen.PressBegin();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCDeploy::Locked());

    // Both held: chosen, clicked, dim; BRIEFING stays.
    for (const MCTab tab : {MCTab::Purchasing, MCTab::MechBay})
    {
        screen.ChooseTab(tab);
        MCTestGame::RunFrame(FlowFrame);
        CHECK(screen.Tab() == MCTab::Briefing);
        CHECK(tabRow.GetChild(static_cast<int>(tab))->IsClassSet("off"));
        ClickOn(*tabRow.GetChild(static_cast<int>(tab)));
        MCTestGame::RunFrame(FlowFrame);
        CHECK(screen.Tab() == MCTab::Briefing);
    }

    // Q and E from BRIEFING past both: BRIEFING stays.
    MCScreenInput::RealKey(SDL_SCANCODE_Q);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.Tab() == MCTab::Briefing);
    MCScreenInput::RealKey(SDL_SCANCODE_E);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(screen.Tab() == MCTab::Briefing);
    CHECK(MCDeploy::SlotUnit(slot) == mech);
    CHECK(mech->Deployed != 0);
}

namespace
{
    /// <summary>The carried BEGIN MISSION's test's port of its own (carried_begin).</summary>
    constexpr std::string_view CarriedBeginPort = "29111";

    /// <summary>A drop slot the player may fill with nothing in it; none with none.</summary>
    std::optional<size_t> EmptyOpenSlot()
    {
        for (size_t slot = 0; slot < MCDeploy::Slots; ++slot)
        {
            if (MCDeploy::Open(slot) && MCDeploy::SlotUnit(slot) == nullptr)
            {
                return slot;
            }
        }

        return std::nullopt;
    }
}

/// <summary>
/// Port-only (the WIP 15 review): a match's BEGIN MISSION pressed while the keys carry a unit (lifted from READY AREA
/// with Space, BEGIN reached with Tab) is refused, the unit still carried, and goes once it's put back. Ready, nothing
/// goes into the drop: a place or a send refused, nothing told the others. WIP 15 said ready with the unit carried, and
/// Space on a slot then put it into the drop of a player the others took as ready, its add sent to them.
/// </summary>
TEST_CASE_ISOLATED("game: a match's BEGIN MISSION waits for a unit the keys carry, and nothing goes in after it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, CarriedBeginPort);
    ResourcePoints = RepairPoints;
    MCRemadeTest::FieldMechs(screen, 2);
    DeployByRightButton(screen, MCDeploy::ReadyUnits()[0]);
    const std::shared_ptr<MCLogPart> second = MCDeploy::ReadyUnits()[0];
    // Room for the second too: only the lock keeps it out.
    MaxDeployTonnage = CurDeployTonnage + static_cast<int32_t>(second->CurTonnage);
    REQUIRE(MCDeploy::CanBegin());
    // The first's add in before the watch.
    MCTestGuest::Settle();
    ann.Watch(MCMPMessageType::Chat);
    ann.Watch(MCMPMessageType::DeployForce);

    // Carried by the keys: BEGIN MISSION refused, nothing said, the unit still carried.
    screen.PickUpReady(0, true);
    REQUIRE(screen.Carried() == second);
    screen.PressBegin();
    MCTestGuest::Settle();
    CHECK(!MCDeploy::Locked());
    CHECK(screen.Carried() == second);
    CHECK(ann.Watched(MCMPMessageType::Chat).empty());

    // The WIP 16 review: Space with the focus on BEGIN MISSION puts the carried unit down (back in READY AREA, no slot
    // there) and is taken: BEGIN isn't pressed by the same key, so nothing is said.
    ElementOf(screen, "begin").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_SPACE, SDL_KMOD_NONE);
    MCTestGame::RunFrame(FlowFrame);
    MCTestGuest::Settle();
    CHECK(screen.Carried() == nullptr);
    CHECK(!MCDeploy::Locked());
    CHECK(ann.Watched(MCMPMessageType::Chat).empty());
    screen.PickUpReady(0, true);
    REQUIRE(screen.Carried() == second);

    // Put back (Escape's), it goes: ready, said once.
    screen.PutBack();
    REQUIRE(screen.Carried() == nullptr);
    screen.PressBegin();
    REQUIRE(MCTestGuest::SettleUntil([&ann] { return !ann.Watched(MCMPMessageType::Chat).empty(); }));
    MCTestGuest::Settle();
    REQUIRE(MCDeploy::Locked());
    const size_t adds = ann.Watched(MCMPMessageType::DeployForce).size();

    // Ready: the second put or sent into an empty slot is refused, nothing told.
    const std::optional<size_t> empty = EmptyOpenSlot();
    REQUIRE(empty.has_value());
    CHECK(MCDeploy::Place(*second, *empty) == MCDeploy::MCRefusal::Locked);
    CHECK(MCDeploy::Send(*second, std::nullopt) == MCDeploy::MCRefusal::Locked);
    MCTestGuest::Settle();
    CHECK(MCDeploy::SlotUnit(*empty) == nullptr);
    CHECK(second->Deployed == 0);
    CHECK_EQ(ann.Watched(MCMPMessageType::DeployForce).size(), adds);
}

/// <summary>
/// Z and C change the list a screen's switch shows as Q and E its tabs (the user's, 26 Nov): MECHS to VEHICLES on
/// PURCHASING and the 'MECH BAY alike, C on and Z back, round from either end, the tab kept; the key hint line names them
/// beside Q and E, no caps at the switch (the user's, 26 Nov: "move to the key bar"). One switch a screen, over the
/// INVENTORY: PURCHASING's, choosing both lists, in the 'MECH BAY's place, none over the store. With Command they're a
/// shortcut (copy), not the list; the buy window open takes them as every key. (A chat's box keeps them as typing: the
/// match's logistics test.)
/// </summary>
TEST_CASE_ISOLATED("game: Z and C change PURCHASING's and the MECH BAY's list, round from either end")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    using MCKind = MCLogisticsTabs::MCKind;
    using MCStock = MCLogisticsTabs::MCStock;

    // PURCHASING: the store's kinds.
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.Kind() == MCKind::Mechs);
    // Lists changing under RmlUi's bindings warn nothing (the store's pips read past a shorter list's end).
    const size_t warnings = MCRmlSystem::Warnings();
    Press(SDL_SCANCODE_C);
    CHECK(tabs.Kind() == MCKind::MechWarriors);
    Press(SDL_SCANCODE_Z);
    CHECK(tabs.Kind() == MCKind::Mechs);
    Press(SDL_SCANCODE_Z);
    CHECK(tabs.Kind() == MCKind::Vehicles);
    Press(SDL_SCANCODE_C);
    CHECK(tabs.Kind() == MCKind::Mechs);
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::Purchasing);
    CHECK(NamesListKeys(tabs));
    // One switch, over the INVENTORY (the user's, 26 Nov): PURCHASING's shown, the 'MECH BAY's hidden, none over the
    // store; the INVENTORY's list under it.
    Rml::Element& kinds = ElementOf(screen, "kinds");
    Rml::Element& inventory = ElementOf(screen, "inventory");
    CHECK(kinds.IsVisible(true));
    CHECK(ElementOf(screen, "lg-left").Contains(&kinds));
    CHECK(!ElementOf(screen, "stock-kinds").IsVisible(true));
    CHECK(ElementOf(screen, "store").QuerySelector(".subtabs") == nullptr);
    Rml::Element* inventoryList = inventory.QuerySelector(".scroll-box");
    REQUIRE(inventoryList != nullptr);
    const auto top = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).y; };
    CHECK(top(*inventoryList) >= top(kinds) + kinds.GetBox().GetSize(Rml::BoxArea::Border).y);

    // Command-C is copy's; with the buy window open, C is the window's.
    Press(SDL_SCANCODE_C, SDL_KMOD_GUI);
    CHECK(tabs.Kind() == MCKind::Mechs);
    tabs.ChooseKind(MCKind::Components);
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, FirstInStore(tabs));
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    Press(SDL_SCANCODE_C);
    CHECK(tabs.Kind() == MCKind::Components);
    CHECK(tabs.DealOpen());
    tabs.DealCancel();
    MCTestGame::RunFrame(FlowFrame);

    // The 'MECH BAY: the INVENTORY's, the same four.
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCStock::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    Press(SDL_SCANCODE_C);
    CHECK(tabs.Stock() == MCStock::MechWarriors);
    Press(SDL_SCANCODE_C);
    CHECK(tabs.Stock() == MCStock::Components);
    Press(SDL_SCANCODE_C);
    CHECK(tabs.Stock() == MCStock::Vehicles);
    Press(SDL_SCANCODE_C);
    CHECK(tabs.Stock() == MCStock::Mechs);
    Press(SDL_SCANCODE_Z);
    CHECK(tabs.Stock() == MCStock::Vehicles);
    CHECK(screen.Tab() == MCCampaignScreen::MCTab::MechBay);
    CHECK(ElementOf(screen, "stock-kinds").IsVisible(true));
    CHECK(NamesListKeys(tabs));
    CHECK_EQ(MCRmlSystem::Warnings(), warnings);
}

/// <summary>
/// A FORCE card's MechWarrior by their photo (the user's, 26 Nov: "pick the pilot out of the mech"): a click on the
/// photo still picks the 'Mech; the right button sends the MechWarrior to the INVENTORY, the lab left as it was; dragged
/// onto an empty 'Mech's card they board it (the card edged while held over it, as BRIEFING's open slot), onto a piloted
/// one's they board it and its MechWarrior goes to the INVENTORY, onto the INVENTORY they go there. Held over the photo,
/// the hint line's words and keys lay out at every window the players' reports name.
/// </summary>
TEST_CASE_ISOLATED("game: a FORCE card's MechWarrior leaves by their photo, dragged or by the right button")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::vector<std::shared_ptr<MCLogMech>> mechs = logistics->ForceMechList->Mechs;
    REQUIRE(mechs.size() >= 3);
    const std::array pilots = {PilotOf(*mechs[0]), PilotOf(*mechs[1]), PilotOf(*mechs[2])};
    REQUIRE(std::ranges::none_of(pilots, [](const std::shared_ptr<MCLogWarrior>& pilot) { return pilot == nullptr; }));
    const std::vector<std::shared_ptr<MCLogWarrior>>& spares = logistics->WarriorList->Warriors;
    const size_t spare = spares.size();
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    MCTestGame::RunFrame(FlowFrame);
    const auto card = [&tabs, &mechs](size_t mech) { return ForceCardOf(tabs, mechs[mech]); };

    // A click on the photo picks the 'Mech.
    ClickOn(PhotoOf(screen, card(1)));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(tabs.LabUnit() == mechs[1]);

    // The right button on the first's: its MechWarrior to the INVENTORY, the lab still on the second.
    ClickOn(PhotoOf(screen, card(0)), SDL_BUTTON_RIGHT);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(PilotOf(*mechs[0]) == nullptr);
    CHECK(std::ranges::contains(spares, pilots[0]));
    CHECK(tabs.ForceCards()[card(0)].Unpiloted);
    CHECK(tabs.LabUnit() == mechs[1]);

    // The second's held over the first's empty card: edged; let go, they board it.
    DragTo(PhotoOf(screen, card(1)), ForceCard(screen, card(0)), false);
    CHECK(tabs.ForceCards()[card(0)].Target);
    CHECK(!tabs.ForceCards()[card(1)].Target);
    LetGo(ForceCard(screen, card(0)));
    CHECK(PilotOf(*mechs[0]) == pilots[1]);
    CHECK(PilotOf(*mechs[1]) == nullptr);
    CHECK_EQ(spares.size(), spare + 1);
    CHECK(!AnyTarget(tabs));

    // The third's onto the first's, piloted: they board it, the one aboard to the INVENTORY.
    DragTo(PhotoOf(screen, card(2)), ForceCard(screen, card(0)));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(PilotOf(*mechs[0]) == pilots[2]);
    CHECK(PilotOf(*mechs[2]) == nullptr);
    CHECK(std::ranges::contains(spares, pilots[1]));
    CHECK_EQ(spares.size(), spare + 2);

    // The first's onto the INVENTORY: there.
    DragTo(PhotoOf(screen, card(0)), ElementOf(screen, "inventory"));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(PilotOf(*mechs[0]) == nullptr);
    CHECK(std::ranges::contains(spares, pilots[2]));
    CHECK_EQ(spares.size(), spare + 3);
    CHECK(!AnyTarget(tabs));

    // Back aboard by the right button on their INVENTORY card (the lab on the first), so its photo shows.
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, card(0));
    tabs.Send(MCLogisticsTabs::MCPlace::Stock, WarriorCard(pilots[2]));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(PilotOf(*mechs[0]) == pilots[2]);

    // Pointed at, its hints laid out with the keys at every window.
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    Rml::Context& context = menus.Menus().Context();

    for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
    {
        menus.SetWindow(window.Width, window.Height);
        menus.Frame();
        const Rml::Vector2f at = Middle(PhotoOf(screen, card(0)));
        context.ProcessMouseMove(static_cast<int>(at.x), static_cast<int>(at.y), 0);
        menus.Frame();
        const std::string where = std::format("photo {}x{}: ", window.Width, window.Height);
        Rml::Element* words = screen.Document()->get().QuerySelector(".hints .mouse-hints");
        REQUIRE(words != nullptr);
        CHECK_EQ(where + std::to_string(words->GetInnerRML().contains(PhotoHint)), where + "1");
        CHECK_EQ(where + MCRmlChecks::BoxProblems(context), where);
    }
}

/// <summary>
/// Port-only (0.9.5): with a MechWarrior's photo dragged, the right button on a spare MechWarrior does nothing: they
/// boarded the 'Mech the photo came off, and letting go moved them instead of the one in the hand.
/// </summary>
TEST_CASE_ISOLATED("game: the MECH BAY's other presses do nothing while a MechWarrior's photo is dragged")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::vector<std::shared_ptr<MCLogMech>> mechs = logistics->ForceMechList->Mechs;
    REQUIRE(mechs.size() >= 3);
    const std::array pilots = {PilotOf(*mechs[0]), PilotOf(*mechs[1]), PilotOf(*mechs[2])};
    REQUIRE(std::ranges::none_of(pilots, [](const std::shared_ptr<MCLogWarrior>& pilot) { return pilot == nullptr; }));
    const std::vector<std::shared_ptr<MCLogWarrior>>& spares = logistics->WarriorList->Warriors;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    const auto card = [&tabs, &mechs](size_t mech) { return ForceCardOf(tabs, mechs[mech]); };

    // The third's MechWarrior out: a spare. The first 'Mech is the one worked on.
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, card(2));
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, card(0));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(std::ranges::contains(spares, pilots[2]));

    // The first's photo dragged; the spare right-clicked under it; let go on the second's card.
    DragTo(PhotoOf(screen, card(0)), ForceCard(screen, card(1)), false);
    ClickOn(ElementOf(screen, std::format("stock{}", WarriorCard(pilots[2]))), SDL_BUTTON_RIGHT);
    CHECK(PilotOf(*mechs[0]) == pilots[0]);
    CHECK(std::ranges::contains(spares, pilots[2]));
    LetGo(ForceCard(screen, card(1)));
    CHECK(PilotOf(*mechs[1]) == pilots[0]);
    CHECK(PilotOf(*mechs[0]) == nullptr);
    CHECK(std::ranges::contains(spares, pilots[1]));
    CHECK(std::ranges::contains(spares, pilots[2]));
}

/// <summary>
/// A MechWarrior dragged from the 'MECH BAY's INVENTORY onto a FORCE card boards that 'Mech (the user's, 26 Nov), the
/// one aboard to the INVENTORY; the card edged while held over it, as BRIEFING's open slot. A row's photo dragged onto
/// another FORCE card moves its MechWarrior there. By the keys: Tab reaches a row's photo, and Enter on it sends the
/// MechWarrior to the INVENTORY, as its right button.
/// </summary>
TEST_CASE_ISOLATED("game: a MechWarrior dragged from the MECH BAY's INVENTORY onto a FORCE card boards it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::vector<std::shared_ptr<MCLogMech>> mechs = logistics->ForceMechList->Mechs;
    REQUIRE(mechs.size() >= 2);
    const std::array pilots = {PilotOf(*mechs[0]), PilotOf(*mechs[1])};
    REQUIRE(std::ranges::none_of(pilots, [](const std::shared_ptr<MCLogWarrior>& pilot) { return pilot == nullptr; }));
    const std::vector<std::shared_ptr<MCLogWarrior>>& spares = logistics->WarriorList->Warriors;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    const auto card = [&tabs, &mechs](size_t mech) { return ForceCardOf(tabs, mechs[mech]); };
    const auto spareCard = [&screen](const std::shared_ptr<MCLogWarrior>& warrior) -> Rml::Element&
    { return ElementOf(screen, std::format("stock{}", WarriorCard(warrior))); };

    // The second's MechWarrior out: a spare.
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, card(1));
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(std::ranges::contains(spares, pilots[1]));
    const size_t spare = spares.size();

    // Held over the first's card (piloted): edged; let go, aboard, the one there to the INVENTORY.
    DragTo(spareCard(pilots[1]), ForceCard(screen, card(0)), false);
    CHECK(tabs.ForceCards()[card(0)].Target);
    CHECK(!tabs.ForceCards()[card(1)].Target);
    LetGo(ForceCard(screen, card(0)));
    CHECK(PilotOf(*mechs[0]) == pilots[1]);
    CHECK(std::ranges::contains(spares, pilots[0]));
    CHECK_EQ(spares.size(), spare);
    CHECK(!AnyTarget(tabs));

    // Onto the second's (empty): aboard.
    DragTo(spareCard(pilots[0]), ForceCard(screen, card(1)));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(PilotOf(*mechs[1]) == pilots[0]);
    CHECK_EQ(spares.size(), spare - 1);

    // The picked row's photo (the first's) onto the second's card: there, the one aboard to the INVENTORY.
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, card(0));
    MCTestGame::RunFrame(FlowFrame);
    DragTo(PhotoOf(screen, card(0)), ForceCard(screen, card(1)), false);
    CHECK(tabs.ForceCards()[card(1)].Target);
    LetGo(ForceCard(screen, card(1)));
    CHECK(PilotOf(*mechs[1]) == pilots[1]);
    CHECK(PilotOf(*mechs[0]) == nullptr);
    CHECK(std::ranges::contains(spares, pilots[0]));

    // By the keys: Tab round to the second's photo, Enter: out to the INVENTORY.
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, card(1));
    MCTestGame::RunFrame(FlowFrame);
    Rml::Element& portrait = PhotoOf(screen, card(1));
    Rml::Context& context = *screen.Document()->get().GetContext();
    screen.Document()->get().Focus();

    for (int32_t press = 0; press < MostTabs && context.GetFocusElement() != &portrait; press++)
    {
        Press(SDL_SCANCODE_TAB);
    }

    REQUIRE(context.GetFocusElement() == &portrait);
    Press(SDL_SCANCODE_RETURN);
    CHECK(PilotOf(*mechs[1]) == nullptr);
    CHECK(std::ranges::contains(spares, pilots[1]));
}

/// <summary>
/// A 'MECH BAY drag acts only on what was pressed (round 15's review): a MechWarrior's INVENTORY card held, the list
/// changed under it meanwhile (here that MechWarrior boards the picked 'Mech, so the next stands in their place), let go
/// over an empty seat's FORCE card: no one boards it, and no card stays edged.
/// </summary>
TEST_CASE_ISOLATED("game: a MECH BAY drag let go after its list changed under it moves nothing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    const std::vector<std::shared_ptr<MCLogMech>> mechs = logistics->ForceMechList->Mechs;
    REQUIRE(mechs.size() >= 2);
    const std::array pilots = {PilotOf(*mechs[0]), PilotOf(*mechs[1])};
    REQUIRE(std::ranges::none_of(pilots, [](const std::shared_ptr<MCLogWarrior>& pilot) { return pilot == nullptr; }));
    const std::vector<std::shared_ptr<MCLogWarrior>>& spares = logistics->WarriorList->Warriors;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    const auto card = [&tabs, &mechs](size_t mech) { return ForceCardOf(tabs, mechs[mech]); };

    // Both MechWarriors out to the INVENTORY, the first 'Mech picked (where a spare's right button boards).
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, card(0));
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, card(1));
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, card(0));
    MCTestGame::RunFrame(FlowFrame);
    const std::shared_ptr<MCLogWarrior> held = WarriorCard(pilots[0]) < WarriorCard(pilots[1]) ? pilots[0] : pilots[1];
    const size_t at = WarriorCard(held);
    REQUIRE(at + 1 < spares.size());

    // Held over the second's empty seat; the held one boards the first meanwhile; let go.
    DragTo(ElementOf(screen, std::format("stock{}", at)), ForceCard(screen, card(1)), false);
    tabs.Send(MCLogisticsTabs::MCPlace::Stock, at);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(PilotOf(*mechs[0]) == held);
    REQUIRE(at < spares.size());
    const std::shared_ptr<MCLogWarrior> standing = spares[at];
    LetGo(ForceCard(screen, card(1)));
    CHECK(PilotOf(*mechs[1]) == nullptr);
    CHECK(std::ranges::contains(spares, standing));
    CHECK(!AnyTarget(tabs));
}

/// <summary>
/// REPAIR FORCE at the FORCE's foot (the user's, 26 Nov) repairs each force 'Mech as its own REPAIR ALL would, at what
/// theirs cost together (its label says it); dark with nothing to repair. Short of points, as REPAIR ALL: the force's
/// 'Mechs in order as far as the points go, 1998's message, the rest left. PURCHASING has none (a match's 'MECH BAY
/// neither: the match's logistics test).
/// </summary>
TEST_CASE_ISOLATED("game: REPAIR FORCE repairs every force 'Mech as each one's REPAIR ALL, at their cost together")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::vector<std::shared_ptr<MCLogMech>> mechs = GlobalLog()->ForceMechList->Mechs;
    REQUIRE(mechs.size() >= 3);
    ResourcePoints = RepairPoints;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);

    // Nothing to repair: shown dark, no price.
    CHECK(RepairForceShown(screen));
    CHECK(!tabs.CanRepairForce());
    CHECK(ElementOf(screen, "repair-force").IsClassSet(DarkClass));
    CHECK(tabs.RepairForcePrice().empty());

    // Every 'Mech's armour halved: the sum of their REPAIR ALLs.
    const auto damage = [&mechs, &tabs]
    {
        for (const std::shared_ptr<MCLogMech>& mech : mechs)
        {
            HalveArmor(*mech);
        }

        tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
        MCTestGame::RunFrame(FlowFrame);
    };

    damage();
    int32_t total = 0;

    for (const std::shared_ptr<MCLogMech>& mech : mechs)
    {
        total += RepairAllCost(*mech);
    }

    REQUIRE(total > 0);
    CHECK(tabs.CanRepairForce());
    CHECK(!ElementOf(screen, "repair-force").IsClassSet(DarkClass));
    CHECK_EQ(tabs.RepairForcePrice(), std::format("{} RP", MCGroupedPoints(total)));
    ClickOn(ElementOf(screen, "repair-force"));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(std::ranges::none_of(mechs, [](const std::shared_ptr<MCLogMech>& mech)
                               { return MCMechBay::StructureDamaged(*mech); }));
    CHECK_EQ(ResourcePoints, RepairPoints - total);
    CHECK(!tabs.CanRepairForce());
    CHECK(!MCRmlDialogs::Shown());

    // Short: the first whole, the second as far as the points go, the third as it was; 1998's message.
    damage();
    const uint8_t thirdArmor = mechs[2]->Armor.front().CurArmor;
    ResourcePoints = RepairAllCost(*mechs[0]) + RepairAllCost(*mechs[1]) / 2;
    ClickOn(ElementOf(screen, "repair-force"));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!MCMechBay::StructureDamaged(*mechs[0]));
    CHECK(MCMechBay::StructureDamaged(*mechs[1]));
    CHECK_EQ(mechs[2]->Armor.front().CurArmor, thirdArmor);
    REQUIRE(MCRmlDialogs::Shown());
    MCRmlDialogs::Dialog()->PressMain();
    MCTestGame::RunFrame(FlowFrame);

    // PURCHASING: none.
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!RepairForceShown(screen));
}

/// <summary>
/// REFIT FORCE (the user's, 27 Nov: "just like we have repair force, we should have refit force as well which also offers
/// to buy what you need from the store"): dark with nothing damaged; from the spares alone, at once with no window;
/// with the store's parts, its label and its window say their price, then what comes off for want of any, each 'Mech's
/// on its line; CANCEL leaves it all, REFIT buys, refits and takes off. Short of the price: the spares alone, then
/// 1998's question with the price over it. REFIT ALL's label says its price too.
/// </summary>
TEST_CASE_ISOLATED("game: REFIT FORCE buys the store's parts at the price it says, and says what comes off")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::vector<std::shared_ptr<MCLogMech>> mechs = GlobalLog()->ForceMechList->Mechs;
    REQUIRE(mechs.size() >= 3);
    ResourcePoints = RepairPoints;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);

    // Nothing damaged: shown dark, no price.
    CHECK(ElementOf(screen, "refit-force").IsVisible(true));
    CHECK(!tabs.CanRefitForce());
    CHECK(ElementOf(screen, "refit-force").IsClassSet(DarkClass));
    CHECK(tabs.RefitForcePrice().empty());

    // The first 'Mech's weapon the store sells, the second's one it has none of: no spares of either.
    const std::shared_ptr<MCLogInventoryItem> bought = WeaponOf(*mechs[0], true);
    REQUIRE(bought != nullptr);
    const std::shared_ptr<MCLogInventoryItem> dropped = WeaponOf(*mechs[1], false, bought->MasterID);
    REQUIRE(dropped != nullptr);
    const std::shared_ptr<MCLogInventoryItem> storePart = StorePart(bought->MasterID);
    NoSpares(bought->MasterID);
    NoSpares(dropped->MasterID);
    const int32_t price = MasterComponentList[bought->MasterID].ResourcePoints;
    REQUIRE(price > 0);

    // With a spare: refitted at once, no window, no price.
    std::shared_ptr<MCLogInventoryItem> spare;
    const int32_t stocked = storePart->Count;
    static_cast<void>(MCStore::BuyParts(*storePart, 1, 0, spare));
    // The store's count as it was: the spare given, not taken from it.
    storePart->Count = stocked;
    GlobalLog()->ReIndexInventory();
    bought->Stats.front()->Hits = 1;
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(tabs.CanRefitForce());
    CHECK(tabs.RefitForcePrice().empty());
    // The first 'Mech's row's REFIT ALL without a price.
    CHECK(tabs.Rows().front().RefitPrice.empty());
    ClickOn(ElementOf(screen, "refit-force"));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!MCRmlDialogs::Shown());
    CHECK_EQ(bought->Stats.front()->Hits, 0);
    CHECK_EQ(spare->Count, 0);
    CHECK_EQ(ResourcePoints, RepairPoints);

    // The spare used: the store's part, at its price, and the second 'Mech's weapon off (changed here as the mission's
    // end does).
    bought->Stats.front()->Hits = 1;
    dropped->Stats.front()->Hits = 1;
    MCDeploy::Changed();
    MCTestGame::RunFrame(FlowFrame);
    const std::string priced = MCGroupedPoints(price);
    CHECK_EQ(tabs.RefitForcePrice(), std::format("{} RP", priced));
    CHECK_EQ(tabs.Rows().front().RefitPrice, std::format("{} RP", priced));
    CHECK(!ElementOf(screen, "refit-force").IsClassSet(DarkClass));
    const int32_t inStore = storePart->Count;
    ClickOn(ElementOf(screen, "refit-force"));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCRmlDialogs::Shown());
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Heading, std::string("Refit the force"));
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text,
             std::format("Buy 1 part for {} RP?\nNot in the store, so these come off:\n{}: {}", priced,
                         CardName(screen, *mechs[1]), dropped->Name));
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Main, std::string("Refit"));
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Other, std::string("Cancel"));

    // CANCEL: all as it was.
    MCRmlDialogs::Dialog()->PressOther();
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(bought->Stats.front()->Hits, 1);
    CHECK(MCMechBay::ItemsDamaged(*mechs[1]));
    CHECK_EQ(ResourcePoints, RepairPoints);

    // REFIT: bought, refitted, the second's weapon off.
    ClickOn(ElementOf(screen, "refit-force"));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCRmlDialogs::Shown());
    MCRmlDialogs::Dialog()->PressMain();
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(bought->Stats.front()->Hits, 0);
    CHECK(!MCMechBay::ItemsDamaged(*mechs[1]));
    CHECK_EQ(ResourcePoints, RepairPoints - price);
    CHECK_EQ(storePart->Count, inStore > 0 ? inStore - 1 : inStore);
    CHECK(!tabs.CanRefitForce());
    CHECK(tabs.RefitForcePrice().empty());

    // Short of the price: nothing bought, 1998's question with the price over it, a 'Mech a line; OK takes off what is
    // still damaged.
    const std::shared_ptr<MCLogInventoryItem> third = WeaponOf(*mechs[2], false, bought->MasterID);
    REQUIRE(third != nullptr);
    NoSpares(bought->MasterID);
    NoSpares(third->MasterID);
    // The store stocked again (the first mission's may have had the one).
    storePart->Count = stocked;
    bought->Stats.front()->Hits = 1;
    third->Stats.front()->Hits = 1;
    ResourcePoints = price - 1;
    MCTestGame::RunFrame(FlowFrame);
    ClickOn(ElementOf(screen, "refit-force"));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCRmlDialogs::Shown());
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text,
             std::format("Not enough RP for the store's parts ({} RP).\n{}\n{}: {}\n{}: {}\n{}", priced,
                         LoadGameString(RefitHeadString, StringBuffer), CardName(screen, *mechs[0]), bought->Name,
                         CardName(screen, *mechs[2]), third->Name, LoadGameString(RefitFootString, StringBuffer)));
    CHECK_EQ(bought->Stats.front()->Hits, 1);
    MCRmlDialogs::Dialog()->PressMain();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!MCMechBay::ItemsDamaged(*mechs[0]));
    CHECK(!MCMechBay::ItemsDamaged(*mechs[2]));
    CHECK_EQ(ResourcePoints, price - 1);
}

namespace
{
    /// <summary>
    /// This game's company and store read again from their image, as a co-op seat's state read here replaces them (another
    /// player's buy).
    /// </summary>
    void ReadSeatAgain()
    {
        MCCoopCompany held;
        held.SwapWith(*GlobalLog());
        const std::expected<std::vector<uint8_t>, std::string> image = held.Image();
        REQUIRE(image.has_value());
        std::expected<MCCoopCompany, std::string> read = MCCoopCompany::FromImage(*image);
        REQUIRE(read.has_value());
        read->SwapWith(*GlobalLog());
    }
}

/// <summary>
/// Another co-op player's buy while a Buy window is open (the scan's campaigns 4 and 5): the last of a part already gone
/// isn't bought too (its stock went to -1: no limit), fewer left offered again as many as there are, and a 'Mech's
/// variant is the one offered, though the store's lists were made again.
/// </summary>
TEST_CASE_ISOLATED("game: a Buy window confirms only what the store still has, and the variant it offered")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    ResourcePoints = RepairPoints;
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Components);
    MCTestGame::RunFrame(FlowFrame);
    const std::shared_ptr<MCLogInventoryItem> part = MCStore::ListedParts().front();
    part->Count = 1;
    MCTestGame::RunFrame(FlowFrame);
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    part->Count = 0;
    tabs.DealConfirm();
    CHECK_EQ(part->Count, 0);
    CHECK_EQ(ResourcePoints, RepairPoints);
    CHECK(!tabs.DealOpen());

    // Three chosen, two left: offered again, then bought.
    part->Count = 3;
    MCTestGame::RunFrame(FlowFrame);
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    tabs.DealCount(3);
    part->Count = 2;
    tabs.DealConfirm();
    CHECK_EQ(part->Count, 2);
    CHECK_EQ(ResourcePoints, RepairPoints);
    REQUIRE(tabs.DealOpen());
    tabs.DealCount(3);
    tabs.DealConfirm();
    CHECK_EQ(part->Count, 0);
    CHECK(!tabs.DealOpen());
    MCRmlDialogs::Close();

    // A 'Mech with two variants in store, the second picked, the store made again under its window.
    // (The campaign's start has none in stock.)
    REQUIRE(!GlobalLog()->PurMechList->Mechs.empty());
    constexpr size_t Row = 0;
    constexpr size_t Other = 2;
    MCPurMech& kind = *GlobalLog()->PurMechList->Mechs[Row];

    for (const std::unique_ptr<MCPurMechData>& data : kind.Variants)
    {
        data->NumAvailable = 1;
    }

    kind.CurVariant = 0;
    const std::string file = kind.Variants[Other]->FileName;
    const int32_t cost = kind.Variants[Other]->Cost;
    const size_t stored = GlobalLog()->MechList->Mechs.size();
    const auto named =
        std::ranges::count_if(GlobalLog()->MechList->Mechs,
                              [&file](const std::shared_ptr<MCLogMech>& mech) { return mech->ProfileName == file; });
    ResourcePoints = cost;
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    tabs.ChooseVariantOf(Row, static_cast<int>(Other));
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, Row);
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    MCTestGame::RunFrame(FlowFrame);
    ReadSeatAgain();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.DealOpen());
    tabs.DealConfirm();
    CHECK_EQ(GlobalLog()->MechList->Mechs.size(), stored + 1);
    CHECK_EQ(std::ranges::count_if(GlobalLog()->MechList->Mechs, [&file](const std::shared_ptr<MCLogMech>& mech)
                                   { return mech->ProfileName == file; }),
             named + 1);
    CHECK_EQ(ResourcePoints, 0);
}

/// <summary>
/// REFIT's question answered after another co-op player bought the store's part (the scan's campaigns 6): asked again,
/// the weapon now coming off said, and nothing done until that's answered.
/// </summary>
TEST_CASE_ISOLATED("game: a refit whose part another player has bought asks again before the weapon comes off")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    ResourcePoints = RepairPoints;
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogMech> mech = GlobalLog()->ForceMechList->Mechs.front();
    const std::shared_ptr<MCLogInventoryItem> weapon = WeaponOf(*mech, true);
    REQUIRE(weapon != nullptr);
    const std::shared_ptr<MCLogInventoryItem> storePart = StorePart(weapon->MasterID);
    NoSpares(weapon->MasterID);
    storePart->Count = 1;
    weapon->Stats.front()->Hits = 1;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    tabs.RefitAll();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCRmlDialogs::Shown());
    CHECK(MCRmlDialogs::Dialog()->Said().Text.starts_with("Buy 1 part"));
    storePart->Count = 0;
    MCRmlDialogs::Dialog()->PressMain();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(MCMechBay::ItemsDamaged(*mech));
    CHECK_EQ(ResourcePoints, RepairPoints);
    REQUIRE(MCRmlDialogs::Shown());
    CHECK(MCRmlDialogs::Dialog()->Said().Text.starts_with("Not in the store"));
    MCRmlDialogs::Dialog()->PressMain();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!MCMechBay::ItemsDamaged(*mech));
    CHECK_EQ(storePart->Count, 0);
}

/// <summary>
/// PURCHASING's and the 'MECH BAY's INVENTORY have one choice, the store's kind (the user's, 27 Nov: "it's not the same
/// tab between the tab"). A mission's briefing shown afresh starts at MECHS ("Every mission, it should start at mechs");
/// back from a save, as it was left.
/// </summary>
TEST_CASE_ISOLATED("game: PURCHASING and the MECH BAY share the INVENTORY's choice, MECHS at each briefing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCKind = MCLogisticsTabs::MCKind;
    using MCStock = MCLogisticsTabs::MCStock;
    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(tabs.Kind() == MCKind::Mechs);
    tabs.ChooseKind(MCKind::Components);
    MCTestGame::RunFrame(FlowFrame);
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(tabs.Stock() == MCStock::Components);
    tabs.ChooseStock(MCStock::MechWarriors);
    MCTestGame::RunFrame(FlowFrame);
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(tabs.Kind() == MCKind::MechWarriors);
    CHECK(tabs.Stock() == MCStock::MechWarriors);

    // Back from a save: as it was left.
    MCCampaignMenu::ComeBack();
    MCCampaignMenu::Hide();
    MCCampaignMenu::Show();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(Shown().Tab() == MCCampaignScreen::MCTab::Purchasing);
    CHECK(Shown().Logistics().Kind() == MCKind::MechWarriors);

    // Afresh, as the next mission's briefing: on BRIEFING, MECHS on both tabs.
    MCCampaignMenu::Hide();
    MCCampaignMenu::Show();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(Shown().Tab() == MCCampaignScreen::MCTab::Briefing);
    CHECK(Shown().Logistics().Kind() == MCKind::Mechs);
    CHECK(Shown().Logistics().Stock() == MCStock::Mechs);
}

/// <summary>
/// A part in the 'MECH BAY's INVENTORY that can't go into the lab's 'Mech keeps its count, the reason after it ("2 OWNED
/// · TOO HEAVY"; the user's, 27 Nov: "I have no way of seeing how many of a component I have if it's overweight").
/// </summary>
TEST_CASE_ISOLATED("game: a MECH BAY INVENTORY part that can't go in still shows how many there are")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogMech> mech = GlobalLog()->ForceMechList->Mechs.front();
    // No weight left: no part goes in.
    mech->UsedTonnage = mech->CurTonnage;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Components);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    MCTestGame::RunFrame(FlowFrame);
    const auto off = std::ranges::find_if(tabs.StockGoods(), [](const MCLogisticsTabs::MCGood& good)
                                          { return good.Part && good.Off && !good.Why.empty(); });
    REQUIRE(off != tabs.StockGoods().end());
    CHECK(!off->Price.empty());

    // Drawn: the count, OWNED and the reason after them on the card's row.
    Rml::ElementList whys;
    ElementOf(screen, "inventory").QuerySelectorAll(whys, ".why-note");
    const auto shown = std::ranges::find_if(whys, [](Rml::Element* why) { return why->IsVisible(true); });
    REQUIRE(shown != whys.end());
    Rml::Element* row = (*shown)->GetParentNode();
    REQUIRE(row != nullptr);
    CHECK_EQ((*shown)->GetInnerRML(), std::format("· {}", off->Why));
    Rml::Element* count = row->QuerySelector(".cream");
    REQUIRE(count != nullptr);
    CHECK(count->IsVisible(true));
    CHECK_EQ(count->GetInnerRML(), off->Price);
    Rml::Element* owned = row->QuerySelector(".grey");
    REQUIRE(owned != nullptr);
    CHECK(owned->IsVisible(true));
    CHECK_EQ(owned->GetInnerRML(), off->Note);
}

/// <summary>
/// The INVENTORY's count agrees with its number (the user's, 26 Nov): "1 MechWarrior" and "1 part" for one, the plural
/// for more (the store's count is made the same way).
/// </summary>
TEST_CASE_ISOLATED("game: the INVENTORY's count agrees with its number")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);

    // One spare MechWarrior (the force's first 'Mech's), then two.
    logistics->WarriorList->Warriors.clear();
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, 0);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(tabs.StockCount(), std::string("1 MechWarrior"));
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, 1);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(tabs.StockCount(), std::string("2 MechWarriors"));

    // One kind of spare part listed, then two (a row each, whatever its copies).
    const std::vector<std::shared_ptr<MCLogInventoryItem>> parts = SpareParts();
    REQUIRE(parts.size() >= 2);
    const int32_t secondRow = parts[1]->ListIndex;

    for (size_t at = 1; at < parts.size(); at++)
    {
        parts[at]->ListIndex = -1;
    }

    tabs.ChooseStock(MCLogisticsTabs::MCStock::Components);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(tabs.StockCount(), std::string("1 part"));
    parts[1]->ListIndex = secondRow;
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Components);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(tabs.StockCount(), std::string("2 parts"));
}

/// <summary>
/// A vehicle's card reads as a 'Mech's without a MechWarrior (the user's tenth note, 26 Nov): its name in its own case,
/// VEHICLE under it in NO PILOT's grey capitals, its tons; a name longer than the card holds a size smaller, and one
/// longer still smaller again (an INVENTORY card); a FORCE row its name, tons and diagram alone (round 15). Every vehicle
/// the store sells, in the FORCE, the INVENTORY's VEHICLES (the 'MECH BAY's and PURCHASING's; none in its MECHS) and
/// BRIEFING's READY AREA and drop: laid out and read at every window the players' reports name.
/// </summary>
TEST_CASE_ISOLATED("game: a vehicle's card reads as a 'Mech's without a MechWarrior, at every window")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();

    // Every vehicle the store sells: in the force, the last in the INVENTORY.
    const std::vector<std::shared_ptr<MCPurVehicle>>& sold = logistics->PurVehicleList->Vehicles;
    REQUIRE(sold.size() >= 2);

    for (size_t at = 0; at + 1 < sold.size(); at++)
    {
        REQUIRE(logistics->ForceVehicleList->AddVehicle(sold[at]->Data->FileName, false, true, true) != nullptr);
    }

    REQUIRE(logistics->VehicleList->AddVehicle(sold.back()->Data->FileName, false, true, true) != nullptr);
    logistics->NumberVehicles();
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    MCTestGame::RunFrame(FlowFrame);

    // Each one's FORCE card: its name as the game's, VEHICLE, the name's size by its length.
    std::vector<std::string> names;
    std::ranges::transform(logistics->ForceVehicleList->Vehicles, std::back_inserter(names),
                           [](const std::shared_ptr<MCLogVehicle>& vehicle) { return vehicle->FileName; });
    size_t vehicles = 0;

    for (size_t at = 0; at < tabs.ForceCards().size(); at++)
    {
        const MCCampaignScreen::MCCard& card = tabs.ForceCards()[at];

        if (!card.Vehicle)
        {
            continue;
        }

        vehicles++;
        CHECK(std::ranges::contains(names, card.Who));
        CHECK_EQ(card.What, std::string("Vehicle"));
        CHECK(!card.Piloted);
        CHECK(!card.Unpiloted);
        CHECK_EQ(card.Long, card.Who.size() > MCCampaignScreen::UnitNameLetters);
        CHECK_EQ(card.Longer, card.Who.size() > MCCampaignScreen::SmallNameLetters);
        // Its row: its name, tons and diagram alone (no MechWarrior, COMBAT EFFECTIVENESS, repairs or payload).
        Rml::Element& row = ForceCard(screen, at);
        Rml::Element* name = row.QuerySelector(".u-name");
        REQUIRE(name != nullptr);
        CHECK(name->IsVisible(true));

        for (const char* part : {".u-pilot", ".ce-up", ".u-repairs", ".u-payload"})
        {
            const Rml::Element* shown = row.QuerySelector(part);
            CHECK((shown == nullptr || !shown->IsVisible(true)));
        }
    }

    CHECK_EQ(vehicles, sold.size() - 1);
    CheckLaidOut(menus, "mechbay vehicles");
    CHECK(std::ranges::none_of(tabs.StoredCards(), &MCCampaignScreen::MCCard::Vehicle));
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Vehicles);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(tabs.StoredCards().size(), 1);
    CHECK(tabs.StoredCards().front().Vehicle);
    CHECK_EQ(tabs.StockCount(), std::string("1 vehicle"));
    // Its INVENTORY card: its name in its own case, VEHICLE in capitals.
    Rml::Element* who = ElementOf(screen, "stored0").QuerySelector(".who");
    Rml::Element* what = ElementOf(screen, "stored0").QuerySelector(".what");
    REQUIRE(who != nullptr);
    REQUIRE(what != nullptr);
    CHECK(who->GetComputedValues().text_transform() == Rml::Style::TextTransform::None);
    CHECK(what->GetComputedValues().text_transform() == Rml::Style::TextTransform::Uppercase);
    CheckLaidOut(menus, "mechbay stored vehicle");
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(std::ranges::none_of(tabs.StoredCards(), &MCCampaignScreen::MCCard::Vehicle));
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Vehicles);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(tabs.StoredCards().size(), 1);
    CHECK(tabs.StoredCards().front().Vehicle);
    CheckLaidOut(menus, "purchase stored vehicle");

    // BRIEFING: in READY AREA, and the first in the drop.
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    const auto ready = std::ranges::find_if(screen.ReadyCards(), &MCCampaignScreen::MCCard::Vehicle);
    REQUIRE(ready != screen.ReadyCards().end());
    screen.SendReady(static_cast<size_t>(ready - screen.ReadyCards().begin()), std::nullopt);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(std::ranges::any_of(screen.ReadyCards(), &MCCampaignScreen::MCCard::Vehicle));
    CheckLaidOut(menus, "deploy vehicles");
}

/// <summary>
/// The 'MECH BAY's INVENTORY holds what the player owns outside the force (the user's A2, 26 Nov): 'Mechs bought on
/// PURCHASING land in its MECHS (PURCHASING's INVENTORY on MECHS with the store's 'Mechs); on the 'MECH BAY each joins
/// the force from there by its card's right button, by ENTER on it and by a drag onto the force, each picked in the lab
/// and counted in the FORCE head ("4 / 15"); a force card's right button sends its unit back to the INVENTORY.
/// </summary>
TEST_CASE_ISOLATED("game: a 'Mech in the MECH BAY's INVENTORY joins the force by either button or ENTER, picked there")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    constexpr int32_t Points = 400000;
    constexpr std::array<std::string_view, 3> Ways = {"right button", "enter", "drag"};
    ResourcePoints = Points;

    // A 'Mech bought for each way: in the INVENTORY's MECHS.
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(tabs.Stock(), MCLogisticsTabs::MCStock::Mechs);
    const std::shared_ptr<MCPurMech> purMech = logistics->PurMechList->Mechs.front();
    purMech->Variants[static_cast<size_t>(purMech->CurVariant)]->NumAvailable = static_cast<int32_t>(Ways.size());
    std::vector<std::shared_ptr<MCLogMech>> bought;

    for (size_t buy = 0; buy < Ways.size(); buy++)
    {
        const std::vector<std::shared_ptr<MCLogMech>> before = logistics->MechList->Mechs;
        tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
        tabs.PressDeal();
        REQUIRE(tabs.DealOpen());
        tabs.DealConfirm();
        MCTestGame::RunFrame(FlowFrame);
        const auto mech = std::ranges::find_if(logistics->MechList->Mechs, [&before](const auto& one)
                                               { return !std::ranges::contains(before, one); });
        REQUIRE(mech != logistics->MechList->Mechs.end());
        bought.push_back(*mech);
        CHECK(ElementOf(screen, StoredCardId(tabs, *mech)).IsVisible(true));
    }

    // On the 'MECH BAY, its INVENTORY on MECHS: each joins the force, picked, counted.
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);
    ClickOn(*ElementOf(screen, "stock-kinds").GetChild(static_cast<int>(MCLogisticsTabs::MCStock::Mechs)));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(tabs.Stock(), MCLogisticsTabs::MCStock::Mechs);

    for (size_t way = 0; way < Ways.size(); way++)
    {
        const MCTest::Scope scope{std::string(Ways[way])};
        const std::shared_ptr<MCLogMech>& mech = bought[way];
        Rml::Element& card = ElementOf(screen, StoredCardId(tabs, mech));
        const size_t force = tabs.ForceCards().size();

        if (Ways[way] == "right button")
        {
            ClickOn(card, SDL_BUTTON_RIGHT);
        }
        else if (Ways[way] == "enter")
        {
            KeyOn(card, SDL_SCANCODE_RETURN);
        }
        else
        {
            DragTo(card, ElementOf(screen, "units"));
        }

        MCTestGame::RunFrame(FlowFrame);
        CHECK(std::ranges::contains(logistics->ForceMechList->Mechs, mech));
        CHECK(!std::ranges::contains(logistics->MechList->Mechs, mech));
        CHECK(tabs.LabUnit() == mech);
        CHECK_EQ(tabs.Rows().size(), force + 1);
    }

    // The last one's force card's right button: back in the INVENTORY's MECHS.
    const size_t force = tabs.ForceCards().size();
    ClickOn(OnRow(screen, std::format("force{}", ForceCardOf(tabs, bought.back())), ".u-well"), SDL_BUTTON_RIGHT);
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!std::ranges::contains(logistics->ForceMechList->Mechs, bought.back()));
    CHECK(std::ranges::contains(logistics->MechList->Mechs, bought.back()));
    CHECK(ElementOf(screen, StoredCardId(tabs, bought.back())).IsVisible(true));
    CHECK_EQ(tabs.Rows().size(), force - 1);
}

/// <summary>
/// The force holds 1998's most, MCMechBay::ForceUnits (15, a row each): one more sent from the 'MECH
/// BAY's INVENTORY is turned back with 1998's message, and stays in the INVENTORY.
/// </summary>
TEST_CASE_ISOLATED("game: a full force turns back a unit from the MECH BAY's INVENTORY with its message")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const size_t most = static_cast<size_t>(MCMechBay::ForceUnits);
    constexpr int32_t Beyond = 2;
    MCTestGame::OwnUnits(MCMechBay::ForceUnits + Beyond);
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    MCTestGame::RunFrame(FlowFrame);

    while (tabs.ForceCards().size() < most)
    {
        REQUIRE(!tabs.StoredCards().empty());
        const size_t force = tabs.ForceCards().size();
        tabs.Send(MCLogisticsTabs::MCPlace::Stored, 0);
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE_EQ(tabs.ForceCards().size(), force + 1);
        REQUIRE(!MCRmlDialogs::Shown());
    }

    CHECK_EQ(tabs.Rows().size(), most);
    REQUIRE(!tabs.StoredCards().empty());
    const std::shared_ptr<MCLogPart> turned = tabs.UnitAt(MCLogisticsTabs::MCPlace::Stored, 0);
    ClickOn(ElementOf(screen, StoredCardId(tabs, turned)), SDL_BUTTON_RIGHT);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(tabs.ForceCards().size(), most);
    CHECK(tabs.UnitAt(MCLogisticsTabs::MCPlace::Stored, 0) == turned);
    REQUIRE(MCRmlDialogs::Shown());
    const MCGuiHandle<MCRmlDialog> dialog = MCRmlDialogs::Dialog();
    REQUIRE(dialog);
    CHECK_EQ(dialog->Said().Text, MCRmlDialogs::AsSentence(LoadGameString(ForceFullString, ForceFullLength)));
    dialog->PressMain();
    MCTestGame::RunFrame(FlowFrame);
    CHECK(!MCRmlDialogs::Shown());
}

/// <summary>
/// A MechWarrior dragged from the 'MECH BAY's INVENTORY onto the lab boards the picked 'Mech though one is aboard: the
/// one aboard goes back to the INVENTORY's MECHWARRIORS; the 'Mech they came from stays without a pilot.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a MechWarrior dragged onto the MECH BAY's piloted 'Mech boards it, the one aboard to the INVENTORY")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(logistics->ForceMechList->Mechs.size() >= 2);
    const std::shared_ptr<MCLogMech> mech = logistics->ForceMechList->Mechs[0];
    const std::shared_ptr<MCLogMech> other = logistics->ForceMechList->Mechs[1];
    const std::shared_ptr<MCLogWarrior> aboard = PilotOf(*mech);
    const std::shared_ptr<MCLogWarrior> boarding = PilotOf(*other);
    REQUIRE(aboard != nullptr);
    REQUIRE(boarding != nullptr);
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);

    // The second 'Mech's MechWarrior out to the INVENTORY (its row's photo's right button).
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, ForceCardOf(tabs, other));
    MCTestGame::RunFrame(FlowFrame);
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, ForceCardOf(tabs, other));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(PilotOf(*other) == nullptr);

    // Dragged onto the first 'Mech's row: aboard it; its MechWarrior in the INVENTORY.
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, ForceCardOf(tabs, mech));
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);
    DragTo(ElementOf(screen, std::format("stock{}", WarriorCard(boarding))),
           ForceCard(screen, ForceCardOf(tabs, mech)));
    MCTestGame::RunFrame(FlowFrame);
    CHECK(PilotOf(*mech) == boarding);
    CHECK(!aboard->Assigned);
    CHECK(std::ranges::contains(logistics->WarriorList->Warriors, aboard));
    CHECK(PilotOf(*other) == nullptr);
    REQUIRE(WarriorCard(aboard) < tabs.StockGoods().size());
    CHECK_EQ(tabs.StockGoods()[WarriorCard(aboard)].Who, aboard->Callsign);
}

/// <summary>
/// The bar in the rows' raised colour (round 15's), RP and the clock two cells with a rule between them (the user's, 26 Nov): at every
/// window the players' reports name (16:9 and 21:9 among them) the rule a unit wide, as tall as the tabs and level with
/// them, 12 units each side, in the heads' rule colour; RP, its points and the clock on the tabs' baseline.
/// </summary>
TEST_CASE_ISOLATED("game: the bar's rule stands between RP and the clock, its words on the tabs' baseline")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    REQUIRE(screen.Document().has_value());
    Rml::ElementDocument& document = screen.Document()->get();
    constexpr float Slack = 1.0f;
    constexpr float Side = 12.0f;
    const Rml::Colourb ruleColour(0x2a, 0x37, 0x42);
    const Rml::Colourb raised(0x16, 0x1f, 0x27);
    Rml::Element* bar = document.QuerySelector("#topbar");
    REQUIRE(bar != nullptr);
    CHECK(bar->GetComputedValues().background_color() == raised);

    for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
    {
        menus.SetWindow(window.Width, window.Height);
        menus.Frame();
        const MCTest::Scope scope{std::format("{}x{}", window.Width, window.Height)};
        const float unit = MCRmlMenus::MenusUnit(window.Width, window.Height);
        Rml::Element* tab = document.QuerySelector("#tabs > .tab");
        Rml::Element* status = document.QuerySelector("#topbar .status");
        REQUIRE(tab != nullptr);
        REQUIRE(status != nullptr);
        REQUIRE_EQ(status->GetNumChildren(), 4);
        Rml::Element& rp = *status->GetChild(0);
        Rml::Element& points = *status->GetChild(1);
        Rml::Element& rule = *status->GetChild(2);
        Rml::Element& clock = *status->GetChild(3);
        REQUIRE(rule.IsClassSet("vrule"));
        const auto left = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).x; };
        const auto right = [&left](Rml::Element& element)
        { return left(element) + element.GetBox().GetSize(Rml::BoxArea::Border).x; };
        const auto top = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).y; };
        const auto height = [](Rml::Element& element) { return element.GetBox().GetSize(Rml::BoxArea::Border).y; };

        CHECK(std::abs(left(rule) - right(points) - Side * unit) <= Slack);
        CHECK(std::abs(left(clock) - right(rule) - Side * unit) <= Slack);
        CHECK(std::abs(rule.GetBox().GetSize(Rml::BoxArea::Border).x - unit) <= Slack);
        CHECK(std::abs(top(rule) - top(*tab)) <= Slack);
        CHECK(std::abs(height(rule) - height(*tab)) <= Slack);
        CHECK(rule.GetComputedValues().background_color() == ruleColour);
        const float baseline = BaselineOf(*tab);
        CHECK(std::abs(BaselineOf(rp) - baseline) <= Slack);
        CHECK(std::abs(BaselineOf(points) - baseline) <= Slack);
        CHECK(std::abs(BaselineOf(clock) - baseline) <= Slack);
    }
}

/// <summary>
/// The bar's RP and clock hold still (the user's, 26 Nov: "The clock in the top right moves the RP and clock fields
/// slightly as the fonts change, they shouldnt"): at every window the players' reports name (4:3, 16:9 and 21:9 among
/// them), as the clock ticks through its seconds, minutes and hours and RP changes, the rule, RP's right edge and the
/// clock's two edges stay where they were, each digit's place one width and its digit inside it.
/// </summary>
TEST_CASE_ISOLATED("game: the bar's RP and clock hold still as their digits change, the rule between them put")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    REQUIRE(screen.Document().has_value());
    Rml::ElementDocument& document = screen.Document()->get();
    auto& clock = dynamic_cast<MCManualClock&>(MCGameContext::Current().Clock());
    constexpr float Slack = 0.01f;
    constexpr uint64_t Second = 1'000'000'000ull;
    // A second at a time through the seconds' digits, then an hour, a minute and a second at a time through the rest.
    constexpr int32_t Seconds = 12;
    constexpr int32_t Hours = 12;
    constexpr uint64_t HourMinuteSecond = 3661 * Second;
    // RP of six figures each, its digits the face's narrowest and widest among them.
    constexpr std::array<int32_t, 4> Points = {111'111, 888'888, 104'815, 999'990};

    struct MCPlaces
    {
        float Rule = 0;
        float PointsRight = 0;
        float ClockLeft = 0;
        float ClockRight = 0;
        std::vector<float> Digits;
    };

    const auto left = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).x; };
    const auto width = [](Rml::Element& element) { return element.GetBox().GetSize(Rml::BoxArea::Border).x; };

    for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
    {
        menus.SetWindow(window.Width, window.Height);
        const MCTest::Scope scope{std::format("{}x{}", window.Width, window.Height)};
        std::optional<MCPlaces> first;
        std::set<std::string> clocks;
        std::set<std::string> shownPoints;

        const auto measure = [&]
        {
            MCTestGame::RunFrame(FlowFrame);
            menus.Frame();
            Rml::Element* status = document.QuerySelector("#topbar .status");
            REQUIRE(status != nullptr);
            REQUIRE_EQ(status->GetNumChildren(), 4);
            Rml::Element& points = *status->GetChild(1);
            Rml::Element& rule = *status->GetChild(2);
            Rml::Element& shownClock = *status->GetChild(3);
            clocks.insert(shownClock.GetInnerRML());
            shownPoints.insert(points.GetInnerRML());
            MCPlaces places{.Rule = left(rule),
                            .PointsRight = left(points) + width(points),
                            .ClockLeft = left(shownClock),
                            .ClockRight = left(shownClock) + width(shownClock)};
            Rml::ElementList digits;
            status->QuerySelectorAll(digits, ".digit");
            REQUIRE(!digits.empty());

            for (Rml::Element* digit : digits)
            {
                places.Digits.push_back(left(*digit));
                CHECK(std::abs(width(*digit) - width(*digits.front())) <= Slack);
                Rml::ElementText* words = FirstWords(*digit);
                REQUIRE(words != nullptr);
                CHECK(static_cast<float>(words->GetLines().front().width) <= width(*digit) + Slack);
            }

            if (!first.has_value())
            {
                first = places;
                return;
            }

            CHECK(std::abs(places.Rule - first->Rule) <= Slack);
            CHECK(std::abs(places.PointsRight - first->PointsRight) <= Slack);
            CHECK(std::abs(places.ClockLeft - first->ClockLeft) <= Slack);
            CHECK(std::abs(places.ClockRight - first->ClockRight) <= Slack);
            REQUIRE_EQ(places.Digits.size(), first->Digits.size());

            for (size_t at = 0; at < places.Digits.size(); ++at)
            {
                CHECK(std::abs(places.Digits[at] - first->Digits[at]) <= Slack);
            }
        };

        for (const int32_t shown : Points)
        {
            ResourcePoints = shown;

            for (int32_t tick = 0; tick < Seconds; ++tick)
            {
                clock.Advance(Second);
                measure();
            }

            for (int32_t tick = 0; tick < Hours; ++tick)
            {
                clock.Advance(HourMinuteSecond);
                measure();
            }
        }

        // The clock and RP did change under it.
        CHECK(clocks.size() > static_cast<size_t>(Seconds));
        CHECK_EQ(shownPoints.size(), Points.size());
    }
}

/// <summary>
/// The 'MECH BAY lists a 'Mech's fitted parts in 1998's order (its weapon list's, MCMechBay::FittedCopies): the
/// short-, medium- and long-range weapons, each by damage, lowest first, then the equipment, each copy's damage on its
/// own row. Two weapons the inventory lists the other way round (by master id, the higher first) show the lower damage
/// first.
/// </summary>
TEST_CASE_ISOLATED("game: the MECH BAY lists a 'Mech's weapons as 1998's, by range, each by damage, lowest first")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    const std::shared_ptr<MCLogMech> mech = GlobalLog()->ForceMechList->Mechs.front();
    const std::vector<std::shared_ptr<MCLogInventoryItem>>& items = mech->Inventory->Items;
    const auto damage = [](uint8_t masterID) { return MasterComponentList[masterID].Damage; };
    const auto carried = [&items](uint8_t masterID)
    { return std::ranges::contains(items, masterID, &MCLogInventoryItem::MasterID); };

    // Two weapons of one range the 'Mech doesn't carry, the one of the higher master id the more damaging.
    std::optional<std::pair<uint8_t, uint8_t>> pair;

    for (int32_t higher = NumMasterComponents() - 1; higher > 0 && !pair.has_value(); --higher)
    {
        for (int32_t lower = higher - 1; lower >= 0 && !pair.has_value(); --lower)
        {
            const auto first = static_cast<uint8_t>(higher);
            const auto second = static_cast<uint8_t>(lower);

            if (IsWeapon(ComponentForm(first)) && MCMechBay::FitListOf(first) == MCMechBay::FitListOf(second) &&
                !carried(first) && !carried(second) && damage(second) < damage(first))
            {
                pair = {first, second};
            }
        }
    }

    REQUIRE(pair.has_value());
    const auto [first, second] = *pair;
    mech->CurTonnage += MCMechBay::FittedTons(first) + MCMechBay::FittedTons(second);
    REQUIRE(MCMechBay::Fit(*mech, second));
    REQUIRE(MCMechBay::Fit(*mech, first));
    const auto itemOf = [&items](uint8_t masterID)
    { return *std::ranges::find(items, masterID, &MCLogInventoryItem::MasterID); };
    const auto inventoryAt = [&items](const std::shared_ptr<MCLogInventoryItem>& item)
    { return std::ranges::find(items, item) - items.begin(); };
    REQUIRE(inventoryAt(itemOf(first)) < inventoryAt(itemOf(second)));
    REQUIRE_EQ(itemOf(second)->Stats.size(), size_t{1});
    itemOf(second)->Stats.front()->Hits = 1;

    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.LabUnit() == mech);

    // The rows are the fitted copies in their order; by list, each weapon list by damage, lowest first.
    const std::vector<MCLogisticsTabs::MCFitRow>& rows = tabs.FittedRows();
    const std::vector<MCMechBay::MCFittedCopy> copies = MCMechBay::FittedCopies(*mech);
    REQUIRE_EQ(rows.size(), copies.size());

    for (size_t at = 0; at < rows.size(); ++at)
    {
        CHECK_EQ(rows[at].Name, copies[at].Item->Name);
        CHECK_EQ(rows[at].State.empty(), copies[at].Copy->Hits == 0);

        if (at == 0)
        {
            continue;
        }

        const uint8_t before = copies[at - 1].Item->MasterID;
        const uint8_t now = copies[at].Item->MasterID;
        const MCMechBay::MCFitList beforeList = *MCMechBay::FitListOf(before);
        const MCMechBay::MCFitList nowList = *MCMechBay::FitListOf(now);
        CHECK(beforeList <= nowList);

        if (beforeList == nowList && nowList != MCMechBay::MCFitList::Equipment)
        {
            CHECK(damage(before) <= damage(now));
        }
    }

    // The two: the lower damage first, its copy's damage on its row.
    const auto rowOf = [&copies](uint8_t masterID)
    {
        return std::ranges::find_if(copies, [masterID](const MCMechBay::MCFittedCopy& copy)
                                    { return copy.Item->MasterID == masterID; }) -
               copies.begin();
    };

    REQUIRE(rowOf(first) < static_cast<ptrdiff_t>(rows.size()));
    REQUIRE(rowOf(second) < static_cast<ptrdiff_t>(rows.size()));
    CHECK(rowOf(second) < rowOf(first));
    CHECK(!rows[static_cast<size_t>(rowOf(second))].State.empty());
    CHECK(rows[static_cast<size_t>(rowOf(first))].State.empty());
}

/// <summary>
/// PURCHASING (the store's 'Mechs, the first picked; its parts, the first in stock picked; the buy window) and the 'MECH
/// BAY (the force's first 'Mech; then arrived damaged and its armour partly repaired) on the software renderer, the whole
/// window at 640x480, 1280x720 and 1280x1024, the hashes recorded: the Mac's and Windows' alike with the game's data.
/// With <c>--shots</c> each is saved.
/// </summary>
TEST_CASE_ISOLATED("game: PURCHASING and the MECH BAY draw the same on every machine")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    StartFirstBriefing();
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    REQUIRE(MCRmlMenus::Running().has_value());
    double clock = 0.0;
    MCRmlMenus::Running()->get().SetClock([&clock] { return clock; });
    ResourcePoints = ShotPoints;

    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
    DrawnEach(*display, clock, "purchase", {0xa8ad874c, 0x5e5b4d99, 0x18fdfa89});
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Components);
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, FirstInStore(tabs));
    DrawnEach(*display, clock, "purchase_parts", {0xdb17194b, 0xc30e1fca, 0x79e605bf});
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    DrawnEach(*display, clock, "purchase_buy", {0x30f98c01, 0xb24c3c8b, 0x8271e563});
    tabs.DealCancel();

    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    DrawnEach(*display, clock, "mechbay", {0x6367049e, 0xcd24bc1c, 0xdaba8b02});
    ArriveDamaged(*GlobalLog()->ForceMechList->Mechs.front());
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    KeyOn(ElementOf(screen, "armor"), SDL_SCANCODE_RIGHT, RepairSteps);
    DrawnEach(*display, clock, "mechbay_repair", {0x8b2f4aab, 0xebc2319f, 0x71e93ac5});
}

/// <summary>
/// Port-only (CLASSIC): its BRIEFING (a ready 'Mech carried over the drop, then in it), PURCHASING (the buy's dialog too)
/// and 'MECH BAY (a part of a damaged 'Mech's carried), as MODERN's are recorded above: the software renderer, the whole
/// window at 640x480, 1280x720 and 1280x1024, each hash the Mac's and Windows' alike with the game's data. With
/// <c>--shots</c> each is saved.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's planning pages draw the same on every machine")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using namespace MCClassicStage;
    using MCTab = MCCampaignScreen::MCTab;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
    MCCampaignMenu::AutoPlaysVideo = false;
    StartFirstBriefing();
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    MCCampaignScreen& screen = Shown();
    REQUIRE(screen.Classic().has_value());
    double clock = 0.0;
    MCRmlMenus::Running()->get().SetClock([&clock] { return clock; });
    ResourcePoints = ShotPoints;
    MCTestGame::StockStore(1);

    // Drawn at each window, <paramref name="hold"/>'s carry picked up at it and put down after.
    const auto drawn =
        [&](std::string_view what, const MCFrameHashes& hashes, const std::function<void(bool down)>& hold = {})
    {
        for (size_t i = 0; i < MCMenusPictures::FrameWindows.size(); i++)
        {
            const MCMenusPictures::MCWindowSize& size = MCMenusPictures::FrameWindows[i];
            REQUIRE(MCMenusPictures::SetWindowPixels(*display, size.Width, size.Height));
            clock += SettleSeconds;
            MCTestGame::RunFrame(FlowFrame);

            if (hold)
            {
                hold(true);
            }

            CHECK_EQ(DrawnWindow(what), std::format("{} {}x{}: {:#010x}", what, size.Width, size.Height, hashes[i]));

            if (hold)
            {
                hold(false);
            }
        }
    };

    const auto show = [&screen](MCTab tab)
    {
        screen.ChooseTab(tab);

        for (int32_t frame = 0; frame < MostChangeFrames && (frame == 0 || screen.Classic()->get().Sliding()); frame++)
        {
            MCTestGame::RunFrame(FlowFrame);
            // (The slide's time is SDL's.)
            SDL_Delay(1);
        }

        REQUIRE(!screen.Classic()->get().Sliding());
    };

    // BRIEFING's mission; READY AREA's first over the drop's first slot; it in the slot.
    constexpr std::pair<int32_t, int32_t> MissionTab = {202, 265};
    constexpr std::pair<int32_t, int32_t> Ready = {40, 385};
    constexpr std::pair<int32_t, int32_t> Slot = {245, 60};
    StageClick(MissionTab.first, MissionTab.second);
    drawn("classic_briefing", {0xe3cd9bb1, 0xf70ae64c, 0xdad6d244});
    const auto carry = [](const std::pair<int32_t, int32_t>& from, const std::pair<int32_t, int32_t>& over)
    {
        return [from, over](bool down)
        {
            if (down)
            {
                StageDrag(from.first, from.second, over.first, over.second, DragFrames, false);
                return;
            }

            StageMove(from.first, from.second);
            StageLetGo(from.first, from.second);
        };
    };

    drawn("classic_briefing_carry", {0xa9e0066d, 0x50081f44, 0x7fc188d4}, carry(Ready, Slot));
    StageDrag(Ready.first, Ready.second, Slot.first, Slot.second);
    drawn("classic_briefing_drop", {0x52932ba5, 0x3518b0b4, 0xdfc906e4});

    // PURCHASING; a buy asked.
    constexpr std::pair<int32_t, int32_t> StoreRow = {300, 80};
    constexpr std::pair<int32_t, int32_t> Inventory = {100, 200};
    show(MCTab::Purchasing);
    drawn("classic_purchase", {0x4177cca3, 0x009c0997, 0x6daa3b29});
    StageDrag(StoreRow.first, StoreRow.second, Inventory.first, Inventory.second);
    drawn("classic_purchase_buy", {0xaac5885f, 0x1b2751bb, 0xca223519});
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);

    // The 'MECH BAY, its first 'Mech arrived damaged; the whole 'Mech carried.
    ArriveDamaged(*GlobalLog()->ForceMechList->Mechs.front());
    show(MCTab::MechBay);
    drawn("classic_mechbay", {0x65245ac0, 0x3395239a, 0x72b5773f});
    constexpr int32_t MechX = 150;
    constexpr int32_t MechY = 50;
    drawn("classic_mechbay_carry", {0xb2d9a048, 0xe06a638e, 0xe39ed17f}, carry(OnFirstRow(MechX, MechY), Inventory));
}

/// <summary>
/// PURCHASING and the 'MECH BAY at every window the players' reports name: the store's four kinds (each first good
/// picked, the INVENTORY on the left following the kind), the buy window, a bought 'Mech in the INVENTORY's MECHS; the
/// 'MECH BAY on the force's first 'Mech arrived damaged, the INVENTORY's MechWarriors and components, and a stored
/// 'Mech picked from its MECHS: every element inside the window, no two siblings overlapping, no text spilling or cut
/// (MCRmlChecks::BoxProblems); every text at least 8 units high, at its contrast (MCRmlChecks::Illegible).
/// </summary>
TEST_CASE_ISOLATED("game: PURCHASING and the MECH BAY lay out and read at every window the players' reports name")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    ResourcePoints = ShotPoints;
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);

    constexpr std::array<std::pair<MCLogisticsTabs::MCKind, std::string_view>, 4> Kinds = {{
        {MCLogisticsTabs::MCKind::Mechs, "purchase mechs"},
        {MCLogisticsTabs::MCKind::MechWarriors, "purchase mechwarriors"},
        {MCLogisticsTabs::MCKind::Components, "purchase components"},
        {MCLogisticsTabs::MCKind::Vehicles, "purchase vehicles"},
    }};

    for (const auto& [kind, what] : Kinds)
    {
        tabs.ChooseKind(kind);
        tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
        MCTestGame::RunFrame(FlowFrame);
        CheckLaidOut(menus, what);
    }

    tabs.ChooseKind(MCLogisticsTabs::MCKind::Components);
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, FirstInStore(tabs));
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    CheckLaidOut(menus, "purchase buy");
    tabs.DealCancel();

    // A 'Mech bought into the INVENTORY's MECHS (the store's first, one put in stock).
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    const std::shared_ptr<MCPurMech> purMech = GlobalLog()->PurMechList->Mechs.front();
    purMech->Variants[static_cast<size_t>(purMech->CurVariant)]->NumAvailable = 1;
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    tabs.DealConfirm();
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!tabs.StoredCards().empty());
    CheckLaidOut(menus, "purchase stored");

    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    ArriveDamaged(*GlobalLog()->ForceMechList->Mechs.front());
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    CheckLaidOut(menus, "mechbay repair");
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    MCTestGame::RunFrame(FlowFrame);
    CheckLaidOut(menus, "mechbay mechwarriors");
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Components);
    MCTestGame::RunFrame(FlowFrame);
    CheckLaidOut(menus, "mechbay components");
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    tabs.Pick(MCLogisticsTabs::MCPlace::Stored, 0);
    MCTestGame::RunFrame(FlowFrame);
    CheckLaidOut(menus, "mechbay stored");
}

namespace
{
    /// <summary>The squarest windows' shape (4:3, 5:4) up to this width to height: the narrow columns (the rcss' 3/2).</summary>
    constexpr float SquareTo = 1.5f;

    /// <summary>An element's border box, in pixels: left, top, right, bottom.</summary>
    std::array<float, 4> BoxOf(Rml::Element& element)
    {
        const Rml::Vector2f corner = element.GetAbsoluteOffset(Rml::BoxArea::Border);
        const Rml::Vector2f size = element.GetBox().GetSize(Rml::BoxArea::Border);
        return {corner.x, corner.y, corner.x + size.x, corner.y + size.y};
    }

    /// <summary>
    /// What is wrong with the switch <paramref name="id"/> over the INVENTORY: its segments not on <paramref name="rows"/>
    /// rows of as many each, any out of the column or narrower than its word, a cap (Z or C) beside it (the key hint line
    /// names them).
    /// </summary>
    std::string SwitchRowFaults(const MCCampaignScreen& screen, const std::string& id, int rows)
    {
        constexpr float Slack = 0.5f;
        Rml::Element& control = ElementOf(screen, id);
        const std::array<float, 4> inside = BoxOf(ElementOf(screen, "inventory"));
        const int perRow = control.GetNumChildren() / rows;
        std::string faults;

        for (int child = 0; child < control.GetNumChildren(); child++)
        {
            Rml::Element& segment = *control.GetChild(child);
            const std::array<float, 4> at = BoxOf(segment);
            const int first = child / perRow * perRow;

            if (std::abs(at[1] - BoxOf(*control.GetChild(first))[1]) > Slack ||
                (child == first && child > 0 && at[1] <= BoxOf(*control.GetChild(child - perRow))[1] + Slack))
            {
                faults += std::format("{} segment {} off its row; ", id, child);
            }

            if (at[0] < inside[0] - Slack || at[2] > inside[2] + Slack)
            {
                faults += std::format("{} segment {} out of the column; ", id, child);
            }

            std::string word = segment.GetInnerRML();

            if (segment.GetComputedValues().text_transform() == Rml::Style::TextTransform::Uppercase)
            {
                std::ranges::transform(word, word.begin(), [](unsigned char letter) { return std::toupper(letter); });
            }

            if (segment.GetBox().GetSize(Rml::BoxArea::Content).x + Slack <
                static_cast<float>(Rml::ElementUtilities::GetStringWidth(&segment, word)))
            {
                faults += std::format("{} segment {} narrower than its word; ", id, child);
            }
        }

        if (control.GetPreviousSibling() != nullptr || control.GetNextSibling() != nullptr)
        {
            faults += std::format("{} has caps beside it; ", id);
        }

        return faults;
    }

}

/// <summary>
/// Round 15's two columns (29 Nov) on PURCHASING and the 'MECH BAY, at every window the players' reports name: the
/// INVENTORY with INVENTORY INFORMATION under it at the left (236 units at 16:9), the store's or the force's rows the
/// rest, 16 apart; each screen's one switch over the INVENTORY, its four kinds on one row, each word whole, no caps
/// beside it (two rows of two at 4:3).
/// </summary>
TEST_CASE_ISOLATED("game: PURCHASING's and the MECH BAY's two columns, the switch over the INVENTORY on one row")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr float LeftColumn = 236.0f;
    constexpr float Gap = 16.0f;
    constexpr float SixteenTenTo = 1.7f;
    constexpr float WideFrom = 2.0f;
    constexpr float Slack = 0.5f;
    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();

    for (const MCCampaignScreen::MCTab tab : {MCCampaignScreen::MCTab::MechBay, MCCampaignScreen::MCTab::Purchasing})
    {
        screen.ChooseTab(tab);
        const bool bay = tab == MCCampaignScreen::MCTab::MechBay;

        for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
        {
            menus.SetWindow(window.Width, window.Height);
            menus.Frame();
            menus.Menus().Tend();
            menus.Frame();
            const float unit = MCRmlMenus::MenusUnit(window.Width, window.Height);
            const float aspect = static_cast<float>(window.Width) / static_cast<float>(window.Height);
            const std::string where =
                std::format("{} {}x{}: ", bay ? "mechbay" : "purchase", window.Width, window.Height);
            const std::array<float, 4> left = BoxOf(ElementOf(screen, "lg-left"));
            const std::string rightId = bay ? "lg-force" : "lg-right";
            const std::array<float, 4> right = BoxOf(ElementOf(screen, rightId));
            Rml::Element& both = ElementOf(screen, "lg");
            const float end =
                both.GetAbsoluteOffset(Rml::BoxArea::Content).x + both.GetBox().GetSize(Rml::BoxArea::Content).x;

            if (aspect > SixteenTenTo && aspect < WideFrom)
            {
                CHECK_EQ(where + std::format("{:.0f}", (left[2] - left[0]) / unit),
                         where + std::format("{:.0f}", LeftColumn));
            }

            CHECK_EQ(where + std::format("{:.0f}", (right[0] - left[2]) / unit), where + std::format("{:.0f}", Gap));
            CHECK(std::abs(right[2] - end) <= Slack);
            CHECK(ElementOf(screen, "lg-left").Contains(&ElementOf(screen, "inventory")));
            CHECK(ElementOf(screen, rightId).Contains(&ElementOf(screen, bay ? "units" : "store")));
            CHECK_EQ(where + SwitchRowFaults(screen, bay ? "stock-kinds" : "kinds", aspect <= SquareTo ? 2 : 1), where);
        }
    }
}

namespace
{
    /// <summary>The user's Mac's screen, 1.54 wide: narrower than the reports' 16:10 windows, so the lab narrower.</summary>
    constexpr MCMenusPictures::MCWindowSize UsersMacWindow = {3024, 1964};

    /// <summary>
    /// What is wrong with the priced button <paramref name="button"/> (its price beside its word): its price not shown,
    /// or out of the button.
    /// </summary>
    std::string PricedFaults(Rml::Element& button, const std::string& what)
    {
        constexpr float Slack = 0.5f;
        Rml::Element* price = button.QuerySelector(".price");

        if (price == nullptr || !price->IsVisible(true))
        {
            return std::format("{}'s price not shown; ", what);
        }

        const std::array<float, 4> room = BoxOf(button);
        const std::array<float, 4> shown = BoxOf(*price);

        if (shown[0] < room[0] - Slack || shown[2] > room[2] + Slack || shown[1] < room[1] - Slack ||
            shown[3] > room[3] + Slack)
        {
            return std::format("{}'s price out of it; ", what);
        }

        return std::string();
    }

    /// <summary>
    /// What is wrong with the hint bar's REFIT FORCE and REPAIR FORCE and each force row's REFIT ALL and REPAIR ALL: the
    /// hint bar's two on two rows, a price not shown or out of its button.
    /// </summary>
    std::string PairFaults(const MCCampaignScreen& screen)
    {
        constexpr float Slack = 0.5f;
        Rml::Element& refit = ElementOf(screen, "refit-force");
        Rml::Element& repair = ElementOf(screen, "repair-force");
        std::string faults = PricedFaults(refit, "refit-force") + PricedFaults(repair, "repair-force");

        if (std::abs(BoxOf(refit)[1] - BoxOf(repair)[1]) > Slack)
        {
            faults += "refit-force and repair-force on two rows; ";
        }

        for (size_t row = 0; row < screen.Logistics().Rows().size(); row++)
        {
            const std::string id = std::format("force{}", row);

            for (const std::string_view button : {".refit", ".repair"})
            {
                if (Rml::Element* shown = ElementOf(screen, id).QuerySelector(std::string(button));
                    shown != nullptr && shown->IsVisible(true))
                {
                    faults += PricedFaults(*shown, id + std::string(button));
                }
            }
        }

        return faults;
    }

    /// <summary>
    /// The force rows' repair lines shown (ARMOR, INTERNAL, ENGINES: each its name, what is left and the mending's price)
    /// whose parts run past the line's end or over each other, as the lab's "27 of 1203,720 RP" at the user's Mac once.
    /// </summary>
    std::string RepairLineFaults(const MCCampaignScreen& screen)
    {
        constexpr float Slack = 0.5f;
        REQUIRE(screen.Document().has_value());
        Rml::ElementList lines;
        screen.Document()->get().QuerySelectorAll(lines, "#lg-force .uline");
        std::string faults;

        for (Rml::Element* line : lines)
        {
            if (!line->IsVisible(true))
            {
                continue;
            }

            const std::array<float, 4> room = BoxOf(*line);
            float reached = room[0];

            for (int child = 0; child < line->GetNumChildren(); child++)
            {
                const std::array<float, 4> part = BoxOf(*line->GetChild(child));

                if (part[0] < reached - Slack || part[2] > room[2] + Slack)
                {
                    faults += std::format("'{}' runs over its line; ", line->GetChild(child)->GetInnerRML());
                }

                reached = std::max(reached, part[2]);
            }
        }

        return faults;
    }
}

/// <summary>
/// The user's WIP 11 note (28 Nov): "we really should compress this it just takes up way too much space", and of REPAIR
/// FORCE and REFIT FORCE, "I'd really like this to fit in one line where possible"; round 15 (29 Nov) put those two in
/// the hint bar and REFIT ALL and REPAIR ALL on each force row, over its bars. Every force 'Mech's armour and structure at
/// a quarter (REPAIR FORCE five figures) and a weapon each damaged with none to spare; at every window the players'
/// reports name and the user's Mac: REFIT FORCE and REPAIR FORCE on one row, every price shown inside its button, the
/// rows' repair lines whole, no two siblings overlapping and no text cut anywhere (the user's Mac's too: its payload's
/// ST SR Missile Pack, which ran a pixel past its box before round 16 cut a long part's name short).
/// </summary>
TEST_CASE_ISOLATED(
    "game: the MECH BAY's REPAIR and REFIT buttons keep their prices whole at every window, five figures too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t FiveFigures = 10000;
    constexpr int32_t LeftShare = 4;
    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();

    for (const std::shared_ptr<MCLogMech>& mech : GlobalLog()->ForceMechList->Mechs)
    {
        for (size_t location = 0; location < mech->Armor.size(); location++)
        {
            MCLogMech::ArmorPoints& armor = mech->Armor[location];
            armor.CurArmor = static_cast<uint8_t>(armor.MaxArmor / LeftShare);
            mech->Arrived.Armor[location] = armor.CurArmor;
        }

        for (size_t location = 0; location < mech->Internals.size(); location++)
        {
            MCLogMech::ArmorPoints& internal = mech->Internals[location];
            internal.CurArmor = static_cast<uint8_t>(std::max(internal.MaxArmor / LeftShare, 1));
            mech->Arrived.Internals[location] = internal.CurArmor;
        }

        MCMechBay::PlaceKnobs(*mech);

        if (const std::shared_ptr<MCLogInventoryItem> weapon = WeaponOf(*mech, true); weapon != nullptr)
        {
            NoSpares(weapon->MasterID);
            weapon->Stats.front()->Hits = 1;
        }
    }

    GlobalLog()->ReIndexInventory();
    ResourcePoints = ShotPoints;
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(tabs.RepairForcePrice().size() >= std::format("{} RP", MCGroupedPoints(FiveFigures)).size());
    REQUIRE(!tabs.RefitForcePrice().empty());
    REQUIRE(!tabs.Rows().empty());
    REQUIRE(tabs.Rows()[0].Buttons);
    REQUIRE(!tabs.Rows()[0].RepairPrice.empty());
    REQUIRE(!tabs.Rows()[0].RefitPrice.empty());
    std::vector<MCMenusPictures::MCWindowSize> windows(MCMenusPictures::PlayersWindows.begin(),
                                                       MCMenusPictures::PlayersWindows.end());
    windows.push_back(UsersMacWindow);

    for (const MCMenusPictures::MCWindowSize& window : windows)
    {
        menus.SetWindow(window.Width, window.Height);
        menus.Frame();
        menus.Menus().Tend();
        menus.Frame();
        const std::string where = std::format("{}x{}: ", window.Width, window.Height);
        CHECK_EQ(where + PairFaults(screen) + RepairLineFaults(screen), where);
        CHECK_EQ(where + MCRmlChecks::BoxProblems(menus.Menus().Context()), where);
    }
}

namespace
{
    /// <summary>
    /// The variant letter <paramref name="card"/>'s line <paramref name="line"/> (".who", ".what") draws after its name,
    /// plain (no box): its letter, none without.
    /// </summary>
    std::string LetterOn(Rml::Element& card, const std::string& line)
    {
        Rml::Element* letter = card.QuerySelector(line + " .vchip");

        if (letter == nullptr || !letter->IsVisible(true))
        {
            return std::string();
        }

        CHECK_EQ(letter->GetProperty<float>("border-left-width"), 0.0f);
        return letter->GetInnerRML();
    }

    /// <summary>
    /// A store row's A W J switch as drawn: a letter each, "o" none left, "s" shown, "c" in store.
    /// </summary>
    std::string SwitchOn(Rml::Element& row)
    {
        std::string choices;
        Rml::Element* control = row.QuerySelector(".switch");
        REQUIRE(control != nullptr);

        for (int child = 0; child < control->GetNumChildren(); child++)
        {
            const Rml::Element* choice = control->GetChild(child);

            // Not the list's own row (RmlUi keeps it, hidden).
            if (choice->IsVisible(true))
            {
                choices += choice->IsClassSet("off") ? 'o' : choice->IsClassSet("on") ? 's' : 'c';
            }
        }

        return choices;
    }
}

/// <summary>
/// The user's variants A of 26 Nov, as round 15 draws them: a 'Mech's variant letter after its chassis on the MECH BAY's
/// rows, the INVENTORY's cards and the store's rows (round 15's mock: the variant shown); a store 'Mech's A W J switch on
/// its row for 1998's variant buttons (none left dim, still shown, as 1998's), a click or the keys (Left, Right)
/// choosing; its description whole, the sentence saying what its variant changes kept. Laid out at every window the
/// players' reports name.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a 'Mech's variant letter after its name on the rows and cards, its A W J switch on the store's")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    constexpr int32_t Stock = 3;
    MCTestGame::StockStore(Stock);
    // The window the pointer's clicks land in, after laying out at the players' sizes.
    const int32_t width = menus.Width();
    const int32_t height = menus.Height();
    const auto laidOut = [&](std::string_view what)
    {
        CheckLaidOut(menus, what);
        menus.SetWindow(width, height);
        menus.Frame();
    };

    // MECH BAY: each 'Mech's row its chassis and letter.
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(logistics->ForceMechList->Mechs.size() >= 2);

    for (const std::shared_ptr<MCLogMech>& mech : logistics->ForceMechList->Mechs)
    {
        const size_t row = ForceCardOf(tabs, mech);
        REQUIRE(row < tabs.Rows().size());
        CHECK_EQ(tabs.Rows()[row].Name, mech->FileName);
        CHECK_EQ(OnRow(screen, std::format("force{}", row), ".u-name").GetInnerRML(), mech->FileName);
    }

    laidOut("variants mechbay");

    // The INVENTORY's MECHS: a 'Mech without a MechWarrior, its chassis first with the letter, NO PILOT under it.
    const std::shared_ptr<MCLogMech> sent = logistics->ForceMechList->Mechs[1];
    const std::string sentName = sent->FileName;
    tabs.Send(MCLogisticsTabs::MCPlace::Force, ForceCardOf(tabs, sent));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE_EQ(tabs.StoredCards().size(), 1);
    const MCCampaignScreen::MCCard& stored = tabs.StoredCards()[0];
    CHECK(stored.Unpiloted);
    CHECK_EQ(stored.Who + " " + stored.Letter, sentName);
    CHECK_EQ(stored.What, std::string(MCCampaignScreen::NoPilotWord));
    CHECK_EQ(LetterOn(ElementOf(screen, "stored0"), ".who"), stored.Letter);

    // PURCHASING: the store's first 'Mech its W sold out; its row the variant shown's name, its letter in its own place
    // (round 16: the switch after it stays put whatever the letter's width), its switch A shown, W none left, J in store.
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    const std::shared_ptr<MCPurMech> purMech = logistics->PurMechList->Mechs.front();
    REQUIRE_EQ(purMech->Variants.size(), 3);
    purMech->CurVariant = 0;
    purMech->Variants[1]->NumAvailable = 0;
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, 0);
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(tabs.StoreGoods()[0].Who + " " + tabs.StoreGoods()[0].Letter, purMech->Variants[0]->Name);
    CHECK_EQ(OnRow(screen, "store0", ".s-name").GetInnerRML() + " " +
                 OnRow(screen, "store0", ".s-letter").GetInnerRML(),
             purMech->Variants[0]->Name);
    const float switchAt = ElementOf(screen, "variants0").GetAbsoluteLeft();
    CHECK_EQ(SwitchOn(ElementOf(screen, "store0")), "soc");

    // Its variants in 1998's order; the description says what the one shown changes.
    const std::vector<MCLogisticsTabs::MCVariantRow>& variants = tabs.StoreGoods()[0].Variants;
    REQUIRE_EQ(variants.size(), 3);
    const std::array<std::string_view, 3> letters = {"A", "W", "J"};

    for (size_t at = 0; at < variants.size(); at++)
    {
        CHECK_EQ(variants[at].Letter, std::string(letters[at]));
        CHECK_EQ(variants[at].On, at == 0);
        CHECK_EQ(variants[at].Off, at == 1);
    }

    laidOut("variants purchase");
    CHECK(OnRow(screen, "store0", ".s-desc").GetInnerRML().contains("variant has"));

    // A click on J shows J, as 1998's button.
    ClickOn(*ElementOf(screen, "variants0").GetChild(2));
    MCTestGame::RunFrame(FlowFrame);
    CHECK_EQ(purMech->CurVariant, 2);
    CHECK_EQ(OnRow(screen, "store0", ".s-name").GetInnerRML() + " " +
                 OnRow(screen, "store0", ".s-letter").GetInnerRML(),
             purMech->Variants[2]->Name);
    CHECK_EQ(ElementOf(screen, "variants0").GetAbsoluteLeft(), switchAt);
    CHECK_EQ(SwitchOn(ElementOf(screen, "store0")), "cos");

    // The keys: Left onto W (none left, still shown, as 1998's).
    KeyOn(ElementOf(screen, "variants0"), SDL_SCANCODE_LEFT);
    CHECK_EQ(purMech->CurVariant, 1);
    CHECK(tabs.StoreGoods()[0].Off);
    CHECK_EQ(SwitchOn(ElementOf(screen, "store0")), "coc");

    // BRIEFING: each READY AREA 'Mech's card has its letter (its plate the MechWarrior's callsign).
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!screen.ReadyCards().empty());

    for (const MCCampaignScreen::MCCard& card : screen.ReadyCards())
    {
        CHECK(!card.Letter.empty());
    }

    laidOut("variants briefing");
}

namespace
{
    /// <summary>The skills' bars in 1998's order (the lab's pilot box's): Gunnery, the array's last, then the rest.</summary>
    constexpr std::array<size_t, MCLogWarrior::NumSkills> BarSkills = {3, 0, 1, 2};
    constexpr std::array<std::string_view, MCLogWarrior::NumSkills> BarWords = {"Gunnery", "Piloting", "Jumping",
                                                                                "Sensors"};
    /// <summary>How far a bar's drawn length may be from its skill's (of 100), in hundredths: a pixel at 640x480.</summary>
    constexpr float BarSlack = 2.0f;

    /// <summary>
    /// <paramref name="drawn"/> (an edge, a length) equal to <paramref name="meant"/> within <paramref name="slack"/>;
    /// both printed after <paramref name="what"/> when not.
    /// </summary>
    void CheckNear(float drawn, float meant, float slack, const std::string& what)
    {
        const float shown = std::abs(drawn - meant) <= slack ? meant : drawn;
        CHECK_EQ(what + std::format("{:.1f}", shown), what + std::format("{:.1f}", meant));
    }

    /// <summary>
    /// The 'MECH BAY's force rows: each piloted 'Mech's MechWarrior's four skills, labelled in 1998's order, their values
    /// the warrior's, drawn as four bars each its value's length of its rail.
    /// </summary>
    void CheckSkillRows(const MCCampaignScreen& screen, const std::string& where)
    {
        const MCLogisticsTabs& tabs = screen.Logistics();
        size_t piloted = 0;

        for (const std::shared_ptr<MCLogMech>& mech : GlobalLog()->ForceMechList->Mechs)
        {
            const std::shared_ptr<MCLogWarrior> warrior = PilotOf(*mech);

            if (warrior == nullptr)
            {
                continue;
            }

            piloted++;
            Rml::ElementList skills;
            ForceCard(screen, ForceCardOf(tabs, mech)).QuerySelectorAll(skills, ".u-skills .mb");
            // Not the list's own row (RmlUi keeps it, hidden).
            std::erase_if(skills, [](const Rml::Element* skill) { return !skill->IsVisible(true); });
            REQUIRE_EQ(skills.size(), BarSkills.size());

            for (size_t at = 0; at < BarSkills.size(); at++)
            {
                const int value = static_cast<int>(warrior->Skills[BarSkills[at]]);
                const std::string what = std::format("{} {} {}: ", where, warrior->Callsign, BarWords[at]);
                Rml::Element* label = skills[at]->QuerySelector(".mb-label");
                Rml::Element* shown = skills[at]->QuerySelector(".mb-value");
                Rml::Element* rail = skills[at]->QuerySelector(".mb-rail");
                Rml::Element* fill = skills[at]->QuerySelector(".mb-fill");
                REQUIRE(label != nullptr);
                REQUIRE(shown != nullptr);
                REQUIRE(rail != nullptr);
                REQUIRE(fill != nullptr);
                CHECK_EQ(what + label->GetInnerRML(), what + std::string(BarWords[at]));
                CHECK_EQ(what + shown->GetInnerRML(), what + std::to_string(value));
                CheckNear(fill->GetBox().GetSize().x / rail->GetBox().GetSize().x * 100.0f, static_cast<float>(value),
                          BarSlack, what);
            }
        }

        CHECK(piloted > 0);
    }
}

/// <summary>
/// A MechWarrior's four skills as bars (the user's A of 26 Nov; round 15, 29 Nov: on the 'MECH BAY's force rows, under
/// the MechWarrior, a label, the bar and the value each): laid out at every window the players' reports name. The
/// INVENTORY's MechWarrior cards their name and rank alone (round 15's), a part's card no skills.
/// </summary>
TEST_CASE_ISOLATED("game: the MECH BAY's rows show their MechWarriors' four skills as bars")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    MCTestGame::RunFrame(FlowFrame);
    CheckSkillRows(screen, "mechbay");
    CheckLaidOut(menus, "skills mechbay");

    // A 'Mech into the INVENTORY, its MechWarrior out of it: their card no skills; nor a part's.
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    tabs.Send(MCLogisticsTabs::MCPlace::Force, 0);
    MCTestGame::RunFrame(FlowFrame);

    for (const MCLogisticsTabs::MCStock stock :
         {MCLogisticsTabs::MCStock::MechWarriors, MCLogisticsTabs::MCStock::Components})
    {
        tabs.ChooseStock(stock);
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(!tabs.StockGoods().empty());

        for (size_t card = 0; card < tabs.StockGoods().size(); card++)
        {
            CHECK(ElementOf(screen, std::format("stock{}", card)).QuerySelector(".mb") == nullptr);
        }
    }
}

namespace
{
    /// <summary>1998's battle rating bar: full at 18010; a MechWarrior a rank under the weight class takes 0x400.</summary>
    constexpr double FullRating = 18010.0;
    constexpr int32_t RankPenalty = 0x400;
    /// <summary>The ranks: Green, then Regular (a Medium's).</summary>
    constexpr int32_t GreenRank = 0;
    constexpr int32_t RegularRank = 1;
    constexpr int32_t MediumClass = 1;
    /// <summary>How far a bar's drawn edge may be from its share: a pixel's rounding.</summary>
    constexpr float EdgeSlack = 1.0f;

    /// <summary>A share of the COMBAT EFFECTIVENESS bar as its width reads ("18.7%").</summary>
    std::string BarShare(double rating)
    {
        return std::format("{:.1f}%", rating / FullRating * 100.0);
    }

    /// <summary>
    /// Force row <paramref name="row"/>'s COMBAT EFFECTIVENESS for <paramref name="mech"/>, its MechWarrior's penalty
    /// <paramref name="taken"/>: the upright gauge filled from its foot to the rating less what the penalty takes, the
    /// penalty in red over it up to the rating.
    /// </summary>
    void CheckCombatGauge(const MCCampaignScreen& screen, size_t row, const MCLogMech& mech, double taken,
                          const std::string& where)
    {
        const MCLogisticsTabs& tabs = screen.Logistics();
        const double rating = std::clamp(static_cast<double>(mech.BattleRating), 0.0, FullRating);
        REQUIRE(row < tabs.Rows().size());
        CHECK_EQ(where + tabs.Rows()[row].Rating, where + BarShare(rating - taken));
        CHECK_EQ(where + tabs.Rows()[row].Penalty, where + BarShare(taken));
        Rml::Element* rail = ForceCard(screen, row).QuerySelector(".ce-rail");
        Rml::Element* fill = ForceCard(screen, row).QuerySelector(".ce-fill");
        Rml::Element* penalty = ForceCard(screen, row).QuerySelector(".ce-pen");
        REQUIRE(rail != nullptr);
        REQUIRE(fill != nullptr);
        REQUIRE(penalty != nullptr);
        CHECK(rail->IsVisible(true));
        const float height = rail->GetBox().GetSize().y;
        const float filled = fill->GetBox().GetSize().y;
        CheckNear(fill->GetAbsoluteTop() + filled, rail->GetAbsoluteTop() + height, EdgeSlack, where + "foot at ");
        CheckNear(filled, static_cast<float>((rating - taken) / FullRating) * height, EdgeSlack, where + "level ");
        // The penalty from the fill's top up to the rating.
        CheckNear(penalty->GetAbsoluteTop() + penalty->GetBox().GetSize().y, fill->GetAbsoluteTop(), EdgeSlack,
                  where + "penalty's foot at ");
        CheckNear(penalty->GetBox().GetSize().y, static_cast<float>(taken / FullRating) * height, EdgeSlack,
                  where + "penalty ");
    }
}

/// <summary>
/// The user's combat effectiveness B of 26 Nov on round 15's rows (29 Nov): each force 'Mech's COMBAT EFFECTIVENESS
/// upright beside its MechWarrior, 1998's battle rating bar filled from its foot to the 'Mech's rating of 18010, less
/// what a MechWarrior ranked under its weight class takes (1998's PilotModifier); with no pilot or a matched one the
/// rating whole. Laid out at every window the players' reports name.
/// </summary>
TEST_CASE_ISOLATED("game: the MECH BAY's COMBAT EFFECTIVENESS with a MechWarrior's penalty")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    REQUIRE(MCRmlMenus::Running().has_value());
    MCRmlMenus& menus = MCRmlMenus::Running()->get();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    // Enough for a Medium.
    constexpr int32_t Points = 2000000;
    constexpr int32_t Stock = 3;
    ResourcePoints = Points;
    MCTestGame::StockStore(Stock);

    // A Medium bought (its variant shown).
    screen.ChooseTab(MCCampaignScreen::MCTab::Purchasing);
    tabs.ChooseKind(MCLogisticsTabs::MCKind::Mechs);
    MCTestGame::RunFrame(FlowFrame);
    const auto& store = logistics->PurMechList->Mechs;
    const auto mediumAt = std::ranges::find_if(
        store, [](const std::shared_ptr<MCPurMech>& mech)
        { return LogWeightClass(mech->Variants[static_cast<size_t>(mech->CurVariant)]->CurTonnage) == MediumClass; });
    REQUIRE(mediumAt != store.end());
    tabs.Pick(MCLogisticsTabs::MCPlace::Store, static_cast<size_t>(mediumAt - store.begin()));
    tabs.PressDeal();
    REQUIRE(tabs.DealOpen());
    tabs.DealConfirm();
    MCTestGame::RunFrame(FlowFrame);
    const auto bought = std::ranges::find_if(logistics->MechList->Mechs, [](const std::shared_ptr<MCLogMech>& mech)
                                             { return LogWeightClass(mech->CurTonnage) == MediumClass; });
    REQUIRE(bought != logistics->MechList->Mechs.end());
    const std::shared_ptr<MCLogMech> medium = *bought;

    // A MechWarrior out of the force's first 'Mech (the store hires none yet).
    screen.ChooseTab(MCCampaignScreen::MCTab::MechBay);
    tabs.ChooseStock(MCLogisticsTabs::MCStock::Mechs);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, 0);
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, 0);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(!logistics->WarriorList->Warriors.empty());
    const std::shared_ptr<MCLogWarrior> warrior = logistics->WarriorList->Warriors.back();

    // The Medium into the force.
    tabs.Send(MCLogisticsTabs::MCPlace::Stored, static_cast<size_t>(bought - logistics->MechList->Mechs.begin()));
    MCTestGame::RunFrame(FlowFrame);

    // The Medium picked without a MechWarrior: its rating whole.
    const size_t row = ForceCardOf(tabs, medium);
    tabs.Pick(MCLogisticsTabs::MCPlace::Force, row);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(PilotOf(*medium) == nullptr);
    CheckCombatGauge(screen, row, *medium, 0.0, "no pilot: ");
    CheckLaidOut(menus, "combat no pilot");

    // A Regular aboard (a Medium's rank): no red end.
    warrior->Rank = RegularRank;
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    tabs.Send(MCLogisticsTabs::MCPlace::Stock, WarriorCard(warrior));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(PilotOf(*medium) == warrior);
    CHECK_EQ(medium->PilotModifier, 0);
    CheckCombatGauge(screen, row, *medium, 0.0, "matched: ");

    // A Green aboard, a rank under: the modifier off the bar's top end, red.
    tabs.Send(MCLogisticsTabs::MCPlace::Aboard, row);
    warrior->Rank = GreenRank;
    tabs.ChooseStock(MCLogisticsTabs::MCStock::MechWarriors);
    tabs.Send(MCLogisticsTabs::MCPlace::Stock, WarriorCard(warrior));
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(PilotOf(*medium) == warrior);
    CHECK_EQ(medium->PilotModifier, -RankPenalty);
    const double rating = std::clamp(static_cast<double>(medium->BattleRating), 0.0, FullRating);
    CheckCombatGauge(screen, row, *medium, std::min(static_cast<double>(RankPenalty), rating), "penalty: ");
    CheckLaidOut(menus, "combat penalty");
}

namespace
{
    /// <summary>The remade recording's window (the frames' 16:9 size) and the frames each step settles over.</summary>
    constexpr MCMenusPictures::MCWindowSize RecordedWindow{1280, 720};
    constexpr int32_t RecordedSettleFrames = 8;
    /// <summary>The store's stock for the recording, as the 1998 recording's (every good two).</summary>
    constexpr int32_t RecordedStock = 2;
    constexpr int32_t RecordedPoints = 100000;

    /// <summary>The mouse over <paramref name="element"/>'s middle (what's under the pointer shows in the details).</summary>
    void Hover(const Rml::Element& element)
    {
        const Rml::Vector2f at = Middle(element);
        MCScreenInput::PixelMove(at.x, at.y, FlowFrame);
    }

    /// <summary>A switch's choice <paramref name="choice"/> clicked (the tabs, the kinds, the INVENTORY's).</summary>
    void ClickChoice(const MCCampaignScreen& screen, const std::string& id, int choice)
    {
        Rml::Element& choices = ElementOf(screen, id);
        REQUIRE(choices.GetNumChildren() > choice);
        ClickOn(*choices.GetChild(choice));
    }

    /// <summary>The good named <paramref name="who"/> among <paramref name="goods"/>: its card's place.</summary>
    size_t GoodNamed(const std::vector<MCLogisticsTabs::MCGood>& goods, std::string_view who)
    {
        const auto found = std::ranges::find(goods, who, &MCLogisticsTabs::MCGood::Who);
        REQUIRE(found != goods.end());
        return static_cast<size_t>(found - goods.begin());
    }

    /// <summary>The INVENTORY's card <paramref name="index"/> of its MECHWARRIORS or COMPONENTS (the goods').</summary>
    Rml::Element& InventoryCard(const MCCampaignScreen& screen, size_t index)
    {
        Rml::Element* card = ElementOf(screen, "inventory").QuerySelector(std::format("#stock{}", index));
        REQUIRE(card != nullptr);
        return *card;
    }

    /// <summary>The card of the unit <paramref name="unit"/> (the FORCE's or the INVENTORY's MECHS' or VEHICLES'): its id.</summary>
    std::string UnitCardId(const MCLogisticsTabs& tabs, const std::shared_ptr<MCLogPart>& unit)
    {
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        const size_t force = tabs.ForceCards().size();

        for (size_t card = 0; card < force + tabs.StoredCards().size(); card++)
        {
            const MCLogisticsTabs::MCPlace place =
                card < force ? MCLogisticsTabs::MCPlace::Force : MCLogisticsTabs::MCPlace::Stored;
            const size_t index = card < force ? card : card - force;

            if (tabs.UnitAt(place, index) == unit)
            {
                return std::format("{}{}", place == MCLogisticsTabs::MCPlace::Force ? "force" : "stored", index);
            }
        }

        FAIL("the unit has no card in the FORCE or the INVENTORY");
        return {};
    }
}

/// <summary>
/// The logistics recording on the remade screens (SPEC-menus.md's Testing: FrameHashTests' logistics recording's
/// purchases and mech lab steps, the same steps by the remade screens' own controls: a 'Mech, a part and a vehicle
/// bought by a drag onto the INVENTORY, two at once, a variant, the list scrolled, a buy too poor refused and its
/// message closed, each kind's tab, what's under the pointer; in the 'MECH BAY a second 'Mech, a weapon taken out and a
/// laser fitted, the MechWarriors, a stored 'Mech into the force and units out of it, the lab scrolled): each step's
/// window on the software renderer at 1280x720 once settled, its hash recorded, and every frame on the way folded into
/// one more. With <c>--shots</c> each step is saved.
/// </summary>
TEST_CASE_ISOLATED("game: the remade PURCHASING and MECH BAY record the logistics recording's steps")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    GRenderer = static_cast<int>(MCRendererKind::Software);
    StartFirstBriefing();
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    REQUIRE(MCMenusPictures::SetWindowPixels(*display, RecordedWindow.Width, RecordedWindow.Height));
    MCCampaignScreen& screen = Shown();
    MCLogisticsTabs& tabs = screen.Logistics();
    REQUIRE(MCRmlMenus::Running().has_value());
    double clock = 0.0;
    MCRmlMenus::Running()->get().SetClock([&clock] { return clock; });
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    std::shared_ptr<MCLogPart> boughtMech;
    // The screen laid out at the recording's window before the first click finds its tab.
    MCTestGame::RunFrame(FlowFrame);

    // Every frame on the way (the cards' slides, the buy window opening) folded into one more hash.
    uint32_t frames = MCMenusPictures::FnvBasis;
    const auto settle = [&]
    {
        for (int32_t frame = 0; frame < RecordedSettleFrames; frame++)
        {
            clock += SettleSeconds / RecordedSettleFrames;
            MCTestGame::RunFrame(FlowFrame);
            const auto window = display->ReadWindow();
            REQUIRE(window.has_value());
            frames = (frames ^ MCMenusPictures::PictureHash(*window)) * MCMenusPictures::FnvPrime;
        }
    };

    struct MCStep
    {
        std::string_view Name;
        std::function<void()> Action;
        uint32_t Expected;
    };

    const std::array<MCStep, 37> steps = {{
        {"purchase_again",
         [&]
         {
             // Enough points and stock to buy with, as the 1998 recording's.
             ResourcePoints = RecordedPoints;
             MCTestGame::StockStore(RecordedStock);
             ClickChoice(screen, "tabs", static_cast<int>(MCCampaignScreen::MCTab::Purchasing));
             CHECK(screen.Tab() == MCCampaignScreen::MCTab::Purchasing);
         },
         0xa025b3ae},
        {"purchase_buy_drag", [&] { DragTo(ElementOf(screen, "store0"), ElementOf(screen, "inventory")); }, 0x629254ff},
        {"purchase_quantity_up", [] { MCScreenInput::RealKey(SDL_SCANCODE_RIGHT); }, 0x7ecece6d},
        {"purchase_accept",
         [&]
         {
             ClickOn(ElementOf(screen, "deal-confirm"));
             MCTestGame::RunFrame(FlowFrame);
             REQUIRE(!logistics->MechList->Mechs.empty());
             boughtMech = logistics->MechList->Mechs.back();
         },
         0x8bc32d99},
        {"purchase_inventory_row", [&] { ClickOn(ElementOf(screen, UnitCardId(tabs, boughtMech))); }, 0xd0997c20},
        {"purchase_variant",
         [&]
         {
             ClickOn(ElementOf(screen, "store0"));
             ClickOn(*ElementOf(screen, "variants0").GetChild(1));
         },
         0x198e9e75},
        {"purchase_scroll",
         [&]
         {
             Hover(ElementOf(screen, "store0"));
             MCScreenInput::RealWheel(-1);
         },
         0x7b244eea},
        {"purchase_too_poor",
         [&]
         {
             ResourcePoints = 0;
             DragTo(ElementOf(screen, "store0"), ElementOf(screen, "inventory"));
         },
         0x5970cfbd},
        {"purchase_message_ok", [] { MCScreenInput::RealKey(SDL_SCANCODE_RETURN); }, 0x8ccc9b1d},
        {"purchase_inventory_info", [&] { Hover(ElementOf(screen, UnitCardId(tabs, boughtMech))); }, 0x3bd59eaa},
        {"purchase_pilots_tab",
         [&] { ClickChoice(screen, "kinds", static_cast<int>(MCLogisticsTabs::MCKind::MechWarriors)); }, 0x6ea6575b},
        {"purchase_components_tab",
         [&]
         {
             ResourcePoints = RecordedPoints;
             ClickChoice(screen, "kinds", static_cast<int>(MCLogisticsTabs::MCKind::Components));
         },
         0x39d62a74},
        {"purchase_component_drag",
         [&] { DragTo(ElementOf(screen, std::format("store{}", FirstInStore(tabs))), ElementOf(screen, "inventory")); },
         0x4288c377},
        {"purchase_component_accept", [&] { ClickOn(ElementOf(screen, "deal-confirm")); }, 0x5071aefb},
        {"purchase_vehicles_tab",
         [&] { ClickChoice(screen, "kinds", static_cast<int>(MCLogisticsTabs::MCKind::Vehicles)); }, 0x06cdc02a},
        {"purchase_vehicle_drag",
         [&] { DragTo(ElementOf(screen, std::format("store{}", FirstInStore(tabs))), ElementOf(screen, "inventory")); },
         0xe13b2b78},
        {"purchase_vehicle_accept", [&] { ClickOn(ElementOf(screen, "deal-confirm")); }, 0xa8104bd1},
        {"purchase_mechs_tab", [&] { ClickChoice(screen, "kinds", static_cast<int>(MCLogisticsTabs::MCKind::Mechs)); },
         0x2f50675e},
        {"repair_again",
         [&]
         {
             // The 1998 bay opened on its parts; the INVENTORY keeps PURCHASING's MECHS, so its COMPONENTS chosen.
             ClickChoice(screen, "tabs", static_cast<int>(MCCampaignScreen::MCTab::MechBay));
             ClickChoice(screen, "stock-kinds", static_cast<int>(MCLogisticsTabs::MCStock::Components));
         },
         0x1e16f438},
        {"repair_payload", [&] { ClickOn(ElementOf(screen, "fit0")); }, 0xd5cbba1f},
        {"repair_second_mech", [&] { ClickOn(ElementOf(screen, "force1")); }, 0xf3a0fde3},
        {"repair_component_info", [&] { Hover(InventoryCard(screen, 0)); }, 0x8b546ce9},
        {"repair_weapon_info", [&] { Hover(ElementOf(screen, "fit0")); }, 0x69cd389d},
        {"repair_mech_info", [&] { Hover(ElementOf(screen, "force1")); }, 0xdc782eb2},
        {"repair_weapon_off", [&] { DragTo(ElementOf(screen, "fit0"), ElementOf(screen, "inventory")); }, 0x0b8fbdf2},
        {"repair_mount_laser",
         [&] { DragTo(InventoryCard(screen, GoodNamed(tabs.StockGoods(), "Laser")), ElementOf(screen, "force1")); },
         0x1c1e5d9d},
        {"repair_pilots_tab", [&]
         { ClickChoice(screen, "stock-kinds", static_cast<int>(MCLogisticsTabs::MCStock::MechWarriors)); }, 0x8dfd8db4},
        {"repair_pilot_info", [&] { Hover(InventoryCard(screen, 0)); }, 0x2ee9f5de},
        {"repair_vehicles_tab",
         [&]
         {
             // The 1998 bay's vehicles tab: the INVENTORY's VEHICLES, the bought vehicle picked there.
             REQUIRE(!logistics->VehicleList->Vehicles.empty());
             ClickChoice(screen, "stock-kinds", static_cast<int>(MCLogisticsTabs::MCStock::Vehicles));
             ClickOn(ElementOf(screen, UnitCardId(tabs, logistics->VehicleList->Vehicles.back())));
         },
         0x5996cb73},
        {"repair_mechs_tab",
         [&]
         {
             ClickChoice(screen, "stock-kinds", static_cast<int>(MCLogisticsTabs::MCStock::Mechs));
             ClickOn(ElementOf(screen, UnitCardId(tabs, boughtMech)));
         },
         0x7e09a893},
        {"repair_mech_row_info", [&] { Hover(ElementOf(screen, UnitCardId(tabs, boughtMech))); }, 0x7e09a893},
        {"repair_mech_into_force",
         [&] { DragTo(ElementOf(screen, UnitCardId(tabs, boughtMech)), ElementOf(screen, "force0")); }, 0x09503c60},
        {"repair_select_first", [&] { ClickOn(ElementOf(screen, "force0")); }, 0xe1ecd9f4},
        {"repair_mech_out",
         [&] { DragTo(ElementOf(screen, UnitCardId(tabs, boughtMech)), ElementOf(screen, "inventory")); }, 0xc6c794f8},
        {"repair_weapon_list_scroll",
         [&]
         {
             // The row taken out was the one picked: the first picked again, its payload's list scrolled.
             ClickOn(ElementOf(screen, "force0"));
             Hover(ElementOf(screen, "fit0"));
             MCScreenInput::RealWheel(-1);
         },
         0x0df247dd},
        {"repair_first_mech_out", [&] { DragTo(OnRow(screen, "force0", ".u-well"), ElementOf(screen, "inventory")); },
         0x780040db},
        {"briefing_after_repair",
         [&] { ClickChoice(screen, "tabs", static_cast<int>(MCCampaignScreen::MCTab::Briefing)); }, 0xa22a481c},
    }};

    for (size_t index = 0; index < steps.size(); index++)
    {
        const MCStep& step = steps[index];
        MCTest::Scope scope(step.Name);
        step.Action();
        settle();
        const std::string name = std::format("recording{:02}_{}", index, step.Name);
        CHECK_EQ(DrawnWindow(name),
                 std::format("{} {}x{}: {:#010x}", name, RecordedWindow.Width, RecordedWindow.Height, step.Expected));
    }

    CHECK_EQ(frames, 0x31678f7du);
}

/// <summary>
/// A message said over the briefing as its mission starts (a match's host starting it while a guest's box is up; here
/// BEGIN MISSION pressed in its place) goes with the briefing, as the original's box went with logistics: it never shows
/// over the loading screen or the battlefield, nor comes back there, and the menus' layer takes no event in the battle.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a message up over the briefing as its mission starts goes with it, never over the battlefield")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    ElementOf(screen, "ready0").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(screen.CanBegin());
    ShowMenuMessage(BriefingMessage);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(MCRmlDialogs::Shown());

    screen.PressBegin();
    constexpr int32_t MostFrames = 600;
    const auto playing = [] { return Scenario() != nullptr && Mission()->State == MCMissionState::Scenario; };
    bool overLoading = false;

    for (int32_t frame = 0; frame < MostFrames && !playing(); frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
        overLoading = overLoading || (LoadingScreenUp && MCRmlDialogs::Shown());
    }

    REQUIRE(playing());
    constexpr int32_t BattleFrames = 20;

    for (int32_t frame = 0; frame < BattleFrames; frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
    }

    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
    REQUIRE(menus.has_value());
    CHECK(!overLoading);
    CHECK(!MCRmlDialogs::Shown());
    CHECK(!MCRmlDialogs::Returning());
    CHECK(!menus->get().Menus().Showing());
}

/// <summary>
/// BRIEFING's BEGIN MISSION clicked: the game's cursor is where the click was, though the remade screen took the mouse's
/// moves and the click (left at the screen's corner, the mission's camera scrolled toward it from its first seconds, off
/// the player's units into the dark round the map); the mission shows its world.
/// </summary>
TEST_CASE_ISOLATED("game: a mission begun from BRIEFING shows its world, the game's cursor where BEGIN MISSION was")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    StartFirstBriefing();
    MCCampaignScreen& screen = Shown();
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    ElementOf(screen, "ready0").Focus();
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    MCTestGame::RunFrame(FlowFrame);
    REQUIRE(screen.CanBegin());

    // The 640x480 window's pixels are the game's screen's.
    const Rml::Element& begin = ElementOf(screen, "begin");
    const Rml::Vector2f at = Middle(begin);
    ClickOn(begin);
    const MCPoint cursor = MCInput::GetCursorPos();
    CHECK_EQ(cursor.x, static_cast<int32_t>(std::floor(at.x)));
    CHECK_EQ(cursor.y, static_cast<int32_t>(std::floor(at.y)));

    constexpr int32_t MostFrames = 600;
    const auto playing = [] { return Scenario() != nullptr && Mission()->State == MCMissionState::Scenario; };

    for (int32_t frame = 0; frame < MostFrames && !playing(); frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
    }

    REQUIRE(playing());
    CheckWorldShown("deploy");
}

/// <summary>
/// The tests' way into a campaign's mission (MCTestGame::StartCampaignMission: the mouse over the remade briefing, its
/// BEGIN MISSION's request): the mission shows its world, as MCTestGame::StartMission's does.
/// </summary>
TEST_CASE_ISOLATED("game: a campaign's mission started as the tests start it shows its world")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    CheckWorldShown("started");
}

namespace
{
    /// <summary>The walk's match's port, its own so it runs beside the other tests (--jobs).</summary>
    constexpr std::string_view MenusWalkPort = "28949";

    /// <summary>The remade menus show a screen at <paramref name="where"/>.</summary>
    void CheckMenusShown(std::string_view where)
    {
        const MCTest::Scope scope{std::string(where)};
        const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
        REQUIRE(menus.has_value());
        CHECK(menus->get().Showing());
    }
}

/// <summary>
/// Port-only (SPEC-menus.md's stage 9): the menus' ways in and out, each a remade screen (no 1998 menu screen is left to
/// make, nor its art: logistics loads only the units' icon shapes, which the remade screens draw their outlines from),
/// from the game's start, through a campaign (its three tabs; the main menu between missions, LOAD GAME, SAVE GAME,
/// Preferences and RETURN TO GAME; a mission, its results and the way back), to a match (the LAN games, the room, its
/// BRIEFING).
/// </summary>
TEST_CASE_ISOLATED("game: the remade menus walked from the start, through a campaign, to a match")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    CheckMenusShown("the main menu");
    REQUIRE(GlobalLog() != nullptr);
    CHECK(std::ranges::none_of(GlobalLog()->MechIconShapes, &MCRegisteredBlock::Empty));

    // The campaign's three tabs.
    NewCampaign();
    RunWhileChanging();

    for (const auto& [tab, name] : {std::pair{MCCampaignScreen::MCTab::Briefing, "BRIEFING"},
                                    std::pair{MCCampaignScreen::MCTab::Purchasing, "PURCHASING"},
                                    std::pair{MCCampaignScreen::MCTab::MechBay, "MECH BAY"}})
    {
        Shown().ChooseTab(tab);
        MCTestGame::RunFrame(FlowFrame);
        CheckMenusShown(name);
    }

    // The main menu between missions: LOAD GAME, SAVE GAME and Preferences, each left by Escape; RETURN TO GAME.
    MCMenuScreens::LeaveCampaign();
    RunWhileChanging();
    CheckMenusShown("the main menu between missions");

    for (const auto& [screen, name] :
         {std::pair{MCMenuScreens::Load(), "LOAD GAME"}, std::pair{MCMenuScreens::Save(), "SAVE GAME"},
          std::pair{MCMenuScreens::Preferences(), "PREFERENCES"}})
    {
        REQUIRE(MCScreenFlow::Open(screen));
        RunWhileChanging();
        CheckMenusShown(name);
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        RunWhileChanging();
        REQUIRE(MCMenuScreens::Top() == MCMenuScreens::Main());
    }

    MCScreenFlow::Via("return to game", ReturnToGame)();
    RunWhileChanging();
    REQUIRE(MCCampaignMenu::Shown());
    CheckMenusShown("RETURN TO GAME");

    // A mission, its results and the way back to the next briefing.
    BeginFromDeploy();
    EndAndCloseResults(Won);
    REQUIRE(GlobalLog() != nullptr);
    REQUIRE(MCCampaignMenu::Shown());
    CheckMenusShown("the next briefing");

    // A match: from the main menu, the LAN games, the room with ANN in it, and its BRIEFING.
    MCMenuScreens::LeaveCampaign();
    RunWhileChanging();
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCCampaignScreen& match = PlanMatch(ann, MenusWalkPort);
    CheckMenusShown("the match's briefing");
    match.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    CheckMenusShown("the match's BRIEFING again");
}

namespace
{
    /// <summary>
    /// A campaign's screen under <paramref name="style"/> made and shown as a change makes it (MCCampaignMenu::ShowPieces,
    /// a piece a dark frame): everything it displays is placed by the piece before it shows, so the frame it shows on
    /// moves and sizes nothing.
    /// </summary>
    void LaidOutBeforeItShows(MCInterfaceStyle style)
    {
        constexpr std::string_view ShownPart = "change.campaign shown";
        constexpr uint32_t LookEvery = 1;
        MCTestGame::BootOptions.MenusStyle = style;
        StartFirstBriefing();
        Shown().Close();

        const auto places = []
        {
            Rml::ElementList elements;
            MCCampaignMenu::Screen()->get().Document()->get().QuerySelectorAll(elements, "*");
            std::map<const Rml::Element*, std::array<float, 4>> found;

            for (Rml::Element* const element : elements)
            {
                const Rml::Vector2f at = element->GetAbsoluteOffset(Rml::BoxArea::Border);
                const Rml::Vector2f size = element->GetBox().GetSize(Rml::BoxArea::Border);
                found[element] = {at.x, at.y, size.x, size.y};
            }

            return found;
        };

        std::map<const Rml::Element*, std::array<float, 4>> before;

        for (const MCScreenChange::MCPiece& piece : MCCampaignMenu::ShowPieces())
        {
            if (piece.Part == ShownPart)
            {
                before = places();
            }

            if (piece.Run)
            {
                piece.Run();
            }

            while (piece.Until && !piece.Until())
            {
                SDL_Delay(LookEvery);
            }
        }

        REQUIRE(MCCampaignMenu::Shown());
        REQUIRE(!before.empty());
        // What showing itself adds (the keys' hints) wasn't there to place.
        const std::map<const Rml::Element*, std::array<float, 4>> after = places();
        size_t moved = 0;

        for (const auto& [element, place] : before)
        {
            const auto now = after.find(element);
            moved += now != after.end() && now->second != place ? 1 : 0;
        }

        CHECK_EQ(moved, size_t{0});
    }
}

/// <summary>
/// Port-only (SPEC-menus.md: no stutter): a mission's briefing is laid out in the dark, on a frame of its own, not on
/// the frame it shows on.
/// </summary>
TEST_CASE_ISOLATED("game: a campaign's briefing is laid out before the frame it shows on, MODERN")
{
    if (MCTestGame::Available())
    {
        LaidOutBeforeItShows(MCInterfaceStyle::Modern);
    }
}

/// <summary>The same in CLASSIC, its lists' rows made at its set-up.</summary>
TEST_CASE_ISOLATED("game: a campaign's briefing is laid out before the frame it shows on, CLASSIC")
{
    if (MCTestGame::Available())
    {
        LaidOutBeforeItShows(MCInterfaceStyle::Classic);
    }
}

namespace
{
    /// <summary>
    /// A new campaign's BRIEFING, PURCHASING and MECH BAY under <paramref name="style"/> at the HP laptop's 1600x900
    /// window (CLASSIC's pages scaled by 1.875, its exact draws at fractions of a pixel), each screen's menus drawn by
    /// the graphics chip behind a hidden window's SDL renderer (MCUiSdl) and by the CPU (MCUiSoftware), compared.
    /// </summary>
    void ChipDrawsTheCampaignScreens(MCInterfaceStyle style)
    {
        constexpr int32_t Width = 1600;
        constexpr int32_t Height = 900;
        // Frames for CLASSIC's slide between pages (a quarter second at the tests' pace) to end.
        constexpr int32_t SlideFrames = 30;
        constexpr int32_t ChipWindowSide = 64;
        // A smooth picture's blend on the chip, off the CPU's by up to this many levels (the 'Mechs: 11 at most here).
        constexpr int ShiftedLevels = 16;
        constexpr int64_t StrayPixelsPer = 10000;
        MCTestGame::BootOptions.MenusStyle = style;
        StartFirstBriefing();
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        REQUIRE(display != nullptr);
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, Width, Height));
        RunWhileChanging();
        MCSdlHandle<SDL_Window> window(
            SDL_CreateWindow("chip menus", ChipWindowSide, ChipWindowSide, SDL_WINDOW_HIDDEN));
        REQUIRE(window != nullptr);
        MCSdlHandle<SDL_Renderer> renderer(SDL_CreateRenderer(window.get(), nullptr));
        REQUIRE(renderer != nullptr);

        if (!MCUiSdl::DrawsOnChip(*renderer))
        {
            MCTest::ReportSkip("SDL's renderer is its software one");
            return;
        }

        MCUiSdl chip(*renderer);
        const std::array<std::pair<MCCampaignScreen::MCTab, std::string_view>, 3> tabs = {{
            {MCCampaignScreen::MCTab::Briefing, "BRIEFING"},
            {MCCampaignScreen::MCTab::Purchasing, "PURCHASING"},
            {MCCampaignScreen::MCTab::MechBay, "MECH BAY"},
        }};

        for (const auto& [tab, name] : tabs)
        {
            Shown().ChooseTab(tab);
            RunWhileChanging();

            for (int32_t frame = 0; frame < SlideFrames; frame++)
            {
                MCTestGame::RunFrame(FlowFrame);
            }

            const std::shared_ptr<const MCUiDraws> draws = display->MenusDraws();
            REQUIRE(draws != nullptr);
            auto onChip = MCMenusPictures::ChipDrawn(*renderer, chip, draws);
            REQUIRE_EQ(onChip.has_value() ? std::string() : onChip.error(), "");
            MCUiSoftware cpu;
            const std::expected<void, std::string> drawn = cpu.Draw(*draws);
            REQUIRE_EQ(drawn.has_value() ? std::string() : drawn.error(), "");
            // As the CPU's but for a nearest texel's tie rounded the other way (1998's art scaled by a fraction: a row or
            // column of its pixels one window pixel over) and a smooth picture's blend (the 'Mechs': the chip's own
            // weights), measured at 1600x900 within 16 levels of a CPU pixel one away (8 Dec's 1998 art, both styles).
            // Both ways: a pixel the chip adds, and one of the CPU's it leaves out (a thin rule missing).
            const int64_t off = MCMenusPictures::PixelsOffNear(**onChip, *cpu.Picture(), ShiftedLevels) +
                                MCMenusPictures::PixelsOffNear(*cpu.Picture(), **onChip, ShiftedLevels);
            CHECK_EQ(std::format("{}x{}", (*onChip)->w, (*onChip)->h),
                     std::format("{}x{}", cpu.Picture()->get().w, cpu.Picture()->get().h));
            std::cout << std::format(
                "  {} ({} draws, {}x{}): {} pixels past {} levels of the CPU's within a pixel ({} past "
                "{} where they lie)\n",
                name, draws->Draws.size(), draws->Width, draws->Height, off, ShiftedLevels,
                MCMenusPictures::PixelsOff(**onChip, *cpu.Picture(), MCMenusPictures::ChipRoundingLevels),
                MCMenusPictures::ChipRoundingLevels);
            // The odd blend at a tie past that (one at 1600x900 on this Mac's Metal; other chips round their own way):
            // a ten-thousandth of the window, far less than a piece of art missing or out of place.
            CHECK(off <= static_cast<int64_t>(draws->Width) * draws->Height / StrayPixelsPer);
        }
    }
}

/// <summary>
/// Port-only: on a machine without Vulkan whose SDL renderer draws on a graphics chip, the campaign's screens under
/// MODERN (the 1998 art, the 'Mechs' pictures, the lists) are drawn by the chip as the CPU draws them.
/// </summary>
TEST_CASE_ISOLATED("game: the campaign's screens are drawn by the graphics chip as by the CPU, MODERN")
{
    if (MCTestGame::Available())
    {
        ChipDrawsTheCampaignScreens(MCInterfaceStyle::Modern);
    }
}

/// <summary>
/// Port-only: the same under CLASSIC: 1998's pages scaled to the window, their exact draws on the CPU's whole pixels.
/// </summary>
TEST_CASE_ISOLATED("game: the campaign's screens are drawn by the graphics chip as by the CPU, CLASSIC")
{
    if (MCTestGame::Available())
    {
        ChipDrawsTheCampaignScreens(MCInterfaceStyle::Classic);
    }
}

/// <summary>
/// OB-331 (fixed): another player's vehicle the net vehicle list has none for (a Mobile Artillery, "NULL" there), or has
/// another for (an Ordnance Truck of index 0, an APC there), comes as itself by its profile's name. The index alone (an
/// older build's) is the list's where it has one; where it has none, which ended the game, or this game lacks the profile
/// said, another vehicle stands in, so the games' units stay numbered alike.
/// </summary>
TEST_CASE_ISOLATED("game: another player's unlisted vehicle comes as itself, and one no list names ends no game")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view MobileArtillery = "PV21150";
    constexpr std::string_view OrdnanceTruck = "PV22200";
    constexpr std::string_view ArmoredCarrier = "PV20600";
    GRenderer = static_cast<int>(MCRendererKind::Software);
    MCTestGuest::Guest ann("ANN", MCMatchRule::Supported);
    MCTestGuest::Guest bob("BOB", MCMatchRule::Supported);
    MCCampaignScreen& screen = PlanMatch(ann, UnlistedVehiclePort, InnerSphereTeam, bob);
    MCRemadeTest::FieldMechs(screen, 2);
    screen.ChooseTab(MCCampaignScreen::MCTab::Briefing);
    MCTestGame::RunFrame(FlowFrame);
    size_t slot = 0;

    while (slot < MCDeploy::Slots && MCDeploy::Open(slot))
    {
        ++slot;
    }

    REQUIRE(slot < MCDeploy::Slots);
    MCLogVehicleList stock;
    const auto sent = [&](std::string_view profile, std::string_view said)
    {
        const std::shared_ptr<MCLogVehicle> vehicle = stock.AddVehicle(profile, false, false, false);
        CHECK_EQ(vehicle->StockProfile, std::string(profile));
        const MCDeployForce force{.Lance = static_cast<uint8_t>(slot / MCDeploy::GroupSlots),
                                  .Slot = static_cast<uint8_t>(slot % MCDeploy::GroupSlots),
                                  .NameIndex = static_cast<uint8_t>(vehicle->NameIndex),
                                  .VehicleProfile = std::string(said)};
        GlobalLog()->HandleDeployForceMessage(bob.Id(), PackDeployForce(force));
        MCTestGame::RunFrame(FlowFrame);
        const std::shared_ptr<MCLogPart> shown = MCDeploy::SlotUnit(slot);
        const std::string name = shown != nullptr ? shown->FileName : std::string();
        GlobalLog()->HandleRemoveForceMessage(bob.Id(), PackRemoveForce(force.Lance, force.Slot));
        return std::pair(name, vehicle->FileName);
    };

    for (const std::string_view profile : {MobileArtillery, OrdnanceTruck, ArmoredCarrier})
    {
        const MCTest::Scope named{std::string(profile)};
        const auto [shown, own] = sent(profile, profile);
        CHECK(!own.empty());
        CHECK_EQ(shown, own);
    }

    const std::string carrier = sent(ArmoredCarrier, "").first;
    CHECK(!carrier.empty());
    CHECK_EQ(sent(MobileArtillery, "").first, carrier);
    CHECK_EQ(sent(MobileArtillery, "pv99999").first, carrier);
    CHECK_EQ(sent(OrdnanceTruck, "").first, carrier);

    // An older build's with more in its list than this one's.
    const auto lance = static_cast<uint8_t>(slot / MCDeploy::GroupSlots);
    const auto place = static_cast<uint8_t>(slot % MCDeploy::GroupSlots);
    GlobalLog()->HandleDeployForceMessage(
        bob.Id(), PackDeployForce({.Lance = lance, .Slot = place, .NameIndex = std::numeric_limits<uint8_t>::max()}));
    REQUIRE(MCDeploy::SlotUnit(slot) != nullptr);
    CHECK_EQ(MCDeploy::SlotUnit(slot)->FileName, carrier);
    GlobalLog()->HandleRemoveForceMessage(bob.Id(), PackRemoveForce(lance, place));

    // This game's own says its name, and an index an older build has a vehicle for.
    ann.Watch(MCMPMessageType::DeployForce);
    const std::shared_ptr<MCLogVehicle> own = stock.AddVehicle(MobileArtillery, false, false, false);
    GlobalLog()->SendAddVehicleMessage(*own, lance, place);
    REQUIRE(MCTestGuest::SettleUntil([&ann] { return !ann.Watched(MCMPMessageType::DeployForce).empty(); }));
    std::optional<MCDeployForce> said = UnpackDeployForce(ann.Watched(MCMPMessageType::DeployForce).back());
    REQUIRE(said.has_value());
    CHECK_EQ(said->VehicleProfile, std::string(MobileArtillery));
    CHECK(said->NameIndex != static_cast<uint8_t>(own->NameIndex));
}
