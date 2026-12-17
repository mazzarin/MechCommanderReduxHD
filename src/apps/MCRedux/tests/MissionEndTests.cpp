// Port-only: how a mission ends (mission/MCMissionEnd): its steps in one order, each once, on every way out of it that a
// game alone can take. Two running games' are MatchTests' (a match) and CoopTests' (a co-op mission).
#include "stdafx.h"
#include "MCTest.h"
#include "MCScratchFolder.h"
#include "MCTestGuest.h"
#include "MCTwoGames.h"
#include "TestGame.h"
#include "gui/MCGuiStartup.h"
#include "gui/MCScreenChange.h"
#include "gui/MCUpdateDisplay.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCPlanningActions.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCSaves.h"
#include "logistics/MCStore.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCMissionEnding.h"
#include "mission/MCScenario.h"
#include "lib/MCFile.h"
#include "platform/MCFileSystem.h"
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <set>
#include <string>

namespace
{
    /// <summary>A win and a loss, as a mission's script gives them.</summary>
    constexpr uint32_t Won = 5;
    constexpr uint32_t Lost = 2;
    constexpr float FrameSeconds = 1.0f / 15.0f;
    /// <summary>Twenty seconds: a mission's end and its results' fade in, or a way out of them.</summary>
    constexpr int32_t MostFrames = 300;
    constexpr std::string_view SaveExtension = ".sav";
    /// <summary>The test of a game stopped dead: the step its second game stops at, and the folder it says it in.</summary>
    constexpr std::string_view DeadAtOption = "mission-end-dead-at";
    constexpr std::string_view DeadFolderOption = "mission-end-folder";
    /// <summary>In that folder, by the step: the save folder the game stopped dead left, and what its results gave.</summary>
    constexpr std::string_view SavesFile = "saves";
    constexpr std::string_view EarnedFile = "earned";
    /// <summary>A single mission the game ships.</summary>
    constexpr std::string_view ShippedSolo = "ACEHUNT";

    /// <summary>Saves by name, each with when it was written: one written over is a new one too.</summary>
    using MCSavesSeen = std::map<std::string, std::filesystem::file_time_type>;

    /// <summary>The campaign's saves in the tests' save folder.</summary>
    MCSavesSeen SavesNow()
    {
        MCSavesSeen saves;
        std::error_code error;

        for (const auto& entry :
             std::filesystem::directory_iterator(MCTestGame::UserFolder() / "data" / "savegame", error))
        {
            if (entry.path().extension() == SaveExtension)
            {
                saves.emplace(MCFileSystem::ToUtf8(entry.path().stem()), entry.last_write_time());
            }
        }

        return saves;
    }

    /// <summary>The mission the save <paramref name="name"/> opens on, as LOAD GAME reads it (-1 for one it can't).</summary>
    int32_t MissionOf(const std::string& name)
    {
        const std::optional<MCSaves::MCSettings> settings =
            MCSaves::ReadSettings(GamePath(SavePath, name, SaveExtension));
        return settings.has_value() ? settings->MissionNumber : -1;
    }

    /// <summary>Whether a save was written since <paramref name="before"/>.</summary>
    bool IsNew(const MCSavesSeen::value_type& save, const MCSavesSeen& before)
    {
        const auto earlier = before.find(save.first);
        return earlier == before.end() || earlier->second != save.second;
    }

    /// <summary>The missions the saves written since <paramref name="before"/> open on, as LOAD GAME reads them (-1 for one it can't).</summary>
    std::multiset<int32_t> NewSavesMissions(const MCSavesSeen& before)
    {
        std::multiset<int32_t> missions;

        for (const MCSavesSeen::value_type& save : SavesNow())
        {
            if (IsNew(save, before))
            {
                missions.insert(MissionOf(save.first));
            }
        }

        return missions;
    }

    /// <summary>The mission under way ended with <paramref name="result"/>, its results up.</summary>
    void EndMission(uint32_t result)
    {
        ScenarioResult = result;
        Mission()->EndScenarioRequested = -1;

        for (int32_t frame = 0; frame < MostFrames && Mission()->State != MCMissionState::Results; ++frame)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        REQUIRE(Mission()->State == MCMissionState::Results);
        REQUIRE(Mission()->ResultsUp());
    }

    /// <summary>The results left by their main button, as a player does, to the screen after them.</summary>
    void Leave()
    {
        Mission()->LeaveResults();

        for (int32_t frame = 0; frame < MostFrames && (Mission()->ResultsUp() || MCScreenChange::Running()); ++frame)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        CHECK(!Mission()->ResultsUp());
    }

    /// <summary>The game quit (its window closed), as RunGame stops it (StopGame).</summary>
    void QuitGame()
    {
        StopGame();
    }

    /// <summary>The campaign's save <paramref name="name"/> loaded, as LOAD GAME does, its points and mission.</summary>
    std::pair<int32_t, int32_t> Loaded(const std::string& name)
    {
        const MCSavedGameLoad load = MCSaves::LoadSavedGameAhead(name, true);
        MCScreenChange::RunPieces(load.Job);
        REQUIRE_EQ(*load.Result, 0);
        REQUIRE(MCSaves::ShowSavedGame(*load.Result));
        REQUIRE(MCTestGame::FinishChanges());
        return {ResourcePoints, GlobalLog()->CurrentMission};
    }

    /// <summary>
    /// The second game of the test of a game stopped dead: the first mission won and its results left, the process gone at
    /// the start of step <paramref name="at"/> of its end, nothing of it run.
    /// </summary>
    void StopDeadAt(size_t at, const std::filesystem::path& folder)
    {
        MCTwoGames::Say(folder / SavesFile, MCFileSystem::ToUtf8(MCTestGame::UserFolder() / "data" / "savegame"));
        MCMissionEnding::SetWatch(
            [at, folder](MCEndStep step)
            {
                if (step == MCEndStep::Gather)
                {
                    MCTwoGames::Say(folder / EarnedFile, std::to_string(Scenario()->CalcResourcePointsEarned()));
                }

                if (static_cast<size_t>(step) == at)
                {
                    std::cout << std::format("  stopped dead at {}\n", MCMissionEnding::NameOf(step)) << std::flush;
                    std::_Exit(0);
                }
            });
        REQUIRE(MCTestGame::ReachFirstResults(Won));
        Leave();
        FAIL("the mission ended without its game stopping");
    }

    /// <summary>What the file <paramref name="path"/> says.</summary>
    std::string Said(const std::filesystem::path& path)
    {
        std::ifstream file(path);
        return {std::istreambuf_iterator<char>(file), {}};
    }

    /// <summary>The single mission <paramref name="name"/> loaded and begun with its force's first 'Mech.</summary>
    void StartSolo(std::string_view name)
    {
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::FinishChanges());
        const MCSavedGameLoad load = MCSaves::LoadSavedGameAhead(name, false);
        MCScreenChange::RunPieces(load.Job);
        REQUIRE_EQ(*load.Result, 0);
        REQUIRE(MCSaves::ShowSavedGame(*load.Result));
        REQUIRE(Solo != 0);
        {
            const std::shared_ptr<MCLogistics> logistics = GlobalLog();
            std::shared_ptr<MCLogMech> mech;

            // The shipped three start with no 'Mech: one of the store's, as a player buys.
            if (logistics->ForceMechList->GetMechInfo(0, mech) != 0)
            {
                MCTestGame::OwnUnits(1);
                REQUIRE_EQ(logistics->MechList->GetMechInfo(0, mech), 0);
                REQUIRE(MCMechBay::JoinForce(*mech));

                if (logistics->WarriorList->Warriors.empty())
                {
                    REQUIRE(!logistics->PurPilotList->Pilots.empty());
                    MCStore::HirePilot(*logistics->PurPilotList->Pilots.front(), 0);
                }

                REQUIRE(!logistics->WarriorList->Warriors.empty());
                REQUIRE(!logistics->ForceMechList->Mechs.empty());
                REQUIRE(MCPlanningActions::BoardPilot(*logistics->WarriorList->Warriors.front(),
                                                      *logistics->ForceMechList->Mechs.front())
                            .has_value());
                logistics->DeploySlots[0][0].Unit = 0;
            }
        }

        Mission()->RequestScenario(Mission()->Scenarios[static_cast<size_t>(Mission()->CurrentScenario)]);
        REQUIRE(MCTestGame::CampaignScenarioStarts());
    }
}

/// <summary>
/// A campaign mission won and the game quit on its results (the window closed, before NEXT MISSION): the win is kept, a
/// save at the next mission there to load. Red before: the game's stop took the results down without their way back, where
/// the win was saved, and the mission was to play again.
/// </summary>
TEST_CASE_ISOLATED("mission's end: a win the player quits on, its results up, is kept")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    const MCSavesSeen before = SavesNow();
    REQUIRE(MCTestGame::ReachFirstResults(Won));
    QuitGame();
    // The save as the mission began, and the win's.
    CHECK(NewSavesMissions(before) == std::multiset<int32_t>({0, 1}));
}

/// <summary>The same win left by NEXT MISSION: the same saves, the next briefing.</summary>
TEST_CASE_ISOLATED("mission's end: a win left by NEXT MISSION is saved once")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    const MCSavesSeen before = SavesNow();
    REQUIRE(MCTestGame::ReachFirstResults(Won));
    Leave();
    REQUIRE(GlobalLog() != nullptr);
    CHECK_EQ(GlobalLog()->CurrentMission, 1);
    CHECK(MCCampaignMenu::Shown());
    CHECK(NewSavesMissions(before) == std::multiset<int32_t>({0, 1}));
}

/// <summary>A loss quit on its results: nothing saved but the mission's start, to play again.</summary>
TEST_CASE_ISOLATED("mission's end: a loss the player quits on leaves the campaign at its mission")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    const MCSavesSeen before = SavesNow();
    REQUIRE(MCTestGame::ReachFirstResults(Lost));
    QuitGame();
    CHECK(NewSavesMissions(before) == std::multiset<int32_t>({0}));
}

/// <summary>A loss left by REPLAY MISSION: the same briefing, nothing more saved.</summary>
TEST_CASE_ISOLATED("mission's end: a loss left by REPLAY MISSION goes to its briefing, nothing saved")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    const MCSavesSeen before = SavesNow();
    REQUIRE(MCTestGame::ReachFirstResults(Lost));
    Leave();
    REQUIRE(GlobalLog() != nullptr);
    CHECK_EQ(GlobalLog()->CurrentMission, 0);
    CHECK(MCCampaignMenu::Shown());
    CHECK(NewSavesMissions(before) == std::multiset<int32_t>({0}));
}

/// <summary>
/// The campaign's last mission won: no mission after it to save at, the end movies, then the main menu, the last
/// mission's start the newest save.
/// </summary>
TEST_CASE_ISOLATED("mission's end: the campaign's last mission won goes to the end movies, then the main menu")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    const MCSavesSeen before = SavesNow();
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    // The first mission made the last.
    Mission()->LastScenario = static_cast<uint32_t>(Mission()->CurrentScenario);
    EndMission(Won);
    Leave();

    for (int32_t frame = 0; frame < MostFrames && MCMenuScreens::Top() != MCMenuScreens::Main(); ++frame)
    {
        MCTestGame::RunFrame(FrameSeconds);
    }

    CHECK(NewSavesMissions(before) == std::multiset<int32_t>({0}));
}

/// <summary>A single mission won: marked WON, and back to SOLO MISSIONS; no campaign's save.</summary>
TEST_CASE_ISOLATED("mission's end: a single mission won goes back to SOLO MISSIONS, nothing saved")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    const MCSavesSeen before = SavesNow();
    StartSolo(ShippedSolo);
    EndMission(Won);
    Leave();
    // (SOLO MISSIONS is a screen over the main menu's.)
    CHECK(MCMenuScreens::Top() == MCMenuScreens::Main());
    CHECK(MCTestGuest::OnSolo());
    CHECK(NewSavesMissions(before).empty());
}

/// <summary>A single mission lost: its campaign's first briefing again; no campaign's save.</summary>
TEST_CASE_ISOLATED("mission's end: a single mission lost goes to its briefing again, nothing saved")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    const MCSavesSeen before = SavesNow();
    StartSolo(ShippedSolo);
    EndMission(Lost);
    Leave();
    CHECK(MCCampaignMenu::Shown());
    CHECK(NewSavesMissions(before).empty());
}

/// <summary>
/// A result changed once the battle is settled (another game's word, late) changes nothing: a loss stays one, nothing
/// saved, and goes to its briefing.
/// </summary>
TEST_CASE_ISOLATED("mission's end: a result that changes on the results changes neither the save nor the way on")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    const MCSavesSeen before = SavesNow();
    REQUIRE(MCTestGame::ReachFirstResults(Lost));
    ScenarioResult = Won;
    Leave();
    REQUIRE(GlobalLog() != nullptr);
    CHECK_EQ(GlobalLog()->CurrentMission, 0);
    CHECK_EQ(NewSavesMissions(before), std::multiset<int32_t>({0}));
}

/// <summary>
/// The campaign as the results' save holds it is the one NEXT MISSION's briefing opens on: the same points, 'Mechs,
/// vehicles, MechWarriors, spare parts and store, whichever way the player goes on.
/// </summary>
TEST_CASE_ISOLATED("mission's end: the save made at the results is the campaign NEXT MISSION opens")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    const MCSavesSeen before = SavesNow();
    REQUIRE(MCTestGame::ReachFirstResults(Won));
    Leave();
    REQUIRE(GlobalLog() != nullptr);
    REQUIRE_EQ(GlobalLog()->CurrentMission, 1);
    const std::string opened = MCTestGame::BooksOf(*GlobalLog());
    CHECK(!opened.empty());
    size_t after = 0;

    for (const MCSavesSeen::value_type& save : SavesNow())
    {
        if (IsNew(save, before) && MissionOf(save.first) == 1)
        {
            CHECK_EQ(Loaded(save.first).second, 1);
            CHECK_EQ(MCTestGame::BooksOf(*GlobalLog()), opened);
            after++;
        }
    }

    CHECK_EQ(after, 1u);
}

/// <summary>
/// The game stopped dead (its process gone) at the start of each step of a won mission's end, then started again: this
/// test's game, which loads what each left. The campaign is wholly before the mission, until its save's step has run, or
/// wholly after it, what the mission gave paid once.
/// </summary>
TEST_CASE_ISOLATED(
    "mission's end: a game stopped dead at any step of a won mission's end has its campaign before it or after")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;

    if (const auto at = MCTest::Option(DeadAtOption); at.has_value())
    {
        StopDeadAt(static_cast<size_t>(at->front() - '0'), MCFileSystem::FromUtf8(*MCTest::Option(DeadFolderOption)));
        return;
    }

    const std::filesystem::path mine = MCTestGame::UserFolder() / "data" / "savegame";
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::FinishChanges());

    for (size_t step = 0; step < MCMissionEnding::Steps; step++)
    {
        const std::string name(MCMissionEnding::NameOf(static_cast<MCEndStep>(step)));
        MCTest::Scope scope("stopped dead at " + name);
        MCScratchFolder folder("mc_tests_mission_end", name);
        const MCTest::PeerResult dead =
            MCTest::StartPeer(MCTest::CurrentTestName(),
                              {{std::string(DeadAtOption), std::to_string(step)},
                               {std::string(DeadFolderOption), MCFileSystem::ToUtf8(folder.Path())}})
                .get();
        REQUIRE(dead.second.contains("stopped dead at " + name));

        // Its saves, loaded here as the game started again would.
        const MCSavesSeen before = SavesNow();
        const std::filesystem::path left = MCFileSystem::FromUtf8(Said(folder.Path() / SavesFile));
        std::map<int32_t, int32_t> points;

        for (const auto& entry : std::filesystem::directory_iterator(left))
        {
            if (entry.path().extension() == SaveExtension)
            {
                // Under a name of its own: a save of the same name may be here from an earlier test.
                const std::string copied = "StoppedDead" + MCFileSystem::ToUtf8(entry.path().stem());
                const std::filesystem::path copy = mine / MCFileSystem::FromUtf8(copied + std::string(SaveExtension));
                std::filesystem::copy_file(entry.path(), copy, std::filesystem::copy_options::overwrite_existing);
                const auto [has, mission] = Loaded(copied);
                CHECK(points.emplace(mission, has).second);
                std::filesystem::remove(copy);
            }
        }

        CHECK(SavesNow() == before);
        const bool saved = static_cast<MCEndStep>(step) > MCEndStep::Save;
        REQUIRE_EQ(points.size(), saved ? 2u : 1u);
        REQUIRE(points.contains(0));

        if (saved)
        {
            REQUIRE(points.contains(1));
            CHECK_EQ(points[1], points[0] + std::stoi(Said(folder.Path() / EarnedFile)));
        }
    }
}
