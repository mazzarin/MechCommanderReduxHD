#include "stdafx.h"
#include "MCRefusedNames.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCFakeUpdaterBackend.h"
#include "MCMenusPictures.h"
#include "MCTestFans.h"
#include "MCTestGuest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "fakes/MCServiceScript.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSmackerWindow.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCScreenChange.h"
#include "gui/MCScreenFlow.h"
#include "lib/MCFatal.h"
#include "lib/MCFile.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "linkup/MCFidpSession.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCCampaignsMenu.h"
#include "logistics/MCCoopHostWindow.h"
#include "logistics/MCCoopSession.h"
#include "logistics/MCDriverNotice.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMapPackage.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCMissionNames.h"
#include "logistics/MCMods.h"
#include "logistics/MCModsFolder.h"
#include "logistics/MCPrefsScreen.h"
#include "logistics/MCRegistrySettings.h"
#include "logistics/MCSaves.h"
#include "main/MCInventoryList.h"
#include "main/MCHdSettings.h"
#include "logistics/MCSettingsModel.h"
#include "logistics/MCStore.h"
#include "logistics/MCPurVehicleList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCSoloMissions.h"
#include "logistics/MCSavesMenu.h"
#include "logistics/MCUpdateModel.h"
#include "logistics/MCUpdateScreen.h"
#include "main/MCGamePaths.h"
#include "main/MCGameStrings.h"
#include "main/MCLogistics.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "main/MCUpdater.h"
#include "update/MCUpdateWork.h"
#include "mission/MCMission.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "main/MCFanCampaign.h"
#include "platform/MCInput.h"
#include "platform/MCRegistry.h"
#include "ui/MCRmlChecks.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <thread>

// Port-only (SPEC-menus.md's stage 7): the main menu remade, its submenu MULTIPLAYER in its panel, and CAMPAIGNS (you,
// 5 Dec) and SOLO MISSIONS (6 Dec), screens of their own, from the keys and the mouse, drawn the same on every machine
// and laid out at every players' window.

namespace
{
    using MCTestGuest::ClickOn;
    using MCTestGuest::OnMainMenu;
    using MCTestGuest::Panel;

    constexpr float FlowFrame = 1.0f / 60.0f;
    constexpr int32_t MostChangeFrames = 600;
    /// <summary>Frames the menus take to lay a new window out and draw it whole.</summary>
    constexpr int32_t SettleFrames = 4;
    /// <summary>The game's names for its own "before the mission" saves (Port Arthur's), as the game writes them.</summary>
    constexpr uint32_t PortArthurBefore = 0x37b;
    constexpr int SaveNameLength = 199;
    /// <summary>The game's string of its build's version (the registry's "Version", a dot after it).</summary>
    constexpr uint32_t BuildVersionString = 0x282;
    constexpr int BuildVersionLength = 99;
    /// <summary>Another build's version, as the registry holds it after an update.</summary>
    constexpr std::string_view OtherBuildVersion = "MCX v0.0 0000.";
    /// <summary>The games service the count is asked of, and how many it says are online.</summary>
    constexpr std::string_view Service = "wss://games.test";
    constexpr std::string_view ServiceVersion = "0.6.0 (812)";
    constexpr std::string_view OnlineAnswer = R"({"online":37})";
    constexpr std::string_view OnlineLine = "37 players online";
    /// <summary>The newer version the fake updater finds.</summary>
    constexpr std::string_view NewVersion = "0.2.2 (480)";

    /// <summary>MCTestGame::RunWhileChanging, at these tests' frames.</summary>
    void RunWhileChanging()
    {
        MCTestGame::RunWhileChanging(FlowFrame);
    }

    void SettleWindow()
    {
        for (int32_t frame = 0; frame < SettleFrames; frame++)
        {
            MCTestGame::RunFrame(FlowFrame);
        }
    }

    /// <summary>
    /// The frames at the recorded windows (MCMenusPictures::CheckWindowFrames), the mouse in the window's corner over no
    /// choice (one under it is drawn in its hover's blue).
    /// </summary>
    void CheckFrames(MCDisplay& display, std::string_view name,
                     const std::array<uint32_t, MCMenusPictures::FrameWindows.size()>& hashes)
    {
        MCScreenInput::RealMove(0, 0);
        MCMenusPictures::CheckWindowFrames(display, name, hashes, SettleWindow);
    }

    /// <summary>A key pressed and let go as the player does it, and the change it starts run out.</summary>
    void Press(SDL_Scancode key)
    {
        MCScreenInput::RealKey(key);
        RunWhileChanging();
    }

    /// <summary>A click on <paramref name="id"/> of <paramref name="panel"/>, and the change it starts run out.</summary>
    void Click(MCMainPanel panel, const char* id)
    {
        ClickOn(panel, id);
        RunWhileChanging();
    }

    /// <summary>Whether the panel shows with nothing over it (on the menus' layer's top).</summary>
    bool OnTop(MCMainPanel panel)
    {
        const std::shared_ptr<MCMainMenuScreen> top = MCRemadeTest::OnTop<MCMainMenuScreen>();
        return top != nullptr && top.get() == &Panel(panel) && !MCScreenChange::Running();
    }

    /// <summary>The flow's stack now.</summary>
    std::vector<MCScreenFlow::MCScreenId> StackNow()
    {
        const std::span<const MCScreenFlow::MCScreenId> stack = MCScreenFlow::Stack();
        return {stack.begin(), stack.end()};
    }

    /// <summary>The element with the keys' focus in the menus' context; none without one.</summary>
    Rml::Element* Focused()
    {
        const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
        REQUIRE(menus.has_value());
        return menus->get().Menus().Context().GetFocusElement();
    }

    /// <summary>The id of the element with the keys' focus; empty without one.</summary>
    std::string FocusId()
    {
        const Rml::Element* focus = Focused();
        return focus != nullptr ? focus->GetId() : std::string();
    }

    /// <summary>The words a panel's element shows.</summary>
    std::string Words(MCMainPanel panel, const char* id)
    {
        return MCRemadeTest::Words(Panel(panel), id);
    }

    bool Visible(MCMainPanel panel, const char* id)
    {
        return MCRemadeTest::Visible(Panel(panel), id);
    }

    /// <summary>CAMPAIGNS, made (a screen of its own: logistics/MCCampaignsMenu).</summary>
    MCCampaignsScreen& CampaignsScreen()
    {
        const MCOptionalRef<MCCampaignsScreen> screen = MCCampaignsMenu::Screen();
        REQUIRE(screen.has_value());
        return screen->get();
    }

    /// <summary>Whether CAMPAIGNS shows with nothing over it, the change that showed it over.</summary>
    bool OnCampaigns()
    {
        const std::shared_ptr<MCCampaignsScreen> top = MCRemadeTest::OnTop<MCCampaignsScreen>();
        return top != nullptr && !MCScreenChange::Running();
    }

    /// <summary>A click on CAMPAIGNS' <paramref name="id"/>, and the change it starts run out.</summary>
    void ClickCampaigns(const char* id)
    {
        Rml::Element* element = MCTestGuest::ElementOf(CampaignsScreen(), id);
        REQUIRE(element != nullptr);
        MCTestGuest::RealClickOn(*element);
        RunWhileChanging();
    }

    /// <summary>Whether the remade briefing shows (stage 8's), whole, the change that showed it over.</summary>
    bool OnBriefing()
    {
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        return logistics != nullptr && MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing) &&
               MCCampaignMenu::Shown() && MCCampaignMenu::Ready() && !MCScreenChange::Running();
    }

    /// <summary>Waits for the old briefing; when it doesn't come, what shows instead.</summary>
    void RequireBriefing()
    {
        if (MCTestGuest::SettleUntil(OnBriefing))
        {
            return;
        }

        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        FAIL(std::format("no briefing: logistics state {}, the briefing current {} and showing {}, a remade screen "
                         "showing {}, a change running {}, the mission's state {}, the flow's stack {}",
                         logistics->LogisticsState, MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing),
                         MCCampaignMenu::Shown(), MCRmlFlow::Showing(), MCScreenChange::Running(),
                         std::to_underlying(Mission()->State), MCScreenFlow::StackText()));
    }

    /// <summary>
    /// The briefing's way back to the main menu (1998's MAIN MENU there): between missions, the campaign behind it.
    /// </summary>
    void BackFromBriefing()
    {
        MCMenuScreens::LeaveCampaign();
        RunWhileChanging();
        REQUIRE(OnMainMenu());
    }

    /// <summary>
    /// The original campaign started and saved as its first mission begins, then the main menu as a start of the game
    /// finds it with that save: no campaign loaded (CONTINUE, not RETURN TO GAME).
    /// </summary>
    void SaveFirstMission()
    {
        NewCampaign();
        RunWhileChanging();
        const std::string before = MCFormatPrintf(LoadGameString(PortArthurBefore, SaveNameLength).c_str(), 1, 1);
        REQUIRE_EQ(MCLogistics::SaveCampaign(before), 0);
        BackFromBriefing();
        GlobalLog()->CurrentMission = -1;
        Panel(MCMainPanel::Main).Refresh();
        SettleWindow();
    }

    /// <summary>
    /// Down pressed until <paramref name="id"/> has the focus (the first press after a change or a click only shows the
    /// ring), at most a press a choice.
    /// </summary>
    void FocusOn(const char* id)
    {
        constexpr int32_t MostPresses = 12;

        for (int32_t press = 0; press < MostPresses && FocusId() != id; press++)
        {
            Press(SDL_SCANCODE_DOWN);
        }

        REQUIRE_EQ(FocusId(), id);
    }

    /// <summary>Whether the quit question shows over the main menu, its heading the question.</summary>
    std::shared_ptr<MCRmlScreen> QuitQuestion()
    {
        std::shared_ptr<MCRmlScreen> question = MCRemadeTest::OnTop<MCRmlScreen>();

        if (question == nullptr || MCRemadeTest::Words(*question, "heading") != MCMenuScreens::QuitQuestion)
        {
            return nullptr;
        }

        return question;
    }

    /// <summary>The top and the foot of <paramref name="element"/>'s border, in the window's pixels.</summary>
    float Top(Rml::Element& element)
    {
        return element.GetAbsoluteOffset(Rml::BoxArea::Border).y;
    }

    float Foot(Rml::Element& element)
    {
        return Top(element) + element.GetBox().GetSize(Rml::BoxArea::Border).y;
    }

    /// <summary>
    /// What <see cref="CheckLayout"/> looks at: a main menu panel (its foot above the legal lines' bar), or CAMPAIGNS (a
    /// screen of its own in LOAD GAME's place, checked as LOAD GAME is: its rhythm too).
    /// </summary>
    enum class MCLaidOut : uint8_t
    {
        Panel,
        Screen,
    };

    /// <summary>The panel's state at every players' window: the layout and legibility checks' findings, by window.</summary>
    void CheckLayout(std::string_view what, MCLaidOut laidOut = MCLaidOut::Panel)
    {
        const MCOptionalRef<MCRmlMenus> running = MCRmlMenus::Running();
        REQUIRE(running.has_value());
        MCRmlMenus& menus = running->get();
        int width = 0;
        int height = 0;
        REQUIRE(SDL_GetWindowSizeInPixels(&MCInput::Display()->Window(), &width, &height));

        for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::PlayersWindows)
        {
            menus.SetWindow(window.Width, window.Height);
            menus.Frame();
            const float unit = MCRmlMenus::MenusUnit(window.Width, window.Height);
            const std::string where = std::format("{} {}x{}: ", what, window.Width, window.Height);
            CHECK_EQ(where + MCRmlChecks::BoxProblems(menus.Menus().Context()), where);
            CHECK_EQ(where + MCRmlChecks::Illegible(menus.Menus().Context(), unit), where);

            if (laidOut == MCLaidOut::Screen)
            {
                CHECK_EQ(where + MCRmlChecks::RhythmProblems(menus.Menus().Context(), unit), where);
                continue;
            }

            // The panel's foot above the legal lines' bar, as the frames draw it.
            const MCTest::Scope scope{where};
            const std::shared_ptr<MCMainMenuScreen> shown = MCRemadeTest::OnTop<MCMainMenuScreen>();
            REQUIRE(shown != nullptr);
            Rml::Element* panel = MCTestGuest::ElementOf(*shown, "menu");
            Rml::Element* legal = MCTestGuest::ElementOf(*shown, "legal");
            REQUIRE(panel != nullptr);
            REQUIRE(legal != nullptr);
            const float panelFoot = Foot(*panel);
            const float legalTop = Top(*legal);
            CHECK_EQ(where + (panelFoot > legalTop
                                  ? std::format("the panel's foot at {} under the legal lines' top at {}", panelFoot,
                                                legalTop)
                                  : std::string()),
                     where);
        }

        // The window's own size again, laid out, for the clicks after.
        menus.SetWindow(width, height);
        SettleWindow();
    }

    /// <summary>
    /// The single missions a player's report listed besides the three shipped (28 Nov): copies of a shipped .sol under
    /// these names, which no campaign file is named for, so they can't be read.
    /// </summary>
    constexpr std::string_view ShippedSolo = "ACEHUNT";
    constexpr std::string_view SoloExtension = ".sol";
    constexpr std::array<std::string_view, 8> CopiedSolos = {"ASD",   "C1_01", "C1_02", "C1_03",
                                                             "C1_04", "C1_05", "C1_06", "C1_07"};
    /// <summary>
    /// One more copy, whose campaign file (put in memory, with the blocks the load reads) names a mission the install
    /// doesn't have.
    /// </summary>
    constexpr std::string_view LostSolo = "LOST";
    constexpr std::string_view LostCampaign = "FITini\n[Movies]\nul numMovies = 0\n[Scenarios]\nul numScenarios = 1\n"
                                              "ul LastScenario = 0\nst Scenario0 = \"nomission\"\nFITend\n";
    /// <summary>The master file of a single mission (MCLogistics' MissionName for a .sol: "campaign" and its name).</summary>
    constexpr std::string_view SoloMasterPrefix = "campaign";
    /// <summary>
    /// More copies, so YOUR MISSIONS' list (the copies, LOST and these) is longer than its room at every window; how many
    /// it lists then. The shipped THEGUNS (Destroy Garrison) is MechCommander Gold's last.
    /// </summary>
    constexpr size_t PaddingSolos = 11;
    constexpr std::string_view PaddingFormat = "PAD{:02}";
    constexpr size_t LongSoloList = 20;
    constexpr std::string_view LastSolo = "THEGUNS";
    constexpr size_t GoldSolos = 3;
    /// <summary>Xenocide &amp; Bengal Lancers' solo missions, as the release's content list counts them.</summary>
    constexpr uint64_t XenocideSolos = 49;
    /// <summary>X-Ray &amp; DSC Raid's.</summary>
    constexpr uint64_t XraySolos = 1;
    /// <summary>The windows SOLO MISSIONS' long list is walked from the keys at: 4:3, 16:9 and 21:9 (3440x1440's).</summary>
    constexpr std::array<MCMenusPictures::MCWindowSize, 3> KeyWindows = {{{640, 480}, {1280, 720}, {1280, 536}}};
    /// <summary>How far a row may lie past its list's room and still show whole (RmlUi's layout is floats).</summary>
    constexpr float ViewSlack = 0.5f;

    /// <summary>The files the test put (MCFileSystem::PutImage) taken away, however the test ends.</summary>
    class PutFiles
    {
    public:
        PutFiles() = default;
        PutFiles(const PutFiles&) = delete;
        PutFiles& operator=(const PutFiles&) = delete;

        ~PutFiles() { MCFileSystem::ClearPutImages(); }
    };

    /// <summary><paramref name="text"/> put in memory as the game file <paramref name="gamePath"/> (MCFileSystem::PutImage).</summary>
    void PutText(const std::string& gamePath, std::string text)
    {
        MCFileSystem::PutImage(gamePath, [text = std::move(text)]
                               { return std::optional(std::vector<uint8_t>(text.begin(), text.end())); });
    }

    /// <summary>The mission file <paramref name="name"/> (data\missions\, its <c>.fit</c> or as named).</summary>
    std::string MissionFile(std::string_view name, std::string_view extension = ".fit")
    {
        return GamePath(MissionPath, name, extension);
    }

    /// <summary>The campaign file of the single mission <paramref name="solo"/> (MCLogistics' MissionName for it).</summary>
    std::string SoloCampaignFile(std::string_view solo)
    {
        return MissionFile(std::format("{}{}", SoloMasterPrefix, solo));
    }

    /// <summary>A copy of the shipped <see cref="ShippedSolo"/> as the single mission <paramref name="name"/>.</summary>
    void CopySolo(std::string_view name)
    {
        REQUIRE(MCFileSystem::CopyFile(GamePath(SavePath, ShippedSolo, SoloExtension),
                                       GamePath(SavePath, name, SoloExtension)));
    }

    /// <summary>
    /// The pinned save folder's single missions (<see cref="MCTestGame::PinnedSaves"/>: the three shipped) made twelve,
    /// as a player's: <see cref="CopiedSolos"/>, and <see cref="LostSolo"/> with its campaign file.
    /// </summary>
    void AddSolos()
    {
        for (const std::string_view name : CopiedSolos)
        {
            CopySolo(name);
        }

        CopySolo(LostSolo);
        PutText(SoloCampaignFile(LostSolo), std::string(LostCampaign));

        for (size_t pad = 1; pad <= PaddingSolos; ++pad)
        {
            CopySolo(std::format(PaddingFormat, pad));
        }
    }

    /// <summary>The row of SOLO MISSIONS' source shown named <paramref name="mission"/>.</summary>
    int SoloRowOf(std::string_view mission)
    {
        const std::vector<MCSoloScreen::MCRow>& rows = MCTestGuest::SoloScreen().Rows();
        const auto found = std::ranges::find(rows, mission, &MCSoloScreen::MCRow::Mission);
        REQUIRE(found != rows.end());
        return static_cast<int>(found - rows.begin());
    }

    /// <summary>
    /// Copies of the shipped <see cref="ShippedSolo"/> whose reads stop each at a step (MCSaves::MCSoloFault), the files
    /// each is given in memory; and, as its row and PLAY say why it can't start, that sentence.
    /// </summary>
    constexpr std::string_view BrokenSolo = "BROKEN";
    constexpr std::string_view NoCampaignSolo = "NOCAMP";
    constexpr std::string_view PastSolo = "PAST";
    constexpr std::string_view NoBriefingFileSolo = "NOBRIEF";
    constexpr std::string_view NoBriefingSolo = "NOTEXT";
    /// <summary>One whose briefing has no title in 1998's layout, and its first heading: it plays, named by it.</summary>
    constexpr std::string_view NoTitleSolo = "NOTITLE";
    constexpr std::string_view NoTitleHeading = "AMBUSH AT DAWN";
    constexpr std::string_view NoTitleLine = "Buy 245 tons with 325,000 RP";
    constexpr std::array<std::pair<std::string_view, std::string_view>, 5> RefusedSolos = {{
        {BrokenSolo, "Its file BROKEN.sol can't be read."},
        {NoBriefingFileSolo, "Its mission file nobrief.fit names no briefing."},
        {NoCampaignSolo, "Its campaign file campaignNOCAMP.fit is missing."},
        {NoBriefingSolo, "Its briefing notext.txt is missing."},
        {PastSolo, "Its mission isn't in campaignPAST.fit."},
    }};
    /// <summary>The rows then: the three shipped, the five refused and the one with no title.</summary>
    constexpr size_t FaultySoloList = 9;
    /// <summary>The shipped mission's files the one with no title copies, and what it names in them.</summary>
    constexpr std::string_view ShippedScenario = "AceHunt";
    constexpr std::string_view ShippedBriefing = "xsbrf0401.TXT";
    constexpr std::string_view NoTitleScenario = "notitle";
    constexpr std::string_view NoTitleBriefing = "notitle.txt";
    /// <summary>A player's briefing: 1998's head, its title centred without stars.</summary>
    constexpr std::string_view NoTitleText = "%fm%fc1%c****CLASSIFIED****%n\r\n"
                                             "%fs%fc4%cFEDCOM:NIGHTFALL/01PRDN01%n\r\n"
                                             "%fc5%c----------%n\r\n"
                                             "%fc6%cAMBUSH AT DAWN%n\r\n"
                                             "%fc21-Destroy Ace Madcat%n%n\r\n"
                                             "%fc5%c----------%n\r\n"
                                             "%fc4The aces wait in the hills.%n%n\r\n"
                                             "%fc6<<<<END DISPATCH\r\n";

    /// <summary>
    /// A campaign file of one scenario, <paramref name="scenario"/>, or of none, with the blocks the load reads (its
    /// movies none: MCMission::ReadMissionLists).
    /// </summary>
    std::string CampaignOf(std::optional<std::string_view> scenario)
    {
        constexpr std::string_view Head = "FITini\n[Movies]\nul numMovies = 0\n[Scenarios]\n";
        return scenario.has_value()
                   ? std::format("{}ul numScenarios = 1\nul LastScenario = 0\nst Scenario0 = \"{}\"\nFITend\n", Head,
                                 *scenario)
                   : std::format("{}ul numScenarios = 0\nul LastScenario = 0\nFITend\n", Head);
    }

    /// <summary>The game file <paramref name="gamePath"/>'s text as the game reads it (loose, or its FastFile's).</summary>
    std::string GameText(const std::string& gamePath)
    {
        MCFile file;
        REQUIRE_EQ(file.Open(gamePath), 0);
        std::string text(file.FileSize(), '\0');
        REQUIRE_EQ(file.Read(std::span(reinterpret_cast<uint8_t*>(text.data()), text.size())),
                   static_cast<int32_t>(text.size()));
        return text;
    }

    /// <summary><paramref name="text"/> with its one <paramref name="from"/> made <paramref name="to"/>.</summary>
    std::string Swapped(std::string text, std::string_view from, std::string_view to)
    {
        const size_t at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    }

    /// <summary>The pinned save folder's single missions made nine: <see cref="RefusedSolos"/> and the one with no title.</summary>
    void AddFaultySolos()
    {
        std::ofstream(MCFileSystem::ResolveWrite(GamePath(SavePath, BrokenSolo, SoloExtension))) << "not a save";

        for (const std::string_view name : {NoCampaignSolo, PastSolo, NoBriefingFileSolo, NoBriefingSolo, NoTitleSolo})
        {
            CopySolo(name);
        }

        PutText(SoloCampaignFile(PastSolo), CampaignOf(std::nullopt));
        PutText(SoloCampaignFile(NoBriefingFileSolo), CampaignOf("nobrief"));
        PutText(MissionFile("nobrief"), "FITini\n[Campaign]\nl MaxTonnage = 245\nFITend\n");
        PutText(SoloCampaignFile(NoBriefingSolo), CampaignOf("notext"));
        PutText(MissionFile("notext"),
                "FITini\n[Campaign]\nst BriefingFile = \"notext.txt\"\nl MaxTonnage = 245\nFITend\n");
        // The one with no title the shipped mission under another name, as a player's copy is, its briefing a player's.
        PutText(SoloCampaignFile(NoTitleSolo),
                Swapped(GameText(SoloCampaignFile(ShippedScenario)), std::format("\"{}\"", ShippedScenario),
                        std::format("\"{}\"", NoTitleScenario)));
        PutText(MissionFile(NoTitleScenario),
                Swapped(GameText(MissionFile(ShippedScenario)), ShippedBriefing, NoTitleBriefing));
        PutText(MissionFile(NoTitleBriefing, ""), std::string(NoTitleText));
    }

    /// <summary>
    /// A copy of the shipped single mission whose briefing has neither a title in 1998's layout nor a centred heading:
    /// it plays, named by its file's name.
    /// </summary>
    constexpr std::string_view UnheadedSolo = "UNHEADED";
    constexpr std::string_view UnheadedScenario = "unheaded";
    constexpr std::string_view UnheadedBriefing = "unheaded.txt";
    constexpr std::string_view UnheadedText = "%fm%fc1%c****CLASSIFIED****%n\r\n"
                                              "%fs%fc4%cFEDCOM:NIGHTFALL/01PRDN01%n\r\n"
                                              "%fc5%c----------%n\r\n"
                                              "%fc21-Destroy Ace Madcat%n%n\r\n"
                                              "%fc5%c----------%n\r\n"
                                              "%fc4The aces wait in the hills.%n%n\r\n"
                                              "%fc6<<<<END DISPATCH\r\n";

    /// <summary>The pinned save folder's single missions and <see cref="UnheadedSolo"/>, its files in memory.</summary>
    void AddUnheadedSolo()
    {
        CopySolo(UnheadedSolo);
        PutText(SoloCampaignFile(UnheadedSolo),
                Swapped(GameText(SoloCampaignFile(ShippedScenario)), std::format("\"{}\"", ShippedScenario),
                        std::format("\"{}\"", UnheadedScenario)));
        PutText(MissionFile(UnheadedScenario),
                Swapped(GameText(MissionFile(ShippedScenario)), ShippedBriefing, UnheadedBriefing));
        PutText(MissionFile(UnheadedBriefing, ""), std::string(UnheadedText));
    }

    /// <summary>
    /// The Astra review's a4-3: single missions whose script stops their load, each with its own unheaded briefing
    /// (named by its file's name), and the sentence its row and PLAY say: one whose script is missing, one whose mission
    /// file names none.
    /// </summary>
    constexpr std::string_view NoScriptSolo = "NOSCRIPT";
    constexpr std::string_view NoScriptNameSolo = "NONAME";
    constexpr std::array<std::pair<std::string_view, std::string_view>, 2> ScriptlessSolos = {{
        {NoScriptSolo, "Its script noscript.abl is missing."},
        {NoScriptNameSolo, "Its mission file noname.fit names no script."},
    }};

    /// <summary>The pinned save folder's single missions and <see cref="ScriptlessSolos"/>, their files in memory.</summary>
    void AddScriptlessSolos()
    {
        CopySolo(NoScriptSolo);
        PutText(SoloCampaignFile(NoScriptSolo), CampaignOf("noscript"));
        PutText(MissionFile("noscript"), "FITini\n[Campaign]\nst BriefingFile = \"noscript.txt\"\nl MaxTonnage = 245\n"
                                         "[Script]\nst ScenarioScript = \"noscript\"\nFITend\n");
        PutText(MissionFile("noscript.txt", ""), std::string(UnheadedText));
        CopySolo(NoScriptNameSolo);
        PutText(SoloCampaignFile(NoScriptNameSolo), CampaignOf("noname"));
        PutText(MissionFile("noname"),
                "FITini\n[Campaign]\nst BriefingFile = \"noname.txt\"\nl MaxTonnage = 245\nFITend\n");
        PutText(MissionFile("noname.txt", ""), std::string(UnheadedText));
    }

    /// <summary>
    /// A copy of the shipped single mission with a script of its own, which has a mistake: its row and page look as any
    /// other's until PLAY, whose look at the scripts finds it.
    /// </summary>
    constexpr std::string_view MistakenSolo = "MISTAKEN";
    constexpr std::string_view MistakenScript = "module Mistaken : integer;\r\ncode\r\n    Fleg1 = TRUE;\r\n"
                                                "    return(0);\r\nendmodule.\r\n";
    constexpr std::string_view MistakenSays = "Its script mistaken.abl has a mistake on line 3: undefined identifier.";

    void AddMistakenSolo()
    {
        CopySolo(MistakenSolo);
        PutText(SoloCampaignFile(MistakenSolo), CampaignOf("mistaken"));
        PutText(MissionFile("mistaken"), "FITini\n[Campaign]\nst BriefingFile = \"mistaken.txt\"\nl MaxTonnage = 245\n"
                                         "[Script]\nst ScenarioScript = \"mistaken\"\nFITend\n");
        PutText(MissionFile("mistaken.txt", ""), std::string(UnheadedText));
        PutText(MissionFile("mistaken", ".abl"), std::string(MistakenScript));
    }

    /// <summary>Whether <paramref name="row"/> shows whole in its list's room (the list scrolled to it).</summary>
    bool InView(Rml::Element& row)
    {
        Rml::Element* list = row.GetParentNode();
        REQUIRE(list != nullptr);
        const float roomTop = Top(*list) + list->GetClientTop();
        return Top(row) >= roomTop - ViewSlack && Foot(row) <= roomTop + list->GetClientHeight() + ViewSlack;
    }

    /// <summary>
    /// SOLO MISSIONS' long list at the window now: longer than its room, the rail beside it, BACK and PLAY whole in the
    /// panel under it; then Down from the first row to the last and Up back, each row picked, with the focus, in view.
    /// </summary>
    void CheckLongSoloList()
    {
        const MCSoloScreen& solo = MCTestGuest::SoloScreen();
        Rml::Element* list = MCTestGuest::ElementOf(solo, "list");
        Rml::Element* panel = MCTestGuest::ElementOf(solo, "solo");
        Rml::Element* back = MCTestGuest::ElementOf(solo, "back");
        Rml::Element* play = MCTestGuest::ElementOf(solo, "main");
        REQUIRE(list != nullptr);
        REQUIRE(panel != nullptr);
        REQUIRE(back != nullptr);
        REQUIRE(play != nullptr);
        CHECK(list->GetScrollHeight() > list->GetClientHeight() + ViewSlack);
        // The rail takes its room at the list's right.
        CHECK(list->GetClientWidth() < list->GetBox().GetSize(Rml::BoxArea::Padding).x);
        CHECK(Foot(*list) <= Top(*back) + ViewSlack);

        for (Rml::Element* button : {back, play})
        {
            const MCTest::Scope scope{button->GetId()};
            CHECK(Top(*button) >= Top(*panel));
            CHECK(Foot(*button) <= Foot(*panel));
        }

        const std::vector<Rml::Element*> rows = MCTestGuest::RowsOf(solo, "list");
        REQUIRE_EQ(rows.size(), LongSoloList);
        REQUIRE_EQ(solo.Picked(), 0);
        rows.front()->Focus(true);
        SettleWindow();
        CHECK(InView(*rows.front()));
        const auto reached = [&solo, &rows](size_t row)
        {
            const MCTest::Scope scope{std::format("row {}", row)};
            CHECK_EQ(solo.Picked(), static_cast<int>(row));
            CHECK(Focused() == rows[row]);
            CHECK(InView(*rows[row]));
        };

        for (size_t row = 1; row < rows.size(); ++row)
        {
            Press(SDL_SCANCODE_DOWN);
            reached(row);
        }

        for (size_t row = rows.size() - 1; row-- > 0;)
        {
            Press(SDL_SCANCODE_UP);
            reached(row);
        }
    }
}

/// <summary>
/// The main menu, its submenus and MULTIPLAYER's two states over the painting on the software renderer, the whole
/// window at 640x480, 1280x720 and 1280x1024, the hashes recorded (the Mac's and Windows' alike with the game's data):
/// the menu with no save, with one (CONTINUE named), between missions (RETURN TO GAME leading, SAVE GAME after LOAD
/// GAME), CAMPAIGNS on a started campaign and on one not started, SOLO MISSIONS, MULTIPLAYER (INTERNET with the count
/// online, LAN), MULTIPLAYER with no network, and QUIT's question. With <c>--shots</c> each is saved.
/// </summary>
TEST_CASE_ISOLATED("game: the main menu and its submenus draw the same on every machine")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    MCTestUpdater::MCFakeUpdater updater;
    MCServiceScript::ListScript list;
    std::string asked;
    const MCServiceScript::SetupScope service(MCServiceScript::ListOpener(list),
                                              MCServiceScript::Answering(std::string(OnlineAnswer), asked), Service,
                                              ServiceVersion);
    GRenderer = static_cast<int>(MCRendererKind::Software);
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(display->RendererKind() == MCRendererKind::Software);
    RunWhileChanging();
    MCUpdater::Found(std::string(NewVersion), "Night missions.");
    SettleWindow();
    REQUIRE(OnMainMenu());

    // No save: no CONTINUE; the version line and UPDATE at the foot.
    CHECK(!Visible(MCMainPanel::Main, "continue"));
    CHECK(!Visible(MCMainPanel::Main, "return"));
    CHECK(!Visible(MCMainPanel::Main, "save"));
    CHECK(Visible(MCMainPanel::Main, "solo"));
    CHECK_EQ(Words(MCMainPanel::Main, "version"),
             std::format("Redux HD {}", ReleaseOf(MCTestUpdater::FakeRunningVersion)));
    CHECK_EQ(Words(MCMainPanel::Main, "update"), std::format("Update to {}", ReleaseOf(NewVersion)));
    CheckFrames(*display, "main_menu", {0xf41cdccf, 0x298e2975, 0xa69d2f53});

    // A save: CONTINUE, naming where it opens.
    SaveFirstMission();
    CHECK_EQ(Panel(MCMainPanel::Main).ContinueLine(), "Original campaign · Operation 1, Mission 1");
    CHECK(Visible(MCMainPanel::Main, "continue"));
    CheckFrames(*display, "main_menu_continue", {0x00ca5f0a, 0x01e23fbd, 0x206f7224});

    // Between missions (from the briefing): RETURN TO GAME leads, naming the mission; SAVE GAME after LOAD GAME.
    NewCampaign();
    RunWhileChanging();
    BackFromBriefing();
    CHECK_EQ(Words(MCMainPanel::Main, "return-line"), "Original campaign · Operation 1, Mission 1");
    CHECK(Visible(MCMainPanel::Main, "return"));
    CHECK(Visible(MCMainPanel::Main, "save"));
    CHECK(!Visible(MCMainPanel::Main, "continue"));
    CheckFrames(*display, "main_menu_between", {0xbb69664a, 0x888447d1, 0x59870a01});
    GlobalLog()->CurrentMission = -1;
    Panel(MCMainPanel::Main).Refresh();
    SettleWindow();

    // CAMPAIGNS, a screen of its own: MechCommander Gold's two, the original (its save) picked, its page the briefing map
    // of the mission its CONTINUE plays, CO-OP, LOAD and NEW CAMPAIGN before it; the expansion, not started, CO-OP and
    // NEW CAMPAIGN, its first mission's map.
    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    MCCampaignsScreen& screen = CampaignsScreen();
    const std::vector<MCCampaignsScreen::MCRow>& campaigns = screen.Rows();
    REQUIRE_EQ(campaigns.size(), size_t{2});
    CHECK_EQ(campaigns[0].Group, "MechCommander Gold");
    CHECK(campaigns[0].Heads);
    CHECK_EQ(campaigns[0].Name, "MechCommander");
    CHECK_EQ(campaigns[0].Credit, "FASA Interactive · ");
    CHECK_EQ(campaigns[0].Line, "30 missions · Operation 1, Mission 1");
    CHECK(!campaigns[1].Heads);
    CHECK_EQ(campaigns[1].Name, "Desperate Measures");
    CHECK_EQ(campaigns[1].Credit, "FASA Interactive · ");
    CHECK_EQ(campaigns[1].Line, "12 missions · Not started");
    CHECK_EQ(MCRemadeTest::Words(screen, "count"), "2 campaigns");
    CHECK_EQ(screen.Picked(), 0);
    CHECK_EQ(MCRemadeTest::Words(screen, "page-name"), "MechCommander");
    CHECK_EQ(MCRemadeTest::Words(screen, "main"), "Continue");
    CHECK(MCRemadeTest::Visible(screen, "load-saves"));
    CHECK(MCRemadeTest::Visible(screen, "new"));
    CHECK_EQ(screen.PictureSource(), "map:mis0101");
    CheckFrames(*display, "campaigns", {0xd5e80dea, 0x54c23803, 0x2f0c4351});
    screen.Pick(1);
    SettleWindow();
    CHECK_EQ(MCRemadeTest::Words(screen, "page-name"), "Desperate Measures");
    CHECK_EQ(MCRemadeTest::Words(screen, "main"), "New campaign");
    CHECK(!MCRemadeTest::Visible(screen, "load-saves"));
    CHECK(!MCRemadeTest::Visible(screen, "new"));
    CHECK_EQ(screen.PictureSource(), "map:MCX0101");
    CheckFrames(*display, "campaigns_new", {0x84f5c70e, 0x42713674, 0x5925527c});

    // Port-only (SPEC-campaigns.md): a fan campaign's package as the updater has it, after the release's two: not got (its
    // size and GET), downloading (its sentence and meter, STOP plain, as UPDATE's), failed for want of space (RETRY).
    MCUpdater::MCCampaignPackage xenocide{.Id = "xenocide-bengal",
                                          .Version = "1.0",
                                          .Name = "Xenocide 1.0",
                                          .Campaigns = {{.Slot = "original",
                                                         .Name = "Xenocide",
                                                         .Missions = 19,
                                                         .Credit = "Shadowcat, remade by RizZen and magicX"},
                                                        {.Slot = "expansion",
                                                         .Name = "Bengal Lancers",
                                                         .Missions = 12,
                                                         .Credit = "Akula, remade by RizZen and magicX"}},
                                          .Solos = XenocideSolos,
                                          .Bytes = 127'900'000};
    const MCUpdater::MCCampaignPackage offered = xenocide;
    MCMainMenuModel::SetPackagesForTests(std::vector{xenocide});
    screen.SetUp(false);
    screen.Pick(2);
    SettleWindow();
    CHECK_EQ(MCRemadeTest::Words(screen, "count"), "4 campaigns");
    CHECK_EQ(MCRemadeTest::Words(screen, "page-name"), "Xenocide");
    CHECK_EQ(MCRemadeTest::Words(screen, "main"), "Get");
    CHECK(!MCRemadeTest::Visible(screen, "remove"));
    // Its picture, which the release ships (its first mission's map; Desperate Measures' first, a stand-in, here).
    CHECK(screen.PictureSource().empty());
    const PutFiles shipped;
    const std::optional<std::string> standInMap = MCLogistics::BriefingMapFile("MCX0101");
    REQUIRE(standInMap.has_value());
    std::optional<std::vector<uint8_t>> standInPicture = MCFanCampaign::MCReader(std::nullopt).Read(*standInMap);
    REQUIRE(standInPicture.has_value());
    const std::optional<std::string> shippedPath = MCFanCampaign::PicturePath(xenocide.Id, MCFanCampaign::OriginalSlot);
    REQUIRE(shippedPath.has_value());
    MCFileSystem::PutImage(*shippedPath, [picture = std::move(*standInPicture)] { return std::optional(picture); });
    screen.SetUp(false);
    SettleWindow();
    CHECK_EQ(screen.PictureSource(), "campaign:xenocide-bengal.original");
    CheckFrames(*display, "campaigns_get", {0x8ce5b7e8, 0x83ab618c, 0x4a7ef329});
    xenocide.Chosen = true;
    xenocide.Stage = MCUpdater::MCStage::Downloading;
    xenocide.Received = 52'000'000;
    xenocide.Expected = 127'900'000;
    MCMainMenuModel::SetPackagesForTests(std::vector{xenocide});
    screen.SetUp(false);
    SettleWindow();
    CHECK_EQ(MCRemadeTest::Words(screen, "main"), "Stop");
    CHECK_EQ(MCRemadeTest::Words(screen, "page-say"), "Downloading: 52.0 of 127.9 MB.");
    CheckFrames(*display, "campaigns_downloading", {0x279dfdbd, 0x5d355946, 0xb1fdd1ba});
    xenocide.Stage = MCUpdater::MCStage::Failed;
    xenocide.Failure = MCUpdateWork::MCFailureKind::DiskFull;
    xenocide.NeededBytes = 127'900'000;
    xenocide.FreeBytes = 40'000'000;
    MCMainMenuModel::SetPackagesForTests(std::vector{xenocide});
    screen.SetUp(false);
    SettleWindow();
    CHECK_EQ(MCRemadeTest::Words(screen, "main"), "Retry");
    CHECK_EQ(MCRemadeTest::Words(screen, "page-say"), "Not enough space: 127.9 MB needed, 40.0 MB free.");
    CheckFrames(*display, "campaigns_no_space", {0x9e35e836, 0xc9199f1f, 0x2fd4bb63});
    // Chosen, its download not begun behind an update's: waiting, no action.
    xenocide.Stage = MCUpdater::MCStage::None;
    xenocide.Failure = MCUpdateWork::MCFailureKind::Other;
    xenocide.Hold = MCUpdater::MCHdHold::UpdateDownloading;
    MCMainMenuModel::SetPackagesForTests(std::vector{xenocide});
    screen.SetUp(false);
    SettleWindow();
    CHECK(!MCRemadeTest::Visible(screen, "main"));
    CHECK_EQ(MCRemadeTest::Words(screen, "page-say"), "Waiting for the update to download.");
    CheckFrames(*display, "campaigns_waiting", {0xdde7ef3d, 0x71d48614, 0x3e42ca34});
    MCMainMenuModel::SetPackagesForTests(std::nullopt);
    screen.SetUp(false);
    SettleWindow();
    // BACK: the main menu again.
    ClickCampaigns("back");
    REQUIRE(OnMainMenu());

    // SOLO MISSIONS, a screen of its own (you, 6 Dec): MechCommander Gold's three alone (no stepper), by their
    // briefings' names, their tons and RP; the first picked, its page (its map) and PLAY.
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    MCSoloScreen& soloScreen = MCTestGuest::SoloScreen();
    CHECK_EQ(soloScreen.Choices().size(), size_t{1});
    const std::vector<MCSoloScreen::MCRow>& solos = soloScreen.Rows();
    REQUIRE_EQ(solos.size(), GoldSolos);
    CHECK_EQ(solos[0].Mission, "Destroy All Aces");
    CHECK_EQ(solos[0].Tons, "245");
    CHECK_EQ(solos[0].Points, "325,000");
    CHECK_EQ(solos[1].Mission, "Port Arthur Redux");
    CHECK_EQ(solos[1].Tons, "990");
    CHECK_EQ(solos[1].Points, "425,000");
    CHECK_EQ(solos[2].Mission, "Destroy Garrison");
    CHECK_EQ(solos[2].Tons, "200");
    CHECK_EQ(solos[2].Points, "185,000");
    CHECK_EQ(soloScreen.Picked(), 0);
    CHECK_EQ(soloScreen.MainWord(), "Play");
    CHECK(!soloScreen.MainOff());
    CheckFrames(*display, "solo_missions", {0xbb701706, 0x817ed7e3, 0x61ed6a07});

    // Port-only (SPEC-campaigns.md): the package as the updater offers it, after Gold's on the stepper: not got (its
    // MISSIONS, the release's count, SIZE and what comes with it; GET), downloading (its sentence and meter, STOP
    // plain), chosen and waiting behind an update's (no action).
    MCUpdater::MCCampaignPackage solosPackage = offered;
    MCMainMenuModel::SetPackagesForTests(std::vector{solosPackage});
    soloScreen.SetUp(false);
    REQUIRE_EQ(soloScreen.Choices().size(), size_t{2});
    soloScreen.Choose(1);
    SettleWindow();
    CHECK(soloScreen.Rows().empty());
    CHECK_EQ(MCRemadeTest::Words(soloScreen, "page-name"), soloScreen.Choices()[1].Name);
    CHECK_EQ(soloScreen.Choices()[1].Solos, std::optional<uint64_t>{XenocideSolos});
    CHECK_EQ(soloScreen.MainWord(), "Get");
    CheckFrames(*display, "solo_missions_get", {0x1766d543, 0xb482d226, 0x1853a906});
    solosPackage.Chosen = true;
    solosPackage.Stage = MCUpdater::MCStage::Downloading;
    solosPackage.Received = 52'000'000;
    solosPackage.Expected = 127'900'000;
    MCMainMenuModel::SetPackagesForTests(std::vector{solosPackage});
    soloScreen.SetUp(false);
    SettleWindow();
    CHECK_EQ(soloScreen.Chosen(), 1);
    CHECK_EQ(soloScreen.MainWord(), "Stop");
    CHECK_EQ(soloScreen.PageSay(), "Downloading: 52.0 of 127.9 MB.");
    CheckFrames(*display, "solo_missions_downloading", {0xa183c800, 0x0e9a7c31, 0x63cff10d});
    solosPackage.Stage = MCUpdater::MCStage::None;
    solosPackage.Hold = MCUpdater::MCHdHold::UpdateDownloading;
    MCMainMenuModel::SetPackagesForTests(std::vector{solosPackage});
    soloScreen.SetUp(false);
    SettleWindow();
    CHECK(soloScreen.MainWord().empty());
    CHECK_EQ(soloScreen.PageSay(), "Waiting for the update to download.");
    CheckFrames(*display, "solo_missions_waiting", {0xdd3b3ef7, 0xff43eeff, 0xd1430241});
    CHECK_EQ(soloScreen.StepLine(), "Waiting to download");
    CHECK_EQ(MCRemadeTest::Words(soloScreen, "empty"), "Waiting to download.");
    MCMainMenuModel::SetPackagesForTests(std::nullopt);
    soloScreen.SetUp(true);
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    // MULTIPLAYER: INTERNET, the count online under it once the service answers, and LAN.
    Click(MCMainPanel::Main, "multiplayer");
    REQUIRE(MCTestGuest::SettleUntil(
        [] { return MCTestGuest::OnAccess() && Panel(MCMainPanel::Multiplayer).OnlineLine() == OnlineLine; }));
    CHECK(Visible(MCMainPanel::Multiplayer, "internet"));
    CHECK(Visible(MCMainPanel::Multiplayer, "lan"));
    CHECK(!Visible(MCMainPanel::Multiplayer, "retry"));
    CheckFrames(*display, "main_menu_multiplayer", {0x3cc068b7, 0x3718bfb2, 0x3a8826ef});

    // No network: it says so where INTERNET and LAN would be, RETRY under it.
    MCMainMenuModel::SetNetworkForTests(false);
    Click(MCMainPanel::Multiplayer, "back");
    Click(MCMainPanel::Main, "multiplayer");
    REQUIRE(OnTop(MCMainPanel::Multiplayer));
    CHECK(Panel(MCMainPanel::Multiplayer).Offline());
    CHECK(!Visible(MCMainPanel::Multiplayer, "internet"));
    CHECK(!Visible(MCMainPanel::Multiplayer, "lan"));
    CHECK(Visible(MCMainPanel::Multiplayer, "retry"));
    CheckFrames(*display, "main_menu_offline", {0x03e7901b, 0x9c330e6d, 0x779b1dde});
    MCMainMenuModel::SetNetworkForTests(std::nullopt);
    Click(MCMainPanel::Multiplayer, "back");
    REQUIRE(OnMainMenu());

    // QUIT's question over the main menu.
    Click(MCMainPanel::Main, "quit");
    REQUIRE(QuitQuestion() != nullptr);
    CheckFrames(*display, "main_menu_quit", {0x96b757f5, 0xb66d208c, 0x15520621});
    Press(SDL_SCANCODE_ESCAPE);
    CHECK(QuitQuestion() == nullptr);
    CHECK(OnMainMenu());
}

/// <summary>
/// The main menu and its submenus at every window the players' reports name, with the longest lines they show (a
/// campaign's save, between missions with RETURN TO GAME and SAVE GAME, an update waiting): every element inside the
/// window, no two siblings overlapping, no text spilling or cut (MCRmlChecks::BoxProblems); every text at least 8
/// units high, at its contrast (MCRmlChecks::Illegible).
/// </summary>
/// <summary>
/// Tool (Redux HD's fan campaigns, SPEC-campaigns.md): <c>--campaigns-shots yes</c>, with <c>--shots &lt;folder&gt;</c> and
/// <c>--game</c> an install with packages: CAMPAIGNS with each campaign picked in turn, the packages in the game folder as
/// the updater has them got (REMOVE beside their size), with their campaigns and the packages each sits on, then
/// REMOVE's question over the first fan campaign whose package others sit on (naming those that go with it), else over
/// the first, each saved for the frames' comparison and its picture's hash printed. <c>--campaigns-shots &lt;width&gt;x&lt;height&gt;</c> takes
/// them at that window instead of the frames' (a window narrower than 3:2 puts the credit on the page).
/// </summary>
TEST_CASE_ISOLATED("tool: --campaigns-shots saves CAMPAIGNS with each campaign picked and REMOVE's question")
{
    const std::optional<std::string_view> shots = MCTest::Option("campaigns-shots");

    if (!shots.has_value() || !MCTestGame::Available())
    {
        return;
    }

    // The frames' window (the style frames are drawn at 1280x720), or the one the option names.
    constexpr int FrameWidth = 1280;
    constexpr int FrameHeight = 720;
    int shotWidth = FrameWidth;
    int shotHeight = FrameHeight;

    if (const size_t by = shots->find('x'); by != std::string_view::npos)
    {
        const std::string_view width = shots->substr(0, by);
        const std::string_view height = shots->substr(by + 1);
        const bool read = std::from_chars(width.data(), width.data() + width.size(), shotWidth).ec == std::errc{} &&
                          std::from_chars(height.data(), height.data() + height.size(), shotHeight).ec == std::errc{};

        if (!read)
        {
            std::cout << std::format("  --campaigns-shots {}: a window is <width>x<height>\n", *shots);
        }

        REQUIRE(read);
    }

    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    // The install's mods, those on in the test's user folder.
    MCMods::Game().Start();
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(MCMenusPictures::SetWindowPixels(*display, shotWidth, shotHeight));
    RunWhileChanging();
    SettleWindow();
    REQUIRE(OnMainMenu());
    std::vector<MCUpdater::MCCampaignPackage> got;

    for (const MCFanCampaign::MCPackage& package : MCFanCampaign::Installed(MCFileSystem::GameRoot()))
    {
        std::vector<MCContentList::MCCampaignFacts> campaigns;

        for (const MCFanCampaign::MCCampaign& campaign : package.Campaigns)
        {
            campaigns.push_back(MCContentList::MCCampaignFacts{
                .Slot = std::string(campaign.Expansion ? MCFanCampaign::ExpansionSlot : MCFanCampaign::OriginalSlot),
                .Name = campaign.Name});
        }

        got.push_back(MCUpdater::MCCampaignPackage{.Id = package.Id,
                                                   .Name = package.Name,
                                                   .Campaigns = std::move(campaigns),
                                                   .Over = package.Over,
                                                   .Installed = true,
                                                   .Chosen = true,
                                                   .Bytes = package.Bytes});
    }

    MCMainMenuModel::SetPackagesForTests(got);
    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    MCCampaignsScreen& screen = CampaignsScreen();
    std::optional<int> firstFan;
    // The first row picked, then each next one with Down, as a player steps: the list scrolls to the row picked.
    screen.Pick(0);

    for (size_t row = 0; row < screen.Campaigns().size(); row++)
    {
        const MCMainMenuModel::MCCampaignEntry& campaign = screen.Campaigns()[row];

        if (!firstFan.has_value() && campaign.Package.has_value())
        {
            firstFan = static_cast<int>(row);
        }

        if (row > 0)
        {
            Press(SDL_SCANCODE_DOWN);
        }

        REQUIRE_EQ(screen.Picked(), static_cast<int>(row));
        SettleWindow();
        std::cout << std::format("  {} ({}): {}\n", campaign.Name, campaign.Line(),
                                 MCMenusPictures::WindowNow(*display, std::format("campaigns_row{:02}", row)));
    }

    REQUIRE(firstFan.has_value());
    const std::vector<MCMainMenuModel::MCCampaignEntry>& rows = screen.Campaigns();
    const auto satOn = std::ranges::find_if(
        rows, [](const MCMainMenuModel::MCCampaignEntry& campaign)
        { return campaign.Package.has_value() && !MCMainMenuModel::PackagesOver(*campaign.Package).empty(); });
    screen.Pick(satOn != rows.end() ? static_cast<int>(satOn - rows.begin()) : *firstFan);
    SettleWindow();
    screen.PressRemove();
    SettleWindow();
    REQUIRE(screen.Dialog());
    std::cout << std::format("  REMOVE: {} {}: {}\n", screen.Dialog()->Saying().Question,
                             screen.Dialog()->Saying().First, MCMenusPictures::WindowNow(*display, "campaigns_remove"));
    MCMainMenuModel::SetPackagesForTests(std::nullopt);
}

TEST_CASE_ISOLATED("game: the main menu and its submenus lay out and read at every window the players' reports name")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestUpdater::MCFakeUpdater updater;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    MCUpdater::Found(std::string(NewVersion), "Night missions.");
    SaveFirstMission();
    REQUIRE(OnTop(MCMainPanel::Main));
    CheckLayout("main menu");

    NewCampaign();
    RunWhileChanging();
    BackFromBriefing();
    CheckLayout("between missions");
    GlobalLog()->CurrentMission = -1;
    Panel(MCMainPanel::Main).Refresh();
    SettleWindow();

    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    CheckLayout("campaigns", MCLaidOut::Screen);
    CampaignsScreen().Pick(1);
    CheckLayout("campaigns, not started", MCLaidOut::Screen);
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnTop(MCMainPanel::Main));
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    CheckLayout("solo missions", MCLaidOut::Screen);

    // Port-only (SPEC-campaigns.md): packages not got, downloading, on the stepper and their pages: the five's longest
    // name (Xenocide & Bengal Lancers) and longest credit (X-Ray's).
    const std::vector<MCUpdater::MCCampaignPackage> longest = {
        {.Id = "xenocide-bengal",
         .Version = "Reloaded",
         .Name = "Xenocide & Bengal Lancers",
         .Campaigns = {{.Slot = "original", .Name = "Xenocide", .Credit = "Shadowcat, remade by RizZen and magicX"}},
         .Solos = XenocideSolos,
         .Chosen = true,
         .Bytes = 127'900'000,
         .Stage = MCUpdater::MCStage::Downloading,
         .Received = 52'000'000,
         .Expected = 127'900'000},
        {.Id = "xray-dsc",
         .Version = "Reloaded",
         .Name = "X-Ray & DSC Raid",
         .Campaigns = {{.Slot = "original",
                        .Name = "X-Ray",
                        .Credit = "magicX, Salgoth and WolfCross, remade by RizZen and magicX"}},
         .Solos = XraySolos,
         .Bytes = 19'400'000}};
    MCMainMenuModel::SetPackagesForTests(longest);
    MCSoloScreen& solo = MCTestGuest::SoloScreen();
    solo.SetUp(false);
    REQUIRE_EQ(solo.Choices().size(), longest.size() + 1);

    for (int choice = 1; choice < static_cast<int>(solo.Choices().size()); choice++)
    {
        solo.Choose(choice);
        CheckLayout(std::format("solo missions, {} not got", solo.Choices()[static_cast<size_t>(choice)].Name),
                    MCLaidOut::Screen);
    }

    MCMainMenuModel::SetPackagesForTests(std::nullopt);
    solo.SetUp(true);
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnTop(MCMainPanel::Main));
    Click(MCMainPanel::Main, "multiplayer");
    REQUIRE(OnTop(MCMainPanel::Multiplayer));
    CheckLayout("multiplayer");
    MCMainMenuModel::SetNetworkForTests(false);
    Click(MCMainPanel::Multiplayer, "retry");
    REQUIRE(OnTop(MCMainPanel::Multiplayer));
    CheckLayout("multiplayer, no network");
    MCMainMenuModel::SetNetworkForTests(std::nullopt);
}

/// <summary>
/// The main menu from the keys alone: the focus on its first choice as it shows, Up and Down along the choices, Enter
/// pressing the one with the focus; CAMPAIGNS on its picked campaign, Escape back; SOLO MISSIONS' Enter playing the
/// mission with the focus (its briefing), Escape there back to the main menu; MULTIPLAYER's LAN and Escape back to it,
/// Escape again to the main menu; Escape on the main menu asking QUIT's question, Escape there keeping the game.
/// </summary>
TEST_CASE_ISOLATED("game: the main menu and its submenus work from the keys")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    CHECK_EQ(FocusId(), "campaigns");

    // CAMPAIGNS: the focus on the picked campaign; Down and Up through the list, the main action following the pick;
    // Escape back.
    Press(SDL_SCANCODE_RETURN);
    REQUIRE(OnCampaigns());
    CHECK_EQ(CampaignsScreen().Picked(), 0);
    CHECK(Focused() != nullptr && Focused()->IsClassSet("list-row"));
    Press(SDL_SCANCODE_DOWN);
    CHECK_EQ(CampaignsScreen().Picked(), 1);
    CHECK_EQ(MCRemadeTest::Words(CampaignsScreen(), "main"), "New campaign");
    Press(SDL_SCANCODE_UP);
    CHECK_EQ(CampaignsScreen().Picked(), 0);
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    // Down to SOLO MISSIONS (past LOAD GAME), and Up and Down again: Enter opens it, Enter again plays the first
    // mission.
    CHECK_EQ(FocusId(), "campaigns");
    Press(SDL_SCANCODE_DOWN);
    CHECK_EQ(FocusId(), "load");
    Press(SDL_SCANCODE_DOWN);
    CHECK_EQ(FocusId(), "solo");
    Press(SDL_SCANCODE_UP);
    CHECK_EQ(FocusId(), "load");
    Press(SDL_SCANCODE_DOWN);
    CHECK_EQ(FocusId(), "solo");
    Press(SDL_SCANCODE_RETURN);
    REQUIRE(MCTestGuest::OnSolo());
    Press(SDL_SCANCODE_RETURN);
    RequireBriefing();
    CHECK(Solo);
    const std::vector<MCScreenFlow::MCScreenId> briefing = {MCMenuScreens::Main(), MCMenuScreens::Campaign()};
    CHECK(StackNow() == briefing);
    // The briefing's way back: the main menu between missions, RETURN TO GAME (the single mission's) with the focus.
    BackFromBriefing();
    CHECK_EQ(FocusId(), "return");
    CHECK_EQ(Words(MCMainPanel::Main, "return-line"), "Solo mission");
    CHECK(!Visible(MCMainPanel::Main, "save"));

    // MULTIPLAYER: LAN (the focus's after INTERNET, or first without it), Escape back to MULTIPLAYER, Escape again.
    FocusOn("multiplayer");
    Press(SDL_SCANCODE_RETURN);
    REQUIRE(MCTestGuest::SettleUntil(MCTestGuest::OnAccess));

    if (FocusId() == "internet")
    {
        Press(SDL_SCANCODE_DOWN);
    }

    CHECK_EQ(FocusId(), "lan");
    Press(SDL_SCANCODE_RETURN);
    REQUIRE(MCTestGuest::SettleUntil(MCTestGuest::OnLan));
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(MCTestGuest::SettleUntil(MCTestGuest::OnAccess));
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    // Escape: QUIT's question, the focus on its answer, for Enter; Escape keeps the game.
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(QuitQuestion() != nullptr);
    CHECK_EQ(FocusId(), "yes");
    Press(SDL_SCANCODE_ESCAPE);
    CHECK(QuitQuestion() == nullptr);
    CHECK(OnMainMenu());
    CHECK(!Mission()->GameOver);
}

/// <summary>
/// SOLO MISSIONS with twenty of the player's own besides the three shipped, as a Windows player's eight copies under
/// other names (28 Nov: the list ran out of its panel over the version line and the legal lines, BACK and PLAY pushed
/// off the window), one whose campaign file names a missing mission, and eleven more copies: none can start, each listed
/// by its file's name, why on its page, PLAY off. YOUR MISSIONS' list scrolls in the panel with the kit's rail, BACK and
/// PLAY under it, at every window the players' reports name; at 4:3, 16:9 and 21:9 Down reaches every row and Up back,
/// each scrolled to; reopened after the list was left at its end, it shows MechCommander Gold's first row picked; Right
/// and Left on the list step the sources; PLAY on Gold's last opens that mission's briefing. The frames are recorded
/// (--shots saves them).
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS' long list scrolls in its panel, BACK and PLAY shown, every row and source "
                   "reached from the keys")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const PutFiles put;
    MCTestUpdater::MCFakeUpdater updater;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics(
        [&pinned]
        {
            pinned.emplace();
            AddSolos();
        }));
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    RunWhileChanging();
    REQUIRE(OnMainMenu());

    // MechCommander Gold's three first, then YOUR MISSIONS: the copies (ASD first) without their campaign files, LOST's
    // naming a mission file it lacks, and the padding's; each can't start, why on its page, PLAY off.
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    MCSoloScreen& solo = MCTestGuest::SoloScreen();
    REQUIRE_EQ(solo.Choices().size(), size_t{2});
    CHECK_EQ(solo.Rows().size(), GoldSolos);
    CHECK_EQ(solo.Rows().back().Mission, "Destroy Garrison");
    MCTestGuest::ChooseSolo(MCSoloMenu::YoursName);
    SettleWindow();
    const std::vector<MCSoloScreen::MCRow>& solos = solo.Rows();
    REQUIRE_EQ(solos.size(), LongSoloList);
    CHECK_EQ(solos.front().Mission, std::string(CopiedSolos.front()));
    CHECK(solos.front().Off);
    CHECK_EQ(solo.PageSay(), "Its campaign file campaignASD.fit is missing.");
    CHECK(solo.MainOff());
    solo.Pick(SoloRowOf(LostSolo));
    CHECK_EQ(solo.PageSay(), "Its mission file nomission.fit is missing.");
    solo.Pick(0);
    SettleWindow();
    CheckFrames(*display, "solo_missions_long", {0x0781a59e, 0x5a5a0212, 0x2725bb4b});
    CheckLayout("twenty solo missions", MCLaidOut::Screen);

    int width = 0;
    int height = 0;
    REQUIRE(SDL_GetWindowSizeInPixels(&display->Window(), &width, &height));

    for (const MCMenusPictures::MCWindowSize& window : KeyWindows)
    {
        const MCTest::Scope scope{std::format("{}x{}", window.Width, window.Height)};
        REQUIRE(MCMenusPictures::SetWindowPixels(*display, window.Width, window.Height));
        SettleWindow();
        CheckLongSoloList();
    }

    REQUIRE(MCMenusPictures::SetWindowPixels(*display, width, height));
    SettleWindow();

    // Left at the list's end and opened again: on MechCommander Gold's first, the focus on it, in view.
    for (size_t row = 1; row < LongSoloList; ++row)
    {
        Press(SDL_SCANCODE_DOWN);
    }

    REQUIRE_EQ(solo.Picked(), static_cast<int>(LongSoloList - 1));
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    CHECK_EQ(solo.Chosen(), 0);
    const std::vector<Rml::Element*> rows = MCTestGuest::RowsOf(solo, "list");
    REQUIRE_EQ(rows.size(), GoldSolos);
    CHECK_EQ(solo.Picked(), 0);
    CHECK(Focused() == rows.front());
    CHECK(InView(*rows.front()));

    // Right on the list: YOUR MISSIONS, the focus on its first row; Left back.
    Press(SDL_SCANCODE_RIGHT);
    CHECK_EQ(solo.Choices()[static_cast<size_t>(solo.Chosen())].Name, MCSoloMenu::YoursName);
    CHECK_EQ(MCTestGuest::RowsOf(solo, "list").size(), LongSoloList);
    CHECK(Focused() == MCTestGuest::RowsOf(solo, "list").front());
    Press(SDL_SCANCODE_LEFT);
    CHECK_EQ(solo.Chosen(), 0);

    // Q and E step them too, as LOAD GAME's switch, to the ends (nothing moves past them), the focus on the list.
    Press(SDL_SCANCODE_E);
    CHECK_EQ(solo.Chosen(), 1);
    CHECK(Focused() == MCTestGuest::RowsOf(solo, "list").front());
    Press(SDL_SCANCODE_E);
    CHECK_EQ(solo.Chosen(), 1);
    Press(SDL_SCANCODE_Q);
    CHECK_EQ(solo.Chosen(), 0);
    CHECK(Focused() == MCTestGuest::RowsOf(solo, "list").front());
    Press(SDL_SCANCODE_Q);
    CHECK_EQ(solo.Chosen(), 0);

    // PLAY on MechCommander Gold's last: its mission's briefing.
    Press(SDL_SCANCODE_DOWN);
    Press(SDL_SCANCODE_DOWN);
    REQUIRE_EQ(solo.Picked(), static_cast<int>(GoldSolos - 1));
    MCTestGuest::ClickSolo("main");
    RunWhileChanging();
    RequireBriefing();
    CHECK(Solo);
    CHECK_EQ(MCMissionNames::Lowered(MissionName),
             MCMissionNames::Lowered(std::format("{}{}", SoloMasterPrefix, LastSolo)));
}

/// <summary>
/// SOLO MISSIONS with single missions whose reads stop each at a step, as a player's copies and own missions (28 Nov:
/// rows of files' names alone, nothing saying why): one whose .sol can't be read, one whose campaign file is missing,
/// one whose mission number its campaign file lacks, one whose mission file names no briefing, one whose briefing is
/// missing, each listed by its file's name and why, at every players' window inside its row, and PLAY refused with the
/// same sentence. One whose briefing has no title in 1998's layout plays: named by its briefing's first heading, the
/// tons and RP it starts with under it, PLAY opens its briefing. The frames are recorded (--shots saves them).
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS says why each that can't start can't, and plays one whose briefing has no "
                   "1998 title")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const PutFiles put;
    MCTestUpdater::MCFakeUpdater updater;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics(
        [&pinned]
        {
            pinned.emplace();
            AddFaultySolos();
        }));
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    RunWhileChanging();
    REQUIRE(OnMainMenu());

    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    MCSoloScreen& solo = MCTestGuest::SoloScreen();
    CHECK_EQ(solo.Rows().front().Mission, "Destroy All Aces");
    MCTestGuest::ChooseSolo(MCSoloMenu::YoursName);
    SettleWindow();
    const std::vector<MCSoloScreen::MCRow>& solos = solo.Rows();
    REQUIRE_EQ(solos.size(), FaultySoloList - GoldSolos);

    // Each that can't start: dim, its file's name, why on its page, PLAY off.
    for (const auto& [name, why] : RefusedSolos)
    {
        const MCTest::Scope scope{std::string(name)};
        const int row = SoloRowOf(name);
        CHECK(solos[static_cast<size_t>(row)].Off);
        solo.Pick(row);
        CHECK_EQ(solo.PageSay(), std::string(why));
        CHECK(solo.MainOff());
    }

    const int noTitle = SoloRowOf(NoTitleHeading);
    CHECK(!solos[static_cast<size_t>(noTitle)].Off);
    CHECK_EQ(solos[static_cast<size_t>(noTitle)].Tons, "245");
    CHECK_EQ(solos[static_cast<size_t>(noTitle)].Points, "325,000");
    solo.Pick(0);
    SettleWindow();
    CheckFrames(*display, "solo_missions_faults", {0xec73ee2f, 0x366c1e99, 0xffce5ca1});
    CheckLayout("solo missions that can't start", MCLaidOut::Screen);

    // PLAY on each that can't start: refused, its click going no further, the list as it was.
    for (const auto& [name, why] : RefusedSolos)
    {
        const MCTest::Scope scope{std::string(name)};
        solo.Pick(SoloRowOf(name));
        SettleWindow();
        MCTestGuest::ClickSolo("main");
        RunWhileChanging();
        CHECK(!MCRmlDialogs::Shown());
        CHECK_EQ(GlobalLog()->CurrentMission, -1);
        CHECK(MCTestGuest::OnSolo());
    }

    // PLAY on the one with no title: its briefing, its campaign file the game's own load opened.
    solo.Pick(noTitle);
    SettleWindow();
    MCTestGuest::ClickSolo("main");
    RunWhileChanging();
    RequireBriefing();
    CHECK(Solo);
    CHECK_EQ(MCMissionNames::Lowered(MissionName),
             MCMissionNames::Lowered(std::format("{}{}", SoloMasterPrefix, NoTitleSolo)));
    REQUIRE(MCCampaignMenu::Screen().has_value());
    CHECK_EQ(MCCampaignMenu::Screen()->get().Title(), std::string(NoTitleHeading));
}

/// <summary>
/// The Astra review's a4-3: a single mission whose script is missing, or whose mission file names none, can't start (its
/// load crashed in 0.8.2): SOLO MISSIONS lists it dim, its page saying why, PLAY off and refused.
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS says one whose script is missing or unnamed can't start, PLAY refused")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const PutFiles put;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics(
        [&pinned]
        {
            pinned.emplace();
            AddScriptlessSolos();
        }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());

    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    MCSoloScreen& solo = MCTestGuest::SoloScreen();
    MCTestGuest::ChooseSolo(MCSoloMenu::YoursName);
    SettleWindow();

    for (const auto& [name, why] : ScriptlessSolos)
    {
        const MCTest::Scope scope{std::string(name)};
        const int row = SoloRowOf(name);
        CHECK(solo.Rows()[static_cast<size_t>(row)].Off);
        solo.Pick(row);
        SettleWindow();
        CHECK_EQ(solo.PageSay(), std::string(why));
        CHECK(solo.MainOff());
        MCTestGuest::ClickSolo("main");
        RunWhileChanging();
        CHECK(!MCRmlDialogs::Shown());
        CHECK_EQ(GlobalLog()->CurrentMission, -1);
        CHECK(MCTestGuest::OnSolo());
    }
}

/// <summary>
/// Port-only (Redux HD): PLAY on a single mission whose script has a mistake says which on its page, and stays on SOLO
/// MISSIONS. Red before: the game ended on it as the mission loaded.
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS says the mistake in a mission's script, where PLAY ended the game")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const PutFiles put;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics(
        [&pinned]
        {
            pinned.emplace();
            AddMistakenSolo();
        }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    MCSoloScreen& solo = MCTestGuest::SoloScreen();
    MCTestGuest::ChooseSolo(MCSoloMenu::YoursName);
    const int row = SoloRowOf(MistakenSolo);
    solo.Pick(row);
    SettleWindow();
    CHECK(!solo.MainOff());
    CHECK_EQ(solo.PageSay(), "");

    MCTestGuest::ClickSolo("main");
    RunWhileChanging();
    CHECK(MCTestGuest::OnSolo());
    CHECK_EQ(GlobalLog()->CurrentMission, -1);
    CHECK_EQ(solo.Picked(), row);
    CHECK_EQ(solo.PageSay(), std::string(MistakenSays));
    CHECK(solo.MainOff());
    CHECK(solo.Rows()[static_cast<size_t>(row)].Off);
}

/// <summary>
/// Port-only (Redux HD, the WIP 15 review's Other 5): SOLO MISSIONS' single missions are read ahead while the main menu
/// shows (off the game's thread since 6 Dec, logistics/MCSoloMissions), and kept: its press reads none, and a later open
/// reads again only one whose file changed. Each open read every .sol, its campaign file, mission and briefing in the
/// press (a few ms with the three shipped, more with each fan one).
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS' missions are read ahead and kept, one read again only once its file changes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    MCSoloMissions& missions = MCSoloMissions::Game();

    // The main menu's reads ahead, a piece a frame: the single missions' look among them, off the game's thread.
    for (int32_t frame = 0; frame < MostChangeFrames && (missions.Reads() == 0 || missions.Looking()); frame++)
    {
        MCTestGame::RunFrame(FlowFrame);
        missions.Update();
    }

    const uint64_t ahead = missions.Reads();
    REQUIRE(ahead > 0);
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    const size_t rows = MCTestGuest::SoloScreen().Rows().size();
    CHECK_EQ(rows, static_cast<size_t>(ahead));
    CHECK_EQ(missions.Reads(), ahead);
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    // One .sol written again (a later time; the pinned save folder's copy, in the tests' user folder): the next open
    // reads it alone.
    constexpr std::string_view SoloFile = ".sol";
    const std::filesystem::path sol = MCFileSystem::ResolveWrite(GamePath(SavePath, ShippedSolo, SoloFile));
    REQUIRE(std::filesystem::is_regular_file(sol));
    constexpr auto Later = std::chrono::seconds(10);
    std::filesystem::last_write_time(sol, std::filesystem::last_write_time(sol) + Later);
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    CHECK_EQ(MCTestGuest::SoloScreen().Rows().size(), rows);
    CHECK_EQ(missions.Reads(), ahead + 1);
}

namespace
{
    /// <summary>The single mission of a player's whose script comes after it (the r16 review's).</summary>
    constexpr std::string_view LateScriptSolo = "LATESCRIPT";
    constexpr std::string_view LateScriptScenario = "latescript";

    /// <summary>The release's single mission <paramref name="name"/> as the last look found it (YOUR MISSIONS' own).</summary>
    MCOptionalRef<const MCSoloMissions::MCMission> YoursFound(std::string_view name)
    {
        for (const MCSoloMissions::MCSource& source : MCSoloMissions::Game().Sources())
        {
            for (const MCSoloMissions::MCMission& mission : source.Missions)
            {
                if (MCMissionNames::Lowered(mission.Solo.Name) == MCMissionNames::Lowered(name))
                {
                    return mission;
                }
            }
        }

        return std::nullopt;
    }
}

/// <summary>
/// The r16 review: a single mission is read again once its script comes (a player's .sol whose .abl is added after):
/// its script and what that includes are stamped with its other files. Its row said "missing" until the game restarted.
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS reads a mission again once its missing script is added, which plays then")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const PutFiles put;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics(
        [&pinned]
        {
            pinned.emplace();
            CopySolo(LateScriptSolo);
            PutText(SoloCampaignFile(LateScriptSolo), CampaignOf(LateScriptScenario));
            PutText(MissionFile(LateScriptScenario),
                    std::format("FITini\n[Campaign]\nst BriefingFile = \"{0}.txt\"\nl MaxTonnage = 245\n"
                                "[Script]\nst ScenarioScript = \"{0}\"\nFITend\n",
                                LateScriptScenario));
            PutText(MissionFile(LateScriptScenario, ".txt"), std::string(UnheadedText));
        }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    MCSoloMissions& missions = MCSoloMissions::Game();
    const std::vector<std::string> order;
    missions.Settle();
    missions.Look(order);
    missions.Settle();
    MCOptionalRef<const MCSoloMissions::MCMission> found = YoursFound(LateScriptSolo);
    REQUIRE(found.has_value());
    CHECK_EQ(found->get().Solo.Stop.Fault, MCSaves::MCSoloFault::NoScript);

    // Its script written (in the user folder, a file of its own whose stamp a look tells): the next look reads it again.
    const std::filesystem::path script = MCFileSystem::ResolveWrite(MissionFile(LateScriptScenario, ".abl"));
    std::ofstream(script) << "fsm latescript : integer;\nendfsm.\n";
    const uint64_t reads = missions.Reads();
    missions.Look(order);
    missions.Settle();
    found = YoursFound(LateScriptSolo);
    REQUIRE(found.has_value());
    CHECK(found->get().Solo.Plays());
    CHECK_EQ(missions.Reads(), reads + 1);
    std::error_code removed;
    std::filesystem::remove(script, removed);
}

/// <summary>
/// Port-only (Redux HD): a single mission added as a package (logistics/MCAddedMaps.h), its files in no folder of the
/// game's: SOLO MISSIONS lists it with the player's own, and it can be played.
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS lists an added map with the player's own missions")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view AddedSolo = "addedsolo";
    const MCScratchFolder unpacked("mc_added_solo", "map");
    MCAddedFiles added;
    const auto add = [&unpacked, &added](const std::string& gamePath, std::string_view bytes)
    {
        const std::filesystem::path to = unpacked.Path() / std::to_string(added.size());
        std::ofstream(to, std::ios::binary) << bytes;
        added.emplace(MCMapPackage::Lowered(gamePath), to);
    };

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics(
        [&pinned, &added, &add, AddedSolo]
        {
            pinned.emplace();
            const std::filesystem::path shipped = MCFileSystem::Resolve(GamePath(SavePath, ShippedSolo, SoloExtension));
            const std::optional<std::vector<uint8_t>> force = MCMapPackage::BytesOf(shipped);
            REQUIRE(force.has_value());
            add(GamePath(SavePath, AddedSolo, SoloExtension), std::string(force->begin(), force->end()));
            add(SoloCampaignFile(AddedSolo), CampaignOf(AddedSolo));
            add(MissionFile(AddedSolo),
                std::format("FITini\n[Campaign]\nst BriefingFile = \"{0}.txt\"\nl MaxTonnage = 245\n"
                            "[Script]\nst ScenarioScript = \"{0}\"\nFITend\n",
                            AddedSolo));
            add(MissionFile(AddedSolo, ".txt"), UnheadedText);
            add(MissionFile(AddedSolo, ".abl"), "fsm addedsolo : integer;\nendfsm.\n");
            MCFileSystem::SetAddedFiles(added);
        }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    MCSoloMissions& missions = MCSoloMissions::Game();
    missions.Settle();
    missions.Look({});
    missions.Settle();
    const MCOptionalRef<const MCSoloMissions::MCMission> found = YoursFound(AddedSolo);
    REQUIRE(found.has_value());
    CHECK(found->get().Solo.Plays());
    MCFileSystem::SetAddedFiles({});
}

namespace
{
    /// <summary>A package removed and got again under CAMPAIGNS (the r16 review's), its campaign two missions long.</summary>
    constexpr std::string_view ReturningGroup = "mc_returning_package_tests";
    constexpr std::string_view ReturningPackId = "back-pack";
    constexpr std::string_view ReturningManifest = R"j({"id": "back-pack", "name": "Back Pack 1", "version": "1",
        "campaigns": [{"slot": "original", "name": "Back Again", "credit": "A fan", "missions": 2}]})j";
    constexpr std::string_view ReturningCampaign = "Back Again";
    constexpr std::string_view ReturningMaster = "FITini\n[Movies]\nul numMovies = 0\n[Scenarios]\n"
                                                 "ul numScenarios = 2\nul LastScenario = 1\n"
                                                 "st Scenario0 = \"backone\"\nst Scenario1 = \"backtwo\"\nFITend\n";
    constexpr std::string_view ReturningSave = "back save";
    /// <summary>Where the package's folder is moved while it's away: no package's name (a '.' in it).</summary>
    constexpr std::string_view AwaySuffix = ".away";

    /// <summary>
    /// A save named <paramref name="name"/> of the original campaign at its first mission in <paramref name="writes"/>'
    /// save folder: a packet file of its settings, written by the game's writer in the user folder and moved there.
    /// </summary>
    void WriteFanSave(const std::filesystem::path& writes, std::string_view name)
    {
        constexpr std::string_view Settings = "FITini\r\n[Planet]\r\nl Setting=0\r\n[General]\r\nl MissionNumber=0\r\n"
                                              "[ResourcePoints]\r\nul numPoints=1000\r\nFITend\r\n";
        const std::string written = GamePath(SavePath, "written-fan-save", ".sav");
        {
            MCPacketFile out;
            REQUIRE_EQ(out.Create(written), 0);
            out.Reserve(1);
            const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(Settings.data()), Settings.size());
            REQUIRE_EQ(out.WritePacket(0, bytes, MCPacketStorage::Raw), static_cast<int32_t>(bytes.size()));
        }

        std::string folder = SavePath;
        std::ranges::replace(folder, '\\', '/');
        const std::filesystem::path saves = writes / MCFileSystem::FromUtf8(folder);
        std::filesystem::create_directories(saves);
        std::filesystem::rename(MCFileSystem::ResolveWrite(written),
                                saves / MCFileSystem::FromUtf8(std::format("{}.sav", name)));
    }

    /// <summary>CAMPAIGNS' row of <paramref name="name"/> as the screen shows it (REQUIREs it listed).</summary>
    const MCMainMenuModel::MCCampaignEntry& CampaignsRow(std::string_view name)
    {
        const std::vector<MCMainMenuModel::MCCampaignEntry>& rows = CampaignsScreen().Campaigns();
        const auto found = std::ranges::find(rows, name, &MCMainMenuModel::MCCampaignEntry::Name);
        REQUIRE(found != rows.end());
        return *found;
    }
}

namespace
{
    constexpr std::string_view LongestPagesGroup = "mc_campaigns_longest_pages_tests";
    /// <summary>The longest page's campaign (a two-line name and summary), and the one the test starts.</summary>
    constexpr std::string_view LongestCampaignName = "Darkest Hours: Expansion Campaign";
    constexpr std::string_view LongestStartedName = "Darkest Hours: Original Campaign";
    /// <summary>
    /// The release's packages with the longest pages, as their campaign.json gives them: Darkest Hours' two-line names
    /// and two-line summaries, Prometheus's, and X-Ray's longest credit.
    /// </summary>
    constexpr std::array<MCTestFans::MCFanManifest, 3> LongestPages{{
        {"dh42", R"j({"id": "dh42", "name": "Darkest Hours 4.2", "version": "4.2", "campaigns": [
            {"slot": "original", "name": "Darkest Hours: Original Campaign", "credit": "RizZen", "missions": 89,
             "summary": "MechCommander's campaign with X-Ray, Xenocide and Exodus, in one."},
            {"slot": "expansion", "name": "Darkest Hours: Expansion Campaign", "credit": "RizZen", "missions": 41,
             "summary": "Desperate Measures' campaign with Bengal Lancers, Turncoat and DSC Raid, in one."}]})j"},
        {"prometheus", R"j({"id": "prometheus", "name": "Prometheus", "version": "1", "campaigns": [
            {"slot": "original", "name": "Prometheus: Clan Campaign", "credit": "RizZen and NimoStar", "missions": 60,
             "summary": "A Clan campaign of its own, then Darkest Hours' Original from its 35th mission."}]})j"},
        {"xray-dsc", R"j({"id": "xray-dsc", "name": "X-Ray & DSC Raid", "version": "Reloaded", "campaigns": [
            {"slot": "original", "name": "X-Ray", "credit": "magicX, Salgoth and WolfCross, remade by RizZen and magicX",
             "missions": 24}]})j"},
    }};
    /// <summary>A got package's size on its page (Darkest Hours' 105.1 MB, the longest of the five's).</summary>
    constexpr uint64_t LongestPageBytes = 105'100'000;
    /// <summary>The save that starts Darkest Hours' original campaign in the test (CONTINUE, LOAD, NEW CAMPAIGN).</summary>
    constexpr std::string_view LongestPageSave = "dark save";
    /// <summary>A download's bytes so far, and a failed one's free bytes, on a page not got.</summary>
    constexpr uint64_t LongestPageReceived = 52'000'000;
    constexpr uint64_t LongestPageFree = 40'000'000;

    /// <summary>With --shots, the window as <paramref name="name"/> at each recorded frame's window, put back after.</summary>
    void ShotOfPage(std::string_view name)
    {
        if (!MCMenusPictures::ShotPath(name).has_value())
        {
            return;
        }

        MCDisplay& display = *MCInput::Display();
        int width = 0;
        int height = 0;
        REQUIRE(SDL_GetWindowSizeInPixels(&display.Window(), &width, &height));

        for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::FrameWindows)
        {
            REQUIRE(MCMenusPictures::SetWindowPixels(display, window.Width, window.Height));
            SettleWindow();
            static_cast<void>(MCMenusPictures::WindowNow(display, name));
        }

        REQUIRE(MCMenusPictures::SetWindowPixels(display, width, height));
        SettleWindow();
    }

    /// <summary>
    /// Every CAMPAIGNS row picked in turn and its page checked (CheckLayout) at every players' window, each named
    /// <paramref name="state"/>; with --shots, each fan campaign's page too (ShotOfPage). The rows checked, counted.
    /// </summary>
    size_t CheckEveryRow(std::string_view state)
    {
        MCCampaignsScreen& screen = CampaignsScreen();
        const size_t rows = screen.Campaigns().size();

        for (size_t row = 0; row < rows; row++)
        {
            const MCMainMenuModel::MCCampaignEntry& campaign = screen.Campaigns()[row];
            screen.Pick(static_cast<int>(row));
            SettleWindow();
            CheckLayout(std::format("campaigns, {}, {}", campaign.Name, state), MCLaidOut::Screen);

            if (campaign.Package.has_value())
            {
                ShotOfPage(std::format("campaigns_longest_{}_{}", state, row));
            }
        }

        return rows;
    }
}

/// <summary>
/// Port-only (SPEC-campaigns.md; Redux HD, "ALL"): every CAMPAIGNS row's page inside the panel at every players' window,
/// over its foot's rule and buttons, in each state a page has: got and not started (its facts the most it has: PLAYED,
/// MISSIONS, SIZE with REMOVE, TECH BASE, and its summary), got and started (CONTINUE, LOAD, NEW CAMPAIGN), and not got
/// (GET), downloading (its sentence and meter) and failed (RETRY); the longest names, summaries and credits the
/// release's packages give, beside the release's two campaigns.
/// </summary>
TEST_CASE_ISOLATED("game: CAMPAIGNS keeps every row's page inside its panel, the longest fan pages in each state")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    {
        const MCTestFans::MCFansGot fans(LongestPagesGroup, LongestPages);

        if (!fans.Linked())
        {
            return;
        }

        std::vector<MCUpdater::MCCampaignPackage> got;

        for (const MCTestFans::MCFanManifest& manifest : LongestPages)
        {
            got.push_back(
                {.Id = std::string(manifest.Id), .Installed = true, .Chosen = true, .Bytes = LongestPageBytes});
        }

        MCMainMenuModel::SetPackagesForTests(got);
        Click(MCMainPanel::Main, "campaigns");
        REQUIRE(OnCampaigns());
        MCCampaignsScreen& screen = CampaignsScreen();
        screen.Pick(static_cast<int>(std::ranges::find(screen.Campaigns(), std::string(LongestCampaignName),
                                                       &MCMainMenuModel::MCCampaignEntry::Name) -
                                     screen.Campaigns().begin()));
        SettleWindow();
        CHECK(screen.TechShown());
        CHECK(MCRemadeTest::Visible(screen, "remove"));
        CHECK(MCRemadeTest::Visible(screen, "page-summary"));
        CHECK_EQ(CheckEveryRow("got"), size_t{6});
        CHECK(!MCRemadeTest::Visible(screen, "mods"));

        // With the player's mods on, a fan campaign's page has a line more: they're off in it. The game's own hasn't.
        const MCScratchFolder modded(LongestPagesGroup, "mods");
        std::filesystem::create_directories(modded.Path() / "Mods" / "Alpha");
        MCMods::SetRootForTests(modded.Path());
        REQUIRE(MCModsFolder::Write(MCFileSystem::UserRoot(), std::array{MCModsFolder::MCListed{"Alpha", true}}));
        MCMods::Game().Start();
        REQUIRE(MCMods::Game().AnyOn());
        CHECK_EQ(CheckEveryRow("got, mods on"), size_t{6});

        for (size_t row = 0; row < screen.Campaigns().size(); row++)
        {
            screen.Pick(static_cast<int>(row));
            SettleWindow();
            CHECK_EQ(MCRemadeTest::Visible(screen, "mods"), screen.Campaigns()[row].Package.has_value());
        }

        // Started: Darkest Hours' original, a save of it.
        const MCTestFans::MCPackageWrites writes(LongestPages[0].Id);
        WriteFanSave(writes.Folder(), LongestPageSave);
        MCSaves::Game().Refresh();
        screen.SetUp(false);
        SettleWindow();
        CHECK_EQ(CampaignsRow(LongestStartedName).Latest, std::string(LongestPageSave));
        CHECK_EQ(CheckEveryRow("started"), size_t{6});
    }

    // Not got: offered, downloading, failed for want of space.
    std::vector<MCUpdater::MCCampaignPackage> offered = {
        {.Id = "dh42",
         .Version = "4.2",
         .Name = "Darkest Hours 4.2",
         .Campaigns =
             {{.Slot = "original", .Name = "Darkest Hours: Original Campaign", .Missions = 89, .Credit = "RizZen"},
              {.Slot = "expansion", .Name = std::string(LongestCampaignName), .Missions = 41, .Credit = "RizZen"}},
         .Bytes = LongestPageBytes},
        {.Id = "xray-dsc",
         .Version = "Reloaded",
         .Name = "X-Ray & DSC Raid",
         .Campaigns = {{.Slot = "original",
                        .Name = "X-Ray",
                        .Missions = 24,
                        .Credit = "magicX, Salgoth and WolfCross, remade by RizZen and magicX"}},
         .Bytes = LongestPageBytes}};
    MCMainMenuModel::SetPackagesForTests(offered);
    MCCampaignsScreen& screen = CampaignsScreen();
    screen.SetUp(false);
    SettleWindow();
    CHECK_EQ(CheckEveryRow("not got"), size_t{5});

    for (MCUpdater::MCCampaignPackage& package : offered)
    {
        package.Chosen = true;
        package.Stage = MCUpdater::MCStage::Downloading;
        package.Received = LongestPageReceived;
        package.Expected = LongestPageBytes;
    }

    MCMainMenuModel::SetPackagesForTests(offered);
    screen.SetUp(false);
    SettleWindow();
    CHECK_EQ(CheckEveryRow("downloading"), size_t{5});

    for (MCUpdater::MCCampaignPackage& package : offered)
    {
        package.Stage = MCUpdater::MCStage::Failed;
        package.Failure = MCUpdateWork::MCFailureKind::DiskFull;
        package.NeededBytes = LongestPageBytes;
        package.FreeBytes = LongestPageFree;
    }

    MCMainMenuModel::SetPackagesForTests(offered);
    screen.SetUp(false);
    SettleWindow();
    CHECK_EQ(CheckEveryRow("failed"), size_t{5});
    MCMainMenuModel::SetPackagesForTests(std::nullopt);
}

/// <summary>
/// The r16 review: a package got again while CAMPAIGNS shows (removed, its saves kept) shows its saves' CONTINUE and LOAD
/// once the saves are looked at again, which its coming starts (off the game's thread). They stayed hidden, its saves
/// marked removed, until the screen was left.
/// </summary>
TEST_CASE_ISOLATED("game: CAMPAIGNS shows a package's saves again once it's got again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    const std::vector<uint8_t> master(ReturningMaster.begin(), ReturningMaster.end());
    const std::array<MCTestFans::MCFanFile, 1> files{{{"data/missions/mechcmdr1.fit", master}}};
    const std::array<MCTestFans::MCFanManifest, 1> packages{{{ReturningPackId, ReturningManifest, files}}};
    MCSoloMissions::Game().Settle();
    const MCTestFans::MCFansGot fans(ReturningGroup, packages);

    if (!fans.Linked())
    {
        return;
    }

    // Played once: its record (what the game keeps of it, so its saves are named once it's gone) and a save.
    const MCTestFans::MCPackageWrites writes(ReturningPackId);
    std::filesystem::create_directories(writes.Folder());
    std::ofstream(writes.Folder() / MCFileSystem::FromUtf8(MCFanCampaign::Manifest)) << ReturningManifest;
    WriteFanSave(writes.Folder(), ReturningSave);
    const std::optional<std::string> package = std::string(ReturningPackId);
    MCSaves& saves = MCSaves::Game();
    saves.Refresh();
    REQUIRE(saves.Latest(MCSaves::MCCampaign::Original, package).has_value());

    // Removed: its save kept, marked so, off CONTINUE.
    const std::filesystem::path folder = MCFileSystem::GameRoot() / MCFileSystem::FromUtf8(MCFanCampaign::Folder) /
                                         MCFileSystem::FromUtf8(ReturningPackId);
    std::filesystem::path away = folder;
    away += MCFileSystem::FromUtf8(AwaySuffix);
    std::filesystem::rename(folder, away);
    saves.Refresh();
    const MCOptionalRef<const MCSaves::MCSave> kept = saves.Find(ReturningSave, package);
    REQUIRE(kept.has_value());
    CHECK(kept->get().Removed);

    // CAMPAIGNS shows it as the updater lists it, got: no save to continue.
    MCMainMenuModel::SetPackagesForTests(std::vector{MCUpdater::MCCampaignPackage{
        .Id = std::string(ReturningPackId),
        .Name = "Back Pack 1",
        .Campaigns = {{.Slot = std::string(MCFanCampaign::OriginalSlot), .Name = std::string(ReturningCampaign)}},
        .Installed = true,
        .Chosen = true}});
    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    CHECK(CampaignsRow(ReturningCampaign).Latest.empty());

    // Got again: the updater's list moves (a stand-in backend set), and the frames run until the saves' look is in.
    std::filesystem::rename(away, folder);
    {
        const MCTestUpdater::MCFakeUpdater updater;

        for (int32_t frame = 0; frame < MostChangeFrames && CampaignsRow(ReturningCampaign).Latest.empty(); frame++)
        {
            MCTestGame::RunFrame(FlowFrame);
        }
    }

    CHECK_EQ(CampaignsRow(ReturningCampaign).Latest, std::string(ReturningSave));
    const MCOptionalRef<const MCSaves::MCSave> latest = saves.Latest(MCSaves::MCCampaign::Original, package);
    REQUIRE(latest.has_value());
    CHECK_EQ(latest->get().Name, std::string(ReturningSave));
    MCMainMenuModel::SetPackagesForTests(std::nullopt);
}

namespace
{
    /// <summary>
    /// The missions the pictures' test saves the original campaign at: a map each, none its first's (the campaign's own
    /// screens draw that one too).
    /// </summary>
    constexpr std::array<int32_t, 3> SavedMissions = {1, 2, 3};
    /// <summary>CAMPAIGNS' row of the expansion, whose picture no save of the test's shows.</summary>
    constexpr int ExpansionRow = 1;
    /// <summary>The rows of SOLO MISSIONS the pictures' test picks (Gold's first, each a map of its own).</summary>
    constexpr size_t SoloRowsPicked = 6;

    /// <summary>A screen's list: how many rows it has, a row picked, its picture wanted and drawn.</summary>
    struct MCPictureList
    {
        std::string_view Name;
        size_t Rows = 0;
        std::function<void(int)> Pick;
        std::function<std::string()> Wanted;
        std::function<std::string()> Drawn;
    };

    /// <summary><paramref name="list"/>'s row <paramref name="row"/> picked, and its picture drawn.</summary>
    void ShowRow(const MCPictureList& list, int row)
    {
        list.Pick(row);

        for (int32_t frame = 0; frame < MostChangeFrames && list.Drawn() != list.Wanted(); frame++)
        {
            MCTestGame::RunFrame(FlowFrame);
        }

        REQUIRE_EQ(list.Drawn(), list.Wanted());
        SettleWindow();
    }

    /// <summary>
    /// Each of <paramref name="list"/>'s rows picked in turn, then the first again: once its picture is drawn, the menus
    /// keep as many pictures as with the first's, and at least two pictures were drawn.
    /// </summary>
    void KeepsOnlyTheShown(const MCPictureList& list)
    {
        const MCTest::Scope scope{list.Name};
        REQUIRE(list.Rows >= 2);
        REQUIRE(MCRmlMenus::Running().has_value());
        const MCRmlMenus& menus = MCRmlMenus::Running()->get();
        std::set<std::string> pictures;
        std::optional<size_t> kept;

        for (size_t row = 0; row <= list.Rows; row++)
        {
            ShowRow(list, static_cast<int>(row % list.Rows));
            pictures.insert(list.Drawn());

            if (!kept.has_value())
            {
                kept = menus.PicturesKept();
            }

            CHECK_EQ(menus.PicturesKept(), *kept);
        }

        CHECK(pictures.size() >= 2);
    }
}

/// <summary>
/// Port-only (the Astra review's a8-10): SOLO MISSIONS, CAMPAIGNS and LOAD GAME keep the picture they show, the one
/// shown before let go of as the pick moves on, as CHOOSE MAP's are: RmlUi kept every one looked at until the data
/// changed, about 4 MiB each in HD (arrowing through the packages' 656 solo missions held hundreds of MiB).
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS, CAMPAIGNS and LOAD GAME keep only the picture shown as the pick moves on")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();

    // A save of the original campaign at each of three missions, then the main menu.
    NewCampaign();
    RunWhileChanging();
    const std::shared_ptr<MCLogistics> logistics = GlobalLog();
    REQUIRE(logistics != nullptr);
    const int32_t mission = logistics->CurrentMission;

    for (const int32_t at : SavedMissions)
    {
        logistics->CurrentMission = at;
        REQUIRE_EQ(MCLogistics::SaveCampaign(std::format("Mission {}", at)), 0);
    }

    logistics->CurrentMission = mission;
    MCMenuScreens::LeaveCampaign();
    RunWhileChanging();
    REQUIRE(OnMainMenu());

    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    MCSoloScreen& solo = MCTestGuest::SoloScreen();
    KeepsOnlyTheShown({.Name = "SOLO MISSIONS",
                       .Rows = std::min(solo.Rows().size(), SoloRowsPicked),
                       .Pick = [&solo](int row) { solo.Pick(row); },
                       .Wanted = [&solo] { return solo.PictureSource(); },
                       .Drawn = [&solo] { return solo.PictureShown(); }});
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    MCCampaignsScreen& campaigns = CampaignsScreen();
    const MCPictureList campaignList{.Name = "CAMPAIGNS",
                                     .Rows = campaigns.Rows().size(),
                                     .Pick = [&campaigns](int row) { campaigns.Pick(row); },
                                     .Wanted = [&campaigns] { return campaigns.PictureSource(); },
                                     .Drawn = [&campaigns] { return campaigns.PictureShown(); }};
    KeepsOnlyTheShown(campaignList);
    // Left on the expansion: the original campaign's latest save's map, LOAD GAME's first, is then LOAD GAME's alone.
    ShowRow(campaignList, ExpansionRow);
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    REQUIRE(MCScreenFlow::Open(MCMenuScreens::Load()));
    RunWhileChanging();
    REQUIRE(MCSavesMenu::Screen().has_value());
    MCSavesScreen& load = MCSavesMenu::Screen()->get();
    REQUIRE_EQ(load.Saves().size(), SavedMissions.size());
    KeepsOnlyTheShown({.Name = "LOAD GAME",
                       .Rows = load.Saves().size(),
                       .Pick = [&load](int row) { load.Pick(row); },
                       .Wanted = [&load] { return load.MapSource(); },
                       .Drawn = [&load] { return load.MapShown(); }});
}

namespace
{
    /// <summary>The scratch folders' group of SOLO MISSIONS' tests.</summary>
    constexpr std::string_view SoloGroup = "mc_solo_missions_tests";
    /// <summary>A package with a solo mission of its own: a copy of a shipped .sol under this name.</summary>
    constexpr std::string_view FanSolo = "FANSOLO";
    constexpr std::string_view SoloPackId = "solo-pack";
    constexpr std::string_view SoloPackManifest = R"j({"id": "solo-pack", "name": "Solo Pack 1", "version": "1",
        "campaigns": [{"slot": "original", "name": "Solo's Own", "credit": "A fan", "missions": 1}]})j";
    /// <summary>Three packages carrying that copy: one over another (its "over"), first in the list, and one apart.</summary>
    constexpr std::string_view OverPackId = "aa-over";
    constexpr std::string_view OverPackManifest = R"j({"id": "aa-over", "name": "Over Pack 1", "version": "1",
        "over": ["zz-base"],
        "campaigns": [{"slot": "original", "name": "Over's Own", "credit": "A fan", "missions": 1}]})j";
    constexpr std::string_view BasePackId = "zz-base";
    constexpr std::string_view BasePackManifest = R"j({"id": "zz-base", "name": "Base Pack 1", "version": "1",
        "campaigns": [{"slot": "original", "name": "Base's Own", "credit": "A fan", "missions": 1}]})j";
    constexpr std::string_view ApartPackId = "mm-apart";
    constexpr std::string_view ApartPackManifest = R"j({"id": "mm-apart", "name": "Apart Pack 1", "version": "1",
        "campaigns": [{"slot": "original", "name": "Apart's Own", "credit": "A fan", "missions": 1}]})j";
    /// <summary>The longest a test waits for a look of a package's one solo mission (far past any disk's).</summary>
    constexpr std::chrono::seconds MostLookWait{30};

    /// <summary>
    /// A package's solo mission: a copy of a shipped .sol as <see cref="FanSolo"/>, in its folder's save folder as the
    /// game has it (the pinned one), where a package's solo missions are looked for.
    /// </summary>
    MCTestFans::MCFanFile FanSoloFile()
    {
        MCFanCampaign::MCReader release(std::nullopt);
        std::optional<std::vector<uint8_t>> sol = release.Read(GamePath(SavePath, ShippedSolo, SoloExtension));
        REQUIRE(sol.has_value());
        std::string inPackage = GamePath(SavePath, FanSolo, SoloExtension);
        std::ranges::replace(inPackage, '\\', '/');
        return MCTestFans::MCFanFile{.Path = std::move(inPackage), .Bytes = std::move(*sol)};
    }

    /// <summary>
    /// For the scope's length, SOLO MISSIONS' looks wait before the packages, as on a slow disk; let go after, however
    /// the test ends, so the look ends before anything settles it.
    /// </summary>
    struct MCPackagesHeld
    {
        MCPackagesHeld() { MCSoloMissions::HoldPackagesForTests(true); }
        ~MCPackagesHeld() { MCSoloMissions::HoldPackagesForTests(false); }
        MCPackagesHeld(const MCPackagesHeld&) = delete;
        MCPackagesHeld& operator=(const MCPackagesHeld&) = delete;
    };

    /// <summary>For the scope's length, SOLO MISSIONS' looks take the packages it's set to as the updater's changing.</summary>
    struct MCPackagesChanging
    {
        MCPackagesChanging() { Set({}); }
        ~MCPackagesChanging() { MCSoloMissions::SetChangingForTests(std::nullopt); }
        MCPackagesChanging(const MCPackagesChanging&) = delete;
        MCPackagesChanging& operator=(const MCPackagesChanging&) = delete;

        static void Set(std::vector<std::string> changing) { MCSoloMissions::SetChangingForTests(std::move(changing)); }
    };
}

/// <summary>
/// Port-only (SPEC-campaigns.md, "Its solo missions"; 6 Dec: the five packages' 656 held the press about a second on
/// this Mac, more on the A10): SOLO MISSIONS shows once the release's own are read, before the packages'. A package got
/// whose missions aren't read yet is on the stepper, its list saying so; once read, its missions join the list, the
/// source and mission picked kept.
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS shows before the packages' missions are read, each joining it once read")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    MCSoloMissions& missions = MCSoloMissions::Game();
    const std::array<MCTestFans::MCFanFile, 1> files{FanSoloFile()};
    const std::array<MCTestFans::MCFanManifest, 1> packages{{{SoloPackId, SoloPackManifest, files}}};
    missions.Settle();
    const MCTestFans::MCFansGot fans(SoloGroup, packages);

    if (!fans.Linked())
    {
        return;
    }

    // Shown with Gold's three while the package's mission is still to read: the package on the stepper, its list
    // saying so.
    std::optional<MCPackagesHeld> held;
    held.emplace();
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    CHECK(missions.Looking());
    MCSoloScreen& solo = MCTestGuest::SoloScreen();
    REQUIRE_EQ(solo.Choices().size(), size_t{2});
    CHECK_EQ(solo.Chosen(), 0);
    CHECK_EQ(solo.Rows().size(), GoldSolos);
    CHECK(solo.Choices()[1].Reading);
    CHECK(solo.Choices()[1].Missions.empty());
    solo.Choose(1);
    SettleWindow();
    CHECK(solo.Rows().empty());
    CHECK_EQ(MCRemadeTest::Words(solo, "empty"), "Reading its missions.");
    solo.Choose(0);
    constexpr int LastGold = static_cast<int>(GoldSolos) - 1;
    solo.Pick(LastGold);
    SettleWindow();

    // Let go: its mission joins the list as the look ends, Gold's last still picked.
    held.reset();
    const auto letGo = std::chrono::steady_clock::now();

    while (missions.Looking() && std::chrono::steady_clock::now() - letGo < MostLookWait)
    {
        MCTestGame::RunFrame(FlowFrame);
    }

    CHECK(!missions.Looking());
    REQUIRE_EQ(solo.Choices().size(), size_t{2});
    CHECK(!solo.Choices()[1].Reading);
    REQUIRE_EQ(solo.Choices()[1].Missions.size(), size_t{1});
    CHECK_EQ(MCMissionNames::Lowered(solo.Choices()[1].Missions.front().Solo.Name), MCMissionNames::Lowered(FanSolo));
    CHECK_EQ(solo.Chosen(), 0);
    CHECK_EQ(solo.Picked(), LastGold);
}

/// <summary>
/// Port-only: SOLO MISSIONS opens with its source stepper's right arrow lit while a package's missions can be stepped to
/// (both were dim until the first step: the arrows were worked out from solo.rml's own one choice).
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS opens with its stepper's arrow lit toward the packages")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    const std::array<MCTestFans::MCFanFile, 1> files{FanSoloFile()};
    const std::array<MCTestFans::MCFanManifest, 1> packages{{{SoloPackId, SoloPackManifest, files}}};
    MCSoloMissions::Game().Settle();
    const MCTestFans::MCFansGot fans(SoloGroup, packages);

    if (!fans.Linked())
    {
        return;
    }

    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    MCSoloScreen& solo = MCTestGuest::SoloScreen();
    REQUIRE_EQ(solo.Choices().size(), size_t{2});
    REQUIRE_EQ(solo.Chosen(), 0);
    Rml::Element* stepper = MCTestGuest::ElementOf(solo, "source");
    REQUIRE(stepper != nullptr);
    Rml::ElementList arrows;
    stepper->GetElementsByClassName(arrows, "arrow");
    REQUIRE_EQ(arrows.size(), size_t{2});
    CHECK(arrows.front()->IsClassSet("off"));
    CHECK(!arrows.back()->IsClassSet("off"));
}

namespace
{
    /// <summary>
    /// Past this a stop that didn't stop a held look lets it go anyway, so the test fails rather than hangs; a stop
    /// takes a mission's read at most (milliseconds).
    /// </summary>
    constexpr std::chrono::seconds HeldLookLetGo{10};
    /// <summary>How often the letting go asks whether the test is done with it.</summary>
    constexpr std::chrono::milliseconds LetGoPoll{10};
}

/// <summary>
/// Port-only (the Astra review's a4-5): a change of the game's data (PLAY on a package's solo mission, LOAD, CONTINUE)
/// stops SOLO MISSIONS' look where it is rather than waiting for the packages it hasn't read (the main menu starts it
/// ahead: 0.1-0.5 s on this Mac with the seven packages, the fade frozen meanwhile): the release's own it read are kept,
/// the package left unread, and read by the next look.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a change of data stops SOLO MISSIONS' look where it is, the packages left read by its next look")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    MCSoloMissions& missions = MCSoloMissions::Game();
    const std::array<MCTestFans::MCFanFile, 1> files{FanSoloFile()};
    const std::array<MCTestFans::MCFanManifest, 1> packages{{{SoloPackId, SoloPackManifest, files}}};
    missions.Settle();
    const MCTestFans::MCFansGot fans(SoloGroup, packages);

    if (!fans.Linked())
    {
        return;
    }

    const auto listsPackage = [&missions]
    {
        return std::ranges::any_of(missions.Sources(), [](const MCSoloMissions::MCSource& source)
                                   { return source.Package == std::string(SoloPackId); });
    };

    // A look held before the packages, as on a slow disk, the release's own taken in.
    std::optional<MCPackagesHeld> held;
    held.emplace();
    const std::vector<std::string> order{std::string(SoloPackId)};
    missions.Look(order);
    const auto looked = std::chrono::steady_clock::now();

    while (!missions.Listed() && std::chrono::steady_clock::now() - looked < MostLookWait)
    {
        missions.Update();
        std::this_thread::sleep_for(LetGoPoll);
    }

    REQUIRE(missions.Listed());
    REQUIRE(missions.Looking());

    // The change of data, the look still held: it stops the look, not waiting for the hold's end.
    std::jthread letGo(
        [](std::stop_token done)
        {
            const auto from = std::chrono::steady_clock::now();

            while (!done.stop_requested() && std::chrono::steady_clock::now() - from < HeldLookLetGo)
            {
                std::this_thread::sleep_for(LetGoPoll);
            }

            MCSoloMissions::HoldPackagesForTests(false);
        });
    const auto start = std::chrono::steady_clock::now();
    REQUIRE(MCFanCampaign::Change(std::string(SoloPackId)));
    const auto took = std::chrono::steady_clock::now() - start;
    letGo.request_stop();
    letGo.join();
    held.reset();
    CHECK(took < HeldLookLetGo);
    CHECK(!missions.Looking());
    CHECK(!missions.Sources().empty());
    CHECK(!listsPackage());
    REQUIRE(MCFanCampaign::Change(std::nullopt));

    // The next look reads the package left: its one mission (the release's own kept).
    const uint64_t reads = missions.Reads();
    missions.Look(order);
    missions.Settle();
    CHECK(listsPackage());
    CHECK_EQ(missions.Reads(), reads + 1);
}

/// <summary>
/// The Astra review's a7-6: SOLO MISSIONS' look leaves a package the updater may be swapping alone (MCUpdater::
/// PackagesChanging), what was read of it shown meanwhile; the first look after its change reads it again, its
/// campaign.json as it was or not, as it does one read while its change began.
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS' look leaves a package being swapped alone, reading it again once it's in")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    MCSoloMissions& missions = MCSoloMissions::Game();
    const std::array<MCTestFans::MCFanFile, 1> files{FanSoloFile()};
    const std::array<MCTestFans::MCFanManifest, 1> packages{{{SoloPackId, SoloPackManifest, files}}};
    missions.Settle();
    const MCTestFans::MCFansGot fans(SoloGroup, packages);

    if (!fans.Linked())
    {
        return;
    }

    const auto listsPackage = [&missions]
    {
        return std::ranges::any_of(missions.Sources(), [](const MCSoloMissions::MCSource& source)
                                   { return source.Package == std::string(SoloPackId); });
    };

    const MCPackagesChanging changing;
    const std::vector<std::string> order{std::string(SoloPackId)};
    const std::vector<std::string> swapping{std::string(SoloPackId)};
    missions.Look(order);
    missions.Settle();
    REQUIRE(listsPackage());

    // Its change under way: not read, what was read shown.
    uint64_t reads = missions.Reads();
    MCPackagesChanging::Set(swapping);
    missions.Look(order);
    missions.Settle();
    CHECK(listsPackage());
    CHECK_EQ(missions.Reads(), reads);

    // Its change over: read again.
    MCPackagesChanging::Set({});
    missions.Look(order);
    missions.Settle();
    CHECK(listsPackage());
    CHECK_EQ(missions.Reads(), reads + 1);

    // Read by a look as its change began: read again by the first look after.
    MCPackagesChanging::Set(swapping);
    missions.Look(order);
    missions.Settle();
    MCPackagesChanging::Set({});
    reads = missions.Reads();

    {
        const MCPackagesHeld held;
        missions.Look(order);
        MCPackagesChanging::Set(swapping);
    }

    missions.Settle();
    CHECK_EQ(missions.Reads(), reads + 1);
    MCPackagesChanging::Set({});
    missions.Look(order);
    missions.Settle();
    CHECK(listsPackage());
    CHECK_EQ(missions.Reads(), reads + 2);
}

/// <summary>
/// The Astra review's a4-9: LOAD GAME's and SOLO MISSIONS' pictures of a mission's briefing map take its map from the
/// saves' and the single missions' looks, which read its mission file already off the game's thread: arrowing onto one
/// not yet seen reads no mission file on the game's thread.
/// </summary>
TEST_CASE_ISOLATED("game: LOAD GAME and SOLO MISSIONS show a mission's briefing map without reading its mission file")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    SaveFirstMission();
    const uint64_t reads = MCRmlArt::MapReadsForTests();

    // SOLO MISSIONS: each of Gold's three picked, its map shown.
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    MCSoloScreen& solo = MCTestGuest::SoloScreen();
    REQUIRE_EQ(solo.Rows().size(), GoldSolos);

    for (int row = 0; row < static_cast<int>(GoldSolos); row++)
    {
        solo.Pick(row);
        SettleWindow();
    }

    CHECK_EQ(MCRmlArt::MapReadsForTests(), reads);
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    // LOAD GAME: each save picked.
    Click(MCMainPanel::Main, "load");
    REQUIRE(MCSavesMenu::Screen().has_value());
    MCSavesScreen& load = MCSavesMenu::Screen()->get();
    REQUIRE(!load.Saves().empty());

    for (int row = 0; row < static_cast<int>(load.Saves().size()); row++)
    {
        load.Pick(row);
        SettleWindow();
    }

    CHECK_EQ(MCRmlArt::MapReadsForTests(), reads);
}

/// <summary>
/// Port-only (the Astra review's a3-6): a change of screen into a package's data (LOAD, CONTINUE, NEW CAMPAIGN, PLAY on
/// its solo mission) changes the data once the screen is dark, the screen shown fading out live until then (it stopped
/// for the change: every archive closed and opened again); one whose data plays already goes on at once.
/// </summary>
TEST_CASE_ISOLATED("game: a change of screen changes the campaign's data once dark, the fade-out live until then")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    const std::array<MCTestFans::MCFanFile, 1> files{FanSoloFile()};
    const std::array<MCTestFans::MCFanManifest, 1> packages{{{SoloPackId, SoloPackManifest, files}}};
    MCSoloMissions::Game().Settle();
    const MCTestFans::MCFansGot fans(SoloGroup, packages);

    if (!fans.Linked())
    {
        return;
    }

    // A change of screen whose job is the change of data, then a piece telling the phase it ran in; the frames run
    // until it ends, counting those of its fade-out, each with the data as it was.
    const auto change = [](const std::optional<std::string>& id, const std::optional<std::string>& was)
    {
        std::optional<MCScreenChange::MCPhase> ranIn;
        size_t outFrames = 0;
        MCScreenFlow::Change("campaign data", [] {},
                             {MCFanCampaign::ChangePiece(id, {{.Run = [&ranIn] { ranIn = MCScreenChange::Phase(); }}},
                                                         [](const std::string&) {})});
        REQUIRE(MCScreenChange::Running());

        for (int32_t frame = 0; frame < MostChangeFrames && MCScreenChange::Running(); frame++)
        {
            if (MCScreenChange::Phase() == MCScreenChange::MCPhase::Out)
            {
                outFrames++;
                CHECK(MCFanCampaign::InPlayId() == was);
            }

            MCTestGame::RunFrame(FlowFrame);
        }

        CHECK(!MCScreenChange::Running());
        CHECK(MCFanCampaign::InPlayId() == id);
        return std::pair{ranIn, outFrames};
    };

    const std::optional<std::string> package(SoloPackId);
    const auto [changed, changedOut] = change(package, std::nullopt);
    CHECK(changed == MCScreenChange::MCPhase::Dark);
    CHECK(changedOut > 1);

    // Its data in play already: the rest at once, in the fade-out.
    const auto [kept, keptOut] = change(package, package);
    CHECK(kept == MCScreenChange::MCPhase::Out);
    CHECK(keptOut > 1);
    REQUIRE(MCFanCampaign::Change(std::nullopt));
}

/// <summary>
/// RETURN TO GAME names the campaign it goes back to: a fan campaign by its own name, as CONTINUE does. Red before: by the
/// slot it fills, "Original campaign".
/// </summary>
TEST_CASE_ISOLATED("game: RETURN TO GAME names the fan campaign it goes back to")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    NewCampaign();
    RunWhileChanging();
    BackFromBriefing();
    CHECK_EQ(Words(MCMainPanel::Main, "return-line"), "Original campaign · Operation 1, Mission 1");
    const std::array<MCTestFans::MCFanManifest, 1> packages{{{SoloPackId, SoloPackManifest}}};
    MCSoloMissions::Game().Settle();
    const MCTestFans::MCFansGot fans(SoloGroup, packages);

    if (!fans.Linked())
    {
        return;
    }

    // The package names its campaign alone, so the mission's data is the game's own still.
    REQUIRE(MCFanCampaign::Change(std::string(SoloPackId)));
    Panel(MCMainPanel::Main).Refresh();
    SettleWindow();
    CHECK_EQ(Words(MCMainPanel::Main, "return-line"), "Solo's Own · Operation 1, Mission 1");
    GlobalLog()->CurrentMission = -1;
    REQUIRE(MCFanCampaign::Change(std::nullopt));
}

/// <summary>
/// Any key or mouse button ends the intro movie, and the movies after it, as Escape does: the main menu's back, the press
/// taking nothing on it. Not Shift, Ctrl, Alt, Command or the Windows key, which start another key's press, nor a key
/// held since before the movie. Red before: Escape alone.
/// </summary>
TEST_CASE_ISOLATED("game: any key or click ends a movie, but no modifier key alone and no key held from before")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    REQUIRE(OnMainMenu());

    // The tests' install has no intro: a pilot's radio movie in its place, in the user's folder.
    constexpr std::string_view Extension = ".smk";
    REQUIRE(!Mission()->Movies.empty());
    const std::filesystem::path intro =
        MCFileSystem::ResolveWrite(GamePath(CDmoviePath, Mission()->Movies[0], Extension));
    std::filesystem::create_directories(intro.parent_path());
    std::filesystem::copy_file(MCFileSystem::Resolve(GamePath(MoviePath, "PILOT00D", Extension)), intro,
                               std::filesystem::copy_options::overwrite_existing);

    const auto plays = [] { return GuiSystem().SmackerWindow != nullptr; };

    // A double click on its button, the second press after the movie is up: it plays on (red before: the first press was
    // the menus', so the second counted as a click of its own). The next press ends it.
    {
        ClickOn(MCMainPanel::Main, "cinema");
        REQUIRE(MCTestGuest::SettleUntil(plays));
        const std::optional<SDL_Point> button = MCInput::MousePixel();
        REQUIRE(button.has_value());

        for (const uint8_t clicks : {2, 3})
        {
            for (const bool down : {true, false})
            {
                MCScreenInput::PixelButton(SDL_BUTTON_LEFT, down, static_cast<float>(button->x),
                                           static_cast<float>(button->y), FlowFrame, clicks);
            }

            CHECK_EQ(plays(), clicks == 2);
        }

        RunWhileChanging();
        REQUIRE(MCTestGuest::SettleUntil([] { return OnMainMenu(); }));
    }

    const std::array<std::pair<std::string_view, std::function<void()>>, 5> presses{
        {{"Space", [] { MCScreenInput::RealKey(SDL_SCANCODE_SPACE); }},
         {"F10", [] { MCScreenInput::RealKey(SDL_SCANCODE_F10); }},
         {"Escape", [] { MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE); }},
         {"a click", [] { MCScreenInput::RealClick(MenuFrameWidth / 2, MenuFrameHeight / 2); }},
         {"a right click", []
          {
              const float at = static_cast<float>(MenuFrameHeight) / 2.0f;
              MCScreenInput::PixelButton(SDL_BUTTON_RIGHT, true, at, at, FlowFrame);
              MCScreenInput::PixelButton(SDL_BUTTON_RIGHT, false, at, at, FlowFrame);
          }}}};

    for (const auto& [name, press] : presses)
    {
        MCTest::Scope scope{std::string(name)};
        ClickOn(MCMainPanel::Main, "cinema");
        REQUIRE(MCTestGuest::SettleUntil(plays));

        for (const auto& [key, mod] :
             {std::pair{SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT}, std::pair{SDL_SCANCODE_RCTRL, SDL_KMOD_RCTRL},
              std::pair{SDL_SCANCODE_LALT, SDL_KMOD_LALT}, std::pair{SDL_SCANCODE_LGUI, SDL_KMOD_LGUI}})
        {
            MCScreenInput::SendKeyEvent(key, true, mod);
            MCScreenInput::SendKeyEvent(key, false);
        }

        MCScreenInput::SendKeyEvent(SDL_SCANCODE_RETURN, true, SDL_KMOD_NONE, true);
        MCTestGame::RunFrame(FlowFrame);
        REQUIRE(plays());
        press();
        CHECK(!plays());
        RunWhileChanging();
        REQUIRE(MCTestGuest::SettleUntil([] { return OnMainMenu(); }));
    }

    std::filesystem::remove(intro);
}

namespace
{
    /// <summary>
    /// A file in folder <c>path</c>'s place while it lives, so nothing can be made there; a folder already there (an
    /// earlier test's of the same worker) set aside and put back after.
    /// </summary>
    class BlockedFolder
    {
    public:
        explicit BlockedFolder(std::filesystem::path path) : _Path(std::move(path)), _Aside(_Path)
        {
            _Aside += ".aside";
            _WasThere = std::filesystem::exists(_Path);

            if (_WasThere)
            {
                std::filesystem::rename(_Path, _Aside);
            }

            std::filesystem::create_directories(_Path.parent_path());
            std::ofstream(_Path) << "a file where a folder goes";
            REQUIRE(std::filesystem::is_regular_file(_Path));
        }

        BlockedFolder(const BlockedFolder&) = delete;
        BlockedFolder& operator=(const BlockedFolder&) = delete;

        ~BlockedFolder()
        {
            std::error_code error;
            std::filesystem::remove(_Path, error);

            if (_WasThere)
            {
                std::filesystem::rename(_Aside, _Path, error);
            }

            if (error)
            {
                SDL_Log("Tests: %s not put back: %s", _Path.string().c_str(), error.message().c_str());
            }
        }

    private:
        std::filesystem::path _Path;
        std::filesystem::path _Aside;
        bool _WasThere = false;
    };
}

/// <summary>
/// The Astra review's a3-2: NEW CAMPAIGN on a package whose data is refused (here its saves' folder can't be made: a
/// file in its place) keeps the campaign held, RETURN TO GAME going back to it; CAMPAIGNS stays, saying why.
/// </summary>
TEST_CASE_ISOLATED("game: a refused change of data on NEW CAMPAIGN keeps the campaign held, CAMPAIGNS saying why")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();

    // The game's own campaign held, at its first briefing.
    NewCampaign();
    RunWhileChanging();
    RequireBriefing();
    const int32_t held = GlobalLog()->CurrentMission;
    REQUIRE(held != -1);
    BackFromBriefing();

    const std::array<MCTestFans::MCFanManifest, 1> packages{{{SoloPackId, SoloPackManifest}}};
    const MCTestFans::MCFansGot fans(SoloGroup, packages);

    if (!fans.Linked())
    {
        return;
    }

    const std::filesystem::path writes = MCFileSystem::UserRoot() / MCFileSystem::FromUtf8(MCFanCampaign::Folder) /
                                         MCFileSystem::FromUtf8(std::string(SoloPackId));
    // The package's saves' folder an earlier test of this worker made, set aside while this one runs.
    const BlockedFolder blocked(writes);

    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    const std::vector<MCMainMenuModel::MCCampaignEntry>& campaigns = CampaignsScreen().Campaigns();
    const auto picked = std::ranges::find(campaigns, std::optional<std::string>(SoloPackId),
                                          &MCMainMenuModel::MCCampaignEntry::Package);
    REQUIRE(picked != campaigns.end());
    CampaignsScreen().Pick(static_cast<int>(picked - campaigns.begin()));
    CampaignsScreen().PressNew();
    RunWhileChanging();

    REQUIRE(MCRmlDialogs::Shown());
    CHECK_EQ(MCRmlDialogs::Dialog()->Said().Text, std::string("Solo Pack can't keep its saves."));
    CHECK_EQ(GlobalLog()->CurrentMission, held);
    CHECK(!MCFanCampaign::InPlayId().has_value());
    MCRmlDialogs::Close();
    CHECK(OnCampaigns());

    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());
    Click(MCMainPanel::Main, "return");
    RequireBriefing();
    CHECK_EQ(GlobalLog()->CurrentMission, held);
}

/// <summary>
/// Port-only (SPEC-campaigns.md, "Its solo missions"; you, 6 Dec: "list them under Prometheus"): a solo mission a package
/// carries from a package it sits on lists under that base, though the list puts the package first, the package named
/// on it; any other copy, as before, under the first package in the list that carries it. (No shipped package has such
/// a copy yet: LosTech for Prometheus's 19 are its own.)
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS lists a package's copy of its base's solo mission under the base")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    const std::array<MCTestFans::MCFanFile, 1> files{FanSoloFile()};
    const std::array<MCTestFans::MCFanManifest, 3> packages{{{OverPackId, OverPackManifest, files},
                                                             {BasePackId, BasePackManifest, files},
                                                             {ApartPackId, ApartPackManifest, files}}};
    MCSoloMissions::Game().Settle();
    const MCTestFans::MCFansGot fans(SoloGroup, packages);

    if (!fans.Linked())
    {
        return;
    }

    // The packages' missions in the list's order given: the copy's source and the packages named on it.
    const auto listedIn = [](std::vector<std::string> order)
    {
        MCSoloMissions list;
        list.Look(order);
        list.Settle();
        std::vector<std::pair<std::string, std::vector<std::string>>> listed;

        for (const MCSoloMissions::MCSource& source : list.Sources())
        {
            for (const MCSoloMissions::MCMission& mission : source.Missions)
            {
                if (MCMissionNames::Lowered(mission.Solo.Name) == MCMissionNames::Lowered(FanSolo))
                {
                    listed.emplace_back(source.Package.value_or(std::string()), mission.AlsoIn);
                }
            }
        }

        return listed;
    };

    using MCListed = std::vector<std::pair<std::string, std::vector<std::string>>>;
    const std::string over(OverPackId);
    const std::string base(BasePackId);
    const std::string apart(ApartPackId);
    CHECK((listedIn({over, base, apart}) == MCListed{{base, {over, apart}}}));
    CHECK((listedIn({apart, over, base}) == MCListed{{apart, {over, base}}}));
}

/// <summary>
/// Port-only (SPEC-menus.md, SOLO MISSIONS; you, 6 Dec: wins kept): a single mission won is marked WON on its row (the
/// day) and its page, its source's line counting it, and kept in the user folder, so the next start's list reads it.
/// </summary>
TEST_CASE_ISOLATED("game: SOLO MISSIONS marks a mission won on its row and page, kept in the user folder")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    MCSoloScreen& solo = MCTestGuest::SoloScreen();
    const std::string_view guns = MCSoloMissions::GoldFiles.back();
    const auto row = static_cast<size_t>(SoloRowOf("Destroy Garrison"));
    CHECK(solo.Rows().at(row).Won.empty());
    CHECK_EQ(solo.StepLine(), "3 missions");

    // THEGUNS won, as a won single mission's end tells it (MCMission): its row and page say today. The mission's end
    // waits for no disk: with it slow, the win isn't there yet.
    const std::filesystem::path winsPath = MCFileSystem::UserRoot() / MCFileSystem::FromUtf8(MCSoloMissions::WinsFile);
    {
        const MCRegistry::MCSavesHeld held;
        MCSoloMissions::Game().Won(guns, std::nullopt);
        CHECK(!std::filesystem::exists(winsPath));
    }

    SettleWindow();
    CHECK_EQ(solo.Rows().at(row).Won, "Today");
    CHECK_EQ(solo.StepLine(), "3 missions · 1 won");
    solo.Pick(static_cast<int>(row));
    SettleWindow();
    CHECK_EQ(MCRemadeTest::Words(solo, "page-won"), "Today");

    // Kept in the user folder: a list of its own, as the next start makes it, reads it.
    MCRegistry::WaitForSaves();
    CHECK(std::filesystem::is_regular_file(winsPath));
    const auto wonAgain = [guns](MCSoloMissions& list)
    {
        list.Look({});
        list.Settle();
        REQUIRE(!list.Sources().empty());
        const MCSoloMissions::MCSource& gold = list.Sources().front();
        const auto won = std::ranges::find_if(
            gold.Missions, [guns](const MCSoloMissions::MCMission& mission)
            { return MCMissionNames::Lowered(mission.Solo.Name) == MCMissionNames::Lowered(guns); });
        REQUIRE(won != gold.Missions.end());
        CHECK(!list.WonAt(gold.Missions.front(), gold).has_value());
        return list.WonAt(*won, gold).has_value();
    };

    MCSoloMissions again;
    CHECK(wonAgain(again));

    // A file that isn't a list of wins: set aside before a win writes over it, the win kept in a new one.
    constexpr std::string_view NotWins = "not a list of wins";
    std::ofstream(winsPath, std::ios::binary | std::ios::trunc) << NotWins;
    MCSoloMissions broken;
    CHECK(!wonAgain(broken));
    std::filesystem::path aside = winsPath;
    aside += ".bad";
    REQUIRE(std::filesystem::is_regular_file(aside));
    std::ifstream asideFile(aside, std::ios::binary);
    CHECK_EQ(std::string(std::istreambuf_iterator<char>(asideFile), std::istreambuf_iterator<char>()), NotWins);
    asideFile.close();
    broken.Won(guns, std::nullopt);
    MCRegistry::WaitForSaves();
    MCSoloMissions after;
    CHECK(wonAgain(after));
    std::error_code removed;
    std::filesystem::remove(aside, removed);
    CHECK(!removed);

#ifndef _WIN32
    // One that's there but can't even be looked at isn't taken for none: a win doesn't write over it (red before). Read
    // again as the next is won, it keeps what it had with the run's wins (red before: neither was kept).
    const auto kept = [&winsPath]
    {
        std::ifstream file(winsPath, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    };

    const std::string before = kept();
    REQUIRE(!before.empty());
    const std::filesystem::perms folder = std::filesystem::status(winsPath.parent_path()).permissions();
    MCSoloMissions unread;
    std::filesystem::permissions(winsPath.parent_path(), std::filesystem::perms::none);
    unread.Won(MCSoloMissions::GoldFiles.front(), std::nullopt);
    MCRegistry::WaitForSaves();
    std::filesystem::permissions(winsPath.parent_path(), folder);
    CHECK_EQ(kept(), before);
    unread.Won(MCSoloMissions::GoldFiles.at(1), std::nullopt);
    MCRegistry::WaitForSaves();
    const std::string all = kept();

    for (const std::string_view file : MCSoloMissions::GoldFiles)
    {
        MCTest::Scope scope{std::string(file)};
        CHECK(all.contains(std::format("\"{}\"", file)));
    }
#endif
}

/// <summary>
/// Port-only (the WIP 15 review): a single mission whose briefing has neither a title in 1998's layout nor a heading
/// is named by its file's name on SOLO MISSIONS and on its briefing alike, by one rule. Its briefing opened with an
/// empty heading.
/// </summary>
TEST_CASE_ISOLATED("game: a single mission its briefing doesn't name is named by its file on SOLO MISSIONS and its "
                   "briefing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    const PutFiles put;
    MCTestUpdater::MCFakeUpdater updater;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics(
        [&pinned]
        {
            pinned.emplace();
            AddUnheadedSolo();
        }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());

    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    MCTestGuest::ChooseSolo(MCSoloMenu::YoursName);
    MCTestGuest::SoloScreen().Pick(SoloRowOf(UnheadedSolo));
    SettleWindow();
    MCTestGuest::ClickSolo("main");
    RunWhileChanging();
    RequireBriefing();
    REQUIRE(MCCampaignMenu::Screen().has_value());
    CHECK_EQ(MCCampaignMenu::Screen()->get().Title(), std::string(UnheadedSolo));
}

/// <summary>
/// NEW CAMPAIGN's press stores the build's version (registry.cfg's, as each menu action does) without waiting for the
/// file: the press done and its change begun while the save is held, the version read back at once, the file written
/// after. Reading the file back as the press wrote it froze the press 1.2-1.3 s on the A10 (Defender scanning it).
/// </summary>
TEST_CASE_ISOLATED("game: NEW CAMPAIGN's press waits for no file, the build's version saved behind it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE(OnMainMenu());

    // Another build's version stored, as after an update.
    MCRegistry::Write(GameRegistryKey, "Version", OtherBuildVersion);
    MCRegistry::WaitForSaves();
    REQUIRE(!CheckRegistryVersionNumber());
    const std::filesystem::path file = MCFileSystem::ResolveWrite("registry.cfg");
    // Read as text, as the store writes it (Windows' line ends read back as \n).
    const auto text = [&file]
    {
        std::ifstream in(file);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };

    const std::string before = text();
    REQUIRE(before.contains(std::format("|version={}\n", OtherBuildVersion)));

    {
        const MCRegistry::MCSavesHeld held;
        NewCampaign();
        CHECK(MCScreenChange::Running());
        CHECK(CheckRegistryVersionNumber());
        CHECK_EQ(text(), before);
    }

    MCRegistry::WaitForSaves();
    CHECK(text().contains(std::format("|version={}.\n", LoadGameString(BuildVersionString, BuildVersionLength))));
    RunWhileChanging();
    RequireBriefing();
}

/// <summary>
/// The main menu from the mouse: CONTINUE plays the latest save (its briefing); between missions RETURN TO GAME goes
/// back to it and SAVE GAME opens SAVE GAME; CAMPAIGNS' LOAD opens LOAD GAME on that campaign, whose Escape goes back to
/// CAMPAIGNS, its CONTINUE the campaign's latest save; LOAD GAME opens on every save; SOLO MISSIONS' PLAY the picked
/// mission; MULTIPLAYER's RETRY looks for the network again, INTERNET and LAN their games, BACK the main menu;
/// PREFERENCES; ORIGINAL CINEMA the intro movie (none in the tests' install: straight back); UPDATE, waiting, its screen;
/// QUIT its question, CANCEL keeping the game.
/// </summary>
TEST_CASE_ISOLATED("game: the main menu and its submenus work from the mouse")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    MCTestUpdater::MCFakeUpdater updater;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    SaveFirstMission();

    // CONTINUE: the save's briefing.
    Click(MCMainPanel::Main, "continue");
    RequireBriefing();
    CHECK(GlobalLog()->CurrentMission != -1);

    // Between missions: RETURN TO GAME back to the briefing; SAVE GAME, Escape back.
    BackFromBriefing();
    Click(MCMainPanel::Main, "return");
    RequireBriefing();
    BackFromBriefing();
    Click(MCMainPanel::Main, "save");
    REQUIRE(MCSavesMenu::Screen().has_value());
    CHECK(MCSavesMenu::Screen()->get().Shown());
    CHECK(MCSavesMenu::Screen()->get().Mode() == MCSavesScreen::MCMode::Save);
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    // CAMPAIGNS: LOAD on the original's saves, Escape back to CAMPAIGNS on the original still; its CONTINUE the
    // campaign's save.
    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    ClickCampaigns("load-saves");
    REQUIRE(MCSavesMenu::Screen().has_value());
    CHECK(MCSavesMenu::Screen()->get().Shown());
    CHECK(MCSavesMenu::Screen()->get().Campaign() == MCSaves::MCCampaign::Original);
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnCampaigns());
    CHECK_EQ(CampaignsScreen().Picked(), 0);
    ClickCampaigns("main");
    RequireBriefing();
    BackFromBriefing();

    // LOAD GAME: on the newest save's campaign (the original's, the one with saves); Escape back.
    Click(MCMainPanel::Main, "load");
    REQUIRE(MCSavesMenu::Screen().has_value());
    CHECK(MCSavesMenu::Screen()->get().Shown());
    CHECK(MCSavesMenu::Screen()->get().Campaign() == MCSaves::MCCampaign::Original);
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    // SOLO MISSIONS: opened by a click, BACK to the main menu; again, a click picks the second, PLAY plays it.
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    MCTestGuest::ClickSolo("back");
    RunWhileChanging();
    REQUIRE(OnMainMenu());
    Click(MCMainPanel::Main, "solo");
    REQUIRE(MCTestGuest::OnSolo());
    const std::vector<Rml::Element*> rows = MCTestGuest::RowsOf(MCTestGuest::SoloScreen(), "list");
    REQUIRE(rows.size() >= 2);
    MCTestGuest::RealClickOn(*rows[1]);
    CHECK_EQ(MCTestGuest::SoloScreen().Picked(), 1);
    MCTestGuest::ClickSolo("main");
    RunWhileChanging();
    RequireBriefing();
    CHECK(Solo);
    BackFromBriefing();

    // MULTIPLAYER with no network: RETRY finds it again; LAN; BACK.
    MCMainMenuModel::SetNetworkForTests(false);
    Click(MCMainPanel::Main, "multiplayer");
    REQUIRE(OnTop(MCMainPanel::Multiplayer));
    CHECK(Visible(MCMainPanel::Multiplayer, "retry"));
    MCMainMenuModel::SetNetworkForTests(true);
    Click(MCMainPanel::Multiplayer, "retry");
    CHECK(!Panel(MCMainPanel::Multiplayer).Offline());
    CHECK(Visible(MCMainPanel::Multiplayer, "lan"));
    MCMainMenuModel::SetNetworkForTests(std::nullopt);
    MCTestGuest::PressLan();
    REQUIRE(MCTestGuest::SettleUntil(MCTestGuest::OnLan));
    MCTestGuest::RealClickOn(*MCTestGuest::ElementOf(*MCTestGuest::Games(MCGamesWhere::Lan), "back"));
    REQUIRE(MCTestGuest::SettleUntil(MCTestGuest::OnAccess));
    Click(MCMainPanel::Multiplayer, "back");
    REQUIRE(OnMainMenu());
    CHECK(StackNow() == std::vector{MCMenuScreens::Main()});

    // PREFERENCES, and back.
    Click(MCMainPanel::Main, "preferences");
    CHECK(MCRemadeTest::OnTop<MCPrefsScreen>() != nullptr);
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    // ORIGINAL CINEMA: the intro movie, none here: the main menu again. Port-only (hotfix 0.8.1): no cursor while its
    // movies play, as the start's intro; the main menu's back. Port-only (hotfix 0.8.2): with the main menu's palette,
    // not the movie's (a movie sets the palette, and the cursor is made from the palette on screen): a movie's palette
    // stands in for the missing movie's.
    const std::array<MCVfxRgb, 256> menuColors = GuiSystem().CurrentPalette;
    constexpr size_t PaletteBytes = 256 * 3;
    std::array<uint8_t, PaletteBytes> movieColors = {};

    for (size_t i = 2; i < PaletteBytes; i += 3)
    {
        movieColors[i] = 0xff;
    }

    ClickOn(MCMainPanel::Main, "cinema");
    bool moviesPlayed = false;
    bool cursorOverMovie = false;
    REQUIRE(MCTestGuest::SettleUntil(
        [&]
        {
            if (Mission()->State == MCMissionState::MoviePlaying)
            {
                if (!moviesPlayed)
                {
                    GuiSystem().ActivateSmackerPalette(movieColors);
                }

                moviesPlayed = true;
                cursorOverMovie = cursorOverMovie || !GuiSystem().CursorHidden;
            }

            return OnMainMenu();
        }));
    CHECK(moviesPlayed);
    CHECK(!cursorOverMovie);
    CHECK(Mission()->State == MCMissionState::Logistics);
    CHECK(!GuiSystem().CursorHidden);
    // The game's own entries (10..245: the rest are Windows' own unless a movie plays) are the main menu's again.
    constexpr size_t FirstGameColor = 10;
    constexpr size_t EndGameColor = 0xf6;
    size_t movieEntries = 0;

    for (size_t i = FirstGameColor; i < EndGameColor; i++)
    {
        const MCVfxRgb& now = GuiSystem().CurrentPalette[i];
        const MCVfxRgb& menu = menuColors[i];
        movieEntries += now.R != menu.R || now.G != menu.G || now.B != menu.B ? 1 : 0;
    }

    CHECK_EQ(movieEntries, 0);

    // UPDATE, once an update waits: its screen, and back.
    CHECK(!Visible(MCMainPanel::Main, "update"));
    MCUpdater::Found(std::string(NewVersion), "Night missions.");
    SettleWindow();
    REQUIRE(Visible(MCMainPanel::Main, "update"));
    Click(MCMainPanel::Main, "update");
    CHECK(MCUpdateScreen::Shows());
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    // QUIT: its question; CANCEL keeps the game.
    Click(MCMainPanel::Main, "quit");
    const std::shared_ptr<MCRmlScreen> question = QuitQuestion();
    REQUIRE(question != nullptr);
    CHECK_EQ(MCRemadeTest::Words(*question, "yes"), "Quit");
    MCTestGuest::RealClickOn(*MCTestGuest::ElementOf(*question, "no"));
    RunWhileChanging();
    CHECK(QuitQuestion() == nullptr);
    CHECK(OnMainMenu());
    CHECK(!Mission()->GameOver);
}

namespace
{
    /// <summary>The fatal error test's option giving its game's part, and that part's name.</summary>
    constexpr std::string_view FatalRoleOption = "fatal-role";
    constexpr std::string_view FatalRole = "game";
    /// <summary>The fatal error its game raises, and what it prints once the process has destroyed its statics.</summary>
    constexpr std::string_view FatalText = "the fatal error test's own";
    constexpr const char* StaticsEnded = "mc_tests: the statics are destroyed\n";

    /// <summary>
    /// The fatal error test's game: a mark for the process's end, then the main menu, and a fatal error. The mark is
    /// registered before the menus and their art are made, so it prints after their statics are destroyed, and only if
    /// none of them crashed.
    /// </summary>
    void RaiseFatalOverMenus()
    {
        const int registered = std::atexit(
            []
            {
                std::fputs(StaticsEnded, stdout);
                std::fflush(stdout);
            });
        REQUIRE_EQ(registered, 0);
        REQUIRE(MCTestGame::StartLogistics());
        RunWhileChanging();
        REQUIRE(OnMainMenu());
        FatalMsg(FatalText);
    }
}

/// <summary>
/// Port-only (hotfix 0.8.1): a fatal error with the menus up ends the game with its error, exit code 1, and no crash
/// after. 0.8.0's exit destroyed the menus' holder after the art's own statics, made after it on first use, and the
/// menus' stop cleared the art's freed maps (a crash after the error's OK; found loading mp0304, 2 Dec).
/// </summary>
TEST_CASE_ISOLATED("game: a fatal error with the menus up ends the game with its error, not a crash after it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    if (MCTest::Option(FatalRoleOption) == FatalRole)
    {
        RaiseFatalOverMenus();
        return;
    }

    const auto [passed, output] =
        MCTest::StartPeer(MCTest::CurrentTestName(), {{std::string(FatalRoleOption), std::string(FatalRole)}}).get();
    CHECK(!passed);
    CHECK(output.contains(FatalText));
    CHECK(output.contains(StaticsEnded));

    if (!output.contains(StaticsEnded))
    {
        std::cout << "  the game's process:\n" << output;
    }
}

namespace
{
    /// <summary>Port-only (the workspace's SPEC-coop.md, "Hosting"): the co-op tests' players and the copy's mission.</summary>
    constexpr std::array<std::string_view, 2> CoopNames = {"Fox", "Kestrel"};
    constexpr std::string_view CoopPlayers = "Fox, Kestrel";
    /// <summary>The copy's next mission (its index): the original campaign's Operation 1, Mission 2.</summary>
    constexpr int32_t CoopMission = 1;
    /// <summary>The scratch folders' group of the co-op tests' fan campaigns, and the package.</summary>
    constexpr std::string_view CoopFansGroup = "mc_coop_host_tests";
    /// <summary>A fan campaign co-op hasn't been checked with, and one by the id of one it has (MCCoopPackages::Plays).</summary>
    constexpr std::array<MCTestFans::MCFanManifest, 2> CoopFans{{
        {"coop-fan", R"j({"id": "coop-fan", "name": "Coop Fan 1", "version": "1", "campaigns": [
            {"slot": "original", "name": "Fan Front", "credit": "A fan", "missions": 2}]})j"},
        {"dh42", R"j({"id": "dh42", "name": "Darkest Hours 4.2", "version": "4.2", "campaigns": [
            {"slot": "original", "name": "Dark Front", "credit": "A fan", "missions": 2}], "files": [
            {"path": "data/missions/mechcmdr1.fit", "bytes": 1, "sha256": "a1"}]})j"},
    }};
    /// <summary>The LAN room's port in the hosting test (the two-game tests' ports run to 29081).</summary>
    constexpr std::string_view CoopLanAddress = "127.0.0.1:29082";
    constexpr std::string_view CoopNameAddress = "127.0.0.1:29865";
    constexpr std::string_view CoopRefusedAddress = "127.0.0.1:29945";
    constexpr std::string_view CoopGameName = "Co-op night";

    /// <summary>A room hosted on a test's own address, the LAN games' own again after.</summary>
    struct MCLanAddress
    {
        explicit MCLanAddress(std::string_view address) { MCCoopHostMenu::SetLanAddressForTests(std::string(address)); }

        ~MCLanAddress() { MCCoopHostMenu::SetLanAddressForTests(std::nullopt); }
        MCLanAddress(const MCLanAddress&) = delete;
        MCLanAddress& operator=(const MCLanAddress&) = delete;
    };

    /// <summary>The co-op HOST GAME, made and shown with nothing over it.</summary>
    MCCoopHostWindow& CoopWindowShown()
    {
        const MCGuiHandle<MCCoopHostWindow> window = MCCoopHostMenu::Window();
        REQUIRE(window);
        REQUIRE(window->Shown());
        REQUIRE(MCRemadeTest::OnTop<MCCoopHostWindow>() != nullptr);
        return *window;
    }

    /// <summary>
    /// Shift+Tab pressed until <paramref name="id"/> of <paramref name="screen"/> has the focus, at most a press a
    /// choice: from a list's picked row back to the foot's buttons, the pick kept (Tab steps the rows, picking each).
    /// </summary>
    void TabBackTo(const MCRmlScreen& screen, const char* id)
    {
        constexpr int32_t MostTabs = 12;
        const Rml::Element* element = MCTestGuest::ElementOf(screen, id);
        REQUIRE(element != nullptr);

        for (int32_t tab = 0; tab < MostTabs && Focused() != element; tab++)
        {
            MCScreenInput::RealKey(SDL_SCANCODE_TAB, SDL_KMOD_SHIFT);
            RunWhileChanging();
        }

        REQUIRE(Focused() == element);
    }
}

/// <summary>
/// Port-only (the workspace's SPEC-coop.md, "What the player sees" and "Hosting"): CAMPAIGNS' CO-OP on MechCommander
/// Gold's two campaigns' pages and a checked fan campaign's, none on another's; from the keys it opens the co-op HOST GAME over CAMPAIGNS, its
/// title the campaign's, its rows the co-op campaign this game keeps (its players over where it stands and when it was
/// saved), picked, then a new one; Up and Down pick, WHO CAN JOIN only for an internet game, Escape back to CAMPAIGNS.
/// </summary>
TEST_CASE_ISOLATED(
    "game: CAMPAIGNS' CO-OP opens the co-op HOST GAME on the release's two, a kept campaign then a new one")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    SaveUserName(CoopNames[0]);
    const std::string kept = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, CoopNames, CoopMission);
    const std::vector<MCCoopCopy> copies = MCCoopCampaign::Copies();
    REQUIRE_EQ(copies.size(), size_t{1});
    REQUIRE(OnMainMenu());

    // CAMPAIGNS: CO-OP on both of MechCommander Gold's.
    Press(SDL_SCANCODE_RETURN);
    REQUIRE(OnCampaigns());
    MCCampaignsScreen& screen = CampaignsScreen();
    CHECK(screen.Coop());
    CHECK(MCRemadeTest::Visible(screen, "coop"));
    CHECK_EQ(MCRemadeTest::Words(screen, "coop"), "Co-op");
    Press(SDL_SCANCODE_DOWN);
    REQUIRE_EQ(screen.Picked(), 1);
    CHECK(screen.Coop());
    CHECK(MCRemadeTest::Visible(screen, "coop"));
    Press(SDL_SCANCODE_UP);
    REQUIRE_EQ(screen.Picked(), 0);

    // Shift+Tab back to CO-OP, Enter: the window over CAMPAIGNS, the original's.
    TabBackTo(screen, "coop");
    CHECK_EQ(screen.Picked(), 0);
    Press(SDL_SCANCODE_RETURN);
    MCCoopHostWindow& window = CoopWindowShown();
    CHECK(window.Campaign() == MCSaves::MCCampaign::Original);
    CHECK_EQ(window.Eyebrow(), "MechCommander · Co-op");
    CHECK_EQ(MCRemadeTest::Words(window, "eyebrow"), "MechCommander · Co-op");
    const std::vector<MCCoopRow>& rows = window.Rows();
    REQUIRE_EQ(rows.size(), size_t{2});
    CHECK_EQ(rows[0].Name, CoopPlayers);
    CHECK_EQ(rows[0].Line, std::format("Operation 1, Mission 2 · {}", MCSaves::Game().DateText(copies[0].Saved)));
    CHECK(rows[0].Id == kept);
    CHECK_EQ(rows[1].Name, "New campaign");
    CHECK_EQ(rows[1].Line, "Operation 1, Mission 1");
    CHECK(!rows[1].Id.has_value());
    CHECK_EQ(window.Picked(), 0);
    CHECK(Focused() != nullptr && Focused()->IsClassSet("list-row"));
    Press(SDL_SCANCODE_DOWN);
    CHECK_EQ(window.Picked(), 1);
    Press(SDL_SCANCODE_UP);
    CHECK_EQ(window.Picked(), 0);

    // WHERE: WHO CAN JOIN for an internet game alone.
    MCCoopHostWindow::MCChoices choices = window.Choices();
    choices.Where = MCGamesWhere::Internet;
    window.SetChoices(choices);
    SettleWindow();
    CHECK(MCRemadeTest::Visible(window, "who-row"));
    choices.Where = MCGamesWhere::Lan;
    window.SetChoices(choices);
    SettleWindow();
    CHECK(!MCRemadeTest::Visible(window, "who-row"));
    TabBackTo(window, "host");
    CHECK_EQ(window.Picked(), 0);

    // Escape: back to CAMPAIGNS, on the original still.
    Press(SDL_SCANCODE_ESCAPE);
    CHECK(!window.Shown());
    REQUIRE(OnCampaigns());
    CHECK_EQ(screen.Picked(), 0);

    // The expansion's CO-OP: its own title, a new campaign alone (the copy kept is the original's).
    screen.Pick(1);
    SettleWindow();
    screen.PressCoop();
    SettleWindow();
    MCCoopHostWindow& expansion = CoopWindowShown();
    CHECK(expansion.Campaign() == MCSaves::MCCampaign::Expansion);
    CHECK_EQ(expansion.Eyebrow(), "Desperate Measures · Co-op");
    REQUIRE_EQ(expansion.Rows().size(), size_t{1});
    CHECK_EQ(expansion.Rows()[0].Name, "New campaign");
    CHECK(!expansion.Rows()[0].Id.has_value());
    expansion.PressCancel();
    SettleWindow();
    REQUIRE(OnCampaigns());
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    // The fan campaigns: CO-OP on one co-op has been checked with, its own window; none on another.
    const MCTestFans::MCFansGot fans(CoopFansGroup, CoopFans);

    if (!fans.Linked())
    {
        return;
    }

    Press(SDL_SCANCODE_RETURN);
    REQUIRE(OnCampaigns());
    const auto pick = [&screen](std::string_view package)
    {
        const std::vector<MCMainMenuModel::MCCampaignEntry>& campaigns = screen.Campaigns();
        const auto fan = std::ranges::find(campaigns, std::optional<std::string>(package),
                                           &MCMainMenuModel::MCCampaignEntry::Package);
        REQUIRE(fan != campaigns.end());
        screen.Pick(static_cast<int>(fan - campaigns.begin()));
        SettleWindow();
    };

    pick(CoopFans[0].Id);
    CHECK(!screen.Coop());
    CHECK(!MCRemadeTest::Visible(screen, "coop"));
    pick(CoopFans[1].Id);
    CHECK(screen.Coop());
    CHECK(MCRemadeTest::Visible(screen, "coop"));
    screen.PressCoop();
    SettleWindow();
    MCCoopHostWindow& fanWindow = CoopWindowShown();
    CHECK(fanWindow.Package() == std::optional<std::string>(CoopFans[1].Id));
    CHECK_EQ(fanWindow.Eyebrow(), "Dark Front · Co-op");
    REQUIRE_EQ(fanWindow.Rows().size(), size_t{1});
    CHECK_EQ(fanWindow.Rows()[0].Name, "New campaign");
    fanWindow.PressCancel();
    SettleWindow();
    REQUIRE(OnCampaigns());
}

/// <summary>
/// Port-only (the workspace's SPEC-coop.md, "Hosting"): more co-op campaigns kept than the co-op HOST GAME's list
/// shows: four rows inside the window, a fade at its foot while more lies below; the keys reach the last, the wheel
/// scrolls it back (MCTestGuest::CheckLongCoopList). With --coop-shots 1 and --shots <folder>, the window then, at
/// 1920x1080 (coop_host_long).
/// </summary>
TEST_CASE_ISOLATED("game: the co-op HOST GAME's co-op campaigns past four scroll inside the window")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const bool shots = MCTest::Option("coop-shots").has_value();

    if (shots)
    {
        GRenderer = static_cast<int>(MCRendererKind::Software);
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    SaveUserName(CoopNames[0]);
    MCTestGuest::KeepCoopCopies(MCTestGuest::CoopListLongCopies, CoopNames);
    REQUIRE(OnMainMenu());
    Press(SDL_SCANCODE_RETURN);
    REQUIRE(OnCampaigns());
    MCCampaignsScreen& screen = CampaignsScreen();
    REQUIRE_EQ(screen.Picked(), 0);
    screen.PressCoop();
    SettleWindow();
    MCCoopHostWindow& window = CoopWindowShown();
    REQUIRE((Focused() != nullptr && Focused()->IsClassSet("coop-row")));
    MCTestGuest::CheckLongCoopList(window, MCTestGuest::CoopListLongCopies + 1, [] { RunWhileChanging(); });

    if (shots)
    {
        MCTestGuest::CoopFramesShot("coop_host_long");
    }

    window.PressCancel();
    SettleWindow();
    CHECK(!window.Shown());
}

/// <summary>
/// Port-only (the workspace's SPEC-coop.md, "Hosting"): the co-op HOST GAME's HOST GAME on LAN, a new campaign picked,
/// hosts the room as LAN's HOST GAME does, for a co-op campaign's three players, in one change from CAMPAIGNS, landing
/// on the LAN games; once it's up, the co-op campaign is hosted in it: this game's player in the first seat, the room on
/// the campaign's first mission.
/// </summary>
TEST_CASE_ISOLATED("game: the co-op HOST GAME hosts a new co-op campaign on LAN from CAMPAIGNS, the room up with it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    SaveUserName(CoopNames[0]);
    const MCLanAddress lanAddress(CoopLanAddress);
    REQUIRE(OnMainMenu());

    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    ClickCampaigns("coop");
    MCCoopHostWindow& window = CoopWindowShown();
    REQUIRE_EQ(window.Rows().size(), size_t{1});
    CHECK_EQ(window.Rows()[0].Name, "New campaign");
    CHECK_EQ(window.Choices().PlayerName, CoopNames[0]);
    window.SetChoices({.Where = MCGamesWhere::Lan,
                       .PlayerName = std::string(CoopNames[0]),
                       .GameName = std::string(CoopGameName),
                       .Public = true});
    Rml::Element* host = MCTestGuest::ElementOf(window, "host");
    REQUIRE(host != nullptr);
    MCTestGuest::RealClickOn(*host);
    RunWhileChanging();
    REQUIRE(MCTestGuest::SettleUntil(MCTestGuest::InRoom));

    // The room: hosted on LAN for three, under the LAN games, MULTIPLAYER and the main menu.
    CHECK(!window.Shown());
    CHECK_EQ(MCScreenFlow::StackText(), std::string("main > multiplayer > lan > room"));
    REQUIRE(MultiPlayer() != nullptr);
    MCSessionManager& manager = *MultiPlayer()->SessionManager;
    REQUIRE(manager.CurrentSession() != nullptr);
    CHECK_EQ(static_cast<size_t>(manager.CurrentSession()->SessionDesc.dwMaxPlayers), MCCoopCampaign::MostSeats);
    CHECK(manager.IsHost);

    // The co-op campaign hosted in it: a new one, this game's player in its first seat, the room on its first mission.
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
    REQUIRE(session.has_value());
    CHECK_EQ(session->get().Campaign.Mission, 0);
    CHECK_EQ(session->get().Campaign.SeatOf(manager.MyPlayerID), std::optional<size_t>(0));
    CHECK(MCTestGuest::DialogText().empty());
}

/// <summary>
/// Port fix (Redux HD): a co-op room that couldn't be hosted at first (another program holds the port) has its campaign
/// when RETRY hosts it; CANCEL drops both. Red before: RETRY's room was an ordinary match's, the campaign forgotten.
/// </summary>
TEST_CASE_ISOLATED("game: a co-op room hosted by RETRY has the campaign picked for it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Port = "29698";
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    MCTestGuest::OpenLan();
    const MCGuiHandle<MCGamesScreen> lan = MCGamesScreenOf(MCGamesWhere::Lan);
    REQUIRE(lan);
    lan->SetPlayerName(std::string(CoopNames[0]));
    MultiPlayer()->SessionManager->ConnectTcp(std::format("127.0.0.1:{}", Port));
    auto other = std::make_unique<MCTestGuest::Host>();
    REQUIRE(other->Open(Port, "OTHER", "OTHER'S GAME"));
    const MCHostWindow::MCHost host{.GameName = std::string(CoopGameName),
                                    .MaxPlayers = static_cast<int32_t>(MCCoopCampaign::MostSeats)};
    int32_t up = 0;
    const auto refused = [&]
    { return MCTestGuest::SettleUntil([] { return MCTestGuest::DialogText() == "Couldn't set up your game."; }); };

    // CANCEL, then HOST GAME again and RETRY.
    lan->HostFor(host, [&up] { up += 10; });
    REQUIRE(refused());
    MCTestGuest::PressDialogCancel();
    lan->HostFor(host, [&up] { up++; });
    REQUIRE(refused());
    CHECK_EQ(up, 0);
    other.reset();
    MCTestGuest::PressDialogOk();
    REQUIRE(MCTestGuest::SettleUntil(MCTestGuest::InRoom));
    CHECK_EQ(up, 1);
}

/// <summary>
/// Port-only (Redux HD): the co-op HOST GAME asks for the player's name as INTERNET does: with none entered before, its
/// box is empty and has the keys, and HOST GAME waits for one (spaces aren't one, nor is a name the seats can't hold or
/// that is too long to be remembered); the name typed is the player's in the room and the first seat's, and is
/// remembered. The game was hosted under no name at all.
/// </summary>
TEST_CASE_ISOLATED("game: the co-op HOST GAME asks a player with no name for one, and hosts under it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    // No name entered before (the worker's user folder may hold an earlier test's).
    SaveUserName("");
    const MCLanAddress lanAddress(CoopNameAddress);
    REQUIRE(OnMainMenu());
    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    ClickCampaigns("coop");
    MCCoopHostWindow& window = CoopWindowShown();
    const Rml::Element* name = MCTestGuest::ElementOf(window, "player-name");
    REQUIRE(name != nullptr);
    CHECK(Focused() == name);
    CHECK_EQ(name->GetAttribute<Rml::String>("placeholder", ""), std::string("Type your name"));
    MCCoopHostWindow::MCChoices choices = window.Choices();
    choices.Where = MCGamesWhere::Lan;
    window.SetChoices(choices);
    Rml::Element* host = MCTestGuest::ElementOf(window, "host");
    REQUIRE(host != nullptr);

    // HOST GAME waits: no name, then spaces; cancelled and opened again, the box has the keys again.
    CHECK(host->IsClassSet("off"));
    MCTestGuest::RealClickOn(*host);
    RunWhileChanging();
    CHECK(window.Shown());
    window.PressCancel();
    SettleWindow();
    ClickCampaigns("coop");
    CHECK(Focused() == name);
    MCTestGuest::RealType(" ");
    RunWhileChanging();
    CHECK(host->IsClassSet("off"));
    Press(SDL_SCANCODE_BACKSPACE);

    // A double quote, which no guest's game takes in a seat's name, and sixteen letters of four bytes each, more than a
    // name remembered holds: off, and a press nothing. One remembered from INTERNET: its box has the keys.
    const std::string_view quoted = "A\"B";
    std::string wide;

    for (size_t letter = 0; letter < 16; letter++)
    {
        wide += "\xF0\x9F\x98\x80";
    }

    for (const std::string& refused : {std::string(quoted), wide})
    {
        const MCTest::Scope scope(refused);
        MCCoopHostWindow::MCChoices held = window.Choices();
        held.PlayerName = refused;
        window.SetChoices(held);
        CHECK(host->IsClassSet("off"));
        window.PressHost();
        RunWhileChanging();
        REQUIRE(window.Shown());
    }

    window.PressCancel();
    SettleWindow();
    SaveUserName(quoted);
    ClickCampaigns("coop");
    CHECK(Focused() == name);
    CHECK(host->IsClassSet("off"));
    MCCoopHostWindow::MCChoices none = window.Choices();
    none.PlayerName.clear();
    window.SetChoices(none);

    // A name: hosted under it, and remembered.
    MCTestGuest::RealType("Fox");
    RunWhileChanging();
    CHECK(!host->IsClassSet("off"));
    MCTestGuest::RealClickOn(*host);
    RunWhileChanging();
    REQUIRE(MCTestGuest::SettleUntil(MCTestGuest::InRoom));
    const MCOptionalRef<MCCoopSession> session = MCCoopSession::Current();
    REQUIRE(session.has_value());
    CHECK_EQ(session->get().Campaign.Seats[0].Name, "Fox");
    CHECK_EQ(SavedPlayerName().value_or(std::string()), "Fox");
}

/// <summary>
/// Port-only (Redux HD): an offensive player's or game's name typed in the co-op HOST GAME: it says the name isn't
/// allowed and goes back to its box, with nothing saved or hosted; swearing passes on LAN, and not in a public internet
/// game's name. A saved player's name that is one is none: its box is empty and has the keys.
/// </summary>
TEST_CASE_ISOLATED(
    "game: the co-op HOST GAME says an offensive player's or game's name isn't allowed, saving and hosting "
    "nothing, and a saved one's box is empty")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::string refused = MCRefusedNames::Slurs(1).front();
    const std::string swearing = MCRefusedNames::NameMarked(MCNameMark::Swearing);
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    SaveUserName("Falcon");
    const MCLanAddress lanAddress(CoopRefusedAddress);
    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    ClickCampaigns("coop");
    MCCoopHostWindow& window = CoopWindowShown();
    const auto press = [&window](MCCoopHostWindow::MCChoices choices)
    {
        window.SetChoices(choices);
        window.PressHost();
        RunWhileChanging();
    };

    const auto refuses = [&window](std::string_view text, const char* box)
    {
        CHECK_EQ(MCTestGuest::DialogText(), text);
        MCTestGuest::PressDialogOk();
        CHECK(window.Shown());
        CHECK(MCTestGuest::ElementOf(window, box) == Focused());
        CHECK(!MCTestGuest::InSession());
        CHECK_EQ(SavedPlayerName().value_or(std::string()), "Falcon");
    };

    press({.Where = MCGamesWhere::Lan, .PlayerName = refused, .GameName = "Night watch", .Public = false});
    refuses("That player name isn't allowed.", "player-name");
    press({.Where = MCGamesWhere::Lan, .PlayerName = "Fox", .GameName = refused + "'s game", .Public = false});
    refuses("That game name isn't allowed.", "game-name");
    press({.Where = MCGamesWhere::Internet, .PlayerName = "Fox", .GameName = swearing, .Public = true});
    refuses("That game name isn't allowed.", "game-name");

    // One saved before (an earlier version's).
    window.PressCancel();
    SettleWindow();
    SaveUserName(refused);
    ClickCampaigns("coop");
    CHECK(window.Choices().PlayerName.empty());
    CHECK(MCTestGuest::ElementOf(window, "player-name") == Focused());

    // LAN is friends: swearing passes.
    press({.Where = MCGamesWhere::Lan, .PlayerName = "Fox", .GameName = swearing, .Public = false});
    REQUIRE(MCTestGuest::SettleUntil(MCTestGuest::InRoom));
    CHECK_EQ(MultiPlayer()->SessionManager->CurrentSession()->Name, swearing);
    CHECK_EQ(SavedPlayerName().value_or(std::string()), "Fox");
}

namespace
{
    /// <summary>The 'Mechs the shop sells whose file is a Clan 'Mech's (clanpur.fit's: "PM2...").</summary>
    size_t ClanMechsSold(const MCLogistics& logistics)
    {
        constexpr std::string_view ClanMechFiles = "PM2";
        return static_cast<size_t>(std::ranges::count_if(
            logistics.PurMechList->Mechs, [ClanMechFiles](const std::shared_ptr<MCPurMech>& mech)
            { return std::string_view(mech->Variants[0]->FileName).starts_with(ClanMechFiles); }));
    }
}

/// <summary>
/// Port-only (Redux HD; SPEC-campaigns.md, "ALL"; you, 13 Dec): CAMPAIGNS' TECH BASE shows Preferences' choice, Campaign's
/// unless set. NEW CAMPAIGN as it was sells the first shop 1998's did (10 I.S. 'Mechs, 21 parts, 5 vehicles, 30
/// MechWarriors); on ALL the Clan side joins it (11 'Mechs, 21 parts), the I.S. 'Mechs the campaign brings later still
/// later, its vehicles and MechWarriors its own. A save of it says ALL (the saves list, CAMPAIGNS' PLAYED) and loads
/// with that shop; Preferences is left as it was.
/// </summary>
TEST_CASE_ISOLATED("game: NEW CAMPAIGN on TECH BASE ALL sells the Clan side from the first mission, kept in its saves")
{
    constexpr size_t FirstMechs = 10;
    constexpr size_t ClanMechs = 11;
    constexpr int32_t FirstParts = 21;
    constexpr int32_t ClanParts = 21;
    constexpr int32_t FirstVehicles = 5;
    constexpr int32_t FirstPilots = 30;
    constexpr std::string_view SaveName = "All tech";

    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    REQUIRE_EQ(GCampaignAllTech, 0);

    // As it was: 1998's first shop.
    NewCampaign();
    RunWhileChanging();
    RequireBriefing();
    {
        const MCLogistics& logistics = *GlobalLog();
        CHECK(!logistics.CampaignAllTech);
        CHECK_EQ(logistics.PurMechList->Mechs.size(), FirstMechs);
        CHECK_EQ(ClanMechsSold(logistics), size_t{0});
        CHECK_EQ(logistics.PurchaseComponents->NumItems(), FirstParts);
    }

    BackFromBriefing();
    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    const std::vector<MCMainMenuModel::MCCampaignEntry>& campaigns = CampaignsScreen().Campaigns();
    const auto original =
        std::ranges::find_if(campaigns, [](const MCMainMenuModel::MCCampaignEntry& entry)
                             { return entry.Campaign == MCSaves::MCCampaign::Original && !entry.Package.has_value(); });
    REQUIRE(original != campaigns.end());
    CampaignsScreen().Pick(static_cast<int>(original - campaigns.begin()));
    CHECK(CampaignsScreen().TechShown());
    CHECK(!CampaignsScreen().AllTech());
    CampaignsScreen().SetAllTech(true);
    REQUIRE(CampaignsScreen().AllTech());
    CampaignsScreen().PressNew();
    RunWhileChanging();
    RequireBriefing();

    const auto checkAllTech = [&](std::string_view when)
    {
        MCTest::Scope scope(when);
        const MCLogistics& logistics = *GlobalLog();
        CHECK(logistics.CampaignAllTech);
        CHECK_EQ(logistics.PurMechList->Mechs.size(), FirstMechs + ClanMechs);
        CHECK_EQ(ClanMechsSold(logistics), ClanMechs);
        CHECK_EQ(logistics.PurchaseComponents->NumItems(), FirstParts + ClanParts);
        CHECK_EQ(logistics.PurVehicleList->GetVehicleCount(), FirstVehicles);
        CHECK_EQ(logistics.PurPilotList->GetPilotCount(), FirstPilots);
        // Every part on sale, the Clan's too.
        CHECK_EQ(MCStore::ListedParts().size(), static_cast<size_t>(FirstParts + ClanParts));
    };

    checkAllTech("started");
    CHECK_EQ(GCampaignAllTech, 0);

    REQUIRE_EQ(MCLogistics::SaveCampaign(std::string(SaveName)), 0);
    MCSaves& saves = MCSaves::Game();
    saves.Refresh();
    const std::vector<MCSaves::MCSave>& all = saves.All();
    const auto saved = std::ranges::find(all, std::string(SaveName), &MCSaves::MCSave::Name);
    REQUIRE(saved != all.end());
    CHECK(saved->AllTech);

    // Loaded: the same shop, ALL still.
    REQUIRE_EQ(GlobalLog()->LoadCampaign(SaveName, ".sav", false, true), 0);
    checkAllTech("loaded");

    // CAMPAIGNS says it where the campaign stands, TECH BASE back at Preferences' for the next.
    BackFromBriefing();
    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    CHECK(!CampaignsScreen().AllTech());
    const std::vector<MCMainMenuModel::MCCampaignEntry>& now = CampaignsScreen().Campaigns();
    const auto standing =
        std::ranges::find_if(now, [](const MCMainMenuModel::MCCampaignEntry& entry)
                             { return entry.Campaign == MCSaves::MCCampaign::Original && !entry.Package.has_value(); });
    REQUIRE(standing != now.end());
    CHECK(standing->Played.ends_with(", all tech"));
}

/// <summary>
/// Port-only (Redux HD; SPEC-campaigns.md, "ALL"): Preferences' GAME holds a new campaign's TECH BASE, Campaign's by
/// default in every build, ALL there starting CAMPAIGNS' TECH BASE on ALL.
/// </summary>
TEST_CASE_ISOLATED("game: Preferences' campaign tech base starts CAMPAIGNS' TECH BASE, Campaign's by default")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    const MCHdSettings::MCSetting& setting = MCHdSettings::Find("CampaignAllTech");
    CHECK(setting.Gameplay);
    CHECK_EQ(MCHdSettings::Default(setting), 0);
    const MCOptionalRef<const MCSettingsModel::MCSetting> row = MCSettingsModel::Find("campaign-tech");
    REQUIRE(row.has_value());
    CHECK(row->get().Section == MCSettingsModel::MCSection::Game);
    CHECK_EQ(row->get().Choices(), (std::vector<std::string>{"Campaign's", "All"}));
    CHECK_EQ(row->get().Get(), 0);

    struct MCPrefsBack
    {
        ~MCPrefsBack() { GCampaignAllTech = 0; }
    } const back;
    row->get().Set(1);
    CHECK_EQ(GCampaignAllTech, 1);
    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    CHECK(CampaignsScreen().AllTech());
}

/// <summary>
/// Tool (port-only, the workspace's SPEC-coop.md, "Hosting"): <c>--coop-shots 1</c> with <c>--shots &lt;folder&gt;</c> saves,
/// at 1920x1080, CAMPAIGNS with CO-OP on the original campaign's page and the co-op HOST GAME over it with a kept co-op
/// campaign and a new one (internet, then LAN); each picture's hash printed.
/// </summary>
TEST_CASE_ISOLATED("tool: --coop-shots saves CAMPAIGNS' CO-OP and the co-op HOST GAME")
{
    if (!MCTest::Option("coop-shots").has_value() || !MCTestGame::Available())
    {
        return;
    }

    constexpr int ShotWidth = 1920;
    constexpr int ShotHeight = 1080;
    constexpr std::array<std::string_view, 3> ShotNames = {"Fox", "Ironside", "Kestrel"};
    constexpr int32_t ShotMission = 5;
    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);
    REQUIRE(MCMenusPictures::SetWindowPixels(*display, ShotWidth, ShotHeight));
    RunWhileChanging();
    SaveUserName(ShotNames[0]);
    SaveFirstMission();
    MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, ShotNames, ShotMission);
    Panel(MCMainPanel::Main).Refresh();
    SettleWindow();
    REQUIRE(OnMainMenu());
    MCScreenInput::RealMove(0, 0);

    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    SettleWindow();
    std::cout << std::format("  CAMPAIGNS: {}\n", MCMenusPictures::WindowNow(*display, "coop_campaigns"));

    ClickCampaigns("coop");
    MCCoopHostWindow& window = CoopWindowShown();
    MCScreenInput::RealMove(0, 0);

    for (const MCGamesWhere where : {MCGamesWhere::Internet, MCGamesWhere::Lan})
    {
        MCCoopHostWindow::MCChoices choices = window.Choices();
        choices.Where = where;
        window.SetChoices(choices);
        SettleWindow();
        const std::string name = where == MCGamesWhere::Internet ? "coop_host_internet" : "coop_host_lan";
        std::cout << std::format("  {}: {}\n", name, MCMenusPictures::WindowNow(*display, name));
    }

    window.PressCancel();
    SettleWindow();
}

/// <summary>
/// Port-only (the workspace's SPEC-coop.md, "Hosting": a co-op campaign is hosted, or deleted, from its campaign's
/// CO-OP; LOAD GAME is single player's): the co-op HOST GAME's DELETE, on for a kept co-op campaign and off on a new
/// one, asks as LOAD GAME asks of a save (the mission it stands before, its players and when it was saved, CANCEL
/// first); Escape keeps the copy, DELETE from the keys deletes this game's copy, the new campaign's row picked after it.
/// LOAD GAME lists no co-op campaign.
/// </summary>
TEST_CASE_ISOLATED("game: the co-op HOST GAME's DELETE asks, then deletes this game's copy of the co-op campaign")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    RunWhileChanging();
    SaveUserName(CoopNames[0]);
    const std::string kept = MCTestGuest::KeepCoopCopy(MCSaves::MCCampaign::Original, CoopNames, CoopMission);
    REQUIRE(OnMainMenu());

    // LOAD GAME: single player's saves alone (none here), the co-op campaign kept not among them.
    Click(MCMainPanel::Main, "load");
    REQUIRE(MCSavesMenu::Screen().has_value());
    CHECK(MCSavesMenu::Screen()->get().Saves().empty());
    Press(SDL_SCANCODE_ESCAPE);
    REQUIRE(OnMainMenu());

    Click(MCMainPanel::Main, "campaigns");
    REQUIRE(OnCampaigns());
    ClickCampaigns("coop");
    MCCoopHostWindow& window = CoopWindowShown();
    REQUIRE_EQ(window.Rows().size(), size_t{2});
    REQUIRE_EQ(window.Picked(), 0);
    const auto deleteOff = [&window]
    {
        const Rml::Element* button = MCRemadeTest::Find(window, "delete");
        REQUIRE(button != nullptr);
        return button->IsClassSet("off");
    };

    CHECK(!deleteOff());

    // The new campaign's row: DELETE off, the Delete key nothing.
    Press(SDL_SCANCODE_DOWN);
    REQUIRE_EQ(window.Picked(), 1);
    CHECK(deleteOff());
    Press(SDL_SCANCODE_DELETE);
    CHECK((!window.Dialog() || !window.Dialog()->Shown()));
    Press(SDL_SCANCODE_UP);
    REQUIRE_EQ(window.Picked(), 0);

    // The copy's row: the Delete key asks, naming its mission and its players; Escape keeps it.
    const MCSaves::MCSave mission = MCSaves::ReleaseMission(MCSaves::MCCampaign::Original, CoopMission);
    REQUIRE(mission.Read);
    Press(SDL_SCANCODE_DELETE);
    REQUIRE(window.Dialog());
    REQUIRE(window.Dialog()->Shown());
    CHECK_EQ(window.Dialog()->Saying().Question, std::string(MCCoopHostMenu::DeleteQuestion));
    CHECK_EQ(window.Dialog()->Saying().First, std::format("Operation 1, Mission 2: {}.", mission.MissionName));
    CHECK(window.Dialog()->Saying().Second.starts_with(std::format("Co-op with {}, saved ", CoopPlayers)));
    Press(SDL_SCANCODE_ESCAPE);
    CHECK(!window.Dialog()->Shown());
    CHECK(window.Shown());
    CHECK(MCCoopCampaign::ReadCopy(kept).has_value());

    // Asked again, right to DELETE, Enter: this game's copy gone, the new campaign's row left and picked.
    Press(SDL_SCANCODE_DELETE);
    REQUIRE(window.Dialog()->Shown());
    Press(SDL_SCANCODE_RIGHT);
    Press(SDL_SCANCODE_RETURN);
    CHECK(!window.Dialog()->Shown());
    CHECK(!MCCoopCampaign::ReadCopy(kept).has_value());
    CHECK(MCCoopCampaign::Copies().empty());
    REQUIRE_EQ(window.Rows().size(), size_t{1});
    CHECK_EQ(window.Rows()[0].Name, "New campaign");
    CHECK_EQ(window.Picked(), 0);
    SettleWindow();
    CHECK(deleteOff());
}

namespace
{
    /// <summary>
    /// The graphics driver notice's question answered by the test (logistics/MCDriverNotice.h), and never seen before
    /// (the worker's PREFS may hold an earlier test's); let go of with it.
    /// </summary>
    class DriverQuestion
    {
    public:
        explicit DriverQuestion(bool missing) : _Missing(missing)
        {
            GraphicsDriverNoticeSeen = false;
            Ask();
        }

        ~DriverQuestion() { MCDriverNotice::SetProbe(nullptr); }

        DriverQuestion(const DriverQuestion&) = delete;
        DriverQuestion& operator=(const DriverQuestion&) = delete;

        /// <summary>The question put again, as the next run of the game does.</summary>
        void Ask()
        {
            MCDriverNotice::SetProbe(
                [this]
                {
                    Asked++;
                    return _Missing;
                });
        }

        int Asked = 0;

    private:
        bool _Missing;
    };

    /// <summary>
    /// With no driver for the graphics card, the notice shows over the main menu in <paramref name="style"/>, laid out
    /// at the frames' windows (saved with --shots); once OK is pressed no later run says it again.
    /// </summary>
    void CheckDriverNotice(MCInterfaceStyle style, std::string_view name)
    {
        const MCTestGame::KeepPrefs keptPrefs;
        MCTestGame::BootOptions.MenusStyle = style;
        GRenderer = static_cast<int>(MCRendererKind::Software);
        REQUIRE(MCTestGame::StartLogistics());
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        REQUIRE(display != nullptr);
        REQUIRE(display->RendererKind() == MCRendererKind::Software);
        DriverQuestion driver(true);
        RunWhileChanging();
        SettleWindow();
        REQUIRE_EQ(MCTestGuest::DialogText(), std::string(MCDriverNotice::Text));
        CHECK_EQ(MCRmlDialogs::Dialog()->Said().Eyebrow, std::string(MCDriverNotice::Eyebrow));
        CHECK_EQ(driver.Asked, 1);
        CHECK(!GraphicsDriverNoticeSeen);

        for (const MCMenusPictures::MCWindowSize& window : MCMenusPictures::FrameWindows)
        {
            REQUIRE(MCMenusPictures::SetWindowPixels(*display, window.Width, window.Height));
            SettleWindow();
            CHECK_EQ(MCMenusPictures::MenusProblems(), std::string());
            MCScreenInput::SaveWindowShot(std::format("{}_{}x{}", name, window.Width, window.Height));
        }

        MCTestGuest::PressDialogOk();
        CHECK(!MCRmlDialogs::Shown());
        CHECK(OnMainMenu());
        CHECK(GraphicsDriverNoticeSeen);

        // The next run reads that it was seen.
        FinishPrefsWrites();
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Open(MCFileSystem::SettingsToWrite(PrefsFile)), 0);
        REQUIRE_EQ(prefs.SeekBlock("MechCommander"), 0);
        CHECK(prefs.Read<bool>("GraphicsDriverNoticeSeen").value_or(MCPrefsDefaults::GraphicsDriverNoticeSeen));
        driver.Ask();
        SettleWindow();
        CHECK(!MCRmlDialogs::Shown());
        CHECK_EQ(driver.Asked, 1);
    }
}

TEST_CASE_ISOLATED("main menu: no driver for the graphics card is said once, never again")
{
    if (MCTestGame::Available())
    {
        CheckDriverNotice(MCInterfaceStyle::Modern, "driver_notice");
    }
}

TEST_CASE_ISOLATED("main menu: no driver for the graphics card is said in CLASSIC too")
{
    if (MCTestGame::Available())
    {
        CheckDriverNotice(MCInterfaceStyle::Classic, "driver_notice_classic");
    }
}

/// <summary>With the driver there nothing shows and nothing is kept, and Windows is asked once a run.</summary>
TEST_CASE_ISOLATED("main menu: the graphics driver notice isn't shown when the card has its driver")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    DriverQuestion driver(false);
    RunWhileChanging();
    SettleWindow();
    CHECK_EQ(driver.Asked, 1);
    CHECK(!MCRmlDialogs::Shown());
    CHECK(!GraphicsDriverNoticeSeen);
    SettleWindow();
    CHECK_EQ(driver.Asked, 1);
}

/// <summary>The notice waits for another dialog to be answered, and then shows.</summary>
TEST_CASE_ISOLATED("main menu: the graphics driver notice waits for the dialog that shows")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Other = "Another dialog.";
    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Software);
    REQUIRE(MCTestGame::StartLogistics());
    RunWhileChanging();
    MCRmlDialogs::Show({.Text = std::string(Other)});
    DriverQuestion driver(true);
    SettleWindow();
    CHECK_EQ(MCTestGuest::DialogText(), std::string(Other));
    CHECK_EQ(driver.Asked, 0);
    CHECK(!GraphicsDriverNoticeSeen);

    MCTestGuest::PressDialogOk();
    SettleWindow();
    CHECK_EQ(MCTestGuest::DialogText(), std::string(MCDriverNotice::Text));
}

/// <summary>A game the GPU draws has its driver: Windows isn't asked.</summary>
TEST_CASE_ISOLATED("main menu: the graphics driver notice isn't asked about while the GPU draws")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::KeepPrefs keptPrefs;
    GRenderer = static_cast<int>(MCRendererKind::Vulkan);
    REQUIRE(MCTestGame::StartLogistics());
    const std::shared_ptr<MCDisplay> display = MCInput::Display();
    REQUIRE(display != nullptr);

    // A computer with no GPU to test on.
    if (display->RendererKind() != MCRendererKind::Vulkan)
    {
        return;
    }

    DriverQuestion driver(true);
    RunWhileChanging();
    SettleWindow();
    CHECK_EQ(driver.Asked, 0);
    CHECK(!MCRmlDialogs::Shown());
}
