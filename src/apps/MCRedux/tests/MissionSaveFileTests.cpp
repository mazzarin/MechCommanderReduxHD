// Port-only (the workspace's SPEC-mission-save.md, "Tests"): a mission of a campaign saved whole, and loaded in a run of
// the game that never launched it: the battle goes on the same, and so does the campaign after it.
#include "stdafx.h"
#include "BattleState.h"
#include "BusyBattle.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCTwoGames.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCScreenChange.h"
#include "iface/MCBattleNotice.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCPauseScreen.h"
#include "main/MCGamePaths.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "platform/MCFileSystem.h"
#include "save/MCMissionSave.h"
#include "save/MCQuickSave.h"

#include <filesystem>
#include <fstream>

namespace
{
    constexpr uint32_t Won = 5;
    constexpr uint32_t Lost = 2;
    /// <summary>The battle saved after this many turns, and played this many more.</summary>
    constexpr int32_t SavedAfter = 200;
    constexpr int32_t PlayedOn = 200;
    /// <summary>Twenty seconds: a mission's end and its results' fade in, or a way out of them.</summary>
    constexpr int32_t MostFrames = 300;
    /// <summary>The second game's: the folder the first left its save in, and the result it ends the battle with.</summary>
    constexpr std::string_view FolderOption = "mission-save-folder";
    constexpr std::string_view ResultOption = "mission-save-result";
    constexpr std::string_view SaveFile = "mission.sav";
    constexpr std::string_view TurnsFile = "turns.txt";
    constexpr std::string_view CampaignFile = "campaign.txt";

    std::vector<uint8_t> BytesOf(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), {}};
    }

    std::string TextOf(const std::filesystem::path& path)
    {
        const std::vector<uint8_t> bytes = BytesOf(path);
        return {bytes.begin(), bytes.end()};
    }

    void Put(const std::filesystem::path& path, std::span<const uint8_t> bytes)
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file.good());
    }

    void Put(const std::filesystem::path& path, const std::string& text)
    {
        Put(path, std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
    }

    /// <summary>The battle's turns played, each turn's state a line.</summary>
    std::string Play(int32_t from, int32_t turns)
    {
        std::string states;

        for (int32_t turn = from; turn < from + turns; turn++)
        {
            MCBusyBattle::SendInto(turn);
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
            states += std::to_string(turn);

            for (const uint32_t part : MCTestGame::PartHashes())
            {
                states += std::format(" {:08x}", part);
            }

            states += '\n';
        }

        return states;
    }

    /// <summary>The mission ended with <paramref name="result"/> and its results left, as a player does.</summary>
    void EndAndLeave(uint32_t result)
    {
        ScenarioResult = result;
        Mission()->EndScenarioRequested = -1;

        for (int32_t frame = 0; frame < MostFrames && Mission()->State != MCMissionState::Results; ++frame)
        {
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        }

        REQUIRE(Mission()->ResultsUp());
        Mission()->LeaveResults();

        for (int32_t frame = 0; frame < MostFrames && (Mission()->ResultsUp() || MCScreenChange::Running()); ++frame)
        {
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        }

        REQUIRE(!Mission()->ResultsUp());
        REQUIRE(GlobalLog() != nullptr);
    }

    /// <summary>The campaign as a save made now holds it, but the clocks of the time the player took.</summary>
    std::string CampaignNow()
    {
        constexpr std::array<std::string_view, 2> Clocks = {"LastScenarioTime", "LastLogisticsTime"};
        const std::expected<MCMissionLogisticsBridge::MCSaveParts, int32_t> parts =
            MCMissionLogisticsBridge::PackSaveGame("compared");
        REQUIRE(parts.has_value());
        std::string whole;

        for (const std::vector<uint8_t>& packet : parts->Packets)
        {
            std::istringstream lines(std::string(packet.begin(), packet.end()));

            for (std::string line; std::getline(lines, line);)
            {
                if (std::ranges::none_of(Clocks, [&line](std::string_view clock) { return line.contains(clock); }))
                {
                    whole += line + '\n';
                }
            }
        }

        return whole;
    }

    /// <summary>The first lines two texts part on.</summary>
    void ShowFirstDifference(std::string_view what, const std::string& wanted, const std::string& got)
    {
        std::istringstream first(wanted);
        std::istringstream second(got);
        std::string a;
        std::string b;

        for (int32_t line = 1;; line++)
        {
            const bool hasA = static_cast<bool>(std::getline(first, a));
            const bool hasB = static_cast<bool>(std::getline(second, b));

            if (!hasA && !hasB)
            {
                return;
            }

            if (hasA != hasB || a != b)
            {
                std::cout << std::format("  {}: line {}: {} | {}\n", what, line, hasA ? a : "(end)",
                                         hasB ? b : "(end)");
                return;
            }
        }
    }

    /// <summary>The second game: the first's save loaded, the same turns played, the mission ended the same.</summary>
    void PlayOnFrom(const std::filesystem::path& folder, uint32_t result)
    {
        const std::expected<MCMissionSaveFile, std::string> file =
            MCMissionSaveFile::Read(SaveFile, BytesOf(folder / SaveFile));
        REQUIRE(file.has_value());
        CHECK(file->Damaged.empty());
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::FinishChanges());
        const std::expected<void, MCMissionSave::MCRefused> loaded = MCMissionSave::Load(*file);

        if (!loaded.has_value())
        {
            std::cout << std::format("  refused: {}\n", loaded.error().Why);
        }

        REQUIRE(loaded.has_value());
        const std::string turns = Play(SavedAfter, PlayedOn);
        const std::string wantedTurns = TextOf(folder / TurnsFile);
        ShowFirstDifference("the battle", wantedTurns, turns);
        CHECK(turns == wantedTurns);
        EndAndLeave(result);
        const std::string campaign = CampaignNow();
        const std::string wantedCampaign = TextOf(folder / CampaignFile);
        ShowFirstDifference("the campaign", wantedCampaign, campaign);
        CHECK(campaign == wantedCampaign);
        std::cout << std::format("  loaded and played on: {} turns, a campaign of {} bytes\n",
                                 std::ranges::count(turns, '\n'), campaign.size())
                  << std::flush;
    }

    /// <summary>A campaign's first mission saved, played on and ended; then its save by a game started afresh.</summary>
    void InANewRun(uint32_t result)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        const MCTestGame::SaveGameCleanup cleanup;

        if (const std::optional<std::string_view> folder = MCTest::Option(FolderOption); folder.has_value())
        {
            PlayOnFrom(MCFileSystem::FromUtf8(*folder), result);
            return;
        }

        const MCScratchFolder folder("mc_tests_mission_save", std::to_string(result));
        REQUIRE(MCTestGame::StartLogistics());
        REQUIRE(MCTestGame::StartCampaignMission());
        static_cast<void>(Play(0, SavedAfter));
        REQUIRE(MCMissionSave::CanSave());
        const std::expected<std::vector<uint8_t>, std::string> saved = MCMissionSave::Take().Pack();
        REQUIRE(saved.has_value());
        Put(folder.Path() / SaveFile, *saved);
        Put(folder.Path() / TurnsFile, Play(SavedAfter, PlayedOn));
        EndAndLeave(result);
        Put(folder.Path() / CampaignFile, CampaignNow());
        const MCTest::PeerResult second =
            MCTest::StartPeer(MCTest::CurrentTestName(),
                              {{std::string(FolderOption), MCFileSystem::ToUtf8(folder.Path())},
                               {std::string(ResultOption), std::to_string(result)}})
                .get();
        std::cout << std::format("  {} bytes saved\n", saved->size()) << second.second;
        CHECK(second.first);
        CHECK(second.second.contains("loaded and played on"));
    }
}

TEST_CASE_ISOLATED(
    "mission save: a campaign's mission loaded in a new run goes on the same, and once won so does its campaign")
{
    InANewRun(Won);
}

TEST_CASE_ISOLATED(
    "mission save: a campaign's mission loaded in a new run and lost is played again from its campaign as it was")
{
    InANewRun(Lost);
}

namespace
{
    /// <summary>The longest a write, a load or a notice takes, in frames.</summary>
    constexpr int32_t MostWait = 600;

    /// <summary>Frames until <paramref name="done"/>; whether it came.</summary>
    bool WaitFor(const std::function<bool()>& done)
    {
        for (int32_t frame = 0; frame < MostWait && !done(); ++frame)
        {
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        }

        return done();
    }

    /// <summary>A key pressed and let go as a player does, between two frames.</summary>
    void Press(SDL_Scancode key)
    {
        MCScreenInput::SendKeyEvent(key, true);
        MCScreenInput::SendKeyEvent(key, false);
    }

    std::string NoticeWords()
    {
        const std::shared_ptr<MCBattleNotice> notice = MCBattleNotice::Made();
        return notice != nullptr && notice->PlateShown() ? notice->Words() : std::string();
    }

    /// <summary>The save's battle come in: the change over, the pause menu over it.</summary>
    void ComesInPaused()
    {
        REQUIRE(MCScreenChange::Running());
        REQUIRE(WaitFor([] { return !MCScreenChange::Running(); }));
        REQUIRE(Mission()->State == MCMissionState::Scenario);
        CHECK(MCPauseScreen::Shows());
        CHECK(GamePaused);
    }

    /// <summary>RESUME, from the keys.</summary>
    void Resume()
    {
        Press(SDL_SCANCODE_ESCAPE);
        CHECK(!MCPauseScreen::Shows());
        CHECK(!GamePaused);
    }

    const std::filesystem::path& QuickSaveFile()
    {
        static const std::filesystem::path path = MCTestGame::UserFolder() / "data" / "savegame" / "Quick save.sav";
        return path;
    }
}

/// <summary>
/// QUICK SAVE and QUICK LOAD by their keys in a campaign's battle: the slot written with "Saved." on the battlefield,
/// the battle playing on; QUICK LOAD back to the turn it was saved on, paused, and from RESUME the same battle; the
/// same from the pause menu, again and again.
/// </summary>
TEST_CASE_ISOLATED("game: F6 saves the battle and F8 goes back to it, paused, in the battle and its pause menu")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));

    // Nothing saved yet: said, and the battle goes on.
    Press(SDL_SCANCODE_F8);
    CHECK(!MCScreenChange::Running());
    CHECK_EQ(NoticeWords(), std::string(MCQuickSave::NothingText));
    CHECK(!GamePaused);

    // The battlefield as the player sees it, the ground explored and the minimap included.
    const std::vector<uint8_t> shown = MCScreenInput::ShownScreen();
    const float savedAt = ScenarioTime;
    const uint32_t savedTurn = Turn;
    Press(SDL_SCANCODE_F6);
    const std::string turns = Play(SavedAfter, PlayedOn);
    REQUIRE(std::filesystem::exists(QuickSaveFile()));
    // (For two seconds of the player's, not of the battle's.)
    CHECK_EQ(NoticeWords(), std::string(MCQuickSave::SavedText));
    MCScreenInput::SaveWindowShot("quick_saved");

    for (const bool fromPause : {false, true, true})
    {
        if (fromPause)
        {
            Press(SDL_SCANCODE_ESCAPE);
            REQUIRE(MCPauseScreen::Shows());
        }

        Press(SDL_SCANCODE_F8);
        ComesInPaused();
        CHECK_EQ(Turn, savedTurn);
        CHECK_EQ(ScenarioTime, savedAt);
        CHECK(MCScreenInput::ShownScreen() == shown);
        MCScreenInput::SaveWindowShot(std::format("quick_load_{}", fromPause ? "from_pause" : "from_battle"));
        Resume();
        const std::string again = Play(SavedAfter, PlayedOn);
        ShowFirstDifference("the battle", turns, again);
        CHECK(again == turns);
    }

    // Saved from the pause menu: "Saved." over the battle it keeps paused.
    Press(SDL_SCANCODE_ESCAPE);
    const std::filesystem::file_time_type before = std::filesystem::last_write_time(QuickSaveFile());
    Press(SDL_SCANCODE_F6);
    REQUIRE(WaitFor([] { return !NoticeWords().empty(); }));
    CHECK_EQ(NoticeWords(), std::string(MCQuickSave::SavedText));
    CHECK(std::filesystem::last_write_time(QuickSaveFile()) > before);
    CHECK(GamePaused);
    MCScreenInput::SaveWindowShot("quick_save_paused");
}
