// Port-only (Redux HD): a campaign of the map maker's own missions (mission/MCCampaignSource.h), from its text to its last
// mission: checked, built and packed by the map command, added to a game, and played from CAMPAIGNS with one company.
// Built as MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"
#include "EditorTestFiles.h"
#include "MCTestMenus.h"

#include "../../MCEditor/DaoDatabase.h"
#include "../../MCEditor/MapCommand.h"
#include "../../MCEditor/MapDelete.h"

#include "gui/MCScreenChange.h"
#include "logistics/MCAddedMaps.h"
#include "logistics/MCCampaignMenu.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMainMenuModel.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCPlanningActions.h"
#include "logistics/MCSaves.h"
#include "logistics/MCSavesMenu.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCFanCampaign.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogistics.h"
#include "mission/MCMission.h"
#include "object/MCForces.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <source_location>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

// The game's planet (ai/MCMoveGeometry.h): the name is the editor's own here (portable/PortableNames.h).
#undef CurPlanet
extern int32_t CurPlanet;

namespace
{
    using namespace MCEditorPlay;
    using namespace MCEditorTestFiles;

    constexpr int Done = 0;
    constexpr int HasMistakes = 1;
    constexpr int NotRun = 2;
    constexpr std::string_view Group = "mc_campaign_play_tests";
    constexpr float FrameSeconds = 1.0f / FramesPerSecond;
    /// <summary>Forty seconds: a mission's end and its results' fade in, or a way out of them.</summary>
    constexpr int32_t MostFrames = 600;

    /// <summary>Two missions on flat ground, each with a force: the second's is left out of a campaign.</summary>
    constexpr std::string_view Patrol = R"({
  "format": 1,
  "kind": "solo",
  "title": "The Patrol",
  "drop zones": [[150, 150]],
  "settings": { "resource points": 45000, "drop weight": 200 },
  "force": {
    "units": [
      { "type": "Mad Cat W" },
      { "type": "Commando A", "equipment": { "Laser": 1, "Machine Gun": 2 } }
    ],
    "pilots": ["Hawk", "Siren"]
  },
  "units": {
    "guard": { "type": "Armored Car", "at": [185, 150], "side": "enemy", "orders": { "do": "sentry" } }
  },
  "objectives": [{ "do": "destroy all enemies", "description": "Destroy the guard", "reward": 7500 }]
})";
    constexpr std::string_view River = R"({
  "format": 1,
  "kind": "solo",
  "title": "The River",
  "drop zones": [[120, 150]],
  "settings": { "resource points": 1000, "drop weight": 300 },
  "force": { "units": [{ "type": "Uller W" }], "pilots": ["Ronin"] },
  "units": {
    "keeper": { "type": "Armored Car", "at": [175, 150], "side": "enemy", "orders": { "do": "sentry" } }
  },
  "objectives": [{ "do": "destroy all enemies", "description": "Destroy the keeper", "reward": 2500 }]
})";
    /// <summary>A third, for the campaign the game plays: its middle one.</summary>
    constexpr std::string_view Ridge = R"({
  "format": 1,
  "kind": "solo",
  "title": "The Ridge",
  "drop zones": [[150, 120]],
  "settings": { "drop weight": 200 },
  "units": {
    "lookout": { "type": "Armored Car", "at": [150, 175], "side": "enemy", "orders": { "do": "sentry" } }
  },
  "objectives": [{ "do": "destroy all enemies", "description": "Destroy the lookout", "reward": 4000 }]
})";
    constexpr std::string_view LongFrontier = R"({
  "format": 1,
  "name": "Frontier Days",
  "summary": "Two days on the border, with one company.",
  "missions": ["patrol", ["ridge", "river"]],
  "operations": ["Border", "Crossing"]
})";
    constexpr std::string_view Frontier = R"({
  "format": 1,
  "name": "Frontier Days",
  "summary": "Two days on the border, with one company.",
  "missions": ["patrol", ["river"]],
  "operations": ["Border", "Crossing"]
})";

    /// <summary>What a command said, and its exit code.</summary>
    struct Ran
    {
        int Code = NotRun;
        std::string Text;
    };

    Ran Run(const std::vector<std::string>& arguments)
    {
        std::ostringstream out;
        const int code = runMapCommand(arguments, out);
        return {.Code = code, .Text = out.str()};
    }

    bool Has(std::string_view text, std::string_view part)
    {
        return text.contains(part);
    }

    std::filesystem::path CampaignText(const MCEditorTestGame& game, std::string_view name)
    {
        return game.DataFolder() / "Missions" / std::format("{}.campaign.json", name);
    }

    /// <summary>The maps of both missions and their texts, not built, and the campaign's.</summary>
    void MakeFrontier(const MCEditorTestGame& game)
    {
        // The second on the other tile set, Cermak's.
        for (const auto& [name, ground, text] :
             {std::tuple{"patrol", "grass", Patrol}, std::tuple{"river", "sand", River}})
        {
            REQUIRE_EQ(Run({"new", name, "--solo", "--ground", ground}).Code, Done);
            WriteBytes(game.TextPath(name), text);
        }

        WriteBytes(CampaignText(game, "frontier"), Frontier);
    }

    void RunUntil(const std::function<bool()>& isDone, std::source_location from = std::source_location::current())
    {
        for (int32_t frame = 0; frame < MostFrames && !isDone(); frame++)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }

        if (!isDone())
        {
            FAIL(std::format("What line {} waits for never came.", from.line()));
        }
    }

    /// <summary>
    /// The mission whose briefing shows begun with all the company has: its 'Mechs in the force, a pilot in each that
    /// hasn't one, and all of them dropped.
    /// </summary>
    void Drop()
    {
        REQUIRE(MCCampaignMenu::Shown());
        {
            // Pinned only for the set-up: starting the scenario takes logistics down.
            const std::shared_ptr<MCLogistics> logistics = GlobalLog();

            for (std::shared_ptr<MCLogMech> mech; logistics->MechList->GetMechInfo(0, mech) == 0;)
            {
                REQUIRE(MCMechBay::JoinForce(*mech));
            }

            REQUIRE(!logistics->ForceMechList->Mechs.empty());

            for (const std::shared_ptr<MCLogMech>& mech : logistics->ForceMechList->Mechs)
            {
                if (mech->PilotIndex < 0)
                {
                    REQUIRE(!logistics->WarriorList->Warriors.empty());
                    REQUIRE(
                        MCPlanningActions::BoardPilot(*logistics->WarriorList->Warriors.front(), *mech).has_value());
                }
            }

            const std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
            CHECK_EQ(ready.size(), logistics->ForceMechList->Mechs.size());

            for (const std::shared_ptr<MCLogPart>& unit : ready)
            {
                REQUIRE(MCDeploy::Lift(*unit) == MCDeploy::MCRefusal::None);
                REQUIRE(MCDeploy::Send(*unit, std::nullopt) == MCDeploy::MCRefusal::None);
            }
        }

        REQUIRE(MCDeploy::CanBegin());
        static_cast<void>(MCDeploy::Begin());
        REQUIRE(MCTestGame::CampaignScenarioStarts());
    }

    /// <summary>The store's lines of the company's books: what there is to buy, and for how much.</summary>
    std::string StoreIn(std::string_view books)
    {
        return std::string(books.substr((std::min)(books.find("store"), books.size())));
    }

    /// <summary>The mission under way won as a player wins it: every enemy destroyed. Its results are up then.</summary>
    void Win()
    {
        for (const std::weak_ptr<MCMover>& entry : MoverRoster)
        {
            if (const std::shared_ptr<MCMover> unit = entry.lock(); unit != nullptr && unit->GetTeam() != HomeTeam())
            {
                Destroy(unit);
            }
        }

        RunUntil([] { return Mission()->State == MCMissionState::Results && Mission()->ResultsUp(); });
    }

    /// <summary>The results left by their main button, to the screen after them.</summary>
    void LeaveResults()
    {
        Mission()->LeaveResults();
        RunUntil([] { return !Mission()->ResultsUp() && !MCScreenChange::Running(); });
    }

    void PressMain(const char* id)
    {
        MCTestGuest::ClickOn(MCMainPanel::Main, id);
        REQUIRE(MCTestGame::FinishChanges());
    }

    /// <summary>LOAD GAME opened on campaign <paramref name="id"/>'s saves, and the one called <paramref name="name"/> loaded.</summary>
    void LoadGame(std::string_view name, const std::string& id)
    {
        MCSavesMenu::OpenLoad(MCSaves::MCCampaign::Original, id);
        REQUIRE(MCTestGame::FinishChanges());
        const MCOptionalRef<MCSavesScreen> screen = MCSavesMenu::Screen();
        REQUIRE(screen.has_value());
        const std::vector<std::string>& names = screen->get().Saves();
        const auto found = std::ranges::find(names, name);
        REQUIRE(found != names.end());
        CHECK_EQ(screen->get().PickedPackage(), std::optional(id));
        screen->get().Pick(static_cast<int>(found - names.begin()));
        screen->get().PressMain();
        REQUIRE(MCTestGame::FinishChanges());
    }

    /// <summary>The row of CAMPAIGNS called <paramref name="name"/>; none when it hasn't one.</summary>
    std::optional<MCMainMenuModel::MCCampaignEntry> RowOf(std::string_view name)
    {
        MCSaves::Game().Refresh();
        const std::vector<MCMainMenuModel::MCCampaignEntry> rows = MCMainMenuModel::Campaigns().Campaigns;
        const auto row = std::ranges::find(rows, name, &MCMainMenuModel::MCCampaignEntry::Name);
        return row != rows.end() ? std::optional(*row) : std::nullopt;
    }
}

TEST_CASE("Map command: a campaign's mission is refused once a script its units run is gone, built or not")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame maker("campaign-script");
    maker.TakeMapArchive();
    maker.TakeUnitArchive();
    MakeFrontier(maker);
    std::string scripted(Patrol);
    constexpr std::string_view Orders = R"("orders": { "do": "sentry" })";
    scripted.replace(scripted.find(Orders), Orders.size(), R"("script": "lookout")");
    WriteBytes(maker.TextPath("patrol"), scripted);
    const std::filesystem::path script = maker.DataFolder() / "Missions" / "Warriors" / "lookout.abl";
    WriteBytes(script, "module lookout : integer;\n");
    REQUIRE_EQ(Run({"campaign", "frontier", "--build"}).Code, Done);
    CHECK_EQ(Run({"campaign", "frontier"}).Code, Done);
    std::filesystem::remove(script);

    for (const std::vector<std::string>& check :
         {std::vector<std::string>{"campaign", "frontier"}, {"campaign", "frontier", "--build"}})
    {
        const Ran gone = Run(check);
        CHECK_EQ(gone.Code, HasMistakes);
        CHECK(gone.Text.starts_with("frontier: 1 mistake.\n  frontier.campaign.json, line 5: a unit of patrol runs the "
                                    "script \"lookout\", which isn't in Data/Missions/Warriors\n"));
    }
}

TEST_CASE(
    "Map command: a campaign is checked with its missions, built, packed and added, and its mistakes told by line")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCScratchFolder sent(Group, "sent");
    const std::filesystem::path package = sent.Path() / "frontier.mcgmap";
    {
        const MCEditorTestGame maker("campaign-maker");
        maker.TakeMapArchive();
        maker.TakeUnitArchive();
        CHECK(Run({"campaign", "frontier"})
                  .Text.starts_with("There is no campaign called frontier. Its text is "
                                    "Data/Missions/frontier.campaign.json, at its smallest:\n"));
        MakeFrontier(maker);

        // Each line's mistake, and what to do about it.
        const Ran unbuilt = Run({"campaign", "frontier", "--check"});
        CHECK_EQ(unbuilt.Code, HasMistakes);
        CHECK_EQ(
            unbuilt.Text,
            "frontier: 2 mistakes.\n"
            "  frontier.campaign.json, line 5: patrol hasn't been built yet: --map build patrol writes the files the "
            "game plays. --map campaign frontier --build builds every mission that needs it.\n"
            "  frontier.campaign.json, line 5: river hasn't been built yet: --map build river writes the files the "
            "game plays. --map campaign frontier --build builds every mission that needs it.\n");
        CHECK(Has(Run({"pack", "frontier", "--author", "Wren"}).Text, "Nothing was written.\n"));

        REQUIRE_EQ(Run({"new", "yard"}).Code, Done);
        WriteBytes(CampaignText(maker, "wrong"), "{\n\"format\": 1,\n\"name\": \"MechCommander\",\n\"missions\": [\n"
                                                 "\"yard\",\n\"rivr\",\n\"achilles\",\n\"patrol\",\n\"patrol\"]\n}");
        const Ran wrong = Run({"campaign", "wrong"});
        CHECK_EQ(wrong.Code, HasMistakes);
        CHECK(wrong.Text.starts_with("wrong: 6 mistakes.\n"));
        CHECK(Has(wrong.Text, "line 3: the game has a campaign called MechCommander: give yours another name\n"));
        CHECK(Has(wrong.Text, "line 5: yard is a match map, and a campaign has single-player missions\n"));
        CHECK(Has(wrong.Text, "line 6: There is no map called rivr; did you mean river?\n"));
        CHECK(Has(wrong.Text,
                  "line 7: achilles isn't a mission of your own. Make a copy to put in a campaign: --map new "
                  "NAME --from achilles\n"));
        CHECK(Has(wrong.Text, "line 8: patrol hasn't been built yet"));

        // To play one, its first mission alone is looked at, as the campaign is.
        WriteBytes(CampaignText(maker, "yards"),
                   "{ \"format\": 1, \"name\": \"Yards\", \"missions\": [\"yard\", \"rivr\"] }");
        CHECK_EQ(Run({"play", "yards"}).Text,
                 "yards: 1 mistake.\n"
                 "  yards.campaign.json, line 1: yard is a match map, and a campaign has single-player missions\n");
        CHECK(Has(wrong.Text, "line 9: \"patrol\" is in the campaign twice: it's in line 8 too\n"));

        // A campaign's own name, beside a map's and the game's.
        WriteBytes(CampaignText(maker, "patrol"), Frontier);
        CHECK_EQ(Run({"campaign", "patrol"}).Text,
                 "patrol is a map's name too. Give the campaign's text another name.\n");
        std::filesystem::remove(CampaignText(maker, "patrol"));
        WriteBytes(CampaignText(maker, "achilles"), Frontier);
        CHECK_EQ(Run({"pack", "achilles", "--author", "Wren"}).Text,
                 "achilles is a map's name too. Give the campaign's text another name.\n");
        std::filesystem::remove(CampaignText(maker, "achilles"));

        const Ran built = Run({"campaign", "frontier", "--build"});
        CHECK_EQ(built.Code, Done);
        CHECK_EQ(built.Text, "Built patrol.\nBuilt river.\nfrontier: nothing wrong.\nFrontier Days, 2 missions:\n"
                             "  Operation 1, Border\n    1 patrol\n  Operation 2, Crossing\n    1 river\n"
                             "The campaign starts with patrol's force and shop. Those of river aren't used.\n"
                             "river is on the other tile set from patrol: the campaign's music and road speeds are "
                             "patrol's.\n");
        CHECK(Run({"campaign", "frontier", "--build"}).Text.starts_with("frontier: nothing wrong.\n"));

        // One whose script has gone isn't built, whatever else is there.
        REQUIRE(std::filesystem::remove(MCEditorTestGame::Found(maker.DataFolder() / "Missions" / "patrol.abl")));
        CHECK(Has(Run({"campaign", "frontier"}).Text, "line 5: patrol hasn't been built yet"));
        // To play it is refused as its first mission is.
        const Ran unplayed = Run({"play", "frontier", "--json"});
        CHECK_EQ(unplayed.Code, NotRun);
        CHECK_EQ(unplayed.Text, Run({"play", "patrol", "--json"}).Text);
        CHECK(Has(unplayed.Text, "\"error\": \"patrol hasn't been built yet"));
        CHECK(Run({"campaign", "frontier", "--build"}).Text.starts_with("Built patrol.\nfrontier: nothing wrong.\n"));

        // A file that can't be written is no mistake of the mission's: the command couldn't run, and says which.
        {
            using std::filesystem::perms;
            const std::filesystem::path objects = maker.TerrainFolder() / "patrol.obj";
            std::filesystem::last_write_time(maker.TextPath("patrol"),
                                             std::filesystem::file_time_type::clock::now() + std::chrono::minutes(1));
            std::filesystem::permissions(objects, perms::owner_write, std::filesystem::perm_options::remove);
            const Ran stopped = Run({"campaign", "frontier", "--build"});
            const nlohmann::json json =
                nlohmann::json::parse(Run({"campaign", "frontier", "--build", "--json"}).Text, nullptr, false);
            std::filesystem::permissions(objects, perms::owner_write, std::filesystem::perm_options::add);
            CHECK_EQ(stopped.Code, NotRun);
            CHECK(Has(stopped.Text, "line 5: patrol couldn't be built. Couldn't write "));
            CHECK(Has(stopped.Text, "patrol.obj."));
            CHECK(!Has(stopped.Text, "--map check"));
            REQUIRE(json.is_object());
            CHECK(Has(json.value("error", ""), "patrol.obj."));
        }

        CHECK(Run({"campaign", "frontier", "--build"}).Text.starts_with("Built patrol.\n"));

        // A mission left at a new one's drop weight pays for what the player's force doesn't weigh.
        REQUIRE_EQ(Run({"new", "ridge", "--solo"}).Code, Done);
        std::string unweighed(Ridge);
        constexpr std::string_view Settings = R"(  "settings": { "drop weight": 200 },)";
        unweighed.replace(unweighed.find(Settings), Settings.size(), "");
        WriteBytes(maker.TextPath("ridge"), unweighed);
        WriteBytes(CampaignText(maker, "heavy"),
                   R"({ "format": 1, "name": "Heavy Days", "missions": ["patrol", "ridge"] })");
        CHECK(Has(
            Run({"campaign", "heavy", "--build"}).Text,
            "ridge has a new mission's drop weight, 990 tons. The game pays for each ton the player doesn't use, so "
            "set it in each mission.\n"));

        // Called as a match map's, river, would be: another mission's.
        WriteBytes(maker.DataFolder() / "Missions" / "criver.txt", "Another's");
        CHECK_EQ(Run({"pack", "frontier"}).Text,
                 "Say who made the campaign: --author \"a name\". It's kept for its next packages.\n");
        const Ran packed = Run({"pack", "frontier", "--author", "Wren", "--out", package.string()});
        CHECK_EQ(packed.Code, Done);
        CHECK(Has(packed.Text, "frontier 1, Frontier Days by Wren, a campaign, "));
        CHECK(Has(Run({"pack", "frontier", "--out", package.string()}).Text, "frontier 2, Frontier Days by Wren"));

        // No map takes its name, and one that has it from before doesn't take what its packages are known by with it.
        CHECK_EQ(Run({"new", "frontier", "--solo"}).Text, "frontier is a campaign's name too. Choose another name.\n");
        const std::filesystem::path record = maker.DataFolder() / "Missions" / "frontier.package.json";
        const std::string kept = Bytes(record);
        CHECK(!kept.empty());
        DaoDatabase database;
        database.Open(CString(maker.DatabasePath().string().c_str()));
        deleteMap(database, "frontier");
        database.Close();
        CHECK(Bytes(record) == kept);

        // Players' saves of it are the original's: a version that starts on the expansion's ground stays there.
        const std::filesystem::path third = sent.Path() / "third.mcgmap";
        WriteBytes(CampaignText(maker, "frontier"),
                   R"({ "format": 1, "name": "Frontier Days", "missions": ["river", "patrol"] })");
        CHECK(
            Has(Run({"campaign", "frontier"}).Text,
                "river is on the other tile set from the campaign's first package. It keeps that one's music and road "
                "speeds, so that players' saves go on.\n"));
        REQUIRE_EQ(Run({"pack", "frontier", "--out", third.string()}).Code, Done);
        const MCMapPackage::MCResult<MCMapPackage::MCPackage> version = MCMapPackage::Read(third);
        REQUIRE(version.has_value());
        CHECK_EQ(version->List.Facts.Version, "3");
        CHECK(!version->List.Facts.Campaign.Expansion);

        // A map that takes the name of a campaign that is gone is another, with an id of its own.
        std::filesystem::remove(CampaignText(maker, "frontier"));
        REQUIRE_EQ(Run({"new", "frontier", "--solo"}).Code, Done);
        WriteBytes(maker.TextPath("frontier"), Patrol);
        REQUIRE_EQ(Run({"build", "frontier"}).Code, Done);
        REQUIRE_EQ(Run({"pack", "frontier", "--author", "Wren", "--version", "4", "--out", third.string()}).Code, Done);
        const MCMapPackage::MCResult<MCMapPackage::MCPackage> map = MCMapPackage::Read(third);
        REQUIRE(map.has_value());
        CHECK(map->List.Facts.Kind == MCMapPackage::MCKind::Solo);
        CHECK(map->List.Facts.Id != version->List.Facts.Id);

        // Nor is a map called as the game's own files are.
        CHECK_EQ(Run({"new", "start12", "--solo"}).Code, NotRun);
        CHECK_EQ(Run({"new", "starter", "--solo"}).Code, Done);
    }

    const MCMapPackage::MCResult<MCMapPackage::MCPackage> read = MCMapPackage::Read(package);
    REQUIRE(read.has_value());
    CHECK(read->List.Facts.Kind == MCMapPackage::MCKind::Campaign);
    CHECK_EQ(read->List.Facts.Campaign.Summary, "Two days on the border, with one company.");
    CHECK(!read->List.Facts.Campaign.Expansion);
    std::map<std::string, size_t, std::less<>> paths;
    std::ranges::for_each(read->Files,
                          [&paths](const MCMapPackage::MCMapFile& file) { paths[file.Path] = file.Bytes.size(); });
    CHECK(paths.contains("data/savegame/patrol.sol"));
    CHECK(!paths.contains("data/savegame/river.sol"));
    CHECK(paths.contains("data/missions/river.txt"));
    CHECK(!paths.contains("data/missions/criver.txt"));
    CHECK(paths.contains("data/terrain/river.elv"));
    // The company's Commando with equipment of its own, and none of the second mission's.
    CHECK_EQ(std::ranges::count_if(paths,
                                   [](const auto& file) { return file.first.starts_with("data/missions/profiles/"); }),
             1);

    const MCEditorTestGame game("campaign-friend");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    const Ran added = Run({"add", package.string()});
    CHECK_EQ(added.Code, Done);
    CHECK(added.Text.starts_with("Added frontier 2, Frontier Days by Wren, a campaign\n"));
    CHECK(Has(added.Text, "It's in CAMPAIGNS from the game's next start.\n"));
    CHECK(Has(Run({"list"}).Text, "frontier 2, Frontier Days by Wren, a campaign: frontier.mcgmap\n"));
    CHECK(Run({"remove", "frontier"}).Text.starts_with("Removed frontier 2"));
}

/// <summary>
/// A friend's game with the campaign's package in its Maps folder: NEW CAMPAIGN to its end with one company, its saves
/// loaded on the way, and kept once the package is taken out.
/// </summary>
TEST_CASE_ISOLATED("game: an added campaign is played from CAMPAIGNS to its last mission with one company")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCScratchFolder folder(Group, "friend");
    const MCAddedMaps::MCPlaces places{.Game = folder.Path() / "game", .User = folder.Path() / "user"};
    std::filesystem::create_directories(places.Game / MCAddedMaps::Folder);
    const std::filesystem::path package = places.Game / MCAddedMaps::Folder / "frontier.mcgmap";
    {
        const MCEditorTestGame maker("campaign-play");
        maker.TakeMapArchive();
        maker.TakeUnitArchive();
        MakeFrontier(maker);
        REQUIRE_EQ(Run({"new", "ridge", "--solo"}).Code, Done);
        WriteBytes(maker.TextPath("ridge"), Ridge);
        WriteBytes(CampaignText(maker, "frontier"), LongFrontier);
        REQUIRE_EQ(Run({"campaign", "frontier", "--build"}).Code, Done);
        REQUIRE_EQ(Run({"pack", "frontier", "--author", "Wren", "--out", package.string()}).Code, Done);
    }

    // As the game's start does (Main.cpp).
    const MCAddedMaps::MCStarted started = MCAddedMaps::Start(places);
    REQUIRE_EQ(started.Campaigns.size(), 1);
    CHECK(started.Files.empty());
    const std::string id = started.Campaigns[0].Id;
    MCFanCampaign::SetAdded({{id, started.Campaigns[0].Folder}});
    const MCTestGame::SaveGameCleanup cleanup;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::FinishChanges());

    std::optional<MCMainMenuModel::MCCampaignEntry> row = RowOf("Frontier Days");
    REQUIRE(row.has_value());
    CHECK_EQ(row->Line(), "Wren \xC2\xB7 3 missions \xC2\xB7 Not started");
    CHECK_EQ(row->Summary, "Two days on the border, with one company.");
    CHECK_EQ(row->Scenario, "patrol");
    CHECK(row->Stage == MCMainMenuModel::MCPackageStage::Got);
    CHECK(!row->Removable);
    REQUIRE_EQ(row->Package, std::optional(id));
    CHECK(row->Campaign == MCSaves::MCCampaign::Original);
    // No mission of it is one of SOLO MISSIONS'.
    CHECK(!RowOf("The Patrol").has_value());

    MCMainMenuModel::NewCampaign(row->Campaign, row->Package);
    RunUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); });
    const MCCampaignMenu::MCMissionRead first = MCCampaignMenu::ReadMission();
    CHECK_EQ(first.Title, "The Patrol");
    CHECK_EQ(first.OperationName, "Border");
    CHECK_EQ(ResourcePoints, 45000);
    const std::string books = MCTestGame::BooksOf(*GlobalLog());
    Drop();
    CHECK_EQ(Mission()->Scenarios.size(), 3u);

    CHECK_EQ(Stand(), ".");
    Win();
    LeaveResults();

    // The second mission's briefing, with the company and what the first paid.
    REQUIRE(MCCampaignMenu::Shown());
    REQUIRE(GlobalLog() != nullptr);
    CHECK_EQ(GlobalLog()->CurrentMission, 1);
    const MCCampaignMenu::MCMissionRead second = MCCampaignMenu::ReadMission();
    CHECK_EQ(second.Title, "The Ridge");
    CHECK_EQ(second.OperationName, "Crossing");
    CHECK_EQ(second.Operation, 2);
    CHECK_EQ(second.Mission, 1);
    // The first's objective, and 1998's bonus for the 100 tons its drop had free.
    CHECK_EQ(ResourcePoints, 45000 + 7500 + 20000);
    const std::string company = MCTestGame::BooksOf(*GlobalLog());
    CHECK(Has(company, "HAWK"));
    CHECK(Has(company, "SIREN"));
    CHECK(!Has(company, "RONIN"));
    CHECK_EQ(StoreIn(company), StoreIn(books));

    // Saved by name, and opened again from the main menu as a game just started has it: by CONTINUE, then LOAD GAME.
    const auto toMain = []
    {
        GlobalLog()->SetUpMainScreen();
        RunUntil([] { return MCTestGuest::OnMainMenu(); });
        GlobalLog()->CurrentMission = -1;
        MCSaves::Game().Refresh();
        MCTestGuest::Panel(MCMainPanel::Main).Refresh();
        static_cast<void>(MCTestGuest::Settle());
    };

    const auto isBack = [&company]
    {
        RunUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); });
        CHECK_EQ(GlobalLog()->CurrentMission, 1);
        CHECK_EQ(MCTestGame::BooksOf(*GlobalLog()), company);
    };

    REQUIRE_EQ(MCLogistics::SaveCampaign("At the ridge"), 0);
    toMain();
    row = RowOf("Frontier Days");
    REQUIRE(row.has_value());
    CHECK_EQ(row->Played, "Operation 2, Mission 1");
    const MCOptionalRef<const MCSaves::MCSave> save = MCSaves::Game().Find("At the ridge", id);
    REQUIRE(save.has_value());
    CHECK_EQ(save->get().OperationName, "Crossing");
    CHECK_EQ(MCTestGuest::Panel(MCMainPanel::Main).ContinueLine(), "Frontier Days \xC2\xB7 Operation 2, Mission 1");
    PressMain("continue");
    isBack();
    toMain();
    LoadGame("At the ridge", id);
    isBack();

    // The middle mission won from the loaded save: the last one's briefing, in the same operation, with the same company
    // and what the middle one paid.
    Drop();
    Win();
    LeaveResults();
    REQUIRE(MCCampaignMenu::Shown());
    REQUIRE(GlobalLog() != nullptr);
    CHECK_EQ(GlobalLog()->CurrentMission, 2);
    const MCCampaignMenu::MCMissionRead third = MCCampaignMenu::ReadMission();
    CHECK_EQ(third.Title, "The River");
    CHECK_EQ(third.OperationName, "Crossing");
    CHECK_EQ(third.Operation, 2);
    CHECK_EQ(third.Mission, 2);
    CHECK_EQ(ResourcePoints, 45000 + 7500 + 20000 + 4000 + 20000);
    const std::string later = MCTestGame::BooksOf(*GlobalLog());
    CHECK(Has(later, "HAWK"));
    CHECK(Has(later, "SIREN"));
    CHECK(!Has(later, "RONIN"));
    CHECK_EQ(StoreIn(later), StoreIn(books));

    // The last mission won: the main menu, as the campaign has no movies. On Cermak, it has the campaign's planet still,
    // the first mission's (its music and its roads' speeds).
    Drop();
    CHECK_EQ(CurPlanet, 0);
    Win();
    LeaveResults();
    RunUntil([] { return MCTestGuest::OnMainMenu() && !MCScreenChange::Running(); });

    // Taken out of the Maps folder: gone from CAMPAIGNS at the next start, which plays the game's own, its saves kept.
    REQUIRE(MCFanCampaign::Change(std::nullopt));
    std::filesystem::remove(package);
    CHECK(MCAddedMaps::Start(places).Campaigns.empty());
    MCFanCampaign::SetAdded({});
    CHECK(!RowOf("Frontier Days").has_value());
    const MCOptionalRef<const MCSaves::MCSave> kept = MCSaves::Game().Find("At the ridge", id);
    REQUIRE(kept.has_value());
    CHECK(kept->get().Removed);
}

/// <summary>
/// A campaign whose next version starts with a mission on the other ground: a save of the first goes on, and a new
/// company's saves are in the same row.
/// </summary>
TEST_CASE_ISOLATED("game: a campaign's new version that starts on the other planet keeps its saves, old and new")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCScratchFolder folder(Group, "versions");
    const MCAddedMaps::MCPlaces places{.Game = folder.Path() / "game", .User = folder.Path() / "user"};
    std::filesystem::create_directories(places.Game / MCAddedMaps::Folder);
    const std::filesystem::path first = places.Game / MCAddedMaps::Folder / "first.mcgmap";
    const std::filesystem::path second = folder.Path() / "second.mcgmap";
    {
        const MCEditorTestGame maker("campaign-versions");
        maker.TakeMapArchive();
        maker.TakeUnitArchive();
        MakeFrontier(maker);
        REQUIRE_EQ(Run({"campaign", "frontier", "--build"}).Code, Done);
        REQUIRE_EQ(Run({"pack", "frontier", "--author", "Wren", "--out", first.string()}).Code, Done);
        WriteBytes(CampaignText(maker, "frontier"),
                   R"({ "format": 1, "name": "Frontier Days", "missions": ["river", "patrol"] })");
        REQUIRE_EQ(Run({"pack", "frontier", "--out", second.string()}).Code, Done);
    }

    const MCTestGame::SaveGameCleanup cleanup;
    REQUIRE(MCTestGame::StartLogistics());
    REQUIRE(MCTestGame::FinishChanges());
    std::string id;

    // A new company of the version in the Maps folder, saved as <name>.
    const auto begin = [&](std::string_view title, const std::string& name)
    {
        const MCAddedMaps::MCStarted started = MCAddedMaps::Start(places);
        REQUIRE_EQ(started.Campaigns.size(), 1);
        id = started.Campaigns[0].Id;
        MCFanCampaign::SetAdded({{id, started.Campaigns[0].Folder}});
        const std::optional<MCMainMenuModel::MCCampaignEntry> row = RowOf("Frontier Days");
        REQUIRE(row.has_value());
        CHECK(row->Campaign == MCSaves::MCCampaign::Original);
        MCMainMenuModel::NewCampaign(row->Campaign, row->Package);
        RunUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); });
        CHECK_EQ(MCCampaignMenu::ReadMission().Title, title);
        CHECK_EQ(CurPlanet, 0);
        REQUIRE_EQ(MCLogistics::SaveCampaign(name), 0);
    };

    const auto toMain = []
    {
        GlobalLog()->SetUpMainScreen();
        RunUntil([] { return MCTestGuest::OnMainMenu(); });
        GlobalLog()->CurrentMission = -1;
        REQUIRE(MCFanCampaign::Change(std::nullopt));
        MCSaves::Game().Refresh();
        MCTestGuest::Panel(MCMainPanel::Main).Refresh();
        static_cast<void>(MCTestGuest::Settle());
    };

    begin("The Patrol", "Old company");
    toMain();
    std::filesystem::remove(first);
    std::filesystem::copy_file(second, places.Game / MCAddedMaps::Folder / "second.mcgmap");
    begin("The River", "New company");
    toMain();

    // CONTINUE has the latest, and the first version's save goes on where it was, on the same row.
    MCSaves::Game().Refresh();
    const MCOptionalRef<const MCSaves::MCSave> latest = MCSaves::Game().Latest(MCSaves::MCCampaign::Original, id);
    REQUIRE(latest.has_value());
    CHECK_EQ(latest->get().Name, "New company");
    LoadGame("Old company", id);
    RunUntil([] { return MCCampaignMenu::Shown() && !MCScreenChange::Running(); });
    CHECK_EQ(MCCampaignMenu::ReadMission().Title, "The Patrol");
    CHECK_EQ(CurPlanet, 0);
}
#endif
