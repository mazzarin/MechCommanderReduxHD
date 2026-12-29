#include "stdafx.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "RemadeScreens.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCScreenChange.h"
#include "gui/MCScreenFlow.h"
#include "gui/MCUpdateDisplay.h"
#include "iface/MCMechIcon.h"
#include "iface/MCTacticalInterface.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCChatView.h"
#include "logistics/MCClassicParts.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCMatchMaps.h"
#include "logistics/MCMenuScreens.h"
#include "main/MCGameContext.h"
#include "main/MCGameSession.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCMissionEnd.h"
#include "mission/MCResultsClassic.h"
#include "mission/MCResultsMenu.h"
#include "mission/MCResultsReads.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "network/MCRematch.h"
#include "network/MCRoomEnd.h"
#include "object/MCBattleMech.h"
#include "object/MCForces.h"
#include "object/MCMasterComponent.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectSystem.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "platform/MCUiDraws.h"
#include "sprite/MCHdArt.h"
#include "terrain/MCTerrain.h"
#include "ui/MCMenusStyle.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlChecks.h"
#include "ui/MCRmlClassic.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlGameFonts.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Box.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>

#include <numeric>

// Port-only (SPEC-menus.md's stage 9, step 1): the results remade over the battlefield (mission/MCResultsMenu): a
// campaign mission won and lost, a match's, each counted as 1998's and laid out at the frames' windows and every
// INTERFACE SIZE, from the keys and the mouse, each way out through the flow; and no 1998 results screen made.

namespace
{
    using MCScreenFlow::MCScreenId;

    /// <summary>A test frame's length: the game's pace.</summary>
    constexpr float FrameSeconds = 1.0f / 15.0f;
    /// <summary>The most frames a change of screen, or a mission's start or end, may take (20 seconds).</summary>
    constexpr int32_t MostFrames = 300;
    /// <summary>Frames a change takes to show (the menus' layout, then the presenter's frame).</summary>
    constexpr int32_t SettleFrames = 3;
    /// <summary>The mouse's ticks a test frame counts (the count's steps are 20, a resource point step one).</summary>
    constexpr uint32_t TicksPerFrame = 5;
    /// <summary>The most frames the count may take (1998's took 55 for mission 1 won).</summary>
    constexpr int32_t MostCountFrames = 3000;

    /// <summary>Results: won, lost (single player's: above 3 a win).</summary>
    constexpr uint32_t Won = 5;
    constexpr uint32_t Lost = 2;
    /// <summary>A body location's damage state once it's destroyed, and an object's status when disabled.</summary>
    constexpr int LocationGone = 2;
    constexpr int ObjectDisabled = 1;

    /// <summary>The results' places (ui/results.rml).</summary>
    constexpr const char* PanelId = "results";
    constexpr const char* MoveOnId = "move-on";
    constexpr const char* RematchId = "rematch";
    constexpr const char* RetryId = "retry";
    constexpr const char* FiguresId = "figures";
    constexpr const char* SalvageId = "salvage";
    constexpr const char* ObjectivesId = "objectives";
    /// <summary>How far the panel's middle may be from the window's (a pixel's rounding).</summary>
    constexpr float MiddleSlack = 1.0f;

    struct MCWindowSize
    {
        int32_t Width;
        int32_t Height;
    };

    /// <summary>A remade screen's recorded frames' windows (SPEC-menus.md, "Testing"): 4:3, 16:9 and 5:4.</summary>
    constexpr std::array<MCWindowSize, 3> FrameWindows = {{{640, 480}, {1280, 720}, {1280, 1024}}};
    /// <summary>The window the INTERFACE SIZEs are each checked in (the players' commonest).</summary>
    constexpr MCWindowSize InterfaceWindow{1920, 1080};
    /// <summary>How near the results' unit must be to the battle's (a float's rounding).</summary>
    constexpr float UnitSlack = 0.01f;

    void RunFrames(int32_t frames)
    {
        for (int32_t frame = 0; frame < frames; ++frame)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }
    }

    /// <summary>MCTestGame::RunWhileChanging, at these tests' frames.</summary>
    void RunWhileChanging()
    {
        MCTestGame::RunWhileChanging(FrameSeconds);
    }

    std::vector<MCScreenId> StackNow()
    {
        const std::span<const MCScreenId> stack = MCScreenFlow::Stack();
        return {stack.begin(), stack.end()};
    }

    /// <summary>The window made <paramref name="width"/> x <paramref name="height"/> pixels (in points on a dense screen).</summary>
    bool SetWindowPixels(int width, int height)
    {
        SDL_Window& window = MCInput::Display()->Window();
        const float density = std::max(SDL_GetWindowPixelDensity(&window), 1.0f);
        SDL_SetWindowSize(&window, static_cast<int>(std::lround(static_cast<float>(width) / density)),
                          static_cast<int>(std::lround(static_cast<float>(height) / density)));
        SDL_SyncWindow(&window);
        int pixelWidth = 0;
        int pixelHeight = 0;
        SDL_GetWindowSizeInPixels(&window, &pixelWidth, &pixelHeight);
        return pixelWidth == width && pixelHeight == height;
    }

    MCRmlMenus& Menus()
    {
        const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();
        REQUIRE(menus.has_value());
        return menus->get();
    }

    /// <summary>
    /// What is wrong with <paramref name="layer"/>'s shown documents at the window: boxes outside it or spilling, and
    /// texts under the floor or without their contrast at the layer's unit; empty: nothing.
    /// </summary>
    std::string Problems(const MCRmlLayer& layer)
    {
        return MCRmlChecks::BoxProblems(layer.Context()) + MCRmlChecks::Illegible(layer.Context(), layer.Unit()) +
               MCRmlChecks::RhythmProblems(layer.Context(), layer.Unit());
    }

    /// <summary>A mouse event at window pixel (<paramref name="x"/>, <paramref name="y"/>) as SDL sends it, then a frame.</summary>
    void SendMouse(SDL_EventType type, float x, float y)
    {
        SDL_Window& window = MCInput::Display()->Window();
        const float density = std::max(SDL_GetWindowPixelDensity(&window), 1.0f);
        SDL_Event event{};
        event.type = type;

        if (type == SDL_EVENT_MOUSE_MOTION)
        {
            event.motion.windowID = SDL_GetWindowID(&window);
            event.motion.x = x / density;
            event.motion.y = y / density;
        }
        else
        {
            event.button.windowID = SDL_GetWindowID(&window);
            event.button.button = SDL_BUTTON_LEFT;
            event.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            event.button.clicks = 1;
            event.button.x = x / density;
            event.button.y = y / density;
        }

        MCInput::HandleEvent(event);
        MCTestGame::RunFrame(FrameSeconds);
    }

    /// <summary>A player's click at the window's pixel <paramref name="at"/>.</summary>
    void ClickAt(Rml::Vector2f at)
    {
        for (const SDL_EventType type :
             {SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP})
        {
            SendMouse(type, at.x, at.y);
        }
    }

    /// <summary>A player's click in the middle of the results' element <paramref name="id"/>.</summary>
    void ClickOn(const MCRmlScreen& screen, const std::string& id)
    {
        Rml::Element* element = MCRemadeTest::Find(screen, id);
        REQUIRE(element != nullptr);
        REQUIRE(element->IsVisible(true));
        ClickAt(MCRemadeTest::Middle(*element));
    }

    std::shared_ptr<MCResultsScreen> TheResults()
    {
        return MCRemadeTest::OnTop<MCResultsScreen>(MCRemadeTest::MCLayer::Mission);
    }

    /// <summary>The mission's end as the game decides it, its count's clock the test's (the mouse timer stopped).</summary>
    void EndMission(uint32_t result, bool quit)
    {
        MouseTimerKill();
        ScenarioResult = result;
        Mission()->EndScenarioRequested = quit ? -1 : 0;

        for (int32_t frame = 0; frame < MostFrames && Mission()->State != MCMissionState::Results; frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        REQUIRE(Mission()->State == MCMissionState::Results);
        REQUIRE(Mission()->ResultsUp());
    }

    /// <summary>The count run to its end, the test's ticks a frame; the frames it took.</summary>
    int32_t CountToTheEnd()
    {
        int32_t frame = 0;

        for (; frame < MostCountFrames && !Mission()->ResultsFinished(); ++frame)
        {
            MouseTicks += TicksPerFrame;
            MCTestGame::RunFrame(FrameSeconds);
        }

        RunFrames(SettleFrames);
        return frame;
    }

    /// <summary>
    /// The results laid out with nothing spilling or cut and every text over the floor at the frames' windows (with
    /// <c>--shots</c> each saved as <paramref name="name"/>).
    /// </summary>
    void CheckLaidOut(std::string_view name)
    {
        for (const MCWindowSize& window : FrameWindows)
        {
            REQUIRE(SetWindowPixels(window.Width, window.Height));
            RunFrames(SettleFrames);
            const std::string where = std::format("{}x{}: ", window.Width, window.Height);
            CHECK_EQ(where + Problems(Menus().Mission()), where);
            MCScreenInput::SaveWindowShot(std::format("{}_{}x{}", name, window.Width, window.Height));
        }
    }

    /// <summary>
    /// A campaign mission won in the players' commonest window at INTERFACE SIZE <paramref name="size"/> (the battle's,
    /// which the results keep): the results drawn at the battle's unit (a line of its screen), that many times fewer
    /// lines than UI RESOLUTION's, nothing spilling or cut and every text over the floor (with <c>--shots</c> saved).
    /// </summary>
    void CheckAtInterfaceSize(int size)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        const MCTestGame::SaveGameCleanup saves;
        MCTestGame::BootInLargeWindow(InterfaceWindow.Height, size);
        MCTestGame::BootOptions.WindowWidth = InterfaceWindow.Width;
        MCTestGame::BootOptions.WindowHeight = InterfaceWindow.Height;
        REQUIRE(MCTestGame::ReachFirstResults(Won));
        REQUIRE(TheResults() != nullptr);
        MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
        RunFrames(SettleFrames);
        REQUIRE(Mission()->ResultsFinished());

        const int lines = MCInput::Display()->Height();
        CHECK_EQ(lines, static_cast<int>(std::lround(static_cast<double>(InterfaceWindow.Height) *
                                                     OriginalInterfaceSize / static_cast<double>(size))));
        CHECK(std::fabs(Menus().Mission().Unit() -
                        static_cast<float>(InterfaceWindow.Height) / static_cast<float>(lines)) < UnitSlack);
        const std::string where = std::format("interface size {}: ", size);
        CHECK_EQ(where + Problems(Menus().Mission()), where);
        MCScreenInput::SaveWindowShot(std::format("results_interface_{}", size));
    }

    /// <summary>
    /// Where the battle's five numbers' strip is, and each number in it ("x,y wxh", the strip's first): what the count
    /// must leave as it was while it shows them.
    /// </summary>
    std::string FigurePlaces(const MCResultsScreen& results)
    {
        Rml::Element* strip = MCRemadeTest::Find(results, FiguresId);
        REQUIRE(strip != nullptr);
        const auto place = [](Rml::Element& element)
        {
            const Rml::Vector2f at = element.GetAbsoluteOffset(Rml::BoxArea::Border);
            const Rml::Vector2f size = element.GetBox().GetSize(Rml::BoxArea::Border);
            return std::format("{},{} {}x{}; ", at.x, at.y, size.x, size.y);
        };

        std::string places = place(*strip);

        for (int i = 0; i < strip->GetNumChildren(); ++i)
        {
            Rml::Element& figure = *strip->GetChild(i);

            for (int j = 0; j < figure.GetNumChildren(); ++j)
            {
                places += place(*figure.GetChild(j));
            }
        }

        return places;
    }

    /// <summary>The results' panel in the middle of the window over the battlefield (SPEC-menus.md, "Over the battlefield").</summary>
    void CheckCentred(const MCResultsScreen& results)
    {
        Rml::Element* panel = MCRemadeTest::Find(results, PanelId);
        REQUIRE(panel != nullptr);
        const float left = panel->GetAbsoluteOffset(Rml::BoxArea::Border).x;
        const float width = panel->GetBox().GetSize(Rml::BoxArea::Border).x;
        const float window = static_cast<float>(Menus().Width());
        CHECK(std::fabs(left + width / 2.0f - window / 2.0f) <= MiddleSlack);
    }

    /// <summary>Every 'Mech on the mission's map salvaged, with <paramref name="parts"/> parts; how many 'Mechs.</summary>
    size_t SalvageEverything(size_t parts)
    {
        REQUIRE(TacticalInterface() != nullptr);

        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> mover = GetMoverFromPartId(partId);
                mover != nullptr && mover->ObjectClass == MCObjectClass::BattleMech)
            {
                TacticalInterface()->AddSalvage(mover);
            }
        }

        const std::vector<std::shared_ptr<MCGameObject>> mechs = MCResultsReads::Salvage();
        REQUIRE(!mechs.empty());
        size_t given = 0;

        for (int32_t id = 1; id < NumMasterComponents() && given < parts; id++)
        {
            if (!MasterComponentList[id].Name.empty())
            {
                mechs.front()->AddSalvage(static_cast<uint8_t>(id), 1);
                given++;
            }
        }

        REQUIRE_EQ(given, parts);
        return mechs.size();
    }

    void SucceedEverywhere()
    {
        for (int32_t i = 0; i < Scenario()->Objectives.Count(); i++)
        {
            Scenario()->Objectives[i].Status = MCScenarioObjective::Succeeded;
        }
    }

    /// <summary>
    /// The campaign's first mission, the menus in CLASSIC (a menus' boot is MODERN's otherwise). Every frame of it then
    /// checks what CLASSIC draws (MCRmlChecks::ClassicProblems): nothing cut, spilling or over another.
    /// </summary>
    void StartClassicMission()
    {
        MCTestGame::BootOptions.MenusStyle = MCInterfaceStyle::Classic;
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
    }

    /// <summary>The results' CLASSIC skin (they're in CLASSIC).</summary>
    MCResultsClassic& ClassicOf(const MCResultsScreen& results)
    {
        const MCOptionalRef<MCResultsClassic> classic = results.Classic();
        REQUIRE(classic.has_value());
        return classic->get();
    }

    /// <summary>Whether CLASSIC writes <paramref name="words"/> as a line of its own.</summary>
    bool Writes(const MCResultsScreen& results, std::string_view words)
    {
        return std::ranges::contains(ClassicOf(results).Seen().Words, words);
    }

    /// <summary>Whether CLASSIC draws a picture whose source ends in <paramref name="name"/>.</summary>
    bool Draws(const MCResultsScreen& results, std::string_view name)
    {
        return std::ranges::any_of(ClassicOf(results).Seen().Pictures,
                                   [name](const std::string& source) { return source.ends_with(name); });
    }

    /// <summary>CLASSIC's results at the frames' windows and a 21:9 one, each frame's checks theirs (with <c>--shots</c> saved).</summary>
    void ShowInWindows(std::string_view name)
    {
        std::vector<MCWindowSize> windows(FrameWindows.begin(), FrameWindows.end());
        windows.push_back({3440, 1440});

        for (const MCWindowSize& window : windows)
        {
            REQUIRE(SetWindowPixels(window.Width, window.Height));
            RunFrames(SettleFrames);
            MCScreenInput::SaveWindowShot(std::format("{}_{}x{}", name, window.Width, window.Height));
        }

        REQUIRE(SetWindowPixels(FrameWindows[0].Width, FrameWindows[0].Height));
        RunFrames(SettleFrames);
    }

    /// <summary>
    /// CLASSIC's results with nothing happening (two seconds): nothing painted, no view told, and the very frame shown
    /// before, not drawn again.
    /// </summary>
    void CheckDrawnOnce(const MCResultsScreen& results)
    {
        constexpr int32_t IdleFrames = 30;
        RunFrames(SettleFrames);
        const MCResultsClassic::MCSeen before = ClassicOf(results).Seen();
        const std::shared_ptr<const MCUiDraws> frame = Menus().Frame();
        RunFrames(IdleFrames);
        const MCResultsClassic::MCSeen after = ClassicOf(results).Seen();
        CHECK_EQ(after.Painted, before.Painted);
        CHECK_EQ(after.Told, before.Told);
        CHECK(Menus().Frame() == frame);
    }

    /// <summary>F7 where the results stand: the other style's.</summary>
    void SwitchStyle()
    {
        MCScreenInput::RealKey(SDL_SCANCODE_F7);
        RunFrames(SettleFrames);
    }

    /// <summary>The player's first pilot's 'Mech in the mission, as the results list it.</summary>
    std::shared_ptr<MCBattleMech> FirstMech()
    {
        for (uint32_t number = 1; number <= Scenario()->NumWarriors(); number++)
        {
            const std::shared_ptr<MCMechWarrior> warrior = Scenario()->Warrior(number);
            const std::shared_ptr<MCGameObject> vehicle =
                warrior != nullptr && warrior->OnHomeTeam() != 0 ? LockObject(warrior->Vehicle) : nullptr;

            if (vehicle != nullptr && vehicle->ObjectClass == MCObjectClass::BattleMech)
            {
                return std::static_pointer_cast<MCBattleMech>(vehicle);
            }
        }

        return nullptr;
    }

    /// <summary>
    /// The mission's first enemy unit (of class <paramref name="kind"/> if given) under a commander a match's player could
    /// be, woken (a match's results count only units in the battle); none for none. (A test keeps no unit: one outliving
    /// the mission would be destroyed after the game.)
    /// </summary>
    std::shared_ptr<MCMover> WakeEnemyUnit(std::optional<MCObjectClass> kind = std::nullopt)
    {
        for (uint32_t number = 1; number <= Scenario()->NumWarriors(); number++)
        {
            const std::shared_ptr<MCMechWarrior> warrior = Scenario()->Warrior(number);
            const auto mover = warrior != nullptr && warrior->OnHomeTeam() == 0
                                   ? std::dynamic_pointer_cast<MCMover>(LockObject(warrior->Vehicle))
                                   : nullptr;

            if (mover != nullptr && MCForces::IsPlayerCommander(mover->GetCommanderId()) &&
                (!kind.has_value() || mover->ObjectClass == *kind))
            {
                mover->SetAwake(1);
                return mover;
            }
        }

        return nullptr;
    }

    /// <summary>The commander of the mission's first enemy unit a match's player could order, woken; -1 for none.</summary>
    int32_t WakeFirstEnemy()
    {
        const std::shared_ptr<MCMover> mover = WakeEnemyUnit();
        return mover != nullptr ? mover->GetCommanderId() : -1;
    }

    /// <summary>The campaign mission under way made a LAN match's, as a guest's game plays it.</summary>
    std::shared_ptr<MCMultiPlayer> MakeMatch()
    {
        auto game = std::make_shared<MCMultiPlayer>();
        MCGameContext::Current().SetMultiPlayer(game);
        REQUIRE_EQ(game->Start(), 0);
        game->SessionManager->CurrentConnection = MCNetProtocol::TcpIp;
        game->InMission = true;
        return game;
    }

    /// <summary>A player named <paramref name="name"/> in the session, ordering commander <paramref name="commander"/>.</summary>
    void AddPlayer(MCSessionManager& session, uint32_t id, const char* name, int32_t commander)
    {
        const auto player = std::make_shared<MCFidpPlayer>(id, DPNAME{name, name}, 0);
        player->PlayerNumber = commander;
        session.Players.push_back(player);
    }

    /// <summary>The campaign's briefing for mission <paramref name="mission"/>, the main menu under it.</summary>
    void CheckOnBriefing(int32_t mission)
    {
        REQUIRE(Mission()->State == MCMissionState::Logistics);
        CHECK(Scenario() == nullptr);
        CHECK(!Mission()->ResultsUp());
        CHECK(!Menus().Mission().Showing());
        const std::shared_ptr<MCLogistics> logistics = GlobalLog();
        REQUIRE(logistics != nullptr);
        CHECK_EQ(logistics->CurrentMission, mission);
        CHECK(MCCampaignMenu::Shown());
        const std::vector<MCScreenId> landed = {MCMenuScreens::Main(), MCMenuScreens::Campaign()};
        CHECK(StackNow() == landed);
        CHECK_EQ(MCScreenFlow::Unrouted(), 0u);
    }
}

/// <summary>
/// A campaign mission won: the remade results come up over the battlefield, MISSION SUCCESSFUL under the mission's name,
/// and count as 1998's did (the RP, the five numbers, the objectives, the pilots, then the salvage), laid out at the
/// frames' windows and every INTERFACE SIZE; ENTER (NEXT MISSION) fades out to the next mission's briefing, the main
/// menu under it. No 1998 results screen is made.
/// </summary>
TEST_CASE_ISOLATED(
    "game: a campaign mission won: the remade results count up, and NEXT MISSION goes to the next briefing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());

    SucceedEverywhere();

    // The 'Mech hurt: its left arm gone, a third of its right arm's armour left.
    {
        const std::shared_ptr<MCBattleMech> mech = FirstMech();
        REQUIRE(mech != nullptr);
        mech->Armor[MechLeftArm].CurArmor = 0.0f;
        mech->BodyAt(MechLeftArm).DamageState = LocationGone;
        mech->Armor[MechRightArm].CurArmor = static_cast<float>(mech->Armor[MechRightArm].MaxArmor) / 3.0f;
    }

    EndMission(Won, false);
    std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    CHECK(results->Eyebrow().starts_with("Operation 1 · Mission 1 · "));
    CHECK_EQ(results->Title(), std::string(MCResultsMenu::WonTitle));
    CHECK_EQ(results->MoveOnWord(), std::string(MCResultsMenu::NextMissionWord));
    CHECK(!results->RematchShown());
    CHECK(!results->RetryShown());
    CHECK(!MCRemadeTest::Visible(*results, RetryId));
    CHECK_EQ(MCRemadeTest::Words(*results, MoveOnId), std::string(MCResultsMenu::NextMissionWord));

    // At first nothing counted; the count shows a step at a time.
    CHECK(!results->Finished());
    CHECK(std::ranges::all_of(results->Pilots(), [](const MCResultsScreen::MCPilotCard& row) { return !row.Shown; }));
    CHECK(
        std::ranges::none_of(results->Figures(), [](const MCResultsScreen::MCFigure& figure) { return figure.Shown; }));
    const std::string figuresAtFirst = FigurePlaces(*results);
    const int32_t frames = CountToTheEnd();
    CHECK(results->Finished());
    CHECK(frames > 1);
    // The numbers showed in places held for them: the strip kept its size and nothing in it moved (in WIP 5 it grew a
    // line as the first showed, moving all under it).
    CHECK_EQ(FigurePlaces(*results), figuresAtFirst);
    // Every objective succeeded: their RP earned, each listed done.
    CHECK_EQ(results->Earned(), MCGroupedPoints(results->Results().ResourcePointsEarned));
    CHECK(results->Results().ResourcePointsEarned > 0);
    REQUIRE(!results->Objectives().empty());
    CHECK(std::ranges::all_of(results->Objectives(), [](const MCResultsScreen::MCObjectiveRow& row)
                              { return row.Shown && row.State == "done"; }));
    REQUIRE(!results->Pilots().empty());
    CHECK(std::ranges::all_of(results->Pilots(), [](const MCResultsScreen::MCPilotCard& row)
                              { return row.Shown && !row.Name.empty() && row.Skills.size() == 4; }));
    // The 'Mech as the battle left it (a tester's "I can't see mech status"): its diagram's locations in their damage's
    // colours, its condition, not lost.
    {
        const MCResultsScreen::MCPilotCard& card = results->Pilots().front();
        const std::string source = card.Outline.substr(0, card.Outline.find(' '));
        const std::string states = source.substr(source.rfind('/') + 1);
        REQUIRE_EQ(states.size(), MCMechIcon::MaxParts);
        CHECK_EQ(states[MechLeftArm], '3');
        CHECK_EQ(states[MechRightArm], '1');
        CHECK_EQ(states[MechCenterTorso], '-');
        CHECK(card.Condition > 0);
        CHECK(card.Condition < 100);
        CHECK(!card.Shade.empty());
        CHECK(!card.Lost);
        CHECK(card.Health > 0);
    }

    CHECK(std::ranges::all_of(results->Figures(), [](const MCResultsScreen::MCFigure& figure)
                              { return figure.Shown && !figure.Number.empty(); }));
    CheckCentred(*results);
    CheckLaidOut("results_won");

    // ENTER: NEXT MISSION, the next briefing.
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    RunWhileChanging();
    CheckOnBriefing(1);
}

/// <summary>
/// A campaign mission lost (ABORT MISSION's way: the player quit it): MISSION FAILED, no RP, REPLAY MISSION; Escape
/// shows the rest of the count at once; a click on REPLAY MISSION fades out to the same mission's briefing.
/// </summary>
TEST_CASE_ISOLATED("game: a campaign mission lost: Escape skips the count, and CHANGE FORCE goes to its briefing again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    // Its 'Mech disabled: crossed out on its pilot's card.
    {
        const std::shared_ptr<MCBattleMech> mech = FirstMech();
        REQUIRE(mech != nullptr);
        mech->Status = ObjectDisabled;
    }

    EndMission(Lost, true);
    std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    CHECK_EQ(results->Title(), std::string(MCResultsMenu::LostTitle));
    CHECK_EQ(results->MoveOnWord(), std::string(MCResultsMenu::ChangeForceWord));
    CHECK_EQ(MCRemadeTest::Words(*results, MoveOnId), std::string(MCResultsMenu::ChangeForceWord));
    CHECK(results->RetryShown());
    CHECK_EQ(MCRemadeTest::Words(*results, RetryId), std::string(MCResultsMenu::RetryWord));
    CHECK(results->Earned().empty());
    CHECK(!results->Finished());

    // Escape: everything at once, the count's time not moved on.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    RunFrames(SettleFrames);
    CHECK(results->Finished());
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK(std::ranges::all_of(results->Pilots(), [](const MCResultsScreen::MCPilotCard& row) { return row.Shown; }));
    REQUIRE(!results->Pilots().empty());
    CHECK(results->Pilots().front().Lost);
    CHECK_EQ(results->Pilots().front().Condition, 0);
    CheckLaidOut("results_lost");

    // Escape once counted does nothing: the results' ways on are their buttons.
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    RunFrames(SettleFrames);
    CHECK(Mission()->State == MCMissionState::Results);
    CHECK(TheResults() == results);

    ClickOn(*results, MoveOnId);
    RunWhileChanging();
    CheckOnBriefing(0);
}

/// <summary>
/// Space or Enter as a mission's results count (the user's, 12 Dec: "i pressed space at a mission debrief and i think
/// it jumped straight to the next mission"): the rest of the count shown and the results kept; pressed again, the
/// way on (REPLAY MISSION here).
/// </summary>
TEST_CASE_ISOLATED("game: Space or Enter finishes the results' count first, and only the next press moves on")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;

    for (const SDL_Scancode key : {SDL_SCANCODE_SPACE, SDL_SCANCODE_RETURN})
    {
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        EndMission(Lost, true);
        const std::shared_ptr<MCResultsScreen> results = TheResults();
        REQUIRE(results != nullptr);
        REQUIRE(!results->Finished());

        MCScreenInput::RealKey(key);
        RunFrames(SettleFrames);
        CHECK(results->Finished());
        CHECK(Mission()->State == MCMissionState::Results);
        REQUIRE(TheResults() == results);

        MCScreenInput::RealKey(key);
        RunWhileChanging();
        CheckOnBriefing(0);
    }
}

/// <summary>
/// A long salvage (the user's, 26 Nov: "the salvage bar overflows": mission 6's six 'Mechs and five parts ran past the
/// panel's foot, over the HUD strip): every 'Mech on mission 1's map salvaged and thirty parts, more rows than the room
/// under the objectives holds at any window. At the frames' windows, 16:9 and 21:9 the list scrolls inside that room,
/// its foot over the panel's, nothing spilling or cut, its rows as wide as the objectives over them (its rail in the gap
/// beside it: the user's, 26 Nov, "why is salvage scroll a little narrower"); Up from NEXT MISSION takes the keys' focus to it, Down scrolls it
/// to its last row, shown whole, and Up at its top goes back to NEXT MISSION.
/// </summary>
TEST_CASE_ISOLATED("game: a long salvage scrolls inside the results' panel, every row reached from the keys")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr size_t Parts = 30;
    constexpr int32_t MostKeys = 200;
    constexpr float Slack = 0.5f;
    constexpr std::array<MCWindowSize, 5> Windows = {
        {{640, 480}, {1280, 720}, {1280, 1024}, {1920, 1080}, {3440, 1440}}};
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    const size_t mechs = SalvageEverything(Parts);
    SucceedEverywhere();
    EndMission(Won, false);
    std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    RunFrames(SettleFrames);
    REQUIRE(results->Finished());
    REQUIRE_EQ(results->Salvage().size(), mechs + Parts);

    Rml::Element* list = MCRemadeTest::Find(*results, SalvageId);
    Rml::Element* moveOn = MCRemadeTest::Find(*results, MoveOnId);
    REQUIRE(list != nullptr);
    REQUIRE(moveOn != nullptr);
    REQUIRE(list->GetParentNode() != nullptr);
    Rml::Element* panel = MCRemadeTest::Find(*results, PanelId);
    REQUIRE(panel != nullptr);
    REQUIRE(panel->GetNumChildren() > 0);
    Rml::Element& box = *list->GetParentNode();
    Rml::Element& frame = *panel->GetChild(0);
    const auto top = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).y; };
    const auto bottom = [&top](Rml::Element& element)
    { return top(element) + element.GetBox().GetSize(Rml::BoxArea::Border).y; };

    for (const MCWindowSize& window : Windows)
    {
        REQUIRE(SetWindowPixels(window.Width, window.Height));
        RunFrames(SettleFrames);
        const std::string where = std::format("{}x{}: ", window.Width, window.Height);
        CHECK_EQ(where + Problems(Menus().Mission()), where);
        // Inside the panel, and longer than its room: it scrolls.
        CHECK(bottom(box) <= bottom(frame) + Slack);
        CHECK(list->GetScrollHeight() > list->GetClientHeight() + Slack);
        CHECK(list->IsClassSet("long"));
        CHECK(list->GetClientWidth() >= box.GetClientWidth() - Slack);
        MCScreenInput::SaveWindowShot(std::format("results_salvage_{}x{}", window.Width, window.Height));
    }

    // From the keys: Down from NEXT MISSION to the list and through it to its last row, then Up through it and back.
    Rml::Context& context = Menus().Mission().Context();
    moveOn->Focus(true);
    MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
    RunFrames(1);
    REQUIRE(context.GetFocusElement() == list);
    const auto atEnd = [list]
    { return list->GetScrollTop() + list->GetClientHeight() >= list->GetScrollHeight() - Slack; };

    for (int32_t key = 0; key < MostKeys && !atEnd(); key++)
    {
        MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
    }

    RunFrames(1);
    CHECK(atEnd());
    CHECK(context.GetFocusElement() == list);
    Rml::ElementList rows;
    list->QuerySelectorAll(rows, ".salvage-row");
    // (RmlUi keeps the rows' pattern among them, never shown.)
    std::erase_if(rows, [](Rml::Element* row) { return !row->IsVisible(true); });
    REQUIRE_EQ(rows.size(), mechs + Parts);
    CHECK(bottom(*rows.back()) <= top(*list) + list->GetClientHeight() + Slack);

    for (int32_t key = 0; key < MostKeys && context.GetFocusElement() == list; key++)
    {
        MCScreenInput::RealKey(SDL_SCANCODE_UP);
    }

    RunFrames(1);
    CHECK(context.GetFocusElement() == moveOn);
}

/// <summary>
/// A match's results, as a LAN guest's game ends its match: MISSION SUCCESSFUL or FAILED for the player's side, the
/// match's time, its numbers at once, the player's side's pilots in 1998's twelve boxes as they stand (a match changes
/// no pilot: no gains, no promotion), C the enemy's and round again; DONE alone (no REMATCH: a guest's); ENTER leaves
/// the match's mission.
/// </summary>
TEST_CASE_ISOLATED("game: a match's results show each side's pilots' cards, and DONE leaves the match")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::shared_ptr<MCMultiPlayer> game = MakeMatch();
    // The two players, BOB the player's commander, ANN the enemy's.
    REQUIRE(HomeCommander() != nullptr);
    const int32_t home = HomeCommander()->GetId();
    const int32_t enemy = WakeFirstEnemy();
    REQUIRE(enemy >= 0);
    REQUIRE(enemy != home);
    AddPlayer(*game->SessionManager, 1, "BOB", home);
    AddPlayer(*game->SessionManager, 2, "ANN", enemy);
    EndMission(Won, false);

    std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    CHECK(results->Finished());
    CHECK_EQ(results->MoveOnWord(), std::string(MCResultsMenu::DoneWord));
    CHECK(!results->RematchShown());
    CHECK(!MCRemadeTest::Visible(*results, RematchId));
    CHECK(!results->RetryShown());
    CHECK(!MCRemadeTest::Visible(*results, RetryId));
    CHECK_EQ(results->MatchTime().size(), 5u);
    // Its team's objectives, which CLASSIC alone lists.
    CHECK(!results->Objectives().empty());
    CHECK(!MCRemadeTest::Visible(*results, ObjectivesId));
    // The pilots by side, as 1998's FRIENDLY UNIT STATISTICS and ENEMY UNIT STATISTICS: the player's first.
    REQUIRE_EQ(results->Pages().size(), 2u);
    CHECK(!results->Pages()[0].Name.empty());
    CHECK(results->Pages()[0].Name != results->Pages()[1].Name);
    const auto shows = [&results](size_t page)
    {
        REQUIRE_EQ(results->PageShown(), page);
        CHECK(!results->Pilots().empty());
        // Each card's name is its MechWarrior's callsign (a match's movers carry their commander's name).
        CHECK(std::ranges::all_of(results->Pilots(),
                                  [](const MCResultsScreen::MCPilotCard& card)
                                  {
                                      return card.Shown && !card.Name.empty() && !card.Promoted &&
                                             std::ranges::all_of(
                                                 card.Skills, [](const MCResultsScreen::MCSkill& skill)
                                                 { return skill.Gain.empty() && skill.Gained == 0.0f; });
                                  }));
    };

    shows(0);
    CHECK(std::ranges::all_of(results->Figures(), [](const MCResultsScreen::MCFigure& figure)
                              { return figure.Shown && !figure.Number.empty(); }));
    CheckLaidOut("results_match");

    // C the enemy's side, C again the player's (round: RmlUi's pattern after the names is no choice), Z the enemy's.
    for (const size_t page : {1u, 0u})
    {
        MCScreenInput::RealKey(SDL_SCANCODE_C);
        RunFrames(1);
        shows(page);
    }

    MCScreenInput::RealKey(SDL_SCANCODE_Z);
    RunFrames(SettleFrames);
    shows(1);
    MCScreenInput::SaveWindowShot("results_match_enemy");

    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    RunWhileChanging();
    CHECK(Mission()->State == MCMissionState::Logistics);
    CHECK(Scenario() == nullptr);
    CHECK(!Mission()->ResultsUp());
    CHECK(!Menus().Mission().Showing());
}

/// <summary>
/// 0.8.2's review (19): a match's vehicle's card names the vehicle, as the battle's own card does, not its crew (every
/// match vehicle's is CREW, PCREWB), and draws its outline as the battle left it; each card's name is in its
/// commander's colour, as the commanders' list beside it names them; the side's page laid out with nothing spilling.
/// </summary>
TEST_CASE_ISOLATED("game: a match's results name a vehicle's card by its vehicle, each card in its commander's colour")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::shared_ptr<MCMultiPlayer> game = MakeMatch();
    REQUIRE(HomeCommander() != nullptr);
    const int32_t home = HomeCommander()->GetId();
    std::string vehicleName;
    int32_t enemy = -1;

    {
        const std::shared_ptr<MCMover> vehicle = WakeEnemyUnit(MCObjectClass::GroundVehicle);
        REQUIRE(vehicle != nullptr);
        REQUIRE(vehicle->GetPilot() != nullptr);
        enemy = vehicle->GetCommanderId();
        vehicleName = vehicle->GetIfaceName();
        vehicle->GetPilot()->Callsign = "CREW";
    }

    REQUIRE(enemy != home);
    REQUIRE(!vehicleName.empty());
    AddPlayer(*game->SessionManager, 1, "BOB", home);
    AddPlayer(*game->SessionManager, 2, "ANN", enemy);
    EndMission(Won, false);

    std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    REQUIRE_EQ(results->Pages().size(), 2u);
    const auto colouredBy = [](const MCResultsScreen::MCPilotPage& page, int32_t commander)
    {
        return std::ranges::all_of(page.Cards, [commander](const MCResultsScreen::MCPilotCard& card)
                                   { return card.NameColour == MCChatView::ColourOf(commander); });
    };

    CHECK(colouredBy(results->Pages()[0], home));
    CHECK(colouredBy(results->Pages()[1], enemy));
    const std::vector<MCResultsScreen::MCPilotCard>& enemies = results->Pages()[1].Cards;
    const auto card = std::ranges::find(enemies, vehicleName, &MCResultsScreen::MCPilotCard::Name);
    REQUIRE(card != enemies.end());
    CHECK(card->Outline.find(std::format("{}vehicle/", MCRmlArt::UnitScheme)) != std::string::npos);
    CHECK(
        std::ranges::none_of(enemies, [](const MCResultsScreen::MCPilotCard& shown) { return shown.Name == "CREW"; }));

    MCScreenInput::RealKey(SDL_SCANCODE_C);
    RunFrames(1);
    REQUIRE_EQ(results->PageShown(), 1u);
    CheckLaidOut("results_match_vehicle");

    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    RunWhileChanging();
    CHECK(Mission()->State == MCMissionState::Logistics);
}

/// <summary>
/// Port-only (SPEC-rematch.md): two players of one name in the line of the others' choices, each in its own colour, as
/// the commanders' list has them (both were the first one's).
/// </summary>
TEST_CASE_ISOLATED("game: a match's results show the choices of two players of one name each in its own colour")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr std::string_view Shared = "PLAYER 47";
    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::shared_ptr<MCMultiPlayer> game = MakeMatch();
    REQUIRE(HomeCommander() != nullptr);
    const int32_t home = HomeCommander()->GetId();
    const int32_t enemy = WakeFirstEnemy();
    REQUIRE(enemy >= 0);
    REQUIRE(enemy != home);
    AddPlayer(*game->SessionManager, 1, Shared.data(), home);
    AddPlayer(*game->SessionManager, 2, Shared.data(), enemy);
    EndMission(Won, false);
    const std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    REQUIRE_EQ(std::ranges::count(results->Places(), Shared, &MCResultsScreen::MCPlaceRow::Name), 2);

    const std::vector<std::string> colours = {MCChatView::ColourOf(home), MCChatView::ColourOf(enemy)};
    REQUIRE(colours[0] != colours[1]);
    MCRematch::MatchStarts({{.Name = std::string(Shared), .Colour = colours[0], .Chooses = true, .HeardFrom = 1},
                            {.Name = std::string(Shared), .Colour = colours[1], .Chooses = true, .HeardFrom = 2}});
    MCRematch::Heard(1, std::to_underlying(MCRematch::MCChoice::Rematch));
    MCRematch::Heard(2, std::to_underlying(MCRematch::MCChoice::Done));
    RunFrames(SettleFrames);
    REQUIRE(results->Document().has_value());
    Rml::ElementList names;
    results->Document()->get().QuerySelectorAll(names, "#choices .who > div:first-child");
    std::vector<std::string> shown;

    for (const Rml::Element* name : names)
    {
        // (The rows' template, which RmlUi keeps hidden, has no name of its own.)
        if (name->GetInnerRML() == Shared)
        {
            const auto colour =
                std::ranges::find_if(colours, [name](const std::string& mine) { return name->IsClassSet(mine); });
            shown.push_back(colour != colours.end() ? *colour : name->GetClassNames());
        }
    }

    CHECK_EQ(shown, colours);
    MCRematch::Forget();
}

/// <summary>
/// CLASSIC's results of a mission won (SPEC-menus.md's INTERFACE STYLE; players missed 1998's): release 12's panel over
/// the same rows as MODERN's, counted up part by part, each part painted only as it changes and nothing drawn again once
/// the count is done; F7 to MODERN and back where they stand, the same results in both; the expansion's planet with its
/// own pictures; Enter the next briefing.
/// </summary>
TEST_CASE_ISOLATED("game: a mission won in CLASSIC: 1998's results count up, then draw nothing until something changes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    StartClassicMission();
    SucceedEverywhere();
    EndMission(Won, false);
    const std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    CHECK(Draws(*results, "mr_bkgd"));
    CHECK(Draws(*results, "mr_ms00"));
    CHECK(MCRemadeTest::Visible(*results, MoveOnId));
    // F7 alone switches to MODERN here.
    CHECK(MCRemadeTest::Find(*results, MCMenusStyle::ButtonId) == nullptr);
    CHECK(!MCRemadeTest::Visible(*results, RematchId));
    CHECK(!MCRemadeTest::Visible(*results, RetryId));
    // Nothing counted: no pilot, no objective, no number.
    CHECK(ClassicOf(*results).Seen().Words.empty());

    CountToTheEnd();
    REQUIRE(results->EarnedPoints().has_value());
    CHECK(Writes(*results, std::to_string(*results->EarnedPoints())));
    REQUIRE(!results->Pilots().empty());
    CHECK(std::ranges::all_of(results->Pilots(), [&results](const MCResultsScreen::MCPilotCard& card)
                              { return Writes(*results, card.Name) && Writes(*results, card.Kills); }));
    CHECK(std::ranges::all_of(results->Figures(), [&results](const MCResultsScreen::MCFigure& figure)
                              { return Writes(*results, figure.Number); }));
    CheckDrawnOnce(*results);
    ShowInWindows("results_classic_won");

    // The same results in MODERN, then CLASSIC's as they were.
    const std::vector<std::string> words = ClassicOf(*results).Seen().Words;
    const std::string earned = results->Earned();
    SwitchStyle();
    CHECK(!results->Classic().has_value());
    REQUIRE(TheResults() == results);
    CHECK(MCRemadeTest::Words(*results, PanelId).contains(earned));
    CHECK_EQ(Problems(Menus().Mission()), std::string());
    SwitchStyle();
    CHECK(ClassicOf(*results).Seen().Words == words);
    CheckDrawnOnce(*results);

    // The expansion's planet: its own copies of the pictures.
    CurPlanet = 1;
    SwitchStyle();
    SwitchStyle();
    CHECK(Draws(*results, "x_mr_bkgd"));
    CHECK(Draws(*results, "x_mr_ms00"));
    CurPlanet = 0;

    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    RunWhileChanging();
    CheckOnBriefing(1);
}

/// <summary>
/// CLASSIC's results of a mission lost: MISSION FAILED's bar, no RP, RETRY SAME FORCE beside CHANGE FORCE; the last count
/// skipped by Escape; from the keys, CHANGE FORCE the same mission's briefing.
/// </summary>
TEST_CASE_ISOLATED("game: a mission lost in CLASSIC: MISSION FAILED, RETRY SAME FORCE and CHANGE FORCE on its bar")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    StartClassicMission();
    EndMission(Lost, true);
    const std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    RunFrames(SettleFrames);
    REQUIRE(results->Finished());
    CHECK(Draws(*results, "mr_mf00"));
    CHECK(!Draws(*results, "mr_ms00"));
    CHECK(!results->EarnedPoints().has_value());
    CHECK(MCRemadeTest::Visible(*results, RetryId));
    CHECK(MCRemadeTest::Visible(*results, MoveOnId));
    CheckDrawnOnce(*results);
    ShowInWindows("results_classic_lost");

    // From the keys: the first arrow lights the main button, the next goes to the one beside it, and back.
    const auto lit = [&results](SDL_Scancode key)
    {
        MCScreenInput::RealKey(key);
        RunFrames(SettleFrames);
        const Rml::Element* focus = Menus().Mission().Context().GetFocusElement();
        return focus != nullptr ? focus->GetId() : std::string();
    };

    CHECK_EQ(lit(SDL_SCANCODE_LEFT), std::string(MoveOnId));
    CHECK_EQ(lit(SDL_SCANCODE_LEFT), std::string(RetryId));
    MCScreenInput::SaveWindowShot("results_classic_lost_lit");
    CHECK_EQ(lit(SDL_SCANCODE_RIGHT), std::string(MoveOnId));
    MCScreenInput::RealKey(SDL_SCANCODE_RETURN);
    RunWhileChanging();
    CheckOnBriefing(0);
}

/// <summary>
/// CLASSIC's salvage past its box: it scrolls by the wheel, the keys and a press of its column's arrow, only its own
/// parts painted, to its last row and no further; kept where it was through MODERN and back.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's long salvage scrolls by the wheel, the keys and its arrows, painting nothing else")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using namespace MCClassicTokens::Results;
    constexpr size_t Parts = 30;
    // The parts a scroll paints: the salvage's rows and its column.
    constexpr uint64_t PartsOfScroll = 2;
    const MCTestGame::SaveGameCleanup saves;
    StartClassicMission();
    const size_t mechs = SalvageEverything(Parts);
    SucceedEverywhere();
    EndMission(Won, false);
    const std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    RunFrames(SettleFrames);
    REQUIRE(results->Finished());
    const auto seen = [&results] { return ClassicOf(*results).Seen(); };
    // 1998's list: a wreck a time, by its name, what came off it under it.
    CHECK_EQ(static_cast<size_t>(
                 std::ranges::count(results->Wrecks(), MCSalvageLines::MCKind::Wreck, &MCSalvageLines::MCLine::Kind)),
             mechs);
    CHECK(std::ranges::contains(results->Wrecks(), MCSalvageLines::MCKind::Weapon, &MCSalvageLines::MCLine::Kind));
    CHECK(Writes(*results, results->Wrecks().front().Text));
    CHECK(Writes(*results, results->Wrecks()[1].Text));
    REQUIRE(seen().SalvageScrolls);
    CHECK_EQ(seen().SalvageOffset, 0);
    ShowInWindows("results_classic_salvage");
    const uint64_t painted = seen().Painted;
    const uint64_t told = seen().Told;

    MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
    RunFrames(SettleFrames);
    // (A row's top at the box's, or a rounding short of it, as release 12's scrolled.)
    CHECK(seen().SalvageOffset >= SalvageStep - 1);
    CHECK(seen().SalvageOffset <= SalvageStep);
    CHECK_EQ(seen().Painted, painted);
    CHECK_EQ(seen().Told, told + PartsOfScroll);

    // The wheel over the list.
    const auto hover = [&results](const char* id)
    {
        Rml::Element* element = MCRemadeTest::Find(*results, id);
        REQUIRE(element != nullptr);
        const Rml::Vector2f middle =
            element->GetAbsoluteOffset(Rml::BoxArea::Border) + element->GetBox().GetSize(Rml::BoxArea::Border) / 2.0f;
        SendMouse(SDL_EVENT_MOUSE_MOTION, middle.x, middle.y);
    };

    hover(SalvageId);
    MCScreenInput::RealWheel(-1);
    RunFrames(SettleFrames);
    CHECK(seen().SalvageOffset > SalvageStep);

    // Its end: the last row whole, no further; its column's arrow up from there.
    MCScreenInput::RealKey(SDL_SCANCODE_END);
    RunFrames(SettleFrames);
    const int end = seen().SalvageOffset;
    const std::vector<MCSalvageLines::MCLine>& lines = results->Wrecks();
    const int furthest = static_cast<int>(lines.size()) * SalvageStep - SalvageHeight;
    CHECK(end >= furthest - 1);
    CHECK(end <= furthest);
    // (An empty line after each wreck's, the last's too, as 1998's.)
    REQUIRE(lines.back().Kind == MCSalvageLines::MCKind::Blank);
    CHECK(Writes(*results, lines[lines.size() - 2].Text));
    MCScreenInput::RealKey(SDL_SCANCODE_DOWN);
    RunFrames(SettleFrames);
    CHECK_EQ(seen().SalvageOffset, end);

    Rml::Element* column = MCRemadeTest::Find(*results, "salvage-column");
    REQUIRE(column != nullptr);
    const Rml::Vector2f at = column->GetAbsoluteOffset(Rml::BoxArea::Border);
    const float unit = static_cast<float>(FrameWindows[0].Height) / static_cast<float>(MCRmlMenus::ScreenHeight);
    SendMouse(SDL_EVENT_MOUSE_MOTION, at.x + 4.0f * unit, at.y + 4.0f * unit);
    SendMouse(SDL_EVENT_MOUSE_BUTTON_DOWN, at.x + 4.0f * unit, at.y + 4.0f * unit);
    SendMouse(SDL_EVENT_MOUSE_BUTTON_UP, at.x + 4.0f * unit, at.y + 4.0f * unit);
    RunFrames(SettleFrames);
    const int up = seen().SalvageOffset;
    CHECK(up < end);

    // Everything else as it was painted; MODERN and back keep its place.
    CHECK_EQ(seen().Painted, painted);
    CheckDrawnOnce(*results);
    SwitchStyle();
    CHECK(!results->Classic().has_value());
    SwitchStyle();
    CHECK_EQ(seen().SalvageOffset, up);
}

/// <summary>
/// CLASSIC's results of a match: 1998's match panel and its two sides' switch, by C and by a click; its team's
/// objectives; the commanders by their kills; a click on DONE leaves the match.
/// </summary>
TEST_CASE_ISOLATED("game: a match's results in CLASSIC: 1998's panel, each side's pilots by its switch, and DONE")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    StartClassicMission();
    const std::shared_ptr<MCMultiPlayer> game = MakeMatch();
    REQUIRE(HomeCommander() != nullptr);
    const int32_t home = HomeCommander()->GetId();
    const int32_t enemy = WakeFirstEnemy();
    REQUIRE(enemy >= 0);
    REQUIRE(enemy != home);
    AddPlayer(*game->SessionManager, 1, "BOB", home);
    AddPlayer(*game->SessionManager, 2, "ANN", enemy);
    EndMission(Won, false);
    const std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    CHECK(Draws(*results, "mrm_bkgd"));
    CHECK(Draws(*results, "mrm_ms00"));
    CHECK(Writes(*results, "BOB"));
    CHECK(Writes(*results, "ANN"));
    CHECK(Writes(*results, results->MatchTime()));
    CHECK(!results->Objectives().empty());
    ShowInWindows("results_classic_match");
    CheckDrawnOnce(*results);

    const auto shows = [&results](size_t page, std::string_view tabs)
    {
        CHECK_EQ(results->PageShown(), page);
        CHECK(Draws(*results, tabs));
    };

    shows(0, "mrm_bkgd00");
    MCScreenInput::RealKey(SDL_SCANCODE_C);
    RunFrames(SettleFrames);
    shows(1, "mrm_bkgd01");
    Rml::Element* tabs = MCRemadeTest::Find(*results, "pages");
    REQUIRE(tabs != nullptr);
    const Rml::Vector2f at = tabs->GetAbsoluteOffset(Rml::BoxArea::Border);
    const Rml::Vector2f size = tabs->GetBox().GetSize(Rml::BoxArea::Border);
    ClickAt(at + Rml::Vector2f(size.x / 4.0f, size.y / 2.0f));
    RunFrames(SettleFrames);
    shows(0, "mrm_bkgd00");
    ClickOn(*results, MoveOnId);
    RunWhileChanging();
    CHECK(Mission()->State == MCMissionState::Logistics);
}

/// <summary>
/// Port-only (the user's, 25 Dec: 1998's tabs have no HD copy, their letters too worn): with HD art, past 0.7.3's window,
/// a match's sides are on tabs drawn again, in 1998's words, each as wide as its words; at its window, 1998's own.
/// </summary>
TEST_CASE_ISOLATED("game: a match's results in CLASSIC with HD art: its sides' tabs drawn again, words and all")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // An HD pack without a picture: HD ART on, each picture 1998's where it has no other.
    const MCScratchFolder pack("mc_results_tests", "tabs");
    constexpr std::string_view FriendlyTab = "FRIENDLY UNIT STATISTICS";
    constexpr std::string_view EnemyTab = "ENEMY UNIT STATISTICS";
    constexpr MCWindowSize SharpWindow{1920, 1080};
    const MCTestGame::SaveGameCleanup saves;
    StartClassicMission();
    const std::shared_ptr<MCMultiPlayer> game = MakeMatch();
    REQUIRE(HomeCommander() != nullptr);
    const int32_t enemy = WakeFirstEnemy();
    REQUIRE(enemy >= 0);
    AddPlayer(*game->SessionManager, 1, "BOB", HomeCommander()->GetId());
    AddPlayer(*game->SessionManager, 2, "ANN", enemy);
    GHdArt = 1;
    MCHdArt::SetPackFolder(pack.Path());
    REQUIRE(MCHdArt::Active());
    EndMission(Won, false);
    const std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    CHECK(Draws(*results, "mrm_bkgd00"));
    CHECK(!Writes(*results, FriendlyTab));

    REQUIRE(SetWindowPixels(SharpWindow.Width, SharpWindow.Height));
    RunFrames(SettleFrames);
    // The menus' art is chosen for HD ART and the window here, as whenever they come up.
    MCRmlFlow::Menus();
    RunFrames(SettleFrames);
    CHECK(!Draws(*results, "mrm_bkgd00"));
    CHECK(Writes(*results, FriendlyTab));
    CHECK(Writes(*results, EnemyTab));
    Rml::Element* tabs = MCRemadeTest::Find(*results, "pages");
    REQUIRE(tabs != nullptr);
    MCScreenInput::SaveWindowShot("results_classic_match_hd");
    // CLASSIC's screen is laid out at 640x480 and shown larger, in the window's middle.
    const MCRmlClassic::MCView view = MCRmlClassic::ViewOf(SharpWindow.Width, SharpWindow.Height);
    const float shown = static_cast<float>(view.Height) / MCRmlClassic::ScreenHeight;
    ClickAt(Rml::Vector2f(static_cast<float>(view.X), static_cast<float>(view.Y)) +
            MCRemadeTest::Middle(*tabs->GetChild(1)) * shown);
    RunFrames(SettleFrames);
    CHECK_EQ(results->PageShown(), size_t{1});
    CheckDrawnOnce(*results);
}

/// <summary>
/// Port-only: with HD art and the smooth font off, CLASSIC's letters are drawn smaller than their places (2 of 1080
/// lines' 2.25), and a name in the line of the others' choices is measured as it's drawn: whole where it fits. Red
/// before: FIRESTORM lost its last letters with the line empty beside it.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's rematch choices write a name whole where it fits, with HD art too")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCScratchFolder pack("mc_results_tests", "choices");
    constexpr const char* Name = "FIRESTORM";
    constexpr MCWindowSize SharpWindow{1920, 1080};
    const MCTestGame::SaveGameCleanup saves;
    StartClassicMission();
    const std::shared_ptr<MCMultiPlayer> game = MakeMatch();
    REQUIRE(HomeCommander() != nullptr);
    AddPlayer(*game->SessionManager, 1, Name, HomeCommander()->GetId());
    GHdArt = 1;
    GSmoothFont = 0;
    MCHdArt::SetPackFolder(pack.Path());
    REQUIRE(MCHdArt::Active());
    EndMission(Won, false);
    const std::shared_ptr<MCResultsScreen> results = TheResults();
    REQUIRE(results != nullptr);
    REQUIRE(SetWindowPixels(SharpWindow.Width, SharpWindow.Height));
    RunFrames(SettleFrames);
    // The menus' art is chosen for HD ART and the window here, as whenever they come up.
    MCRmlFlow::Menus();
    RunFrames(SettleFrames);
    // (The kills page may write the name too.)
    const auto written = [&results, Name] { return std::ranges::count(ClassicOf(*results).Seen().Words, Name); };
    const auto before = written();
    MCRematch::MatchStarts({{.Name = Name, .Colour = {}, .Chooses = true, .HeardFrom = 1}});
    MCRematch::Heard(1, std::to_underlying(MCRematch::MCChoice::Rematch));
    RunFrames(SettleFrames);
    REQUIRE(results->ChoicesShown());
    REQUIRE(MCRmlGameFonts::Lettering().Share < 1.0f);
    CHECK_EQ(written(), before + 1);
    MCScreenInput::SaveWindowShot("results_classic_choices_hd");
    MCRematch::Forget();
}

/// <summary>
/// CLASSIC's scroll column (release 12's, MCClassicParts::MCScroll) at the panes that have one, over lists from just past
/// the pane to one of thousands of lines: a press under the thumb pages down and one over it up, the thumb dragged to
/// either end of its track shows the list's, and the wheel goes a line each way. No page passes over a line, and a thumb
/// dragged up after the wheel goes up. Red before: a press just under a thumb shorter than the arrow paged up, a list of
/// more than 19 panes never reached its last lines, and a page either way passed over some.
/// </summary>
TEST_CASE("classic: a list's column pages toward the press and drags to its end, however long the list")
{
    constexpr int ArrowHeight = MCClassicTokens::Scroll::ArrowHeight;
    constexpr int LineHeight = MCClassicTokens::Results::SalvageStep;

    for (const int pane : {MCClassicTokens::Results::SalvageHeight, 120, 184, 300, 380})
    {
        for (const int panes : {2, 4, 7, 15, 25, 100})
        {
            const MCTest::Scope scope(std::format("a pane of {}, {} panes of lines", pane, panes));
            const int height = pane * panes / LineHeight * LineHeight;
            // (An end's offset can be a rounding short of it, as release 12's.)
            const int furthest = height - pane;
            MCClassicParts::MCScroll scroll(pane);
            scroll.SetRowHeight(LineHeight);
            scroll.Show(height, false);
            REQUIRE(scroll.Scrolls());
            CHECK_EQ(scroll.SliderPos(), ArrowHeight);

            CHECK(scroll.Wheel(MCClassicParts::WheelParts));
            CHECK(scroll.Offset() >= LineHeight - 1);
            CHECK(scroll.Offset() <= LineHeight);
            CHECK(scroll.Wheel(-MCClassicParts::WheelParts));
            CHECK_EQ(scroll.Offset(), 0);

            // From the middle: under the thumb, then over it.
            scroll.SetSliderPos((pane - scroll.SliderHeight()) / 2);
            const int middle = scroll.Offset();
            scroll.Press(scroll.SliderPos() + scroll.SliderHeight() + 1);
            scroll.Release(true);
            const int lower = scroll.Offset();
            CHECK(lower > middle);
            scroll.Press(scroll.SliderPos() - 1);
            scroll.Release(true);
            CHECK(scroll.Offset() < lower);

            const auto drag = [&scroll](int to)
            {
                const int thumb = scroll.SliderPos() + 1;
                scroll.Press(thumb);
                scroll.Drag(thumb + to);
                scroll.Release(true);
            };

            drag(pane);
            CHECK(scroll.Offset() >= furthest - 1);
            CHECK(scroll.Offset() <= furthest);
            CHECK(scroll.SliderPos() + scroll.SliderHeight() <= pane - ArrowHeight);
            // A line up by the wheel, then a pixel up by the thumb.
            CHECK(scroll.Wheel(-MCClassicParts::WheelParts));
            const int wheeled = scroll.Offset();
            drag(-1);
            CHECK(scroll.Offset() < wheeled);
            drag(-pane);
            CHECK_EQ(scroll.Offset(), 0);

            for (int page = 0; page <= height && scroll.Offset() < furthest - 1; page++)
            {
                const int from = scroll.Offset();
                scroll.Press(scroll.SliderPos() + scroll.SliderHeight() + 1);
                scroll.Release(true);
                CHECK(scroll.Offset() > from);
                CHECK(scroll.Offset() - from <= pane);
            }

            CHECK(scroll.Offset() >= furthest - 1);

            for (int page = 0; page <= height && scroll.Offset() > 0; page++)
            {
                // Held and moved across alone, the thumb stays.
                const int from = scroll.Offset();
                scroll.Press(scroll.SliderPos() + 1);
                scroll.Drag(scroll.SliderPos() + 1);
                scroll.Release(true);
                CHECK_EQ(scroll.Offset(), from);

                scroll.Press(scroll.SliderPos() - 1);
                scroll.Release(true);
                CHECK(scroll.Offset() < from);
                CHECK(from - scroll.Offset() <= pane);
            }

            CHECK_EQ(scroll.Offset(), 0);
        }
    }
}

/// <summary>
/// Port-only: CLASSIC's results' tabs over the pilots' boxes: 1998's letters where the names fit, smaller together where
/// they don't, and only past the least size cut, whole letters at a time.
/// </summary>
TEST_CASE_ISOLATED("game: CLASSIC's results' tabs: the names' letters shrink before any is cut")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using namespace MCClassicTokens::Results;
    REQUIRE(MCTestGame::StartLogistics());
    const auto across = [](const MCResultsClassic::MCTabsSet& set)
    { return std::accumulate(set.Widths.begin(), set.Widths.end(), 0); };

    // 0.7.3's window, and those 720, 900, 1080, 1440 and 2160 tall.
    for (const double pixels : {1.0, 1.5, 1.875, 2.25, 3.0, 4.5})
    {
        const MCTest::Scope scope(std::format("{} pixels", pixels));
        const auto full = static_cast<int>(TabLetters * pixels);
        std::vector<std::string> names{"BOB", "FIRESTORM", "ANN"};
        const MCResultsClassic::MCTabsSet few = MCResultsClassic::FitTabs(names, pixels);
        CHECK_EQ(few.Size, full);
        CHECK_EQ(few.Widths.front(), TabLeast);
        CHECK(across(few) <= TabsWidth);

        const std::vector<std::string> longer{"ANNABELLE™ THE GREAT", "BARTHOLOMEW THE GREAT", "CHRISTABEL THE GREAT"};
        names = longer;
        const MCResultsClassic::MCTabsSet three = MCResultsClassic::FitTabs(names, pixels);
        CHECK(three.Size < full);
        CHECK(three.Size >= static_cast<int>(TabLettersLeast * pixels));
        CHECK(across(three) <= TabsWidth);
        CHECK(names == longer);

        // Two full teams of three, 36 pilots a side: the later pages by their places.
        const std::vector<std::string> teams{"FRIENDLY 1-12", "13-24", "25-36", "ENEMY 1-12", "13-24", "25-36"};
        names = teams;
        CHECK(across(MCResultsClassic::FitTabs(names, pixels)) <= TabsWidth);
        CHECK(names == teams);

        constexpr std::string_view Letters = "ANNABELLE";
        constexpr std::string_view LongName = "ANNABELLE™™™™™™™™™™™™";
        names.assign(6, std::string(LongName));
        const MCResultsClassic::MCTabsSet six = MCResultsClassic::FitTabs(names, pixels);
        CHECK_EQ(six.Size, static_cast<int>(TabLettersLeast * pixels));
        CHECK(across(six) <= TabsWidth);

        for (const std::string& name : names)
        {
            CHECK(!name.empty());
            CHECK(name.size() < LongName.size());
            CHECK((Letters.starts_with(name) || name.ends_with("™")));
        }
    }
}

/// <summary>
/// A launcher's match: its results close by themselves after 1998's 90 seconds, ending the game as DONE does (its room
/// doesn't take on after the match: MCMission::EndsAtResults).
/// </summary>
TEST_CASE_ISOLATED("game: a launcher's match's results end the game after 90 seconds")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup saves;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    MCGameContext::Current().SetMultiPlayer(std::make_shared<MCMultiPlayer>());
    MultiPlayer()->InMission = true;
    IsMPlayerGame = true;
    LaunchedFromLobby = true;
    // Port-only (the workspace's SPEC-coop.md, "After the mission"): a match, not a co-op mission, ends at its results.
    CHECK(!MCRoomEnd::TakesOnAfterMatch());
    double now = 0.0;
    Menus().SetClock([&now] { return now; });
    EndMission(Won, false);
    REQUIRE(TheResults() != nullptr);

    // Up until the time is up.
    now = static_cast<double>(MCMissionEnd::MatchTimeout) / 1000.0 - 1.0;
    RunFrames(SettleFrames);
    CHECK(Mission()->ResultsUp());

    std::optional<int32_t> quit;
    now += 2.0;

    try
    {
        RunFrames(SettleFrames);
    }
    catch (const MCGameQuit& thrown)
    {
        quit = thrown.ExitCode;
    }

    CHECK(quit == std::optional<int32_t>(0));
    CHECK(Scenario() == nullptr);
    Menus().SetClock({});
    IsMPlayerGame = false;
    LaunchedFromLobby = false;
}

/// <summary>The results at each INTERFACE SIZE, over a battle played at it (CheckAtInterfaceSize).</summary>
TEST_CASE_ISOLATED("game: the results at INTERFACE SIZE 100% keep the battle's size, nothing spilling")
{
    CheckAtInterfaceSize(InterfaceSizes[0]);
}

TEST_CASE_ISOLATED("game: the results at INTERFACE SIZE 125% keep the battle's size, nothing spilling")
{
    CheckAtInterfaceSize(InterfaceSizes[1]);
}

TEST_CASE_ISOLATED("game: the results at INTERFACE SIZE 150% keep the battle's size, nothing spilling")
{
    CheckAtInterfaceSize(InterfaceSizes[2]);
}

TEST_CASE_ISOLATED("game: the results at INTERFACE SIZE 175% keep the battle's size, nothing spilling")
{
    CheckAtInterfaceSize(InterfaceSizes[3]);
}

TEST_CASE_ISOLATED("game: the results at INTERFACE SIZE 200% keep the battle's size, nothing spilling")
{
    CheckAtInterfaceSize(InterfaceSizes[4]);
}
