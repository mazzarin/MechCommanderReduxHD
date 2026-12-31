// Port-only (the workspace's SPEC-mission-save.md, "Tests"): a mission of a campaign saved whole, and loaded in a run of
// the game that never launched it: the battle goes on the same, and so does the campaign after it.
#include "stdafx.h"
#include "BattleState.h"
#include "BusyBattle.h"
#include "MCContentFixture.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCTestGuest.h"
#include "MCTwoGames.h"
#include "RemadeScreens.h"
#include "SavedPlay.h"
#include "ScreenInput.h"
#include "TestGame.h"
#include "fakes/MCFakeReports.h"
#include "camera/MCMainWindow.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiTimerManager.h"
#include "gui/MCScreenChange.h"
#include "iface/MCBattleNotice.h"
#include "iface/MCBattleModel.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCMissionLogisticsBridge.h"
#include "logistics/MCMissionNames.h"
#include "logistics/MCPauseScreen.h"
#include "iface/MCTacticalInterface.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSavesMenu.h"
#include "logistics/MCSoloMenu.h"
#include "logistics/MCSoloMissions.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCGamePaths.h"
#include "main/MCGameStrings.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "main/MCPrefs.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCCommander.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectList.h"
#include "object/MCTeam.h"
#include "object/MCWeaponShotInfo.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "platform/MCRenderer.h"
#include "platform/MCUploadSlots.h"
#include "save/MCMissionLaunch.h"
#include "save/MCMissionSave.h"
#include "save/MCMissionSaveFile.h"
#include "save/MCPlayedSettings.h"
#include "save/MCQuickSave.h"
#include "save/MCSaveText.h"
#include "terrain/MCMinimap.h"
#include "terrain/MCTacticalMap.h"
#include "ui/MCRmlDialog.h"

#include <RmlUi/Core/Element.h>
#include <filesystem>
#include <fstream>
#include <random>

namespace
{
    using namespace MCSavedPlay;

    constexpr uint32_t Won = 5;
    constexpr uint32_t Lost = 2;
    /// <summary>The battle saved after this many turns, and played this many more.</summary>
    constexpr int32_t SavedAfter = 200;
    constexpr int32_t PlayedOn = 200;
    /// <summary>Frames a support strike takes to land.</summary>
    constexpr int32_t StrikeFrames = 45;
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

    /// <summary>The battle's turns played, each turn's state a line, <paramref name="each"/> looking after each.</summary>
    std::string Play(int32_t from, int32_t turns, const std::function<void()>& each = [] {})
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
            each();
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
        const std::string campaign = CampaignText();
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
        Put(folder.Path() / CampaignFile, CampaignText());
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

/// <summary>
/// A save's file damaged in any one byte: each part, the header with them, read back as it was written or named as
/// damaged, never read wrong; and cut short anywhere, the same.
/// </summary>
/// <summary>
/// What a refused battle's reports say of it is only ever the save format's own names: a section the game writes, a
/// field's names and numbers, a version and a commit; anything else a file holds is "other" or "?", never sent.
/// </summary>
TEST_CASE("mission save: a refused battle's report names its part only in the save format's own names")
{
    // Sections: the game's, an object's key, numbered ones; a script library's without its file.
    for (const std::string_view section : {"battle", "mission's own", "movement map", "pilot 3", "script pilot 12",
                                           "group 2.1", "part:2a4", "part:2a4:2", "made:12"})
    {
        CHECK_EQ(MCSaveReportSection(section), std::string(section));
    }

    CHECK_EQ(MCSaveReportSection("script library lib_tests.abl"), std::string("script library"));

    for (const std::string_view section :
         {"", "john smith", "Battle", "battle ", "pilot", "pilot x", "pilot 3 4", "pilot 123456789", "group 2.1.3",
          "part:2A4", "part:", "made:x", "script library", "C:/Users/someone/saves", "mission\n"})
    {
        CHECK_EQ(MCSaveReportSection(section), std::string("other"));
    }

    // Fields: names and numbers between dots, a script's type line; another part is "?", and a long one cut at a dot.
    for (const std::string_view field :
         {"Turn", "Force.0.Lance", "MoveOrders.GlobalPath.0.GoalDoor", "Static.hpg2state:type", "_Craters", "part:2a4"})
    {
        CHECK_EQ(MCSaveReportField(field), std::string(field));
    }

    CHECK_EQ(MCSaveReportField("Drop.john smith.Pilot"), std::string("Drop.?.Pilot"));
    CHECK_EQ(MCSaveReportField("C:/Users/someone"), std::string("?"));
    CHECK_EQ(MCSaveReportField("0x41"), std::string("?"));
    CHECK_EQ(MCSaveReportField(""), std::string("?"));
    CHECK_EQ(MCSaveReportField("Appearance..End"), std::string("Appearance.?.End"));
    std::string deep = "A";

    for (int32_t i = 0; i < 40; i++)
    {
        deep += ".Part";
    }

    const std::string reported = MCSaveReportField(deep);
    CHECK(reported.size() <= 80);
    CHECK(reported.ends_with(".Part"));
    CHECK(MCSaveReportField(std::string(200, 'a')).size() == 1);

    // The build that made it, as its header says: a release and its build, as a build shows its version.
    for (const std::string_view version : {"0.9.2 (2950)", "0.9.2", "10.0.12 (1234567)"})
    {
        CHECK_EQ(MCSaveReportVersion(version), std::string(version));
    }

    CHECK_EQ(MCSaveReportVersion(""), std::string());

    for (const std::string_view version : {"JohnSmith", "0.9.2 john", "0.9.2 (2950) john", "0.9.2 ()", "0.9.2 (29a)",
                                           "0.9", "0.9.2.1", "0..2", "12345.0.0", "0.9.2 (12345678)", "0.9.3-trial.1"})
    {
        CHECK_EQ(MCSaveReportVersion(version), std::string("other"));
    }

    CHECK_EQ(MCSaveReportCommit("46967488a"), std::string("46967488a"));
    CHECK_EQ(MCSaveReportCommit("4696748"), std::string("4696748"));
    CHECK_EQ(MCSaveReportCommit("face"), std::string("other"));
    CHECK_EQ(MCSaveReportCommit("unknown"), std::string("other"));
    CHECK_EQ(MCSaveReportCommit(""), std::string());
    CHECK_EQ(MCSaveReportCommit("4696748G"), std::string("other"));
    CHECK_EQ(MCSaveReportCommit(std::string(41, 'a')), std::string("other"));

    // Each kind by the name the reports know it by.
    for (const auto& [fault, name] :
         std::to_array<std::pair<MCSaveFault, std::string_view>>({{MCSaveFault::OtherUnits, "otherUnits"},
                                                                  {MCSaveFault::ObjectLine, "objectLine"},
                                                                  {MCSaveFault::NoObject, "noObject"},
                                                                  {MCSaveFault::Unread, "unread"},
                                                                  {MCSaveFault::DoesntFit, "doesntFit"},
                                                                  {MCSaveFault::DoesntAgree, "doesntAgree"},
                                                                  {MCSaveFault::TooMany, "tooMany"},
                                                                  {MCSaveFault::OtherType, "otherType"},
                                                                  {MCSaveFault::OtherSize, "otherSize"},
                                                                  {MCSaveFault::Timer, "timer"}}))
    {
        CHECK_EQ(MCSaveFaultName(fault), name);
    }
}

TEST_CASE("mission save: a file damaged in any byte, or cut short, never reads a part wrong")
{
    MCMissionSaveFile file;
    file.Header = "FITini\r\n\r\n[MissionSave]\r\nl Format = 1\r\n\r\nFITend\r\n";
    file.Add("launch", std::string_view("[launch]\nScenario=mis0101\nPoints=5000\n"));
    file.Add("battle", std::string_view("[scenario]\nTurn=200\nTime=13.3333\n"));
    const std::expected<std::vector<uint8_t>, std::string> packed = file.Pack();
    REQUIRE(packed.has_value());
    constexpr std::array<uint8_t, 3> Flips = {0x01, 0x80, 0xff};
    int32_t refused = 0;
    int32_t named = 0;

    const auto isRight = [&](std::vector<uint8_t> bytes)
    {
        const std::expected<MCMissionSaveFile, std::string> read = MCMissionSaveFile::Read("damaged", std::move(bytes));

        if (!read.has_value())
        {
            refused++;
            return true;
        }

        named += read->Damaged.empty() ? 0 : 1;
        // A part missing with none named would be one the file never had.
        return (read->Header == file.Header || !read->HeaderWhole()) &&
               std::ranges::all_of(read->Parts,
                                   [&file](const auto& part) { return std::ranges::contains(file.Parts, part); }) &&
               (read->Parts.size() == file.Parts.size() || !read->Damaged.empty());
    };

    for (size_t at = 0; at < packed->size(); at++)
    {
        for (const uint8_t flip : Flips)
        {
            std::vector<uint8_t> bytes = *packed;
            bytes[at] ^= flip;
            MCTest::Scope scope(std::format("byte {} of {} changed by {:02x}", at, packed->size(), flip));
            CHECK(isRight(std::move(bytes)));
        }

        MCTest::Scope scope(std::format("cut at byte {} of {}", at, packed->size()));
        CHECK(isRight({packed->begin(), packed->begin() + static_cast<std::ptrdiff_t>(at)}));
    }

    std::cout << std::format("  {} bytes: {} files refused whole, {} with a part named damaged\n", packed->size(),
                             refused, named);
    CHECK(refused > 0);
    CHECK(named > 0);
}

/// <summary>A save over another on a disk that fills part of the way: not written, and the one there whole.</summary>
TEST_CASE("mission save: a full disk leaves the save that was there whole")
{
    const MCScratchFolder folder("mc_tests_mission_save", "full-disk");
    const std::filesystem::path path = folder.Path() / SaveFile;
    MCMissionSaveFile old;
    old.Header = "FITini\r\n\r\n[MissionSave]\r\nl Format = 1\r\n\r\nFITend\r\n";
    old.Add("battle", std::string_view("[scenario]\nTurn=200\n"));
    MCContentFixture::MCTestDisk disk;
    REQUIRE(old.Write(disk, path));
    const std::vector<uint8_t> before = BytesOf(path);
    MCMissionSaveFile later = old;
    later.Add("launch", std::string_view("[launch]\nScenario=mis0101\n"));
    const std::expected<std::vector<uint8_t>, std::string> packed = later.Pack();
    REQUIRE(packed.has_value());

    for (const size_t room : {size_t{0}, size_t{1}, packed->size() / 2, packed->size() - 1})
    {
        MCTest::Scope scope(std::format("room for {} of {} bytes", room, packed->size()));
        disk.Room = room;
        CHECK(!later.Write(disk, path));
        CHECK(BytesOf(path) == before);
        // Nor is the part written left beside it.
        CHECK_EQ(std::ranges::distance(std::filesystem::directory_iterator(folder.Path())), 1);
    }

    disk.Room = packed->size();
    CHECK(later.Write(disk, path));
    CHECK(BytesOf(path) == *packed);

    // One longer than the game would read back: the one there stays.
    MCMissionSaveFile huge = old;
    std::vector<uint8_t> noise(MCMissionSaveFile::MostBytes);
    std::minstd_rand rolls;
    std::ranges::generate(noise, [&rolls] { return static_cast<uint8_t>(rolls() >> 8); });
    huge.Add("battle", noise);
    disk.Room.reset();
    CHECK(!huge.Write(disk, path));
    CHECK(BytesOf(path) == *packed);
}

/// <summary>The names the game gives its own saves, which a player's can't have; and a battle's own name, whole letters.</summary>
TEST_CASE("mission save: a battle's name never cuts a letter, and is never one the game writes over")
{
    for (const std::string_view name :
         {"Quick save", "quick save", "Quick save 2", "Quick save (Expansion)", "Quick save (Ace Hunt) 3"})
    {
        MCTest::Scope scope(name);
        CHECK(MCSaves::IsGamesName(name));
    }

    for (const std::string_view name : {"Quick saves", "Quick save before the base", "M1 Quick save 12.40", "Quick"})
    {
        MCTest::Scope scope(name);
        CHECK(!MCSaves::IsGamesName(name));
    }

    MCMissionLaunch launch;
    launch.Number = 3;

    // One byte of "a", then letters of two, so that some of them end past the room there is.
    for (const std::string_view start : {"", "a"})
    {
        launch.Title = start;

        for (size_t letter = 0; letter < MCSaves::MostNameLength; letter++)
        {
            launch.Title += "\xc3\xa9";
        }

        const std::string name = MCSaves::BattleName(launch, 760.0f);
        CHECK(name.size() <= MCSaves::MostNameLength);
        CHECK(name.ends_with("\xc3\xa9 12.40"));
    }
}

/// <summary>A launch read from a save names a campaign the game has, as what it's listed under is looked up by it.</summary>
TEST_CASE("mission save: a launch on a planet with no campaign is refused")
{
    for (const int32_t planet : {-1, 0, 1, 2, 256})
    {
        const MCTest::Scope scope(std::format("planet {}", planet));
        MCMissionLaunch launch;
        launch.Scenario = "mis0101";
        launch.Planet = planet;
        MCMissionSaveFile file;
        launch.AddTo(file);
        CHECK_EQ(MCMissionLaunch::From(file).has_value(), planet == 0 || planet == 1);
    }
}

/// <summary>
/// A battle 0.9.3 saved has its mission's title in the briefing's own Windows-1252 ("Defend Çther Valley"): LOAD GAME's
/// row (the header's) and the name SAVE GAME offers (the launch's) read it as UTF-8, as a battle saved now has it.
/// </summary>
TEST_CASE("mission save: a title saved in Windows-1252 is read as UTF-8, the header's and the launch's")
{
    const std::string mended = "Defend \xC3\x87ther Valley";

    for (const std::string& title : {std::string("Defend \xC7ther Valley"), mended})
    {
        MCMissionLaunch launch;
        launch.Scenario = "mis0101";
        launch.Title = title;
        launch.SoloFile = "valley";
        MCMissionSaveFile file;
        file.Header = std::format("FITini\r\n\r\n[MissionSave]\r\nl Format = 1\r\nst Scenario = \"mis0101\"\r\n"
                                  "st Title = \"{}\"\r\n\r\nFITend\r\n",
                                  title);
        launch.AddTo(file);
        const std::optional<MCMissionSave::MCHeader> header = MCMissionSave::ReadHeader(file);
        REQUIRE(header.has_value());
        CHECK_EQ(header->Title, mended);
        const std::expected<MCMissionLaunch, std::string> read = MCMissionLaunch::From(file);
        REQUIRE(read.has_value());
        CHECK_EQ(read->Title, mended);
        CHECK_EQ(MCSaves::BattleName(*read, 65.0f), mended + " 1.05");
    }
}

namespace
{
    std::string NoticeWords()
    {
        const std::shared_ptr<MCBattleNotice> notice = MCBattleNotice::Made();
        return notice != nullptr && notice->PlateShown() ? notice->Words() : std::string();
    }

    /// <summary>Whether the notice's words lie within its plate, as the next frame lays them out.</summary>
    bool NoticeHoldsItsWords()
    {
        MCTestGame::RunFrame(MCRemadeTest::FrameSeconds);
        const std::shared_ptr<MCBattleNotice> notice = MCBattleNotice::Made();
        const MCOptionalRef<Rml::Element> plate =
            notice != nullptr ? notice->ElementById("plate") : MCOptionalRef<Rml::Element>(std::nullopt);
        return plate.has_value() && plate->get().GetClientWidth() > 0.0f &&
               plate->get().GetScrollWidth() <= plate->get().GetClientWidth() &&
               plate->get().GetScrollHeight() <= plate->get().GetClientHeight();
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

    /// <summary>A quick load's battle come in: it stands still till the change is over, then plays on.</summary>
    void ComesInPlayingOn()
    {
        REQUIRE(MCScreenChange::Running());
        REQUIRE(WaitFor([] { return !MCScreenChange::Running(); }));
        REQUIRE(Mission()->State == MCMissionState::Scenario);
        CHECK(!MCPauseScreen::Shows());
        CHECK(!GamePaused);
    }

    /// <summary>The battlefield as shown now against <paramref name="then"/>: how many pixels differ, and where.</summary>
    std::string ScreenDifference(const std::vector<uint8_t>& then)
    {
        const std::vector<uint8_t> now = MCScreenInput::ShownScreen();

        if (now.size() != then.size())
        {
            return std::format("{} pixels, not {}", now.size(), then.size());
        }

        const auto across = static_cast<size_t>(ScreenWindow()->Width());
        size_t differ = 0;
        size_t left = across;
        size_t right = 0;
        size_t top = 0;
        size_t bottom = 0;

        for (size_t at = 0; at < now.size(); at++)
        {
            if (now[at] == then[at])
            {
                continue;
            }

            top = differ == 0 ? at / across : top;
            bottom = at / across;
            left = std::min(left, at % across);
            right = std::max(right, at % across);
            differ++;
        }

        return differ == 0 ? std::string()
                           : std::format("{} pixels differ, in {},{} to {},{}", differ, left, top, right, bottom);
    }

    /// <summary>The original campaign's quick slot, in the saves' folder the game uses now.</summary>
    std::filesystem::path QuickSaveFile()
    {
        return MCFileSystem::ResolveWrite(SavePath + "Quick save.sav");
    }
}

/// <summary>
/// A single-player mission's script's lines (its print, as an event's "say" writes it): over the battlefield, one after
/// the other, where a match has them in its chat; a word of the game's own goes before them.
/// </summary>
TEST_CASE_ISOLATED("game: a solo mission's script tells its lines over the battlefield, each in its turn")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    CHECK_EQ(NoticeWords(), "");

    // In the game's letters; "<" and "&" are the line's own.
    TacticalInterface()->ShowScriptLine("The caf\xe9 <is> under attack & needs help.");
    TacticalInterface()->ShowScriptLine("Two.");
    CHECK_EQ(NoticeWords(), "The caf\xc3\xa9 <is> under attack & needs help.");
    REQUIRE(WaitFor([] { return NoticeWords() == "Two."; }));

    // Each asks for time to be read, so a script that says more than there is time for loses the oldest that wait.
    for (const std::string_view line : {"3", "4", "5", "6"})
    {
        TacticalInterface()->ShowScriptLine(line);
    }

    CHECK_EQ(NoticeWords(), "Two.");
    MCBattleNotice::Say("Saved.");
    CHECK_EQ(NoticeWords(), "Saved.");
    CHECK(NoticeHoldsItsWords());
    MCScreenInput::SaveWindowShot("quick_save_notice");

    for (const std::string_view line : {"4", "5", "6", ""})
    {
        const std::string before = NoticeWords();
        REQUIRE(WaitFor([&before] { return NoticeWords() != before; }));
        CHECK_EQ(NoticeWords(), std::string(line));
    }

    // One that takes more than a line.
    TacticalInterface()->ShowScriptLine("Renegade reinforcements head for the tower. Hold it until the dropship lands, "
                                        "and keep the gates to the north closed: nothing else stands in their way.");
    REQUIRE(WaitFor([] { return !NoticeWords().empty(); }));
    CHECK(NoticeHoldsItsWords());
    MCScreenInput::SaveWindowShot("mission_line");

    // And one with no space to break it at.
    constexpr size_t WordLetters = 100;
    const std::string before = NoticeWords();
    TacticalInterface()->ShowScriptLine(std::string(WordLetters, 'W'));
    REQUIRE(WaitFor([&before] { return NoticeWords() != before && !NoticeWords().empty(); }));
    CHECK(NoticeHoldsItsWords());
    MCScreenInput::SaveWindowShot("mission_word");
}

/// <summary>
/// QUICK SAVE and QUICK LOAD by their keys in a campaign's battle: the slot written with "Saved." on the battlefield,
/// the battle playing on; QUICK LOAD back to the turn it was saved on, paused, and from RESUME the same battle; the
/// same from the pause menu, again and again.
/// </summary>
TEST_CASE_ISOLATED("game: F6 saves the battle and F8 goes back to it, playing on, in the battle and its pause menu")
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
    MCScreenInput::SaveWindowShot("quick_save");
    const bool lit = MCMinimap::MarkersLit;
    const float savedAt = ScenarioTime;
    const int32_t savedTurn = Turn;
    Press(SDL_SCANCODE_F6);
    // "Saved." shows for two seconds of the player's, not of the battle's, which may take longer over these turns.
    using Clock = std::chrono::steady_clock;
    std::optional<Clock::time_point> toldAt;
    std::optional<Clock::time_point> goneAt;
    const auto look = [&toldAt, &goneAt]
    {
        if (std::optional<Clock::time_point>& at = toldAt.has_value() ? goneAt : toldAt;
            !at.has_value() && (NoticeWords() == MCQuickSave::SavedText) != toldAt.has_value())
        {
            at = Clock::now();
        }

        return toldAt.has_value();
    };

    const std::string turns = Play(SavedAfter, PlayedOn, look);
    REQUIRE(WaitFor(look));
    // It stays up for two real seconds. Timed from frame to frame it can read a long frame short, so one second is asked for.
    CHECK((!goneAt.has_value() || *goneAt - *toldAt >= std::chrono::seconds(1)));
    REQUIRE(std::filesystem::exists(QuickSaveFile()));
    MCScreenInput::SaveWindowShot("quick_saved");

    for (const bool fromPause : {false, true, true})
    {
        if (fromPause)
        {
            Press(SDL_SCANCODE_ESCAPE);
            REQUIRE(MCPauseScreen::Shows());
        }

        Press(SDL_SCANCODE_F8);
        ComesInPlayingOn();
        CHECK_EQ(Turn, savedTurn);
        CHECK_EQ(ScenarioTime, savedAt);
        MCScreenInput::SaveWindowShot(std::format("quick_load_{}", fromPause ? "from_pause" : "from_battle"));
        // Paused to be looked at: the objectives' marks blink on in a pause.
        MCPauseScreen::OpenOverMission();
        REQUIRE(WaitFor([lit] { return MCMinimap::MarkersLit == lit; }));
        CHECK_EQ(ScreenDifference(shown), "");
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

    // Another save begun before a quick one's result is told: each is told its own.
    MCSaves& saves = MCSaves::Game();
    MCQuickSave::Save();
    REQUIRE(!saves.BeginWriteMission("another", MCMissionSave::Take(), MCSaves::MCThen::Look).has_value());
    std::optional<MCSaves::MCWritten> another;
    REQUIRE(WaitFor(
        [&another, &saves]
        {
            // (Told once, and asked again after.)
            another = another.has_value() ? another : saves.WriteEnded();
            return another.has_value();
        }));
    CHECK(*another == MCSaves::MCWritten::Saved);
    MCQuickSave::Finish();
    CHECK(!saves.Writes());
}

/// <summary>
/// A battle whose save its own load would refuse (a value past what a load takes) isn't saved over a good one: the quick
/// save and a named save there stay as they were, and "Couldn't save the game." says so. Red before: written over them,
/// "Saved." said.
/// </summary>
TEST_CASE_ISOLATED("game: a battle its own load would refuse is never saved over a good save")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    Press(SDL_SCANCODE_F6);
    REQUIRE(WaitFor([] { return NoticeWords() == MCQuickSave::SavedText; }));
    const std::vector<uint8_t> good = BytesOf(QuickSaveFile());
    REQUIRE(MCMissionSave::Take().Write(PathOf("named")));
    const std::vector<uint8_t> goodNamed = BytesOf(PathOf("named"));
    static_cast<void>(Play(0, SavedAfter));

    // The value wrong only as it's saved, never as a frame draws.
    int32_t& zoom = TacticalInterface()->Battle().Minimap().Zoom;
    const int32_t was = std::exchange(zoom, MCMinimap::MostZoom + 1);
    MCQuickSave::Save();
    MCSaves& saves = MCSaves::Game();
    const std::optional<MCSaves::MCWritten> named =
        saves.BeginWriteMission("named", MCMissionSave::Take(), MCSaves::MCThen::Look);
    zoom = was;
    CHECK(named == MCSaves::MCWritten::Failed);
    CHECK(!saves.Writes());
    CHECK_EQ(NoticeWords(), std::string(MCSavesMenu::SaveFailedText));
    // (One begun all the same is on the disk by now.)
    saves.TakeLook();
    CHECK(BytesOf(QuickSaveFile()) == good);
    CHECK(BytesOf(PathOf("named")) == goodNamed);

    // Right again, it saves.
    MCQuickSave::Save();
    CHECK(MCQuickSave::Finish());
    CHECK(BytesOf(QuickSaveFile()) != good);
}

/// <summary>
/// A battle that couldn't come back if the load in its place failed (a save of it is one its load would refuse) is asked
/// about before it's left: CANCEL, the answer it opens on, goes on with it; LOAD loads. Red before: left unasked, and
/// lost where the save loaded was bad too.
/// </summary>
TEST_CASE_ISOLATED("game: loading over a battle that can't be saved asks first")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCRemadeTest::OnTop;
    constexpr auto Battle = MCRemadeTest::MCLayer::Mission;
    constexpr std::string_view BetweenMissions = "At the briefing";
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    MCMainMenuModel::NewCampaign(MCSaves::MCCampaign::Original);
    REQUIRE(MCTestGame::FinishChanges());
    REQUIRE(MCSaves::Game().Write(BetweenMissions) == MCSaves::MCWritten::Saved);
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    const int32_t savedTurn = Turn;
    MCQuickSave::Save();
    REQUIRE(MCQuickSave::Finish());
    static_cast<void>(Play(SavedAfter, 15));
    const int32_t turn = Turn;

    // The value wrong only as it's looked at, never as a frame draws.
    const auto load = [](const std::function<void()>& press)
    {
        int32_t& zoom = TacticalInterface()->Battle().Minimap().Zoom;
        const int32_t was = std::exchange(zoom, MCMinimap::MostZoom + 1);
        press();
        zoom = was;
        CHECK(!MCScreenChange::Running());
        CHECK(GamePaused);
        const std::shared_ptr<MCRmlDialog> asked = MCRemadeTest::OnTop<MCRmlDialog>(MCRemadeTest::MCLayer::Mission);
        REQUIRE(asked != nullptr);
        CHECK_EQ(MCRemadeTest::Words(*asked, "say"), std::string("This battle can't be saved. Load anyway?"));
        CHECK_EQ(MCRemadeTest::Words(*asked, "main"), std::string("Load"));
        CHECK_EQ(MCRemadeTest::Words(*asked, "other"), std::string("Cancel"));
        return asked;
    };

    // Enter, on the answer it opens on: the battle goes on.
    load(MCQuickSave::Load);
    MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    MCScreenInput::SaveWindowShot("load_over_unsaved");
    Press(SDL_SCANCODE_RETURN);
    CHECK(!MCRmlDialogs::Shown());
    CHECK(!MCScreenChange::Running());
    CHECK(!GamePaused);
    CHECK(Turn >= turn);

    load(MCQuickSave::Load)->PressMain();
    ComesInPlayingOn();
    CHECK_EQ(Turn, savedTurn);

    // One that can be saved loads at once, as ever.
    Press(SDL_SCANCODE_F8);
    ComesInPlayingOn();

    // LOAD GAME's LOAD of a save made between missions, over the pause: CANCEL is back at LOAD GAME, the battle waiting.
    Press(SDL_SCANCODE_ESCAPE);
    const std::shared_ptr<MCPauseScreen> pause = OnTop<MCPauseScreen>(Battle);
    REQUIRE(pause != nullptr);
    REQUIRE(MCRemadeTest::Press(*pause, "load"));
    REQUIRE(WaitFor([] { return !MCSaves::Game().Looking(); }));
    MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    const std::shared_ptr<MCSavesScreen> saves = OnTop<MCSavesScreen>(Battle);
    REQUIRE(saves != nullptr);
    const auto row = std::ranges::find(saves->Saves(), BetweenMissions);
    REQUIRE(row != saves->Saves().end());
    saves->Pick(static_cast<int>(row - saves->Saves().begin()));
    const auto pressLoad = [&saves]
    {
        saves->PressMain();
        const std::shared_ptr<MCSavesDialog> leaves = OnTop<MCSavesDialog>(Battle);
        REQUIRE(leaves != nullptr);
        leaves->Answer();
    };

    load(pressLoad);
    MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    MCScreenInput::SaveWindowShot("load_over_unsaved_from_pause");
    Press(SDL_SCANCODE_RETURN);
    CHECK(OnTop<MCSavesScreen>(Battle) == saves);
    CHECK(GamePaused);
    CHECK(!MCScreenChange::Running());

    load(pressLoad)->PressMain();
    REQUIRE(MCTestGame::FinishChanges());
    CHECK(Scenario() == nullptr);
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK(!GamePaused);
}

/// <summary>
/// A second QUICK SAVE asked for while the first is written is written too when the game closes before a frame could
/// begin it (closed from the Dock, another window in front): red before, the first alone was kept.
/// </summary>
TEST_CASE_ISOLATED("game: a second quick save asked for while the first is written is kept as the game closes")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr float PlayedMeanwhile = 5.0f;
    const MCTestGame::SaveGameCleanup cleanup;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    MCQuickSave::Save();
    ScenarioTime += PlayedMeanwhile;
    const float last = ScenarioTime;
    MCQuickSave::Save();

    ApplicationActive = false;
    MCInput::PostQuitMessage(0);
    GuiSystem().Run();
    ApplicationActive = true;
    MCSaves::Game().TakeLook();
    const std::expected<MCMissionSaveFile, std::string> kept =
        MCMissionSaveFile::Read("a test's save", BytesOf(QuickSaveFile()));
    REQUIRE(kept.has_value());
    const std::optional<MCMissionSave::MCHeader> header = MCMissionSave::ReadHeader(*kept);
    REQUIRE(header.has_value());
    CHECK_EQ(header->Time, last);
    // Its map's files, each by itself, as they are now.
    CHECK(!header->Data.MapFiles.empty());
    CHECK(header->Data == MCScenarioDataHash(header->Scenario));

    // Saved with other heights: refused, saying which kind of file differs.
    MCMissionSaveFile other = *kept;
    const auto turnHex = [&other](std::string_view before)
    {
        const size_t from = other.Header.find(before);
        REQUIRE(from != std::string::npos);
        const size_t digit = other.Header.find('"', from + before.size());
        REQUIRE(digit != std::string::npos);
        other.Header[digit - 1] = other.Header[digit - 1] == '0' ? '1' : '0';
    };

    turnHex("MapData=\"");
    turnHex("\"elv ");
    const std::expected<MCMissionSave::MCChecked, MCMissionSave::MCRefused> checked =
        MCMissionSave::Check(other, false);
    REQUIRE(checked.has_value());
    const std::optional<MCMissionSave::MCRefused> refused = MCMissionSave::Refusal(*checked);
    REQUIRE(refused.has_value());
    CHECK_EQ(refused->Detail.Fault, std::string("mapChanged"));
    CHECK_EQ(refused->Detail.Field, std::string("elv"));

    // A list changed by hand: none of its own words reach a report.
    other.Header.replace(other.Header.find("\"elv "), std::string_view("\"elv ").size(), "\"C:/Pat/x ");
    const std::optional<MCMissionSave::MCHeader> odd = MCMissionSave::ReadHeader(other);
    REQUIRE(odd.has_value());
    CHECK_EQ(odd->Data.MapFiles.size(), header->Data.MapFiles.size());
    CHECK(std::ranges::none_of(odd->Data.MapFiles, [](const auto& file) { return file.Kind.contains("Pat"); }));
    CHECK(std::ranges::contains(odd->Data.MapFiles, std::string("other"), &MCScenarioDataHashes::MCMapFile::Kind));
}

/// <summary>Port-only (Redux HD): a save refused as its map changed says how, and which kinds of its files.</summary>
TEST_CASE("mission save: a changed map is told by the kinds of its files that differ")
{
    const auto of = [](std::vector<MCScenarioDataHashes::MCMapFile> files)
    { return MCScenarioDataHashes{.Mission = 0, .Map = 0, .MapFiles = std::move(files)}; };
    const auto change = [](const MCScenarioDataHashes& saved, const MCScenarioDataHashes& now)
    {
        const auto [fault, kinds] = MCMissionSave::MapChangeOf(saved, now);
        return fault + " " + kinds;
    };

    const MCScenarioDataHashes saved = of({{"dat", "5 a"}, {"elv", "7 b"}, {"other", "1 c"}});
    CHECK_EQ(change(of({}), saved), std::string("mapUnlisted "));
    CHECK_EQ(change(saved, of({{"dat", "5 a"}, {"elv", "7 d"}, {"other", "1 c"}})), std::string("mapChanged elv"));
    CHECK_EQ(change(saved, of({{"dat", "5 b"}, {"elv", "none"}, {"other", "1 c"}})), std::string("mapChanged dat.elv"));
    CHECK_EQ(change(saved, of({{"dat", "5 a"}, {"other", "1 c"}})), std::string("mapMissing elv"));
    CHECK_EQ(change(saved, of({{"dat", "5 a"}, {"elv", "7 b"}, {"new", "2 e"}, {"other", "1 c"}, {"other", "1 f"}})),
             std::string("mapAdded new.other"));
    CHECK_EQ(change(saved, saved), std::string("mapChanged other"));
}

/// <summary>The battle stands still as the screen goes dark for a quick load: no 1998 pause box shows over it meanwhile.</summary>
TEST_CASE_ISOLATED("game: a quick load's way out shows no pause box")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    Press(SDL_SCANCODE_F6);
    REQUIRE(WaitFor([] { return NoticeWords().empty(); }));

    // Where 1998's box went: the middle of the view's top. (The objectives' marks blink beside it.)
    const auto boxPlace = []
    {
        const std::vector<uint8_t> screen = MCScreenInput::ShownScreen();
        const auto across = static_cast<size_t>(ScreenWindow()->Width());
        std::vector<uint8_t> place;

        for (size_t y = 0; y < screen.size() / across / 4; y++)
        {
            const auto row = screen.begin() + static_cast<ptrdiff_t>(y * across);
            place.insert(place.end(), row + static_cast<ptrdiff_t>(across / 3),
                         row + static_cast<ptrdiff_t>(across * 2 / 3));
        }

        return place;
    };

    const std::vector<uint8_t> battle = boxPlace();
    Press(SDL_SCANCODE_F8);
    MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    REQUIRE(MCScreenChange::Running());
    REQUIRE(GamePaused);
    CHECK(!MCPauseScreen::Shows());
    CHECK(boxPlace() == battle);
    ComesInPlayingOn();
}

/// <summary>
/// A support strike aimed, its click held as F8 finds this mission's quick save's battle damaged: the strike waits under
/// the words, and goes where it was aimed as the player lets go after CANCEL. F8 let go of the mouse's buttons with the
/// keys, and the battle took that as the click's end: the strike went off under the words.
/// </summary>
TEST_CASE_ISOLATED("game: a strike's click held as F8's quick load is refused doesn't go off under its words")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const MCTestGame::SaveGameCleanup cleanup;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    MCQuickSave::Save();
    REQUIRE(MCQuickSave::Finish());
    // Its battle damaged (a byte of it changed; the battle is most of the file), which F8 finds at once.
    std::vector<uint8_t> bytes = BytesOf(QuickSaveFile());
    bytes[bytes.size() / 2] ^= 0xff;
    Put(QuickSaveFile(), bytes);
    MCSaves::Game().Refresh();

    // The sensor strike armed by its button, and its click held in the view's middle.
    constexpr size_t sensorButton = 2;
    constexpr int32_t strikes = 2;
    constexpr int32_t sensor = MCBattleModel::SupportCommands[sensorButton];
    const MCBattleModel& battle = TacticalInterface()->Battle();
    HomeCommander()->SetNumSensorStrikes(strikes);
    // (A frame for the support buttons to take their count.)
    MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    const std::shared_ptr<MCTacticalMap> map = TacticalMap();
    REQUIRE(map != nullptr);
    MCArtilleryButton& button = *map->ArtilleryButtons[sensorButton];
    MCScreenInput::RealClick(button.GlobalX() + (button.Width() / 2), button.GlobalY() + (button.Height() / 2));
    REQUIRE(battle.IsArmed(sensor));
    const std::shared_ptr<MCGuiObject> pane = MainHolder()->GetActivePane();
    REQUIRE(pane != nullptr);
    MCScreenInput::RealMove(pane->GlobalX() + (pane->Width() / 2), pane->GlobalY() + (pane->Height() / 2));
    MCScreenInput::RealButton(true);

    Press(SDL_SCANCODE_F8);
    MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    CHECK(!MCScreenChange::Running());
    const std::shared_ptr<MCRmlDialog> refused = MCRemadeTest::OnTop<MCRmlDialog>(MCRemadeTest::MCLayer::Mission);
    REQUIRE(refused != nullptr);
    CHECK_EQ(MCRemadeTest::Words(*refused, "say"), std::string("This battle can't be restored."));
    CHECK(battle.IsArmed(sensor));
    CHECK_EQ(HomeCommander()->NumSensorStrikes, strikes);

    // CANCEL, then the click let go: the strike goes.
    REQUIRE_EQ(MCRemadeTest::Words(*refused, "other"), std::string("Cancel"));
    refused->PressOther();
    MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    CHECK(!GamePaused);
    CHECK(battle.IsArmed(sensor));
    MCScreenInput::RealButton(false);
    CHECK(!battle.IsArmed(sensor));

    for (int32_t frame = 0; frame < StrikeFrames; frame++)
    {
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    }

    CHECK_EQ(HomeCommander()->NumSensorStrikes, strikes - 1);
}

/// <summary>
/// The quick slot beside a save the player gave its name (in 0.8.6 nothing kept them from it): never written over, the
/// quick save in a file of its own, the same one each time. SAVE GAME takes no such name. QUICK LOAD loads nothing in
/// place of a quick save that wasn't kept, nor once the mission has ended.
/// </summary>
TEST_CASE_ISOLATED("game: a quick save never writes over a save the player named")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    REQUIRE(MCMissionSave::Take().Write(QuickSaveFile()));
    const std::vector<uint8_t> players = BytesOf(QuickSaveFile());
    const std::string slot = MCQuickSave::Slot();
    CHECK(!MCSaves::InQuickSlot(slot).has_value());
    static_cast<void>(Play(SavedAfter, 15));
    const int32_t savedTurn = Turn;

    for (int32_t time = 0; time < 2; time++)
    {
        MCQuickSave::Save();
        CHECK(MCQuickSave::Finish());
        CHECK_EQ(MCSaves::InQuickSlot(slot).value_or(""), slot + " 2");
        CHECK(BytesOf(QuickSaveFile()) == players);
        CHECK(!std::filesystem::exists(PathOf(slot + " 3")));
    }

    // SAVE GAME on the quick save's row: a name of its own, not the quick save's.
    {
        Press(SDL_SCANCODE_ESCAPE);
        const std::shared_ptr<MCPauseScreen> pause = MCRemadeTest::OnTop<MCPauseScreen>(MCRemadeTest::MCLayer::Mission);
        REQUIRE(pause != nullptr);
        REQUIRE(MCRemadeTest::Press(*pause, "save"));
        REQUIRE(WaitFor([] { return !MCSaves::Game().Looking(); }));
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        const std::shared_ptr<MCSavesScreen> save = MCRemadeTest::OnTop<MCSavesScreen>(MCRemadeTest::MCLayer::Mission);
        REQUIRE(save != nullptr);
        const auto row = std::ranges::find(save->Saves(), slot + " 2");
        REQUIRE(row != save->Saves().end());
        const auto at = row - save->Saves().begin();
        CHECK_EQ(save->Rows()[static_cast<size_t>(at)].Mission, std::string(MCSavesMenu::QuickText));
        save->Pick(static_cast<int>(at));
        CHECK_EQ(save->Name(), MCSaves::BattleName(Mission()->Launch()->get(), ScenarioTime));
        Press(SDL_SCANCODE_ESCAPE);
        Resume();
    }

    static_cast<void>(Play(SavedAfter + 15, 30));
    Press(SDL_SCANCODE_F8);
    ComesInPlayingOn();
    CHECK_EQ(Turn, savedTurn);

    // No file left for it: said, and QUICK LOAD just after says the same, loading nothing.
    REQUIRE(std::filesystem::remove(PathOf(slot + " 2")));

    for (int32_t number = 2; number <= 9; number++)
    {
        std::filesystem::create_directory(PathOf(std::format("{} {}", slot, number)));
    }

    MCQuickSave::Save();
    MCQuickSave::Load();
    CHECK(!MCScreenChange::Running());
    MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    CHECK_EQ(NoticeWords(), std::string(MCSavesMenu::FailedText(MCSaves::MCWritten::Failed)));
    CHECK(BytesOf(QuickSaveFile()) == players);
    std::filesystem::remove(PathOf(slot + " 2"));

    // The mission ended: its results come, not the quick save.
    MCQuickSave::Save();
    REQUIRE(MCQuickSave::Finish());
    ScenarioResult = Lost;
    MCQuickSave::Load();
    CHECK(!MCScreenChange::Running());
    CHECK(!GamePaused);
    REQUIRE(WaitFor([] { return Mission()->State == MCMissionState::Results && Mission()->ResultsUp(); }));
    MCQuickSave::Load();
    CHECK(!MCScreenChange::Running());
    CHECK(Mission()->ResultsUp());
}

namespace
{
    /// <summary>The 'Mechs a new campaign has.</summary>
    constexpr size_t NewCampaignMechs = 3;

    /// <summary>The save's file changed by <paramref name="change"/>, then written again.</summary>
    void Rewrite(const std::function<void(MCMissionSaveFile&)>& change)
    {
        std::expected<MCMissionSaveFile, std::string> file =
            MCMissionSaveFile::Read("a test's save", BytesOf(QuickSaveFile()));
        REQUIRE(file.has_value());
        change(*file);
        REQUIRE(file->Write(QuickSaveFile()));
        // (MCSaves::Look leaves a look under way to end, as the main menu's may be: its list the one before this change.)
        MCSaves::Game().Refresh();
    }

    /// <summary>The change of screen running, and any it leads to, done.</summary>
    void FinishChange()
    {
        REQUIRE(WaitFor([] { return !MCScreenChange::Running(); }));
    }

    /// <summary>LOAD GAME from the main menu; its one save, the quick one, picked.</summary>
    MCSavesScreen& OpenLoadGame()
    {
        REQUIRE(MCScreenFlow::Open(MCMenuScreens::Load()));
        FinishChange();
        REQUIRE(MCSavesMenu::Screen().has_value());
        MCSavesScreen& load = MCSavesMenu::Screen()->get();
        REQUIRE_EQ(load.Rows().size(), size_t{1});
        CHECK_EQ(load.Rows()[0].Mission, std::string(MCSavesMenu::QuickText));
        return load;
    }

    /// <summary>The dialog a refused load opens.</summary>
    MCRmlDialog& Refused()
    {
        const std::shared_ptr<MCRmlDialog> dialog = MCRemadeTest::OnTop<MCRmlDialog>();
        REQUIRE(dialog != nullptr);
        return *dialog;
    }

    std::string RefusedWith()
    {
        return MCRemadeTest::Words(Refused(), "say");
    }

    /// <summary><paramref name="text"/> with the line <paramref name="name"/> holding <paramref name="value"/>.</summary>
    std::string WithLine(std::string_view text, std::string_view name, std::string_view value)
    {
        const std::string start = std::format("\n{}=", name);
        std::string changed(text);
        const size_t at = changed.find(start);
        REQUIRE(at != std::string::npos);
        const size_t from = at + start.size();
        changed.replace(from, changed.find('\n', from) - from, value);
        return changed;
    }

    void SetPart(MCMissionSaveFile& file, std::string_view name, const std::string& text)
    {
        const auto part = std::ranges::find(file.Parts, name, &std::pair<std::string, std::vector<uint8_t>>::first);
        REQUIRE(part != file.Parts.end());
        part->second.assign(text.begin(), text.end());
    }

    void ToMainMenuFromTheBattle()
    {
        EndAndLeave(Lost);
        MCMenuScreens::LeaveCampaign();
        FinishChange();
        REQUIRE(MCMenuScreens::Top() == MCMenuScreens::Main());
    }
}

/// <summary>
/// A save made in a battle, from the menus: LOAD GAME's row says it's one, and LOAD goes straight to its battle,
/// paused, as CONTINUE does; one that can't be loaded says why and changes nothing: a file that isn't a save, one whose
/// campaign isn't there, and one whose battle is damaged, which offers its mission from the start.
/// </summary>
TEST_CASE_ISOLATED("game: LOAD GAME and CONTINUE load a battle's save, and a damaged one offers its mission's start")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    MCReportsTest::MCFakeReports reports;
    MCReportsTest::StartReporting(reports);
    // (A build of the game says its own; the tests' none.)
    MCMissionSave::SetBuild("0.9.3 (3100)", "92809fda");
    // What the reports say of the save refused, once: never its name; the build that made it, and for a battle that
    // didn't read, where.
    const auto isReported = [&reports](std::string_view reason, std::string_view failed = {})
    {
        const auto loads = std::ranges::count_if(reports.Log->Requests, [](const auto& request)
                                                 { return request.second.contains(R"("kind":"load")"); });
        REQUIRE_EQ(loads, 1);
        const std::string expected =
            std::format(R"j("load":{{"reason":"{}","file":"battle","player":true,"format":{},"made":"0.9.3 (3100)",)j"
                        R"("commit":"92809fda","quick":false{}}}}})",
                        reason, MCMissionSave::FormatVersion, failed);
        const std::string& sent = reports.Log->Requests.back().second;

        if (!sent.contains(expected))
        {
            std::cout << std::format("  sent: {}\n  not: {}\n", sent, expected);
        }

        CHECK(sent.contains(expected));
        reports.Log->Requests.clear();
        reports.Log->Replies.clear();
    };

    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    const int32_t savedTurn = Turn;
    // Only the quick save is left in the folder, the newest.
    const std::filesystem::path folder = QuickSaveFile().parent_path();
    const MCMissionSaveFile made = MCMissionSave::Take();
    const std::expected<MCMissionLaunch, std::string> launch = MCMissionLaunch::From(made);
    REQUIRE(launch.has_value());
    const int32_t points = launch->Points;
    const auto onlyTheQuickSave = [&folder, &made]
    {
        std::vector<std::filesystem::path> others;

        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(folder))
        {
            if (entry.path().extension() == ".sav")
            {
                others.push_back(entry.path());
            }
        }

        for (const std::filesystem::path& path : others)
        {
            std::filesystem::remove(path);
        }

        REQUIRE(made.Write(QuickSaveFile()));
        MCSaves::Game().Refresh();
    };

    ToMainMenuFromTheBattle();
    onlyTheQuickSave();

    // LOAD GAME: its row, then the battle.
    {
        MCSavesScreen& load = OpenLoadGame();
        CHECK_EQ(load.Rows()[0].When, std::string("During"));
        MCScreenInput::SaveWindowShot("load_game_in_mission");
        load.PressMain();
        ComesInPaused();
        CHECK_EQ(Turn, savedTurn);
        CHECK(MCSavesMenu::Screen() == std::nullopt || !MCSavesMenu::Screen()->get().Shown());
        // LOAD GAME opens on its campaign next.
        const std::optional<MCSaves::MCListedUnder> loaded = MCSaves::Game().LoadedSinceSaved();
        REQUIRE(loaded.has_value());
        CHECK(!loaded->Solos);
        CHECK(loaded->Campaign == MCSaves::MCCampaign::Original);
        Resume();
        static_cast<void>(Play(SavedAfter, 15));
    }

    // CONTINUE: the newest save, the battle's.
    ToMainMenuFromTheBattle();
    onlyTheQuickSave();
    // No campaign open, as at the game's start (with one, RETURN TO GAME is there instead).
    GlobalLog()->CurrentMission = -1;
    MCMainMenuScreen& main = MCMainMenuScreens::Screen(MCMainPanel::Main)->get();
    main.Refresh();
    REQUIRE(WaitFor([&main] { return MCRemadeTest::Visible(main, "continue"); }));
    REQUIRE(MCRemadeTest::Press(main, "continue"));
    ComesInPaused();
    CHECK_EQ(Turn, savedTurn);
    Resume();
    ToMainMenuFromTheBattle();

    // Refused with nothing changed: LOAD GAME still up under the words.
    const auto isRefused = [](std::string_view words)
    {
        MCSavesScreen& load = OpenLoadGame();
        load.PressMain();
        FinishChange();
        CHECK_EQ(RefusedWith(), std::string(words));
        CHECK(load.Shown());
        CHECK(Scenario() == nullptr);
    };

    // Its campaign's package not there.
    onlyTheQuickSave();
    Rewrite([](MCMissionSaveFile& file)
            { SetPart(file, "launch", WithLine(*file.Text("launch"), "Package", "1 no-such-pack")); });
    reports.Log->Requests.clear();
    reports.Log->Replies.clear();
    isRefused("This save needs no-such-pack.");
    isReported("needsPackage");
    Refused().PressMain();
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    FinishChange();

    // Not a save at all.
    Put(QuickSaveFile(), std::string("not a save"));
    REQUIRE(MCScreenFlow::Open(MCMenuScreens::Load()));
    FinishChange();
    MCScreenInput::RealKey(SDL_SCANCODE_ESCAPE);
    FinishChange();

    // Its battle damaged: found at the press (a byte of it changed), and once its mission is in (a value that isn't one).
    for (const bool late : {false, true})
    {
        onlyTheQuickSave();

        if (late)
        {
            Rewrite([](MCMissionSaveFile& file)
                    { SetPart(file, "battle", WithLine(*file.Text("battle"), "Turn", "no number")); });
        }
        else
        {
            std::vector<uint8_t> bytes = BytesOf(QuickSaveFile());
            // (The battle is most of the file.)
            bytes[bytes.size() / 2] ^= 0xff;
            Put(QuickSaveFile(), bytes);
        }

        MCSavesScreen& load = OpenLoadGame();
        load.PressMain();
        FinishChange();
        CHECK_EQ(RefusedWith(), std::string("This battle can't be restored."));
        isReported(late ? "battleUnread" : "battleDamaged",
                   late ? R"(,"fault":"unread","section":"battle","field":"Turn")" : "");
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        MCScreenInput::SaveWindowShot(std::format("battle_gone_{}", late ? "late" : "at_the_press"));

        if (!late)
        {
            CHECK(load.Shown());
            CHECK_EQ(MCRemadeTest::Words(Refused(), "main"), std::string("Start mission"));
            CHECK_EQ(MCRemadeTest::Words(Refused(), "other"), std::string("Cancel"));
        }

        Refused().PressMain();
        FinishChange();

        // The campaign as it was launched, at the mission's briefing.
        CHECK(Scenario() == nullptr);
        CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
        REQUIRE(GlobalLog() != nullptr);
        CHECK_EQ(GlobalLog()->CurrentMission, 0);
        CHECK_EQ(ResourcePoints, points);
        CHECK_EQ(GlobalLog()->ForceMechList->Mechs.size(), NewCampaignMechs);
        MCMenuScreens::LeaveCampaign();
        FinishChange();
    }
}

/// <summary>
/// The game's own save before a mission never takes the place of a battle's save: one a player named so (0.9.4 let them,
/// in small letters) stays as it is, and the game's goes under the next number, listed as before the mission; the next
/// launch writes that one again. Red before: the battle's save written over.
/// </summary>
TEST_CASE_ISOLATED("game: the save before a mission never writes over a battle's save that has its name")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr uint32_t PortArthurBefore = 0x37b;
    constexpr uint32_t SaveNameLength = 199;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    const MCMissionSaveFile battle = MCMissionSave::Take();
    const std::string name = MCFormatPrintf(LoadGameString(PortArthurBefore, SaveNameLength).c_str(), 1, 1);
    REQUIRE(std::filesystem::remove(PathOf(name)));
    const std::filesystem::path players = PathOf(MCMissionNames::Lowered(name));
    REQUIRE(battle.Write(players));
    const std::vector<uint8_t> bytes = BytesOf(players);
    ToMainMenuFromTheBattle();

    for (int32_t launch = 0; launch < 2; launch++)
    {
        MCTest::Scope scope(std::format("launch {}", launch));
        REQUIRE(MCTestGame::StartCampaignMission());
        CHECK(BytesOf(players) == bytes);
        CHECK(std::filesystem::exists(PathOf(name + " 2")));
        CHECK(!std::filesystem::exists(PathOf(name + " 3")));
        ToMainMenuFromTheBattle();
    }

    MCSaves::Game().Refresh();
    const MCOptionalRef<const MCSaves::MCSave> listed = MCSaves::Game().Find(name + " 2");
    REQUIRE(listed.has_value());
    CHECK(listed->get().When == MCSaves::MCWhen::Before);
    CHECK_EQ(listed->get().Mission, 1);
    CHECK(MCSaves::IsGamesName(name + " 2"));
}

/// <summary>
/// LOAD goes by the save's file as it is, not by what the list last saw in it: a battle's put there since (a copy of the
/// saves restored by another program) goes to its battle. Red before: loaded as the campaign's save the list had.
/// </summary>
TEST_CASE_ISOLATED("game: LOAD GAME goes to the battle of a save whose file changed since the list was made")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    const int32_t savedTurn = Turn;
    const MCMissionSaveFile battle = MCMissionSave::Take(MCMissionSave::MCMadeBy::QuickSave);
    ToMainMenuFromTheBattle();

    // The list's: a campaign's save (a start file is one).
    Put(QuickSaveFile(), BytesOf(MCFileSystem::Resolve(SavePath + "start1.pkk")));
    MCSaves::Game().Refresh();
    REQUIRE(MCScreenFlow::Open(MCMenuScreens::Load()));
    FinishChange();
    REQUIRE(WaitFor([] { return !MCSaves::Game().Looking(); }));
    const std::string name = QuickSaveFile().stem().string();
    REQUIRE(MCSaves::Game().Find(name).has_value());
    REQUIRE(!MCSaves::Game().Find(name)->get().InMission.has_value());
    REQUIRE(MCSavesMenu::Screen().has_value());
    MCSavesScreen& load = MCSavesMenu::Screen()->get();
    const auto row = std::ranges::find(load.Saves(), name);
    REQUIRE(row != load.Saves().end());
    load.Pick(static_cast<int>(row - load.Saves().begin()));

    REQUIRE(battle.Write(QuickSaveFile()));
    CHECK(MCSaves::Game().MadeInMission(name, std::nullopt));
    load.PressMain();
    ComesInPaused();
    CHECK_EQ(Turn, savedTurn);
}

/// <summary>
/// A save that turns out bad in a battle leaves the player in the battle: refused at the press (a file of its launch's
/// gone), or found once its mission is in, with the battle before it taken out: that comes back as it was, paused.
/// START MISSION goes to the save's mission from there, CANCEL on with the battle.
/// </summary>
TEST_CASE_ISOLATED("game: a battle comes back when the save loaded in its place can't be restored")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    const MCMissionSaveFile made = MCMissionSave::Take(MCMissionSave::MCMadeBy::QuickSave);
    static_cast<void>(Play(SavedAfter, 15));
    const uint32_t turn = Turn;
    const MCTestGame::MCPartHashes battle = MCTestGame::PartHashes();
    const auto dialog = []
    {
        std::shared_ptr<MCRmlDialog> shown = MCRemadeTest::OnTop<MCRmlDialog>(MCRemadeTest::MCLayer::Mission);
        REQUIRE(shown != nullptr);
        return shown;
    };

    enum class MCBad : uint8_t
    {
        FileGone,
        StartGone,
        Late,
    };

    for (const MCBad bad : {MCBad::FileGone, MCBad::StartGone, MCBad::Late, MCBad::Late})
    {
        MCTest::Scope scope(std::format("bad in way {}", static_cast<int>(bad)));
        REQUIRE(made.Write(QuickSaveFile()));
        Rewrite(
            [bad](MCMissionSaveFile& file)
            {
                if (bad == MCBad::Late)
                {
                    SetPart(file, "battle", WithLine(*file.Text("battle"), "Turn", "no number"));
                    return;
                }

                const std::string_view part = bad == MCBad::FileGone ? "file bridge.fit" : "file start1.pkk";
                CHECK_EQ(std::erase_if(file.Parts, [part](const auto& each) { return each.first == part; }), size_t{1});
            });
        MCQuickSave::Load();
        CHECK_EQ(MCScreenChange::Running(), bad == MCBad::Late);
        FinishChange();
        CHECK_EQ(MCRemadeTest::Words(*dialog(), "say"), std::string("This battle can't be restored."));
        CHECK_EQ(MCRemadeTest::Words(*dialog(), "main"), std::string("Start mission"));
        REQUIRE(Mission()->State == MCMissionState::Scenario);
        CHECK(GamePaused);
        CHECK_EQ(Turn, turn);
        CHECK(MCTestGame::PartHashes() == battle);
        dialog()->PressOther();

        if (bad == MCBad::Late)
        {
            CHECK(MCPauseScreen::Shows());
            Resume();
        }

        CHECK(!GamePaused);
    }

    // START MISSION, from the battle that came back.
    MCQuickSave::Load();
    FinishChange();
    dialog()->PressMain();
    FinishChange();
    CHECK(Scenario() == nullptr);
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK_EQ(GlobalLog()->CurrentMission, 0);
    CHECK(!GamePaused);
}

/// <summary>
/// Port-only (Redux HD): a save whose mission's ground the GPU refuses, at every try, leaves the player in the battle it
/// was loaded over, which comes back as it was; with that one's refused too, at the save's briefing. Each says why. The
/// game closed at the first refusal.
/// </summary>
TEST_CASE_ISOLATED("game: a save whose ground the GPU refuses says so, over the battle before it or at its briefing")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t OneLoadsTries = 3;
    constexpr int32_t EveryTry = 1000;
    MCRenderer::RequestGpuDrawing(MCGpuDrawing::On);
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));

    if (MCRenderer::Hardware() == nullptr || MCRenderer::GpuDrawing() != MCGpuDrawing::On)
    {
        MCTest::ReportSkip(MCTestGame::NoGpuRenderer);
        return;
    }

    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    REQUIRE(MCMissionSave::Take(MCMissionSave::MCMadeBy::QuickSave).Write(QuickSaveFile()));
    static_cast<void>(Play(SavedAfter, 15));
    const uint32_t turn = Turn;
    const MCTestGame::MCPartHashes battle = MCTestGame::PartHashes();
    MCUploadBatch::RefuseGroundForTests(OneLoadsTries);
    MCQuickSave::Load();
    FinishChange();
    const std::shared_ptr<MCRmlDialog> over = MCRemadeTest::OnTop<MCRmlDialog>(MCRemadeTest::MCLayer::Mission);
    REQUIRE(over != nullptr);
    CHECK_EQ(MCRemadeTest::Words(*over, "say"), std::string(MCMission::NoGraphicsMemoryText));
    REQUIRE(Mission()->State == MCMissionState::Scenario);
    CHECK_EQ(Turn, turn);
    CHECK(MCTestGame::PartHashes() == battle);
    over->PressMain();
    CHECK(MCPauseScreen::Shows());
    Resume();

    MCUploadBatch::RefuseGroundForTests(EveryTry);
    MCQuickSave::Load();
    FinishChange();
    CHECK_EQ(RefusedWith(), std::string(MCMission::NoGraphicsMemoryText));
    CHECK(Scenario() == nullptr);
    CHECK(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK(!GamePaused);
    CHECK(MCDeploy::CanBegin());
    Refused().PressMain();
    FinishChange();

    // The save is whole: it loads once there's room.
    MCUploadBatch::RefuseGroundForTests(0);
    MCMenuScreens::LeaveCampaign();
    FinishChange();
    REQUIRE(MCScreenFlow::Open(MCMenuScreens::Load()));
    FinishChange();
    REQUIRE(MCSavesMenu::Screen().has_value());
    MCSavesScreen& load = MCSavesMenu::Screen()->get();
    // (Beside the campaign's own, made as it was launched.)
    const auto quick =
        std::ranges::find(load.Rows(), std::string(MCSavesMenu::QuickText), &MCSavesScreen::MCRow::Mission);
    REQUIRE(quick != load.Rows().end());
    load.Pick(static_cast<int>(quick - load.Rows().begin()));
    load.PressMain();
    FinishChange();
    REQUIRE(Mission()->State == MCMissionState::Scenario);
    CHECK(!Mission()->GroundRefused());
}

/// <summary>
/// A battle of a mission that an update of its campaign has moved since: its start file, its drop and its name are by
/// its place now, which the way on from it reads them by.
/// </summary>
TEST_CASE_ISOLATED("game: a battle's launch goes to where its mission is in the campaign now")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Then = 4;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    REQUIRE(MCTestGame::StartCampaignMission());
    MCMissionLaunch launch = Mission()->Launch()->get();
    const auto& [start, bytes] = launch.Files.at(1);
    REQUIRE_EQ(start, std::string("start1.pkk"));
    const std::vector<uint8_t> startBytes = bytes;
    const std::string title = launch.Title;
    EndAndLeave(Lost);

    // As if it had been the fifth when it was saved.
    launch.Files[1].first = "start5.pkk";
    launch.Mission = Then;
    launch.Drop.Mission = Then;
    launch.Number = 0;
    launch.Title = "As it was";
    REQUIRE(launch.PutBack().has_value());
    CHECK_EQ(launch.Mission, 0);
    CHECK_EQ(launch.Number, 1);
    CHECK_EQ(launch.Title, title);
    CHECK_EQ(LastLogisticsMissionState, 0);
    CHECK(MCDeploy::Kept(0));
    CHECK_EQ(launch.Files[1].first, std::string("start1.pkk"));
    CHECK(BytesOf(MCFileSystem::ResolveWrite(SavePath + "start1.pkk")) == startBytes);
}

/// <summary>
/// The saves of two missions loaded one after the other, again and again, one of them left paused for a minute: each
/// battle is its own every time, with nothing left in it of the one before.
/// </summary>
TEST_CASE_ISOLATED("game: saves of two missions loaded in turn, and one left paused a minute, each go on the same")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Before = 120;
    constexpr int32_t After = 120;
    constexpr int32_t PausedFrames = 60 * 15;
    const std::array<std::string, 2> names = {"First", "Second"};
    std::array<std::string, 2> turns;
    std::array<uint64_t, 2> phases{};
    std::array<MCListings, 2> listed;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    REQUIRE(MCTestGame::StartCampaignMission());

    const auto saveAndPlay = [&](size_t which)
    {
        // A timer of the mission's script runs, as most missions have: the loading screen's time isn't its. The second
        // mission sets the same one itself, and both run on.
        constexpr int32_t TimerMs = 60'000;
        GuiSystem().AddTimer(GuiSystem().weak_from_this(), MCBusyBattle::ScriptTimer, TimerMs, MCScriptTimerEvent, 0,
                             false);
        static_cast<void>(Play(0, Before));
        // The second saved at the end of a minute's pause, which the timer doesn't count either.
        const bool pauses = which == 1;

        if (pauses)
        {
            Press(SDL_SCANCODE_ESCAPE);
            REQUIRE(MCPauseScreen::Shows());

            for (int32_t frame = 0; frame < PausedFrames; ++frame)
            {
                MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
            }
        }

        REQUIRE(MCMissionSave::Take().Write(PathOf(names[which])));

        if (pauses)
        {
            Resume();
        }

        phases[which] = ClockPhase();
        listed[which] = Listings();
        turns[which] = Play(Before, After);
    };

    saveAndPlay(0);
    EndAndLeave(Won);
    FinishChange();
    REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    REQUIRE_EQ(GlobalLog()->CurrentMission, 1);
    REQUIRE(MCRemadeTest::CrewAndDeploy("the second mission") > 0);
    MCTestGame::ParkCursor();
    Mission()->RequestScenario(Mission()->Scenarios[1]);
    REQUIRE(MCTestGame::CampaignScenarioStarts());
    saveAndPlay(1);
    CHECK(turns[0] != turns[1]);
    MCSaves::Game().Refresh();

    struct MCTry
    {
        size_t Which = 0;
        bool WaitsPaused = false;
        bool Plays = true;
    };

    // The last two with nothing played between: loaded over a battle that never ran.
    constexpr std::array<MCTry, 6> Tries = {MCTry{.Which = 0},
                                            {.Which = 1, .WaitsPaused = true},
                                            {.Which = 1},
                                            {.Which = 0, .WaitsPaused = true},
                                            {.Which = 1, .Plays = false},
                                            {.Which = 0}};

    for (const MCTry& attempt : Tries)
    {
        LoadAsAPlayer(names[attempt.Which]);

        if (!attempt.Plays)
        {
            continue;
        }

        const MCTestGame::MCPartHashes loaded = MCTestGame::PartHashes();

        for (int32_t frame = 0; attempt.WaitsPaused && frame < PausedFrames; ++frame)
        {
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        }

        CHECK(MCTestGame::PartHashes() == loaded);
        Resume();
        MoveClockTo(phases[attempt.Which]);
        ShowDifferences(listed[attempt.Which], Listings());
        const std::string again = Play(Before, After);
        MCTest::Scope scope(std::format("{}{}", names[attempt.Which], attempt.WaitsPaused ? ", paused a minute" : ""));
        ShowFirstDifference(names[attempt.Which], turns[attempt.Which], again);
        CHECK(again == turns[attempt.Which]);
    }
}

/// <summary>
/// Port-only (Redux HD 0.9.1): QUICK LOAD of another mission's quick save asks first, as the pause menu's LOAD does, from
/// the battle and its pause menu: CANCEL leaves the battle as it was, LOAD goes to the quick save, playing on; one of the
/// mission played loads at once.
/// </summary>
TEST_CASE_ISOLATED("game: F8 asks before it leaves the mission for another mission's quick save")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::string first = Mission()->Launch()->get().Scenario;
    static_cast<void>(Play(0, SavedAfter));
    const int32_t savedTurn = Turn;
    MCQuickSave::Save();
    REQUIRE(MCQuickSave::Finish());
    EndAndLeave(Won);
    FinishChange();
    REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    REQUIRE(MCRemadeTest::CrewAndDeploy("the second mission") > 0);
    MCTestGame::ParkCursor();
    Mission()->RequestScenario(Mission()->Scenarios[1]);
    REQUIRE(MCTestGame::CampaignScenarioStarts());
    const std::string second = Mission()->Launch()->get().Scenario;
    REQUIRE(second != first);
    static_cast<void>(Play(0, SavedAfter));
    const auto dialog = []
    {
        std::shared_ptr<MCRmlDialog> shown = MCRemadeTest::OnTop<MCRmlDialog>(MCRemadeTest::MCLayer::Mission);
        REQUIRE(shown != nullptr);
        return shown;
    };

    for (const bool fromPause : {false, true})
    {
        MCTest::Scope scope(fromPause ? "from the pause menu" : "from the battle");

        if (fromPause)
        {
            Press(SDL_SCANCODE_ESCAPE);
            REQUIRE(MCPauseScreen::Shows());
        }

        // From the battle, the keys held as F8 goes are let go under the question, which their release goes to.
        const std::shared_ptr<MCTacticalInterface> tactical = TacticalInterface();
        REQUIRE(tactical != nullptr);

        if (!fromPause)
        {
            MCScreenInput::RealKeyEvent(SDL_SCANCODE_UP, true, SDL_KMOD_NONE);
            REQUIRE(tactical->ScrollDirection >= 0);
            // And a forced order's key (Ctrl, LAPTOP's Ctrl+L) held, as its key down leaves it.
            tactical->ForcingOrder = true;
            tactical->ForcedOrder = MCForcedOrder::Move;
        }

        const int32_t turn = Turn;
        Press(SDL_SCANCODE_F8);
        CHECK(!MCScreenChange::Running());
        CHECK(GamePaused);
        CHECK_EQ(tactical->ScrollDirection, -1);
        CHECK(std::ranges::none_of(tactical->ScrollKeysHeld, std::identity{}));
        CHECK(!tactical->ForcingOrder);
        CHECK(tactical->ForcedOrder == MCForcedOrder::None);

        if (!fromPause)
        {
            MCScreenInput::RealKeyEvent(SDL_SCANCODE_UP, false, SDL_KMOD_NONE);
        }

        CHECK_EQ(MCRemadeTest::Words(*dialog(), "heading"), std::string(MCSavesMenu::LeaveQuestion));
        const std::string says = MCRemadeTest::Words(*dialog(), "say");
        MCTest::Scope saying(says);
        CHECK(says.starts_with("Operation 1, Mission 1: "));
        CHECK(says.contains("into the mission"));
        CHECK_EQ(MCRemadeTest::Words(*dialog(), "main"), std::string(MCSavesMenu::LoadWord));
        CHECK_EQ(MCRemadeTest::Words(*dialog(), "other"), std::string(MCMenuScreens::CancelWord));
        // (Drawn in the next frame; the battle stands still.)
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        MCScreenInput::SaveWindowShot(std::format("quick_load_asks_{}", fromPause ? "from_pause" : "from_battle"));

        // Pressed again, the question stands as it is.
        Press(SDL_SCANCODE_F8);
        CHECK(!MCScreenChange::Running());
        dialog()->PressOther();
        CHECK(MCRemadeTest::OnTop<MCRmlDialog>(MCRemadeTest::MCLayer::Mission) == nullptr);
        CHECK_EQ(Mission()->Launch()->get().Scenario, second);
        CHECK_EQ(Turn, turn);
        CHECK_EQ(GamePaused, fromPause);
        CHECK_EQ(MCPauseScreen::Shows(), fromPause);
        CHECK_EQ(tactical->ScrollDirection, -1);

        if (fromPause)
        {
            Resume();
        }

        CHECK(!GamePaused);
    }

    Press(SDL_SCANCODE_F8);
    dialog()->PressMain();
    ComesInPlayingOn();
    CHECK_EQ(Mission()->Launch()->get().Scenario, first);
    CHECK_EQ(Turn, savedTurn);

    // The mission played's own: at once.
    static_cast<void>(Play(SavedAfter, PlayedOn));
    Press(SDL_SCANCODE_F8);
    ComesInPlayingOn();
    CHECK_EQ(Turn, savedTurn);
}

/// <summary>
/// Port-only (Redux HD 0.9.1; the Astra review of fixes-091): QUICK LOAD's own mission is the battle's place in its
/// campaign, not its scenario alone: a campaign may list one scenario twice (MCFanCampaign::MissionNow), and F8 in the
/// later asks before it loads the earlier.
/// </summary>
TEST_CASE("save: F8's own mission is its place in the campaign, not its scenario alone")
{
    MCMissionLaunch launch;
    launch.Scenario = "mis0103";
    launch.Mission = 4;
    launch.Operation = 1;
    launch.Number = 3;
    const MCSaves::MCSettings made{.MissionNumber = launch.Mission,
                                   .InMission =
                                       MCSaves::MCInMission{.Scenario = launch.Scenario, .Operation = 1, .Number = 3}};
    CHECK(MCQuickSave::MadeIn(made, launch));

    // The same scenario listed again, at the same operation and number (its mission file's), earlier in the campaign.
    MCSaves::MCSettings earlier = made;
    earlier.MissionNumber = 2;
    CHECK(!MCQuickSave::MadeIn(earlier, launch));
    MCSaves::MCSettings otherScenario = made;
    otherScenario.InMission->Scenario = "mis0104";
    CHECK(!MCQuickSave::MadeIn(otherScenario, launch));
    MCSaves::MCSettings betweenMissions = made;
    betweenMissions.InMission.reset();
    CHECK(!MCQuickSave::MadeIn(betweenMissions, launch));

    // A single mission's: its own file.
    launch.SoloFile = "sol0001";
    CHECK(!MCQuickSave::MadeIn(made, launch));
    MCSaves::MCSettings solo = made;
    solo.InMission->Solo = launch.SoloFile;
    CHECK(MCQuickSave::MadeIn(solo, launch));
}

/// <summary>
/// The pause menu's SAVE and LOAD: SAVE GAME's panel over the battle with the battle's name typed, written and back to
/// the pause; LOAD the campaign's saves, asking before it leaves the mission, into a battle's save or a briefing's.
/// </summary>
TEST_CASE_ISOLATED("game: the pause menu's SAVE writes the battle by name and its LOAD asks, then goes to any save")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    using MCRemadeTest::OnTop;
    constexpr auto Battle = MCRemadeTest::MCLayer::Mission;
    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    MCMainMenuModel::NewCampaign(MCSaves::MCCampaign::Original);
    FinishChange();
    REQUIRE(MCSaves::Game().Write("At the briefing") == MCSaves::MCWritten::Saved);
    const int32_t briefingPoints = ResourcePoints;
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    const std::string battleName = MCSaves::BattleName(Mission()->Launch()->get(), ScenarioTime);
    REQUIRE(MCSaves::CanName(battleName));
    CHECK(battleName.starts_with("M1 "));
    CHECK(battleName.size() <= MCSaves::MostNameLength);

    const auto shot = [](const std::string& name)
    {
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        MCScreenInput::SaveWindowShot(name);
    };

    const auto openFromPause = [](const char* button) -> std::shared_ptr<MCSavesScreen>
    {
        if (!MCPauseScreen::Shows())
        {
            Press(SDL_SCANCODE_ESCAPE);
        }

        const std::shared_ptr<MCPauseScreen> pause = OnTop<MCPauseScreen>(Battle);
        REQUIRE(pause != nullptr);
        REQUIRE(MCRemadeTest::Visible(*pause, button));
        REQUIRE(MCRemadeTest::Press(*pause, button));
        REQUIRE(WaitFor([] { return !MCSaves::Game().Looking(); }));
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        std::shared_ptr<MCSavesScreen> saves = OnTop<MCSavesScreen>(Battle);
        REQUIRE(saves != nullptr);
        CHECK(MCPauseScreen::Shows());
        CHECK(GamePaused);
        return saves;
    };

    const auto dialog = []
    {
        std::shared_ptr<MCSavesDialog> shown = OnTop<MCSavesDialog>(Battle);
        REQUIRE(shown != nullptr);
        return shown;
    };

    const auto written = [&dialog](const MCSavesScreen& saves)
    {
        REQUIRE(WaitFor([&saves] { return !saves.Writing(); }));
        CHECK_EQ(dialog()->Saying().Question, std::string(MCSavesMenu::SavedText));
        dialog()->Answer();
        // The pause again, the battle still waiting.
        REQUIRE(OnTop<MCPauseScreen>(Battle) != nullptr);
        CHECK(GamePaused);
    };

    // SAVE: the battle's name typed, "This save" its page.
    const MCTestGame::MCPartHashes battle = MCTestGame::PartHashes();
    const int32_t savedTurn = Turn;
    {
        Press(SDL_SCANCODE_ESCAPE);
        shot("pause_with_save");
        const std::shared_ptr<MCSavesScreen> save = openFromPause("save");
        CHECK_EQ(save->Name(), battleName);
        CHECK_EQ(save->Picked(), -1);
        CHECK_EQ(MCRemadeTest::Words(*save, "pick-heading"), Mission()->Launch()->get().Title);
        shot("save_in_battle");
        save->PressMain();
        written(*save);
        CHECK(std::filesystem::exists(PathOf(battleName)));
    }

    // Picked, it's written over, asked first.
    {
        const std::shared_ptr<MCSavesScreen> save = openFromPause("save");
        const auto row = std::ranges::find(save->Saves(), battleName);
        REQUIRE(row != save->Saves().end());
        save->Pick(static_cast<int>(row - save->Saves().begin()));
        save->PressMain();
        CHECK_EQ(dialog()->Saying().Question, std::string(MCSavesMenu::OverwriteQuestion));
        shot("overwrite_in_battle");
        dialog()->Answer();
        written(*save);
    }

    // BACK, and Escape: the pause.
    for (const bool key : {false, true})
    {
        const std::shared_ptr<MCSavesScreen> load = openFromPause("load");

        if (key)
        {
            Press(SDL_SCANCODE_ESCAPE);
        }
        else
        {
            REQUIRE(MCRemadeTest::Press(*load, "back"));
        }

        CHECK(OnTop<MCPauseScreen>(Battle) != nullptr);
    }

    CHECK(MCTestGame::PartHashes() == battle);
    Resume();
    static_cast<void>(Play(SavedAfter, 30));

    // LOAD: the newest picked; asked, CANCEL keeps the battle, LOAD goes to the save's, paused.
    const auto loadNamed = [&](const std::string& name)
    {
        const std::shared_ptr<MCSavesScreen> load = openFromPause("load");
        CHECK(load->Choices().empty());
        const auto row = std::ranges::find(load->Saves(), name);
        REQUIRE(row != load->Saves().end());
        load->Pick(static_cast<int>(row - load->Saves().begin()));
        shot("load_in_battle");
        load->PressMain();
        CHECK_EQ(dialog()->Saying().Question, std::string(MCSavesMenu::LeaveQuestion));
        shot("leave_this_mission");
    };

    loadNamed(battleName);
    REQUIRE(MCRemadeTest::Press(*dialog(), "cancel"));
    CHECK(!MCScreenChange::Running());
    CHECK(Turn > savedTurn);
    Press(SDL_SCANCODE_ESCAPE);
    loadNamed(battleName);
    dialog()->Answer();
    ComesInPaused();
    CHECK_EQ(Turn, savedTurn);
    CHECK(MCTestGame::PartHashes() == battle);
    Resume();
    static_cast<void>(Play(SavedAfter, 15));

    // A save made at a briefing: there, its campaign as it was.
    loadNamed("At the briefing");
    dialog()->Answer();
    FinishChange();
    CHECK(Scenario() == nullptr);
    REQUIRE(MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing));
    CHECK_EQ(GlobalLog()->CurrentMission, 0);
    CHECK_EQ(ResourcePoints, briefingPoints);
    CHECK(!GamePaused);

    // And from there a mission starts and ends as ever.
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, 15));
    EndAndLeave(Won);
    FinishChange();
    CHECK_EQ(GlobalLog()->CurrentMission, 1);
}

namespace
{
    /// <summary>A 'Mech and a MechWarrior of the stores', by their files.</summary>
    constexpr std::string_view BoughtMech = "PM206100";
    constexpr std::string_view BoughtPilot = "PMW00074";

    /// <summary>The units the player has in the battle, with their pilots.</summary>
    std::string ForceText()
    {
        std::string text;

        for (const std::shared_ptr<MCMoverGroup>& group : HomeCommander()->Groups)
        {
            for (const std::shared_ptr<MCMover>& unit :
                 group != nullptr ? group->GetMovers() : std::vector<std::shared_ptr<MCMover>>())
            {
                const std::shared_ptr<MCMechWarrior> pilot = unit->GetPilot();
                text += std::format("{} {}\n", unit->PartId, pilot != nullptr ? pilot->Callsign : std::string());
            }
        }

        return text;
    }

    /// <summary>The battle lost, its results' RETRY pressed: the mission from its start, with the force it was launched with.</summary>
    void LoseAndRetry(const std::string& force)
    {
        ScenarioResult = Lost;
        Mission()->EndScenarioRequested = -1;
        REQUIRE(WaitFor([] { return Mission()->ResultsUp() && !MCScreenChange::Running(); }));
        REQUIRE(Mission()->CanRetry());
        Mission()->Retry();
        REQUIRE(MCTestGame::CampaignScenarioStarts());
        CHECK(Turn < static_cast<uint32_t>(SavedAfter));
        CHECK_EQ(ForceText(), force);
        CHECK(!GamePaused);
    }
}

/// <summary>
/// Saving in a mission is single player's alone: with a session up, a match's or co-op's, the battle can't be saved, its
/// quick keys do nothing and the pause menu has no SAVE or LOAD.
/// </summary>
TEST_CASE_ISOLATED("game: a battle of a match or of co-op offers no save and no load")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Places = 3;
    const MCTestGame::SaveGameCleanup cleanup;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::StartCampaignMission());
    static_cast<void>(Play(0, SavedAfter));
    // The pause menu opened, its SAVE and LOAD looked for, and closed (no frame of the game runs with the session up).
    const auto offers = [](bool wanted)
    {
        MCPauseScreen::OpenOverMission();
        const std::shared_ptr<MCPauseScreen> pause = MCRemadeTest::OnTop<MCPauseScreen>(MCRemadeTest::MCLayer::Mission);
        REQUIRE(pause != nullptr);
        CHECK_EQ(MCRemadeTest::Visible(*pause, "save"), wanted);
        CHECK_EQ(MCRemadeTest::Visible(*pause, "load"), wanted);
        pause->Resume();
    };

    CHECK(MCMissionSave::CanSave());
    offers(true);

    const std::shared_ptr<MCMultiPlayer> game = MCTestGuest::HostMatch("29571", "BOB", "NOSAVES", Places);
    REQUIRE(game != nullptr);

    for (const uint32_t rules : {uint32_t{MCMatchFeature::Coop}, uint32_t{0}})
    {
        MCTest::Scope scope(rules != 0 ? "co-op" : "a match");
        MCSetMatchFeaturesInForce(rules);
        CHECK(!MCMissionSave::CanSave());
        CHECK_EQ(MCQuickSave::Slot(), std::string());
        MCQuickSave::Save();
        MCQuickSave::Finish();
        CHECK(!std::filesystem::exists(QuickSaveFile()));
        MCQuickSave::Load();
        CHECK(!MCScreenChange::Running());
        offers(false);
    }

    MCSetMatchFeaturesInForce(0);
}

/// <summary>
/// A battle loaded from a save and lost gives RETRY as any other: the mission from its start with the force it was
/// launched with, never from the save; and REPLAY MISSION its briefing, the campaign as it was.
/// </summary>
TEST_CASE_ISOLATED("game: a loaded battle that is lost gives RETRY from the mission's start")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    REQUIRE(MCTestGame::StartCampaignMission());
    const std::string force = ForceText();
    CHECK(!force.empty());
    static_cast<void>(Play(0, SavedAfter));
    REQUIRE(MCMissionSave::Take().Write(PathOf("Retried")));
    MCSaves::Game().Refresh();
    LoadAsAPlayer("Retried");
    Resume();
    static_cast<void>(Play(SavedAfter, 15));
    LoseAndRetry(force);
    EndAndLeave(Lost);
    CHECK_EQ(GlobalLog()->CurrentMission, 0);
    CHECK_EQ(GlobalLog()->ForceMechList->Mechs.size(), NewCampaignMechs);
}

namespace
{
    /// <summary>A hit on everything of one side that can be destroyed: its units, its turrets and its buildings.</summary>
    void HitAllOf(const MCTeam& side)
    {
        constexpr float Damage = 40.0f;

        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject> object : *list)
            {
                const auto thing = std::static_pointer_cast<MCGameObject>(object);

                if (thing->GetAlignment() == side.Alignment && thing->IsDestroyed() == 0)
                {
                    MCWeaponShotInfo shot;
                    shot.Init(nullptr, -1, Damage, 0, 0.0f);
                    thing->HandleWeaponHit(shot, 0);
                }
            }
        }
    }

    /// <summary>
    /// The battle fought to its end, every unit and building of one side hit turn after turn until the mission's own
    /// script ends it: how it ended, and the campaign after its results.
    /// </summary>
    std::string FoughtToTheEnd(bool won)
    {
        constexpr int32_t MostTurns = 3000;
        const std::shared_ptr<MCTeam> loser = won ? MCBusyBattle::EnemyTeam() : HomeTeam();
        int32_t turns = 0;

        for (; turns < MostTurns && ScenarioResult == 0; ++turns)
        {
            HitAllOf(*loser);
            MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
        }

        const uint32_t result = ScenarioResult;
        std::string ended = std::format("result {} at turn {}\n", result, Turn);
        const MCObjectiveList& objectives = Scenario()->Objectives;

        for (int32_t at = 0; at < objectives.Count(); ++at)
        {
            ended += std::format("objective {}: {}\n", at + 1, objectives.Status(at));
        }

        std::cout << "  " << ended;
        CHECK_EQ(result == Won, won);
        REQUIRE(WaitFor([] { return Mission()->State == MCMissionState::Results && Mission()->ResultsUp(); }));
        Mission()->LeaveResults();
        REQUIRE(WaitFor([] { return !Mission()->ResultsUp() && !MCScreenChange::Running(); }));
        return ended + CampaignText();
    }

    /// <summary>
    /// A battle ended by its own script, then loaded from its save and fought the same: the same end, the same campaign
    /// after it. The player has changed the difficulty meanwhile: the battle keeps the one it was saved with.
    /// </summary>
    void EndsTheSame(bool won)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        constexpr int32_t Easy = 0;
        constexpr int32_t Hard = 2;
        const std::string name = won ? "Won" : "Lost";
        std::optional<MCTestGame::PinnedSaves> pinned;
        REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
        const int32_t own = std::exchange(GameDifficulty, Easy);
        REQUIRE(MCTestGame::StartCampaignMission());
        static_cast<void>(Play(0, SavedAfter));
        REQUIRE(MCMissionSave::Take().Write(PathOf(name)));
        const std::string unbroken = FoughtToTheEnd(won);
        MCSaves::Game().Refresh();
        GameDifficulty = Hard;
        LoadAsAPlayer(name);
        CHECK_EQ(MCPlayedSettings::Of(GameDifficulty), Easy);
        Resume();
        const std::string loaded = FoughtToTheEnd(won);
        ShowFirstDifference("its end and the campaign after", unbroken, loaded);
        CHECK(loaded == unbroken);
        // The mission over, the player's own difficulty plays again.
        CHECK_EQ(MCPlayedSettings::Of(GameDifficulty), Hard);
        GameDifficulty = own;
    }
}

TEST_CASE_ISOLATED("game: a loaded battle won by its own orders leaves the campaign the unbroken one does")
{
    EndsTheSame(true);
}

TEST_CASE_ISOLATED("game: a loaded battle lost by its own orders leaves the campaign the unbroken one does")
{
    EndsTheSame(false);
}

/// <summary>
/// A single mission's battle, saved: SOLO MISSIONS has LOAD for that mission alone, which opens LOAD GAME on its save,
/// the force's place marked on the map; the battle goes on the same, its RETRY starts it again, and won, the mission
/// is marked so. No campaign's LOAD or CONTINUE offers it.
/// </summary>
TEST_CASE_ISOLATED("game: a single mission's battle is saved, and loaded from SOLO MISSIONS' LOAD")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    std::optional<MCTestGame::PinnedSaves> pinned;
    REQUIRE(MCTestGame::StartLogistics([&pinned] { pinned.emplace(); }));
    const auto toSolos = []
    {
        MCSoloMenu::Open();
        REQUIRE(WaitFor([] { return MCTestGuest::OnSolo() && !MCSoloMissions::Game().Looking(); }));
        MCTestGame::RunFrame(MCBusyBattle::TurnSeconds);
    };

    REQUIRE(WaitFor([] { return !MCScreenChange::Running(); }));
    toSolos();
    MCSoloScreen& solos = MCTestGuest::SoloScreen();
    REQUIRE(solos.Rows().size() > 1);
    CHECK(!solos.HasSaves());
    solos.PressMain();
    REQUIRE(WaitFor([] { return MCMenuScreens::CampaignOn(MCMenuScreens::MCCampaignPage::Briefing); }));
    FinishChange();
    // A single mission of 1998's starts with no force: one bought, as a player would.
    REQUIRE(GlobalLog()->MechList->AddMech(BoughtMech, false, false, true) != nullptr);
    REQUIRE(GlobalLog()->WarriorList->AddWarrior(BoughtPilot, false) >= 0);
    REQUIRE(MCRemadeTest::CrewAndDeploy("solo") > 0);
    Mission()->RequestScenario(Mission()->Scenarios[static_cast<size_t>(Mission()->CurrentScenario)]);
    REQUIRE(MCTestGame::CampaignScenarioStarts());
    const std::string force = ForceText();
    static_cast<void>(Play(0, SavedAfter));
    const std::optional<MCMapPlace> place = MCMissionSave::ForcePlace();
    REQUIRE(place.has_value());
    const uint64_t phase = ClockPhase();
    const int32_t savedTurn = Turn;
    MCQuickSave::Save();
    MCQuickSave::Finish();
    const std::string on = Play(SavedAfter, PlayedOn);
    EndAndLeave(Won);
    REQUIRE(WaitFor([] { return MCTestGuest::OnSolo(); }));

    // CONTINUE names the mission, which has no place in a campaign.
    const std::string mission = solos.Rows().front().Mission;
    CHECK_EQ(MCMainMenuModel::Choices().ContinueLine, std::format("Solo mission · {}", mission));

    // LOAD for the mission saved, and for no other.
    CHECK(solos.HasSaves());
    MCScreenInput::SaveWindowShot("solo_with_load");
    solos.Pick(1);
    CHECK(!solos.HasSaves());
    solos.Pick(0);
    CHECK(solos.HasSaves());
    solos.PressLoad();
    FinishChange();
    REQUIRE(MCSavesMenu::Screen().has_value());
    MCSavesScreen& load = MCSavesMenu::Screen()->get();
    REQUIRE_EQ(load.Rows().size(), size_t{1});
    CHECK_EQ(load.Picked(), 0);
    REQUIRE(WaitFor([&load] { return load.ForceShown().has_value(); }));
    CHECK(std::abs(load.ForceShown()->X - place->X) < 0.001f);
    CHECK(std::abs(load.ForceShown()->Y - place->Y) < 0.001f);
    MCScreenInput::SaveWindowShot("load_game_solo");
    load.PressMain();
    ComesInPaused();
    CHECK_EQ(Turn, savedTurn);
    Resume();
    MoveClockTo(phase);
    const std::string again = Play(SavedAfter, PlayedOn);
    CHECK(on == again);
    LoseAndRetry(force);
    EndAndLeave(Lost);
}
