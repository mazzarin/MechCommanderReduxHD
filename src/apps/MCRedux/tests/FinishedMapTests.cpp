// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the game's finished match maps in the map editor
// (MCEditor/FinishedMaps.h): listed by the names the game shows, open with their missions, and never saved over. Built as
// MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorTestFiles.h"
#include "EditorTestGame.h"
#include "MCFastFileFixture.h"

#include "../../MCEditor/DaoDatabase.h"
#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorObject.h"
#include "../../MCEditor/FinishedMaps.h"
#include "../../MCEditor/GameFiles.h"
#include "../../MCEditor/MapCommand.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MapDocumentFiles.h"
#include "../../MCEditor/MapListText.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionForce.h"
#include "../../MCEditor/MapDelete.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/TileLibrary.h"
#include "../../MCEditor/VertexTool.h"
#include "logistics/MCMapPackage.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <map>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    /// <summary>A map maker's own map, made from one of the game's.</summary>
    constexpr const char* OwnMap = "mybase";

    using namespace MCEditorTestFiles;
    using MCFastFileFixture::BuildFastFile;
    using MCFastFileFixture::FastEntry;

    constexpr int Done = 0;
    constexpr int NotRun = 2;

    /// <summary>A ground four of 1998's missions are on, two of them, and their names in the game.</summary>
    constexpr std::string_view SharedGround = "mp0701";
    constexpr std::string_view BaseRoom = "cptrbase";
    constexpr std::string_view LockedRoom = "cptrlock";
    constexpr std::string_view BaseTitle = "Capture Base";
    constexpr ptrdiff_t SharedMissions = 4;
    /// <summary>A mission whose objectives are the map editor's own, and its ground: a copy of it can be saved.</summary>
    constexpr std::string_view WholeRoom = "arena";
    constexpr std::string_view WholeGround = "mp0703";

    /// <summary>What a map command said, and its exit code.</summary>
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

    /// <summary>Gives <paramref name="game"/> the maps and missions of the game as an install has them.</summary>
    void TakeMissions(const MCEditorTestGame& game)
    {
        game.TakeMapArchive();
        game.TakeUnitArchive();
        game.TakeRoomFiles();
    }

    const MapListing* ByRoom(const std::vector<MapListing>& maps, std::string_view room)
    {
        const auto found = std::ranges::find(maps, room, &MapListing::room);
        return found != maps.end() ? &*found : nullptr;
    }

    /// <summary>
    /// Makes a match map of a map maker's own in <paramref name="game"/>, saves it, and takes its finished files: all but
    /// the mission's text.
    /// </summary>
    std::vector<std::pair<std::string, std::string>> MakeOwnMap(const MCEditorTestGame& game)
    {
        const Ran copied = Run({"new", OwnMap, "--from", std::string(WholeRoom)});
        CHECK_EQ(std::format("{}: {}", copied.Code, copied.Code == Done ? "" : copied.Text), "0: ");
        const Ran built = Run({"build", OwnMap});
        CHECK_EQ(std::format("{}: {}", built.Code, built.Code == Done ? "" : built.Text), "0: ");
        std::vector<std::pair<std::string, std::string>> files;

        for (auto& [file, bytes] : FilesIn(game.DataFolder()))
        {
            if (file.contains(OwnMap) && !file.ends_with(".mission.json"))
            {
                files.emplace_back(file, bytes);
            }
        }

        return files;
    }

    /// <summary>Puts a solo mission of another map maker's in the game's folder: a campaign's, called <paramref name="name"/>.</summary>
    void PutOthersSolo(const MCEditorTestGame& game, std::string_view name)
    {
        WriteBytes(
            game.DataFolder() / "Missions" / std::format("campaign{}.fit", name),
            "FITini\r\n[Scenarios]\r\nul numScenarios = 1\r\nul LastScenario = 0\r\nst Scenario0 = \"mis0101\"\r\n"
            "FITend\r\n");
        WriteBytes(game.SavesFolder() / std::format("{}.sol", name), SaveOf({"FITini\r\nFITend\r\n"}));
    }
}

TEST_CASE("Finished map: the game's match maps are listed by the names it shows, whatever their files are called")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("finished-list");
    TakeMissions(game);
    WriteBytes(game.DataFolder().parent_path() / "ui" / "missions.json",
               R"({"maps": {"captisld.mpk": "Capture Island", "cptrbase.mpk": 7},
                   "missions": {"brf0101.txt": "Liberate work camps", "brf0506.txt": "The spaceport",
                                "xbrf0305.txt": "The last stand"}})");
    WriteBytes(game.SavesFolder() / "fan_maps.json",
               R"({"maps": {"fort.mpk": {"listed": false}, "arena.mpk": {"name": "The Arena"}, "three.mpk": null}})");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const std::vector<MapListing> maps = document.listMaps();
    const size_t rooms = GameFiles(EditorDataPath() + "\\").looseNames("data\\savegame", ".mpk").size();

    // (The released game has the fan maps' rooms too, their grounds in archives of their own, which this folder hasn't.)
    if (constexpr size_t OriginalRooms = 37; rooms == OriginalRooms)
    {
        CHECK_EQ(std::ranges::count_if(maps, [](const MapListing& map)
                                       { return !map.room.empty() && map.match == std::optional(true); }),
                 static_cast<ptrdiff_t>(rooms) - 1);
    }

    CHECK_EQ(ByRoom(maps, "fort"), nullptr);

    const auto shownFor = [&maps](std::string_view room)
    {
        const MapListing* map = ByRoom(maps, room);
        return map != nullptr ? map->shown() : std::string("not listed");
    };

    CHECK_EQ(shownFor("captisld"), "Capture Island");
    CHECK_EQ(shownFor("arena"), "The Arena");
    CHECK_EQ(shownFor("three"), "3 is a Magic Number (three)");
    // Two of 1998's have one name.
    CHECK_EQ(shownFor(BaseRoom), std::format("{} ({})", BaseTitle, BaseRoom));
    CHECK_EQ(std::ranges::count(maps, CString(std::string(SharedGround).c_str()), &MapListing::name), SharedMissions);
    const MapListing* base = ByRoom(maps, BaseRoom);
    REQUIRE(base != nullptr);
    CHECK(!base->own);
    CHECK_EQ(base->match, std::optional(true));

    // The campaigns' are listed by their missions, whatever their files' numbers say; a ground none of them plays on (1998's
    // first of the last mission) is one alone.
    const auto ground = [&maps](std::string_view name)
    {
        const auto map = std::ranges::find(maps, name, [](const MapListing& one) { return one.name.GetString(); });
        return map == maps.end() ? std::string("not listed")
                                 : std::format("{}, {}{}", map->shown(), map->tiles,
                                               map->match == std::optional(false) ? ", mission" : "");
    };

    CHECK_EQ(ground("m0101"), "Campaign 1-1: Liberate work camps, 120, mission");
    // A search finds it by its mission's file as well as its ground's.
    const MapListing* camps = ByRoom(maps, "mis0101");
    REQUIRE(camps != nullptr);
    CHECK_EQ(camps->name, CString("m0101"));
    CHECK(std::string(mapSearchText(*camps).GetString()).contains("mis0101"));
    CHECK_EQ(ground("m0506"), "m0506, 240");
    CHECK_EQ(ground("m0506m"), "Campaign 5-6: The spaceport, 180, mission");
    CHECK_EQ(ground("mx0305"), "Expansion 3-5: The last stand, 120, mission");
    CHECK_EQ(ground("m0203"), "mis0203 (m0203), 180, mission");
}

/// <summary>
/// The routes over a map that a save makes aren't those 1998's tools made (EB-208), so a mission's units went other ways in
/// a copy of it. It has the original's until its ground changes, however often it is saved.
/// </summary>
TEST_CASE("Finished map: a copy of a mission's ground has the original's routes until the ground changes")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    // One of 1998's whose areas and doors aren't what the editor makes of its ground either.
    constexpr std::string_view Ground = "m0103";
    const MCEditorTestGame game("kept-routes");
    TakeMissions(game);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const CString folder = EditorDataPath() + "\\";
    const std::string ground = std::format("Data\\Terrain\\{}", Ground);
    REQUIRE(document.openMap(folder + ground.c_str() + ".fit", false));
    const std::optional<std::vector<uint8_t>> archived = GameFiles(folder).read(ground + GMM_EXTENSION);
    REQUIRE(archived.has_value());
    const std::string original(archived->begin(), archived->end());
    const auto saved = [&](MissionSave save)
    {
        document.SetModifiedFlag();
        REQUIRE(document.saveWhole(game.MapPath(OwnMap), false, save));
        return Bytes(game.TerrainFolder() / (std::string(OwnMap) + GMM_EXTENSION));
    };

    CHECK(saved(MissionSave::Full) == original);
    REQUIRE(document.openMap(game.MapPath(OwnMap), false));
    CHECK(saved(MissionSave::Quick) == original);
    REQUIRE(document.openMap(game.MapPath(OwnMap), false));
    CHECK(saved(MissionSave::Full) == original);

    // A Quick Save under another name first: it has them for the full save after it.
    constexpr const char* Quick = "quickway";
    REQUIRE(document.openMap(folder + ground.c_str() + ".fit", false));
    document.SetModifiedFlag();
    REQUIRE(document.saveWhole(game.MapPath(Quick), false, MissionSave::Quick));
    REQUIRE(document.openMap(game.MapPath(Quick), false));
    document.SetModifiedFlag();
    REQUIRE(document.saveWhole(game.MapPath(Quick), false, MissionSave::Full));
    CHECK(Bytes(game.TerrainFolder() / (std::string(Quick) + GMM_EXTENSION)) == original);

    // The ground's settings alone as a loose file, as 1998's own maps are.
    const std::optional<std::vector<uint8_t>> settings = GameFiles(folder).read(ground + ".fit");
    REQUIRE(settings.has_value());
    const std::filesystem::path loose = game.TerrainFolder() / (std::string(Ground) + ".fit");
    WriteBytes(loose, std::string(settings->begin(), settings->end()));
    REQUIRE(document.openMap(folder + ground.c_str() + ".fit", false));
    CHECK(saved(MissionSave::Full) == original);
    REQUIRE(std::filesystem::remove(loose));
    REQUIRE(document.openMap(game.MapPath(OwnMap), false));

    // A Quick Save on the ground as it was, over a save of the ground changed since: the routes are the old ground's too.
    EditorTile* const wet = document.map->getTile(60, 60);
    REQUIRE(wet != nullptr);
    const auto heights = std::to_array(wet->elevations);
    const std::filesystem::path movement = game.TerrainFolder() / (std::string(OwnMap) + DAT_EXTENSION);
    const std::string before = Bytes(movement);
    std::ranges::for_each(wet->elevations, [](auto& elevation) { elevation += 40; });
    CHECK(saved(MissionSave::Full) != original);
    CHECK(Bytes(movement) != before);
    std::ranges::copy(heights, wet->elevations);
    CHECK(saved(MissionSave::Quick) == original);
    CHECK(Bytes(movement) == before);
    REQUIRE(document.openMap(game.MapPath(OwnMap), false));

    // Its units move as the ground says, with nothing kept: another movement map. A Quick Save leaves the routes for the
    // next save to make.
    document.map->keptMovement = {};
    CHECK(saved(MissionSave::Full) != original);
    REQUIRE(document.openMap(game.MapPath(OwnMap), false));
    CHECK(saved(MissionSave::Full) != original);
}

/// <summary>A Mac's app and Linux's have the table of names, and not the game's folder.</summary>
TEST_CASE("Finished map: the campaigns' missions have the program's names where the game's folder has no table")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("finished-names");
    TakeMissions(game);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const auto shown = [&document]
    {
        const std::vector<MapListing> maps = document.listMaps();
        const auto map = std::ranges::find(maps, std::string_view("m0101"),
                                           [](const MapListing& one) { return one.name.GetString(); });
        return map == maps.end() ? std::string("not listed") : map->shown();
    };

    const std::filesystem::path program = game.DataFolder().parent_path() / "program.json";
    WriteBytes(program, R"({"missions": {"brf0101.txt": "Liberate work camps"}})");
    CHECK_EQ(shown(), "mis0101 (m0101)");
    setNamesTable(program);
    CHECK_EQ(shown(), "Campaign 1-1: Liberate work camps");
    // The game's own comes first.
    WriteBytes(game.DataFolder().parent_path() / "ui" / "missions.json",
               R"({"missions": {"brf0101.txt": "The camps"}})");
    CHECK_EQ(shown(), "Campaign 1-1: The camps");
    setNamesTable({});
}

TEST_CASE("Finished map: a match map of the game opens with its mission, and a copy of it keeps that")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("finished-open");
    TakeMissions(game);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const CString ground(std::string(SharedGround).c_str());
    REQUIRE(document.openMission(ground, false, std::string(LockedRoom)));
    CHECK(document.map->isMatchMap());
    CHECK(!document.map->objects.empty());
    // The game's own has no name to be saved under.
    CHECK(document.GetPathName().IsEmpty());
    REQUIRE(document.readBackNotes.has_value());
    const auto listed = [&document]
    {
        return static_cast<size_t>(
            std::ranges::count(document.findProblems().list, MCMapProblemKind::ReadBack, &MCMapProblem::Kind));
    };

    CHECK_EQ(listed(), document.readBackNotes->size());
    const std::string locked = MCMissionText(missionOf(*document.map));

    // Another mission of the same ground is another mission.
    REQUIRE(document.openMission(ground, false, std::string(BaseRoom)));
    CHECK(MCMissionText(missionOf(*document.map)) != locked);
    REQUIRE(document.openMission(CString(std::string(WholeGround).c_str()), false, std::string(WholeRoom)));

    // What a save changes is said in the copy's text, until it's written over the text it then has.
    document.readBackNotes = {"One thing.", "Another."};
    const std::string mission = MCMissionText(missionOf(*document.map));
    static_cast<void>(MCEditorTestGame::Said());
    const bool saved = document.saveAll(game.MapPath(OwnMap), true);
    CHECK_EQ(MCEditorTestGame::Said(), "");
    REQUIRE(saved);
    CHECK(!document.readBackNotes.has_value());
    CHECK_EQ(listed(), size_t{0});
    const std::string text = Bytes(game.TextPath(OwnMap));
    CHECK_EQ(text, "// The editor read this mission from a finished map's files. These parts are different:\n// One "
                   "thing.\n// Another.\n" +
                       mission);
    CHECK(MCReadMission(text).Mistakes.empty());
    CHECK_EQ(MCMissionText(MCReadMission(text).Mission), mission);
}

/// <summary>
/// 1998's campaigns have their buildings and trees anywhere, and the editor shows each in the middle of a cell. A copy has
/// them where they were, but for those that the ground is changed under.
/// </summary>
TEST_CASE("Finished map: a copy has the original's buildings and trees where they were")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Ground = "m0103";
    const MCEditorTestGame game("kept-objects");
    TakeMissions(game);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const CString folder = EditorDataPath() + "\\";
    const std::string ground = std::format("Data\\Terrain\\{}", Ground);
    REQUIRE(document.openMap(folder + ground.c_str() + ".fit", false));
    const std::vector<std::string> original = ObjectPlaces(TextOf(GameFiles(folder), ground + ".obj"));
    constexpr size_t Many = 500;
    REQUIRE(original.size() > Many);
    const auto saved = [&]
    {
        document.SetModifiedFlag();
        REQUIRE(document.saveWhole(game.MapPath(OwnMap), false, MissionSave::Full));
        return ObjectPlaces(Bytes(game.TerrainFolder() / (std::string(OwnMap) + ".obj")));
    };

    CHECK(saved() == original);
    REQUIRE(document.openMap(game.MapPath(OwnMap), false));
    CHECK(saved() == original);

    // A damaged file: one thing is in a block that no map has, and one is at a vertex that no block has. The rest stay.
    const std::filesystem::path objects = game.TerrainFolder() / (std::string(OwnMap) + ".obj");
    const std::string whole = Bytes(objects);
    std::string damaged = whole;
    PutInObject(damaged, 0, ObjectBlock, -1);
    PutInObject(damaged, Many, ObjectVertex, 30000);
    WriteBytes(objects, damaged);
    REQUIRE(document.openMap(game.MapPath(OwnMap), false));
    std::vector<std::string> lost;
    std::ranges::set_difference(original, saved(), std::back_inserter(lost));
    CHECK_EQ(lost.size(), 2);
    WriteBytes(objects, whole);
    REQUIRE(document.openMap(game.MapPath(OwnMap), false));

    EditorTile* const tile = document.map->getTile(document.map->objects.front()->cellCol / MAP_CELLS_PER_TILE,
                                                   document.map->objects.front()->cellRow / MAP_CELLS_PER_TILE);
    REQUIRE(tile != nullptr);
    std::ranges::for_each(tile->elevations, [](auto& elevation) { elevation++; });
    std::vector<std::string> moved;
    std::ranges::set_difference(original, saved(), std::back_inserter(moved));
    constexpr size_t Few = 20;
    CHECK(!moved.empty());
    CHECK(moved.size() < Few);
}

/// <summary>
/// The start of a mission is known by its name alone, so another map maker's may have the name of one's own map: a save
/// doesn't go over it.
/// </summary>
TEST_CASE("Finished map: a save does not go over the start of another map maker's mission")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Name = "river";

    for (const bool isMatch : {false, true})
    {
        MCTest::Scope named(isMatch ? "a match map" : "a solo mission");
        const MCEditorTestGame game(isMatch ? "finished-start-match" : "finished-start-solo");
        TakeMissions(game);
        const std::filesystem::path start = game.SavesFolder() / (isMatch ? "river.mpk" : "river.sol");
        const Ran made = Run({"new", Name, "--from", isMatch ? std::string(WholeRoom) : "mis0101"});
        REQUIRE_EQ(std::format("{}: {}", made.Code, made.Code == Done ? "" : made.Text), "0: ");

        if (isMatch)
        {
            std::filesystem::copy_file(MCEditorTestGame::Found(game.SavesFolder() / "arena.mpk"), start);
        }
        else
        {
            PutOthersSolo(game, Name);
        }

        const std::string others = Bytes(start);
        const Ran refused = Run({"build", Name});
        CHECK(refused.Code != Done);
        CHECK(
            refused.Text.contains(std::format("{} starts a different mission, by a different map maker. Save this map "
                                              "by a different name.",
                                              start.filename().string())));
        CHECK(Bytes(start) == others);

        std::filesystem::remove(start);
        const Ran built = Run({"build", Name});
        CHECK_EQ(std::format("{}: {}", built.Code, built.Code == Done ? "" : built.Text), "0: ");
        CHECK(Bytes(start) != others);
    }
}

/// <summary>
/// Without its text a mission opens as its last full save has it: a newer Quick Save is told of. Its own script is still
/// the map maker's file, changed while the map is open or not.
/// </summary>
TEST_CASE("Finished map: a mission without its text tells of a Quick Save, and its script stays the file's")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Name = "river";
    constexpr const char* Other = "ford";
    const MCEditorTestGame game("finished-without-text");
    TakeMissions(game);
    REQUIRE_EQ(Run({"new", Name, "--from", "mis0101"}).Code, Done);
    const std::filesystem::path own = game.DataFolder() / "Missions" / "river_OWN.abi";
    // Events have all of its script.
    REQUIRE(!std::filesystem::exists(own));
    WriteBytes(own, "function OwnPass;\ncode\n    Flag1 = TRUE;\nendfunction;\n");
    REQUIRE_EQ(Run({"build", Name}).Code, Done);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const auto isTold = [&document]
    {
        return std::ranges::any_of(document.readBackNotes.value_or(std::vector<std::string>()),
                                   [](const std::string& note) { return note.contains("a Quick Save that is newer"); });
    };

    REQUIRE(std::filesystem::remove(game.TextPath(Name)));
    REQUIRE(document.openMission(Name, false));
    CHECK(!isTold());
    const std::string changed = Bytes(own) + "// changed\r\n";
    WriteBytes(own, changed);
    REQUIRE(document.saveAll(game.MapPath(Other), true));
    CHECK_EQ(Bytes(game.DataFolder() / "Missions" / "ford_OWN.abi"), changed);

    document.SetModifiedFlag();
    REQUIRE(document.saveWhole(game.MapPath(Other), true, MissionSave::Quick));
    REQUIRE(std::filesystem::remove(game.TextPath(Other)));
    REQUIRE(document.openMission(Other, false));
    CHECK(isTold());
}

/// <summary>The game starts the mission of a save's number, whatever the campaign says is its last.</summary>
TEST_CASE("Finished map: a save starts the mission that it has the number of")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("finished-start-number");
    TakeMissions(game);
    WriteBytes(game.DataFolder() / "Missions" / "campaignriver.fit",
               "FITini\r\n[Scenarios]\r\nul NumScenarios = 2\r\nul LastScenario = 0\r\nst Scenario0 = \"river\"\r\n"
               "st Scenario1 = \"mis0102\"\r\nFITend\r\n");
    const auto startedBy = [&game](int32_t number, size_t units = 0)
    {
        std::vector<std::string> packets(units, "FITini\r\nFITend\r\n");
        packets.insert(packets.begin(),
                       std::format("FITini\r\n[General]\r\nl MissionNumber = {}\r\nFITend\r\n", number));
        WriteBytes(game.SavesFolder() / "river.sol", SaveOf(packets));
        return missionStartedBy(GameFiles(EditorDataPath() + "\\"), "river", false).value_or("none");
    };

    CHECK_EQ(startedBy(0), "river");
    CHECK_EQ(startedBy(1), "mis0102");
    CHECK_EQ(startedBy(2), "none");
    // One with a packet for each of the player's units.
    constexpr size_t Many = 50;
    CHECK_EQ(startedBy(1, Many), "mis0102");
}

TEST_CASE("Finished map: units move in a copy as in the game's map, but where the map maker changed it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    // One of 1998's whose movement map isn't what the editor makes of its ground.
    constexpr std::string_view Ground = "m0103";
    constexpr const char* MovementEnd = ".dat";
    const MCEditorTestGame game("finished-movement");
    TakeMissions(game);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const CString folder = EditorDataPath() + "\\";
    const std::string ground = std::format("Data\\Terrain\\{}", Ground);
    REQUIRE(document.openMap(folder + ground.c_str() + ".fit", false));
    const std::optional<std::vector<uint8_t>> archived = GameFiles(folder).read(ground + MovementEnd);
    REQUIRE(archived.has_value());
    const std::string original(archived->begin(), archived->end());
    const auto saved = [&]
    {
        REQUIRE(document.saveAll(game.MapPath(OwnMap), false));
        return Bytes(game.TerrainFolder() / (std::string(OwnMap) + MovementEnd));
    };

    // As the editor makes the ground, with nothing kept.
    const auto made = [&]
    {
        const KeptMovement kept = std::exchange(document.map->keptMovement, {});
        document.SetModifiedFlag();
        const std::string bytes = saved();
        document.map->keptMovement = kept;
        document.SetModifiedFlag();
        return bytes;
    };

    const auto tileOf = [](const std::string& bytes, size_t tile)
    {
        constexpr size_t Header = 3 * sizeof(int32_t);
        constexpr size_t TileSize = 2 * sizeof(uint32_t);
        return bytes.substr(Header + tile * TileSize, TileSize);
    };

    const auto width = static_cast<size_t>(document.map->maxCol + 1);
    const auto differing = [&](const std::string& one, const std::string& other)
    {
        std::vector<size_t> tiles;

        for (size_t i = 0; i < width * width; i++)
        {
            if (tileOf(one, i) != tileOf(other, i))
            {
                tiles.push_back(i);
            }
        }

        return tiles;
    };

    const std::vector<size_t> kept = differing(original, made());
    constexpr size_t Many = 100;
    REQUIRE(kept.size() > Many);
    CHECK(saved() == original);

    // Opened again, and saved again.
    REQUIRE(document.openMap(game.MapPath(OwnMap), false));
    CHECK(saved() == original);

    // One of them paved is as the editor makes it, and the others stay.
    const auto tileAt = [&](size_t i)
    { return document.map->getTile(static_cast<int32_t>(i % width), static_cast<int32_t>(i / width)); };

    const auto unpaved =
        std::ranges::find_if(kept, [&tileAt](size_t i)
                             { return !tileAt(i)->hasTexture(TEXTURE_CONC) && !tileAt(i)->hasTexture(TEXTURE_WATER); });
    REQUIRE(unpaved != kept.end());
    const size_t paved = *unpaved;
    const uint8_t concrete[] = {TEXTURE_CONC, TEXTURE_CONC, TEXTURE_CONC, TEXTURE_CONC};
    REQUIRE(tileAt(paved)->setTextures(concrete));
    const std::string remade = made();
    const std::string after = saved();
    CHECK(tileOf(after, paved) == tileOf(remade, paved));
    CHECK(tileOf(after, paved) != tileOf(original, paved));
    CHECK_EQ(differing(after, original).size(), size_t{1});
}

/// <summary>
/// A tile's height is told over the map's lowest: lowering that gives every other tile another word, and loses nothing the
/// map's own file has of them.
/// </summary>
TEST_CASE("Finished map: a new lowest ground leaves the other tiles' own movement")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* MovementEnd = ".dat";
    constexpr size_t Header = 3 * sizeof(int32_t);
    constexpr size_t TileSize = 2 * sizeof(uint32_t);
    // A bit of a tile's first word for a cell that units can pass, past its type and height.
    constexpr size_t PassByte = 2;
    constexpr char PassBit = 0x10;
    constexpr POINT Own = {40, 60};
    constexpr POINT Raised = {80, 60};
    constexpr POINT Lowered = {60, 30};
    const MCEditorTestGame game("finished-lowest");
    const std::filesystem::path movement = game.TerrainFolder() / (std::string(OwnMap) + MovementEnd);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(
        document.makeMap(false, NewMapSettings{.size = 0, .texture = TEXTURE_GRASS, .water = 0, .forest = 0, .hill = 0})
            .value_or(false));
    const auto saved = [&]
    {
        REQUIRE(document.saveAll(game.MapPath(OwnMap), false));
        return Bytes(movement);
    };

    const auto width = static_cast<size_t>(document.map->maxCol + 1);
    const auto placeOf = [width](const POINT& tile)
    { return Header + (static_cast<size_t>(tile.y) * width + static_cast<size_t>(tile.x)) * TileSize; };

    // The file of a map that wasn't made here: two of its tiles aren't as the editor makes them.
    std::string file = saved();
    const std::string plain = file;

    for (const POINT& tile : {Own, Raised})
    {
        file[placeOf(tile) + PassByte] = static_cast<char>(file[placeOf(tile) + PassByte] ^ PassBit);
    }

    WriteBytes(movement, file);
    const std::filesystem::path settings = game.TerrainFolder() / (std::string(OwnMap) + ".fit");
    WriteBytes(settings, Bytes(settings) + KEPT_MOVEMENT_LINE);
    REQUIRE(document.openMap(game.MapPath(OwnMap), false));
    CHECK(saved() == file);

    // The lowest ground goes down, and one of the two up.
    VertexTool heights(1, TEXTURE_NONE, true, 0);

    for (const auto& [tile, step] : {std::pair(Lowered, -1), std::pair(Raised, 1)})
    {
        heights.begin(*document.map);
        document.map->selectedVertices.clear();
        document.map->setVertexSelected(tile.x, tile.y, true);
        heights.applyToSelection(*document.map, step);
        document.map->selectedVertices.clear();
        delete heights.end();
    }

    document.SetModifiedFlag();
    const std::string after = saved();
    document.map->keptMovement = {};
    document.SetModifiedFlag();
    std::string expected = saved();
    CHECK(expected.substr(placeOf(Own), TileSize) != plain.substr(placeOf(Own), TileSize));
    expected[placeOf(Own) + PassByte] = static_cast<char>(expected[placeOf(Own) + PassByte] ^ PassBit);
    CHECK(after == expected);
}

TEST_CASE("Finished map: no map is saved under the name of one the game brings")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("finished-names");
    TakeMissions(game);
    // As Redux HD's own maps are: the room file is loose, and its mission is in an archive.
    const std::filesystem::path rooms = game.SavesFolder();
    std::filesystem::copy_file(rooms / "CPTRBASE.MPK", rooms / "winter.mpk");
    const auto isGames = [](const std::string& name) { return isGamesMap(GameFiles(EditorDataPath() + "\\"), name); };
    CHECK(isGames("Winter"));
    CHECK(isGames("cptrbase"));
    CHECK(!isGames("mybase"));
    const Ran refused = Run({"new", "winter"});
    CHECK_EQ(refused.Code, NotRun);
    CHECK_EQ(refused.Text, "winter is a map of the game's own. Choose another name.\n");

    // A map maker's that was there first stays theirs.
    WriteBytes(game.TerrainFolder() / "winter.fit", "");
    CHECK(!isGames("winter"));
}

TEST_CASE("Finished map: the command takes the game's names, and writes the text of a map maker's own finished map")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    std::string text;
    std::vector<std::pair<std::string, std::string>> files;

    {
        const MCEditorTestGame game("finished-command");
        TakeMissions(game);
        const Ran shown = Run({"show", "king of the hill"});
        CHECK_EQ(std::format("{}: {}", shown.Code, shown.Code == Done ? "" : shown.Text), "0: ");
        CHECK_EQ(shown.Text.substr(0, shown.Text.find('"')), "kinghill: ");
        // By a name with an accent too, which the command line has in UTF-8.
        WriteBytes(game.SavesFolder() / "fan_maps.json",
                   "{\"maps\": {\"captisld.mpk\": {\"name\": \"Le Caf\u00e9\"}}}");
        CHECK_EQ(Run({"show", "le caf\u00e9"}).Text.substr(0, 10), "captisld: ");
        CHECK_EQ(Run({"show", std::string(BaseTitle)}).Text,
                 "Capture Base has 2 missions: cptbasna (Capture Base), cptrbase (Capture Base). Name one of them.\n");
        const Ran many = Run({"show", std::string(SharedGround)});
        CHECK_EQ(many.Code, NotRun);
        CHECK(many.Text.starts_with("mp0701 has 4 missions: "));
        CHECK(many.Text.ends_with("Name one of them.\n"));
        CHECK(Run({"read", std::string(BaseRoom)}).Text.starts_with("cptrbase is a map of the game's own"));

        files = MakeOwnMap(game);
        text = Bytes(game.TextPath(OwnMap));
    }

    // The same map in another player's folder, as a finished one: no text, and nothing of it in the editor's database.
    const MCEditorTestGame game("finished-command-other");
    game.TakeUnitArchive();

    for (const auto& [file, bytes] : files)
    {
        WriteBytes(game.DataFolder() / file, bytes);
    }

    const Ran refused = Run({"build", OwnMap});
    CHECK_EQ(refused.Code, NotRun);
    CHECK_EQ(refused.Text,
             "mybase's mission is only in its finished files. --map read mybase writes its text, which can "
             "then be changed.\n");
    // It's packed as it came, in whatever order its files were put there: here its ground after its mission.
    const Ran packed = Run({"pack", OwnMap, "--author", "Wren", "--out", (game.DataFolder() / "sent.mcgmap").string()});
    CHECK_EQ(std::format("{}: {}", packed.Code, packed.Code == Done ? "" : packed.Text), "0: ");
    const Ran read = Run({"read", OwnMap});
    CHECK_EQ(std::format("{}: {}", read.Code, read.Code == Done ? "" : read.Text), "0: ");
    const MCMissionReading was = MCReadMission(text);
    const MCMissionReading is = MCReadMission(Bytes(game.TextPath(OwnMap)));
    CHECK(was.Mistakes.empty());
    CHECK(is.Mistakes.empty());
    CHECK_EQ(is.Mission.Units.size(), was.Mission.Units.size());
    CHECK_EQ(is.Mission.Title, was.Mission.Title);
    CHECK_EQ(Run({"read", OwnMap}).Text, "mybase's mission has its text already: Data/Missions/mybase.mission.json.\n");
    CHECK_EQ(Run({"build", OwnMap}).Code, Done);

    // Beside a solo mission of the same name: what it says to do names the one of the two.
    const MCEditorTestGame both("finished-command-both");
    TakeMissions(both);

    for (const auto& [file, bytes] : files)
    {
        WriteBytes(both.DataFolder() / file, bytes);
    }

    PutOthersSolo(both, OwnMap);
    CHECK_EQ(Run({"build", "mybase.mpk"}).Text,
             "mybase's mission is only in its finished files. --map read mybase.mpk writes its text, which can "
             "then be changed.\n");
    CHECK_EQ(Run({"read", "mybase.mpk"}).Code, Done);
}

/// The mission of a finished map may use its maker's script by another map's name: 1998's maps were often copied so.
TEST_CASE("Finished map: the text of a finished map comes with its maker's script, by the map's own name")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    static constexpr std::string_view OwnPart = "function OwnPass;\ncode\n    Flag1 = TRUE;\nendfunction;\n";
    static constexpr std::string_view Others = "// Another map's\n";
    static constexpr std::string_view OwnName = "mybase_OWN.abi";
    std::vector<std::pair<std::string, std::string>> files;

    {
        const MCEditorTestGame game("finished-own-script");
        TakeMissions(game);
        WriteBytes(game.DataFolder() / "Missions" / OwnName, OwnPart);
        files = MakeOwnMap(game);
    }

    const MCEditorTestGame game("finished-own-script-other");
    game.TakeUnitArchive();
    const std::filesystem::path missions = game.DataFolder() / "Missions";
    size_t included = 0;

    for (auto& [file, bytes] : files)
    {
        if (const size_t at = bytes.find(OwnName); file.ends_with(".ABL") && at != std::string::npos)
        {
            bytes.replace(at, OwnName.size(), "first_OWN.abi");
            included++;
        }

        WriteBytes(file.ends_with(OwnName) ? missions / "first_OWN.abi" : game.DataFolder() / file, bytes);
    }

    REQUIRE_EQ(included, size_t{1});
    // Another script has the name: nothing is written.
    WriteBytes(missions / OwnName, Others);
    const Ran refused = Run({"read", OwnMap});
    CHECK_EQ(refused.Code, NotRun);
    CHECK_EQ(refused.Text,
             "mybase_OWN.abi is there already, with another script than the one the mission uses. Move it "
             "away first.\n");
    CHECK_EQ(Bytes(missions / OwnName), Others);
    CHECK(!std::filesystem::exists(game.TextPath(OwnMap)));

    std::filesystem::rename(missions / OwnName, missions / "others_OWN.abi");
    const Ran read = Run({"read", OwnMap});
    CHECK_EQ(std::format("{}: {}", read.Code, read.Code == Done ? "" : read.Text), "0: ");
    CHECK(read.Text.contains("\n  Data/Missions/mybase_OWN.abi\n"));
    CHECK_EQ(Bytes(missions / OwnName), OwnPart);
    CHECK_EQ(Run({"build", OwnMap}).Code, Done);
    CHECK_EQ(Bytes(missions / OwnName), OwnPart);
    const std::string script = Bytes(missions / "mybase.ABL");
    CHECK(script.contains(OwnName));
    CHECK(script.contains(" OwnPass;"));
}

/// Units start on closed ground in some of the game's maps, and walk out: that's said of a zone once it's changed.
TEST_CASE("Finished map: a drop zone's units on closed ground are told of where the zone isn't as the map came")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    std::vector<std::pair<std::string, std::string>> files;
    // The second of the zone's units starts on the tile right of it.
    constexpr MCMapCell Zone = {.Col = 220, .Row = 163};
    constexpr std::string_view Wall = R"([{ "lay": "Heavy Wall", "area": [222, 162, 224, 164] }])";
    constexpr std::string_view Told = "Move the Team 1 drop zone at [";

    {
        const MCEditorTestGame game("finished-zones");
        TakeMissions(game);
        REQUIRE_EQ(Run({"new", OwnMap, "--from", std::string(WholeRoom)}).Code, Done);
        nlohmann::json text = nlohmann::json::parse(Bytes(game.TextPath(OwnMap)), nullptr, true, true);
        text["drop zones"]["team 1"][0] = {Zone.Col, Zone.Row};
        WriteBytes(game.TextPath(OwnMap), text.dump(1));
        const std::filesystem::path list = game.DataFolder() / "list.json";
        WriteBytes(list, Wall);
        const Ran edited = Run({"edit", OwnMap, list.string()});
        REQUIRE_EQ(std::format("{}: {}", edited.Code, edited.Code == Done ? "" : edited.Text), "0: ");
        const Ran built = Run({"build", OwnMap});
        REQUIRE_EQ(std::format("{}: {}", built.Code, built.Code == Done ? "" : built.Text), "0: ");
        // The map maker's own is told of.
        CHECK(Run({"check", OwnMap}).Text.contains(Told));

        for (auto& [file, bytes] : FilesIn(game.DataFolder()))
        {
            if (file.contains(OwnMap) && !file.ends_with(".mission.json"))
            {
                files.emplace_back(file, bytes);
            }
        }
    }

    const MCEditorTestGame game("finished-zones-other");
    game.TakeUnitArchive();

    for (const auto& [file, bytes] : files)
    {
        WriteBytes(game.DataFolder() / file, bytes);
    }

    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMission(CString(OwnMap), true));
    const auto zone = std::ranges::find_if(document.map->dropZones, [Zone](const EditorObject* one)
                                           { return one->cellCol == Zone.Col && one->cellRow == Zone.Row; });
    REQUIRE(zone != document.map->dropZones.end());
    const auto isTold = [&document, Told]
    {
        return std::ranges::any_of(document.findProblems().list,
                                   [Told](const MCMapProblem& problem) { return problem.Sentence.starts_with(Told); });
    };

    CHECK(!isTold());
    const int32_t square = (*zone)->formation.Square;
    (*zone)->formation.Facing = 2;
    CHECK(!isTold());
    (*zone)->cellRow--;
    CHECK(isTold());
    (*zone)->cellRow++;
    CHECK(!isTold());
    // Southeast goes over the wall too, and west doesn't.
    (*zone)->formation.Square = 1;
    CHECK(isTold());
    (*zone)->formation.Square = 6;
    CHECK(!isTold());
    (*zone)->formation.Square = square;
    CHECK(!isTold());
    // Another team's zone in its place isn't the one the map came with.
    (*zone)->side = MCMapSide::Team2;
    CHECK(std::ranges::any_of(document.findProblems().list, [](const MCMapProblem& problem)
                              { return problem.Sentence.starts_with("Move the Team 2 drop zone at ["); }));
    (*zone)->side = MCMapSide::Team1;
    CHECK(!isTold());
    // Saved, it's the map maker's own, as it is when it's opened again.
    REQUIRE(document.saveAll(game.MapPath("yard"), true));
    CHECK(isTold());
}

/// An added map's script may include others that its package brings. A copy takes the script alone, and says so.
TEST_CASE("Finished map: a copy tells which files its script includes that only the added map has")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    // One of the game's, one that the package brings, with another in it, and one the maker of the copy has too.
    static constexpr std::string_view OwnPart = "#include \"data\\missions\\warriors\\helper.abi\"\n"
                                                "#include \"data\\missions\\warriors\\shared.abi\"\n"
                                                "function OwnPass;\nconst\n#include_ \"misconst.abi\"\n"
                                                "code\n    Flag1 = TRUE;\nendfunction;\n";
    std::string packed;

    {
        const MCEditorTestGame game("finished-includes");
        TakeMissions(game);
        const std::filesystem::path missions = game.DataFolder() / "Missions";
        WriteBytes(missions / "mybase_OWN.abi", OwnPart);
        WriteBytes(missions / "Warriors" / "helper.abi", "#include \"data\\missions\\warriors\\deeper.abi\"\n");
        WriteBytes(missions / "Warriors" / "deeper.abi", "// deeper\n");
        WriteBytes(missions / "Warriors" / "shared.abi", "// shared\n");
        static_cast<void>(MakeOwnMap(game));
        const std::filesystem::path package = game.DataFolder().parent_path() / "sent.mcgmap";
        const Ran made = Run({"pack", OwnMap, "--author", "Wren", "--out", package.string()});
        REQUIRE_EQ(std::format("{}: {}", made.Code, made.Code == Done ? "" : made.Text), "0: ");
        packed = Bytes(package);
    }

    const MCEditorTestGame game("finished-includes-other");
    TakeMissions(game);
    WriteBytes(game.DataFolder().parent_path() / "Maps" / "sent.mcgmap", packed);
    WriteBytes(game.DataFolder() / "Missions" / "Warriors" / "shared.abi", "// shared\n");
    const Ran copied = Run({"new", "mycopy", "--from", OwnMap});
    CHECK_EQ(std::format("{}: {}", copied.Code, copied.Code == Done ? "" : copied.Text), "0: ");
    std::string notes;

    for (const std::string_view line : std::views::split(std::string_view(copied.Text), '\n') |
                                           std::views::transform([](auto&& part) { return std::string_view(part); }))
    {
        notes += line.starts_with("The script") ? std::format("{}\n", line) : "";
    }

    CHECK_EQ(notes,
             "The script uses the file \"data\\missions\\warriors\\helper.abi\", which only the added map has. Your "
             "copy will not have it.\n"
             "The script uses the file \"data\\missions\\warriors\\deeper.abi\", which only the added map has. Your "
             "copy will not have it.\n");
}

TEST_CASE("Finished map: a map in the game's Maps folder opens with its mission, and stays as it is")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    static constexpr std::string_view TextEnd = ".mission.json";
    static constexpr std::string_view OwnPart = "function OwnPass;\ncode\n    Flag1 = TRUE;\nendfunction;\n";
    std::string packed;
    std::string text;
    std::string ground;

    {
        const MCEditorTestGame game("finished-packed");
        TakeMissions(game);
        WriteBytes(game.DataFolder() / "Missions" / "mybase_OWN.abi", OwnPart);
        static_cast<void>(MakeOwnMap(game));
        const std::filesystem::path package = game.DataFolder().parent_path() / "sent.mcgmap";
        const Ran made = Run({"pack", OwnMap, "--author", "Wren", "--out", package.string()});
        REQUIRE_EQ(std::format("{}: {}", made.Code, made.Code == Done ? "" : made.Text), "0: ");
        packed = Bytes(package);
        text = Bytes(game.TextPath(OwnMap));
        ground = Bytes(game.DataFolder() / "Terrain" / "mybase.fit");
    }

    const MCMissionReading was = MCReadMission(text);
    MCMapPackage::MCResult<MCMapPackage::MCPackage> sent =
        MCMapPackage::FromBytes(std::vector<uint8_t>(packed.begin(), packed.end()));
    REQUIRE(sent.has_value());
    // Without its text, as 1998's .dpk has none: its mission is then in its finished files alone.
    std::erase_if(sent->Files, [](const MCMapPackage::MCMapFile& file) { return file.Path.ends_with(TextEnd); });
    const MCMapPackage::MCResult<std::vector<uint8_t>> bare =
        MCMapPackage::Zip(sent->List.Facts, std::move(sent->Files));
    REQUIRE(bare.has_value());

    for (const bool hasText : {true, false})
    {
        MCTest::Scope named(hasText ? "with its text" : "without it");
        const MCEditorTestGame game(hasText ? "finished-added" : "finished-added-bare");
        game.TakeUnitArchive();
        const std::string bytes = hasText ? packed : std::string(bare->begin(), bare->end());
        WriteBytes(game.DataFolder().parent_path() / "Maps" / "sent.mcgmap", bytes);

        {
            MapDocument document;
            REQUIRE(document.openMissions() != nullptr);
            const std::vector<MapListing> maps = document.listMaps();
            const auto listed = std::ranges::find(maps, CString(OwnMap), &MapListing::name);
            REQUIRE(listed != maps.end());
            CHECK(listed->added);
            CHECK(!listed->own);
            CHECK(!listed->mayBeDeleted());
            CHECK_EQ(listed->shown(), was.Mission.Title);
            CHECK(listed->match == std::optional(true));
            CHECK_EQ(listed->tiles, 120);
        }

        const Ran shown = Run({"show", OwnMap});
        CHECK_EQ(shown.Code, Done);
        CHECK(shown.Text.contains(", an added map.\n"));
        CHECK_EQ(Run({"check", OwnMap}).Code, Done);
        CHECK_EQ(Run({"build", OwnMap}).Text,
                 "mybase is an added map, in the Maps folder, which stays as it is. Make a "
                 "copy to change: --map new NAME --from mybase\n");
        CHECK_EQ(Run({"new", OwnMap}).Text, "mybase is an added map, in the Maps folder. Choose another name.\n");

        for (const auto& [file, contents] : FilesIn(game.DataFolder()))
        {
            CHECK(!file.contains(OwnMap));
        }

        const Ran copied = Run({"new", "mycopy", "--from", OwnMap});
        CHECK_EQ(std::format("{}: {}", copied.Code, copied.Code == Done ? "" : copied.Text), "0: ");
        const MCMissionReading is = MCReadMission(Bytes(game.TextPath("mycopy")));
        CHECK(is.Mistakes.empty());
        CHECK_EQ(is.Mission.Title, was.Mission.Title);
        CHECK_EQ(is.Mission.Units.size(), was.Mission.Units.size());
        // Its script comes too, which is in the package alone, to a copy the window saves as well.
        CHECK(copied.Text.contains("\n  Data/Missions/mycopy_OWN.abi\n"));
        CHECK_EQ(Run({"build", "mycopy"}).Code, Done);

        {
            MapDocument document;
            REQUIRE(document.openMissions() != nullptr);
            REQUIRE(document.openMission(CString(OwnMap), true));
            REQUIRE(document.saveAll(game.MapPath("saved"), true));
        }

        const std::filesystem::path missions = game.DataFolder() / "Missions";

        // Nor is it lost to Save Map Only, which names the map and leaves its mission to the next save.
        {
            MapDocument document;
            REQUIRE(document.openMissions() != nullptr);
            REQUIRE(document.openMission(CString(OwnMap), true));

            for (const bool withMission : {false, true})
            {
                REQUIRE(document.saveAll(game.MapPath("ground"), withMission));
                document.nameDocument(game.MapPath("ground"));
                CHECK_EQ(std::filesystem::exists(missions / "ground_OWN.abi"), withMission);
            }

            // From then on it's the file's: one deleted isn't brought back.
            std::filesystem::rename(missions / "ground_OWN.abi", missions / "ground_OWN.old");
            const auto script = document.ownScript();
            CHECK(script.has_value() && !script->has_value());
            std::filesystem::rename(missions / "ground_OWN.old", missions / "ground_OWN.abi");
        }

        // Another's script that has the name isn't taken for it.
        {
            const std::filesystem::path theirs = missions / "theirs_OWN.abi";
            WriteBytes(theirs, "// theirs\n");
            MapDocument document;
            REQUIRE(document.openMissions() != nullptr);
            REQUIRE(document.openMission(CString(OwnMap), true));
            REQUIRE(document.saveAll(game.MapPath("theirs"), false));
            document.nameDocument(game.MapPath("theirs"));

            for (const MissionSave save : {MissionSave::Quick, MissionSave::Full})
            {
                answerNextEditorMessage(IDNO);
                CHECK(!document.saveWhole(game.MapPath("theirs"), true, save));
                CHECK_EQ(Bytes(theirs), "// theirs\n");
            }

            answerNextEditorMessage(IDYES);
            CHECK(document.saveWhole(game.MapPath("theirs"), true, MissionSave::Full));
        }

        // Quick Save leaves all of the mission for the next time the map is open.
        for (const MissionSave save : {MissionSave::Quick, MissionSave::Full})
        {
            MapDocument document;
            REQUIRE(document.openMissions() != nullptr);
            REQUIRE(document.openMission(CString(save == MissionSave::Quick ? OwnMap : "quick"), true));
            CHECK(document.saveWhole(game.MapPath("quick"), true, save));
            CHECK_EQ(Bytes(missions / "quick_OWN.abi"), OwnPart);
        }

        // A file of the ground beside the package's, as a mod may have, is no sign that the script is there too.
        {
            const std::filesystem::path loose = game.DataFolder() / "Terrain" / "mybase.fit";
            WriteBytes(loose, ground);
            MapDocument document;
            REQUIRE(document.openMissions() != nullptr);
            REQUIRE(document.openMission(CString(OwnMap), true));
            const auto script = document.ownScript();
            REQUIRE(script.has_value() && script->has_value());
            CHECK_EQ(std::string((*script)->begin(), (*script)->end()), OwnPart);
            std::filesystem::remove(loose);
        }

        for (const std::string_view copy : {"mycopy", "saved", "ground", "theirs", "quick"})
        {
            CHECK_EQ(Bytes(missions / std::format("{}_OWN.abi", copy)), OwnPart);
            CHECK(Bytes(missions / std::format("{}.ABL", copy)).contains(" OwnPass;"));
        }

        CHECK_EQ(Bytes(game.DataFolder().parent_path() / "Maps" / "sent.mcgmap"), bytes);
    }
}

/// <summary>
/// A match map and a solo mission can have one name, as those of two map makers. Each opens as what it is, and the solo
/// mission is the one of its campaign that its save starts.
/// </summary>
TEST_CASE("Finished map: a match map and a solo mission of one name are told apart")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Room = "river";
    constexpr const char* Campaigns = "mis0101";
    const MCEditorTestGame game("finished-twins");
    TakeMissions(game);
    const std::filesystem::path rooms = game.SavesFolder();
    std::optional<FinishedMap> arena;
    std::optional<FinishedMap> campaigns;

    {
        const GameFiles files(EditorDataPath() + "\\");
        arena = finishedMapCalled(files, std::string(WholeRoom));
        campaigns = finishedMapCalled(files, Campaigns);
        REQUIRE(arena.has_value() && campaigns.has_value());
        std::filesystem::copy_file(MCEditorTestGame::Found(rooms / "arena.mpk"), rooms / "river.mpk");
        WriteBytes(game.DataFolder() / "Missions" / "campaignriver.fit",
                   std::format("FITini\r\n[Scenarios]\r\nul numScenarios = 2\r\nul LastScenario = 1\r\nst Scenario0 = "
                               "\"{}\"\r\nst Scenario1 = \"{}\"\r\nFITend\r\n",
                               arena->Mission, campaigns->Mission));
    }

    // The first is on the match map's ground, and the second isn't.
    for (const int32_t number : {0, 1})
    {
        const std::string ground = number == 0 ? arena->Terrain : campaigns->Terrain;
        WriteBytes(rooms / "river.sol", MCEditorTestFiles::SaveOf({std::format(
                                            "FITini\r\n[General]\r\nl MissionNumber = {}\r\nFITend\r\n", number)}));
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        const std::vector<MapListing> maps = document.listMaps();

        for (const bool isMatch : {true, false})
        {
            const auto map = std::ranges::find_if(maps, [Room, isMatch](const MapListing& one)
                                                  { return one.room == Room && one.match == std::optional(isMatch); });
            REQUIRE(map != maps.end());
            CHECK_EQ(map->name.CompareNoCase((isMatch ? arena->Terrain : ground).c_str()), 0);
            REQUIRE(document.openMission(map->name, isMatch, map->room));
            CHECK_EQ(document.map->isMatchMap(), isMatch);
            CHECK(document.readBackNotes.has_value());
        }
    }

    const std::string both = Run({"show", Room}).Text;
    CHECK(both.starts_with("river has 2 missions: river.mpk ("));
    CHECK(both.ends_with("), river.sol. Name one of them.\n"));
    CHECK(Run({"show", "river.mpk"}).Text.contains("a match map"));
    CHECK(Run({"show", "river.sol"}).Text.contains("a single-player map"));
    CHECK(Run({"build", "river.sol"}).Text.ends_with("--from river.sol\n"));
    const Ran copied = Run({"new", "mycopy", "--from", "river.sol"});
    CHECK_EQ(std::format("{}: {}", copied.Code, copied.Code == Done ? "" : copied.Text), "0: ");
    CHECK(MCReadMission(Bytes(game.TextPath("mycopy"))).Mission.Kind == MCMissionKind::Solo);
}

/// <summary>
/// Another map maker's match map or mission can have the name of the player's own mission. A save of that, or a delete, takes
/// away what starts it alone.
/// </summary>
TEST_CASE("Finished map: a save and a delete leave another's map of the same name, of the other kind")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Name = "river";

    for (const bool isMatch : {false, true})
    {
        MCTest::Scope named(isMatch ? "a match map" : "a solo mission");
        const MCEditorTestGame game(isMatch ? "finished-same-name-match" : "finished-same-name-solo");
        TakeMissions(game);
        const std::filesystem::path room = game.SavesFolder() / "river.mpk";
        const std::filesystem::path save = game.SavesFolder() / "river.sol";
        const std::filesystem::path campaign = game.DataFolder() / "Missions" / "campaignriver.fit";
        const Ran made = Run({"new", Name, "--from", isMatch ? std::string(WholeRoom) : "mis0101"});
        REQUIRE_EQ(std::format("{}: {}", made.Code, made.Code == Done ? "" : made.Text), "0: ");
        const Ran built = Run({"build", Name});
        REQUIRE_EQ(std::format("{}: {}", built.Code, built.Code == Done ? "" : built.Text), "0: ");
        CHECK_EQ(std::filesystem::exists(room), isMatch);
        CHECK_EQ(std::filesystem::exists(save), !isMatch);

        if (isMatch)
        {
            PutOthersSolo(game, Name);
        }
        else
        {
            std::filesystem::copy_file(MCEditorTestGame::Found(game.SavesFolder() / "arena.mpk"), room);
        }

        const Ran again = Run({"build", Name});
        CHECK_EQ(std::format("{}: {}", again.Code, again.Code == Done ? "" : again.Text), "0: ");
        CHECK(std::filesystem::exists(room));
        CHECK(std::filesystem::exists(save));
        CHECK(std::filesystem::exists(campaign));

        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        CHECK(deleteMap(document.database, Name));
        CHECK_EQ(std::filesystem::exists(room), !isMatch);
        CHECK_EQ(std::filesystem::exists(save), isMatch);
        CHECK_EQ(std::filesystem::exists(campaign), isMatch);
        CHECK(!std::filesystem::exists(game.TextPath(Name)));
    }
}

/// <summary>
/// A map's package can bring a unit's file and a pilot's that nobody else has. The map opens with its mission, whether its
/// text came or not, and a copy of it has the two files, so it plays without the package. A text that names one that is
/// nowhere leaves the mission to the finished files.
/// </summary>
TEST_CASE("Finished map: a copy of an added map has the files of its units and pilots that only the package had")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    static constexpr std::string_view TextEnd = ".mission.json";
    // The mission's own, by the blanks a part of the whole starts with; a team's briefing has another.
    constexpr std::string_view Objectives = "\n  \"objectives\"";
    constexpr std::string_view Unit = "\n  \"units\": { \"ace\": { \"type\": \"Mad Cat A\", \"at\": [178, 178], "
                                      "\"side\": \"third side\", \"unit file\": \"ziggy\", \"pilot file\": "
                                      "\"rookie\" } },\n  \"objectives\"";
    std::string packed;
    std::string profile;
    std::string pilot;

    {
        const MCEditorTestGame game("finished-units");
        TakeMissions(game);
        const GameFiles files(EditorDataPath() + "\\");
        const auto textOf = [&files](std::string_view path)
        {
            const std::optional<std::vector<uint8_t>> bytes = files.read(path);
            REQUIRE(bytes.has_value());
            return std::string(bytes->begin(), bytes->end());
        };

        profile = textOf("data\\missions\\profiles\\PM207350.fit");
        pilot = textOf("data\\missions\\warriors\\PMW00057.fit");
        WriteBytes(game.DataFolder() / "Missions" / "Profiles" / "ziggy.fit", profile);
        WriteBytes(game.DataFolder() / "Missions" / "Warriors" / "rookie.fit", pilot);
        static_cast<void>(MakeOwnMap(game));
        std::string text = Bytes(game.TextPath(OwnMap));
        REQUIRE(text.contains(Objectives));
        text.replace(text.find(Objectives), Objectives.size(), Unit);
        WriteBytes(game.TextPath(OwnMap), text);
        const Ran built = Run({"build", OwnMap});
        REQUIRE_EQ(std::format("{}: {}", built.Code, built.Code == Done ? "" : built.Text), "0: ");
        const std::filesystem::path package = game.DataFolder().parent_path() / "sent.mcgmap";
        const Ran made = Run({"pack", OwnMap, "--author", "Wren", "--out", package.string()});
        REQUIRE_EQ(std::format("{}: {}", made.Code, made.Code == Done ? "" : made.Text), "0: ");
        packed = Bytes(package);
    }

    enum class Text : uint8_t
    {
        Whole,
        Mistaken,
        Without
    };

    for (const Text state : {Text::Whole, Text::Mistaken, Text::Without})
    {
        const std::string name = std::format("finished-units-{}", static_cast<int32_t>(state));
        MCTest::Scope named(name.c_str());
        MCMapPackage::MCResult<MCMapPackage::MCPackage> sent =
            MCMapPackage::FromBytes(std::vector<uint8_t>(packed.begin(), packed.end()));
        REQUIRE(sent.has_value());
        const auto text = std::ranges::find_if(sent->Files, [](const MCMapPackage::MCMapFile& file)
                                               { return file.Path.ends_with(TextEnd); });
        REQUIRE(text != sent->Files.end());

        if (state == Text::Mistaken)
        {
            std::string words(text->Bytes.begin(), text->Bytes.end());
            constexpr std::string_view There = "\"rookie\"";
            REQUIRE(words.contains(There));
            words.replace(words.find(There), There.size(), "\"nobody\"");
            text->Bytes.assign(words.begin(), words.end());
        }
        else if (state == Text::Without)
        {
            sent->Files.erase(text);
        }

        const MCMapPackage::MCResult<std::vector<uint8_t>> made =
            MCMapPackage::Zip(sent->List.Facts, std::move(sent->Files));
        REQUIRE(made.has_value());
        const MCEditorTestGame game(name);
        game.TakeUnitArchive();
        const std::filesystem::path package = game.DataFolder().parent_path() / "Maps" / "sent.mcgmap";
        WriteBytes(package, std::string(made->begin(), made->end()));
        const Ran copied = Run({"new", "mycopy", "--from", OwnMap});
        CHECK_EQ(std::format("{}: {}", copied.Code, copied.Code == Done ? "" : copied.Text), "0: ");
        const MCMissionReading is = MCReadMission(Bytes(game.TextPath("mycopy")));
        CHECK(is.Mistakes.empty());
        REQUIRE_EQ(is.Mission.Units.size(), 1);
        CHECK_EQ(is.Mission.Units[0].UnitFile, "ziggy");
        CHECK_EQ(is.Mission.Units[0].PilotFile, "rookie");
        CHECK_EQ(Bytes(game.DataFolder() / "Missions" / "Profiles" / "ziggy.fit"), profile);
        CHECK_EQ(Bytes(game.DataFolder() / "Missions" / "Warriors" / "rookie.fit"), pilot);

        // Without the package the copy is whole, and so is what is made of it for others.
        std::filesystem::remove(package);
        CHECK_EQ(Run({"build", "mycopy"}).Code, Done);
        const std::filesystem::path others = game.DataFolder().parent_path() / "mine.mcgmap";
        CHECK_EQ(Run({"pack", "mycopy", "--author", "Wren", "--out", others.string()}).Code, Done);
        const std::string bytes = Bytes(others);
        const MCMapPackage::MCResult<MCMapPackage::MCPackage> mine =
            MCMapPackage::FromBytes(std::vector<uint8_t>(bytes.begin(), bytes.end()));
        REQUIRE(mine.has_value());
        CHECK(std::ranges::contains(mine->Files, "data/missions/profiles/ziggy.fit", &MCMapPackage::MCMapFile::Path));
        CHECK(std::ranges::contains(mine->Files, "data/missions/warriors/rookie.fit", &MCMapPackage::MCMapFile::Path));
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission("mycopy", true));
        const std::string listed(ownProfilesToPack(*document.map, "mycopy").GetString());
        CHECK(listed.contains("Data\\Missions\\Profiles\\ziggy.fit\n"));
        CHECK(listed.contains("Data\\Missions\\Warriors\\rookie.fit\n"));
    }
}

/// <summary>
/// A map's package can bring the scripts its units run, and files that those include: a copy has them all, so it plays, and
/// goes to other players, without the package.
/// </summary>
TEST_CASE("Finished map: a copy of an added map has the scripts of its units that only the package had")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Objectives = "\n  \"objectives\"";
    constexpr std::string_view Unit = "\n  \"units\": { \"guard\": { \"type\": \"Mad Cat A\", \"at\": [178, 178], "
                                      "\"side\": \"third side\", \"script\": \"Lookout\" } },\n  \"objectives\"";
    const std::map<std::string, std::string> scripts = {{"lookout.abl", UnitScript("#include_ \"lookout.abi\"\n")},
                                                        {"lookout.abi", "#include_ \"lookmore.abi\"\n"},
                                                        {"lookmore.abi", "// Nothing yet.\n"}};
    std::string packed;

    {
        const MCEditorTestGame game("finished-scripts");
        TakeMissions(game);
        static_cast<void>(MakeOwnMap(game));
        std::string text = Bytes(game.TextPath(OwnMap));
        REQUIRE(text.contains(Objectives));
        text.replace(text.find(Objectives), Objectives.size(), Unit);
        WriteBytes(game.TextPath(OwnMap), text);

        for (const auto& [file, script] : scripts)
        {
            WriteBytes(game.DataFolder() / "Missions" / "Warriors" / file, script);
        }

        const Ran built = Run({"build", OwnMap});
        REQUIRE_EQ(std::format("{}: {}", built.Code, built.Code == Done ? "" : built.Text), "0: ");
        const std::filesystem::path package = game.DataFolder().parent_path() / "sent.mcgmap";
        const Ran made = Run({"pack", OwnMap, "--author", "Wren", "--out", package.string()});
        REQUIRE_EQ(std::format("{}: {}", made.Code, made.Code == Done ? "" : made.Text), "0: ");
        packed = Bytes(package);
    }

    const MCEditorTestGame game("finished-scripts-copy");
    game.TakeUnitArchive();
    const std::filesystem::path package = game.DataFolder().parent_path() / "Maps" / "sent.mcgmap";
    WriteBytes(package, packed);
    const Ran copied = Run({"new", "mycopy", "--from", OwnMap});
    CHECK_EQ(std::format("{}: {}", copied.Code, copied.Code == Done ? "" : copied.Text), "0: ");

    for (const auto& [file, script] : scripts)
    {
        CHECK_EQ(Bytes(filePath(CString((game.DataFolder() / "Missions" / "Warriors" / file).c_str()))), script);
    }

    std::filesystem::remove(package);
    const Ran built = Run({"build", "mycopy"});
    CHECK_EQ(std::format("{}: {}", built.Code, built.Code == Done ? "" : built.Text), "0: ");
    const std::filesystem::path others = game.DataFolder().parent_path() / "mine.mcgmap";
    CHECK_EQ(Run({"pack", "mycopy", "--author", "Wren", "--out", others.string()}).Code, Done);
}

/// 1998's .dpk gives its map's ground a name of its own, and the list took it for the map's: the map was there to open, and
/// opening it failed ("Couldn't open the ...\\Data\\Terrain\\mybase.fit file.").
TEST_CASE("Finished map: a .dpk in the game's Maps folder opens by its map's name, whatever its ground is called")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    static constexpr std::string_view OwnPart = "function OwnPass;\ncode\n    Flag1 = TRUE;\nendfunction;\n";
    constexpr std::string_view GroundName = "3f2504e0_4f89_11d3_9a0c_0305e82c3301";
    constexpr std::string_view Terrain = "terrain/";
    // Its script has a name of its own too, as a map made by hand may, and includes the maker's part by the old one.
    constexpr std::string_view ScriptName = "script";
    std::vector<FastEntry> packed;
    FastEntry room;
    MCMissionReading was;

    {
        const MCEditorTestGame game("finished-dpk-made");
        TakeMissions(game);
        WriteBytes(game.DataFolder() / "Missions" / "mybase_OWN.abi", OwnPart);

        const auto rename = [](std::string& bytes, std::string_view format, std::string_view name)
        {
            const std::string named = std::vformat(format, std::make_format_args(OwnMap));
            const size_t at = bytes.find(named);
            REQUIRE(at != std::string::npos);
            bytes.replace(at, named.size(), std::vformat(format, std::make_format_args(name)));
        };

        for (auto& [file, bytes] : MakeOwnMap(game))
        {
            std::string path = file;
            std::ranges::transform(path, path.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });

            if (path.starts_with(Terrain))
            {
                path = std::format("{}{}{}", Terrain, GroundName, path.substr(Terrain.size() + strlen(OwnMap)));
            }
            else if (path == std::format("missions/{}.fit", OwnMap))
            {
                rename(bytes, "TerrainFileName = \"{}\"", GroundName);
                rename(bytes, "ScenarioScript = \"{}\"", ScriptName);
            }
            else if (path == std::format("missions/{}.abl", OwnMap))
            {
                path = std::format("missions/{}.abl", ScriptName);
            }

            std::ranges::replace(path, '/', '\\');
            const bool isRoom = path.ends_with(".mpk");
            (isRoom ? room : packed.emplace_back()) = MCFastFileFixture::FastEntry{
                .Name = "data\\" + path, .Data = std::vector<uint8_t>(bytes.begin(), bytes.end())};
        }

        was = MCReadMission(Bytes(game.TextPath(OwnMap)));
        REQUIRE(was.Mistakes.empty());
    }

    REQUIRE(!room.Name.empty());
    const auto dpk = [&packed](FastEntry start)
    {
        const std::vector<uint8_t> made =
            BuildFastFile({std::move(start), {.Name = "sent.fst", .Data = BuildFastFile(packed)}});
        return std::string(made.begin(), made.end());
    };

    const MCEditorTestGame game("finished-dpk");
    game.TakeUnitArchive();
    const std::filesystem::path maps = game.DataFolder().parent_path() / "Maps";
    // With other heights by the map's name, which its mission doesn't name.
    packed.push_back({.Name = std::format("data\\terrain\\{}.elv", OwnMap), .Data = {'x'}});
    WriteBytes(maps / "sent.dpk", dpk(room));
    packed.pop_back();

    {
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        const std::vector<MapListing> listed = document.listMaps();
        const MapListing* const map = ByRoom(listed, OwnMap);
        REQUIRE(map != nullptr);
        CHECK(map->added);
        CHECK(!map->mayBeDeleted());
        CHECK(map->match == std::optional(true));
        CHECK_EQ(map->shown(), OwnMap);
        CHECK_EQ(map->tiles, 120);
        REQUIRE(document.openMission(map->name, true, map->room));
        CHECK_EQ(document.GetTitle(), CString(OwnMap));
        CHECK(document.GetPathName().IsEmpty());
        // The map maker's own part of the script, which a copy keeps, is no difference.
        REQUIRE(document.readBackNotes.has_value());
        CHECK_EQ(std::ranges::count_if(*document.readBackNotes, [](const std::string& note)
                                       { return note.contains("Own") || note.contains("Flag1"); }),
                 0);
    }

    // One that CHOOSE MAP leaves out has the ground its mission names too.
    {
        const std::filesystem::path table = game.DataFolder() / "savegame" / "fan_maps.json";
        WriteBytes(table, std::format("{{\"maps\": {{\"{}.mpk\": {{\"listed\": false}}}}}}", OwnMap));
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        const std::vector<MapListing> listed = document.listMaps();
        const MapListing* const map = ByRoom(listed, OwnMap);
        REQUIRE(map != nullptr);
        CHECK_EQ(map->name, CString(std::string(GroundName).c_str()));
        std::filesystem::remove(table);
    }

    CHECK_EQ(Run({"check", OwnMap}).Code, Done);
    const Ran copied = Run({"new", "mycopy", "--from", OwnMap});
    CHECK_EQ(std::format("{}: {}", copied.Code, copied.Code == Done ? "" : copied.Text), "0: ");
    const MCMissionReading is = MCReadMission(Bytes(game.TextPath("mycopy")));
    CHECK(is.Mistakes.empty());
    CHECK_EQ(is.Mission.Units.size(), was.Mission.Units.size());
    // Its script comes too, by the name the mission's script gives it.
    CHECK_EQ(Bytes(game.DataFolder() / "Missions" / "mycopy_OWN.abi"), OwnPart);
    CHECK_EQ(Run({"build", "mycopy"}).Code, Done);
    CHECK(Bytes(game.DataFolder() / "Missions" / "mycopy.ABL").contains(" OwnPass;"));

    // So does one it includes by its folder too, as the game takes it, and not another by the script's own name.
    const std::string scriptFile = std::format("data\\missions\\{}.abl", ScriptName);
    const auto script = std::ranges::find(packed, scriptFile, &FastEntry::Name);
    REQUIRE(script != packed.end());
    std::string words(script->Data.begin(), script->Data.end());
    constexpr std::string_view Included = "#include_ \"mybase_OWN.abi\"";
    const size_t include = words.find(Included);
    REQUIRE(include != std::string::npos);
    words.replace(include, Included.size(), "#include \"data\\missions\\mybase_OWN.abi\"");
    script->Data.assign(words.begin(), words.end());
    WriteBytes(maps / "sent.dpk", dpk(room));
    WriteBytes(game.DataFolder() / "Missions" / std::format("{}_OWN.abi", ScriptName), "// theirs\n");
    CHECK_EQ(Run({"new", "bypath", "--from", OwnMap}).Code, Done);
    CHECK_EQ(Bytes(game.DataFolder() / "Missions" / "bypath_OWN.abi"), OwnPart);
    CHECK(!Bytes(game.TextPath("bypath")).contains("is missing"));

    // Without the file, a copy has none, and the notes say so.
    std::erase_if(packed, [](const FastEntry& entry) { return entry.Name == "data\\missions\\mybase_own.abi"; });
    WriteBytes(maps / "sent.dpk", dpk(room));
    CHECK_EQ(Run({"new", "without", "--from", OwnMap}).Code, Done);
    CHECK(!std::filesystem::exists(game.DataFolder() / "Missions" / "without_OWN.abi"));
    CHECK(Bytes(game.TextPath("without")).contains("The script file \"mybase_own.abi\" is missing."));

    // So does a single-player one, by its save.
    const MCEditorTestGame other("finished-dpk-solo");
    other.TakeUnitArchive();
    packed.push_back({.Name = std::format("data\\missions\\campaign{}.fit", OwnMap), .Data = {'[', ']'}});
    // With other heights too, as the match map has above.
    packed.push_back({.Name = std::format("data\\terrain\\{}.elv", OwnMap), .Data = {'x'}});
    WriteBytes(other.DataFolder().parent_path() / "Maps" / "sent.dpk",
               dpk({.Name = std::format("data\\savegame\\{}.sol", OwnMap), .Data = {'x'}}));
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const std::vector<MapListing> listed = document.listMaps();
    const MapListing* const map = ByRoom(listed, OwnMap);
    REQUIRE(map != nullptr);
    CHECK(map->added);
    CHECK(map->match == std::optional(false));
    CHECK_EQ(map->name, CString(std::string(GroundName).c_str()));
    // An added map's name says enough: its ground's is a number.
    CHECK_EQ(map->shown(), std::string(OwnMap));
    CHECK(document.openMapAlone(map->name, true));
    const Ran shown = Run({"show", OwnMap});
    CHECK_EQ(shown.Code, Done);
    CHECK(shown.Text.contains("a single-player map"));
}

/// A map of the game's own that was made in the editor (the Starbase) is in its archives with its mission's text and script.
TEST_CASE("Finished map: a map in the game's archives with its mission's text opens from that")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    static constexpr std::string_view OwnPart = "function OwnPass;\ncode\n    Flag1 = TRUE;\nendfunction;\n";
    constexpr std::string_view MissingPart =
        "The script uses the file \"mybase_OWN.abi\", which is missing. Your copy will not have it.";
    std::vector<FastEntry> packed;
    std::string text;
    std::string room;
    std::string settings;

    {
        const MCEditorTestGame game("finished-archived-made");
        TakeMissions(game);
        WriteBytes(game.DataFolder() / "Missions" / "mybase_OWN.abi", OwnPart);

        for (auto& [file, bytes] : MakeOwnMap(game))
        {
            std::string path = "data\\" + file;
            std::ranges::replace(path, '/', '\\');
            std::ranges::transform(path, path.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
            settings = path == "data\\missions\\mybase.fit" ? bytes : settings;

            if (path.ends_with(".mpk"))
            {
                room = bytes;
            }
            else
            {
                packed.push_back({.Name = std::move(path), .Data = {bytes.begin(), bytes.end()}});
            }
        }

        text = Bytes(game.TextPath(OwnMap));
    }

    REQUIRE(!room.empty());
    REQUIRE(!settings.empty());
    packed.push_back({.Name = "data\\missions\\mybase.mission.json", .Data = {text.begin(), text.end()}});

    // Without the script that the mission's includes, it opens with a note.
    {
        std::vector<FastEntry> fewer = packed;
        std::erase_if(fewer, [](const FastEntry& entry) { return entry.Name == "data\\missions\\mybase_own.abi"; });
        REQUIRE_EQ(fewer.size() + 1, packed.size());
        const std::vector<uint8_t> without = BuildFastFile(fewer);
        const MCEditorTestGame game("finished-archived-without");
        game.TakeUnitArchive();
        WriteBytes(game.DataFolder().parent_path() / "MYBASE.FST", std::string(without.begin(), without.end()));
        WriteBytes(game.DataFolder() / "savegame" / "mybase.mpk", room);
        const Ran copied = Run({"new", "mycopy", "--from", OwnMap});
        CHECK_EQ(copied.Code, Done);
        CHECK(copied.Text.contains(std::format("\n{}\n", MissingPart)));
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        const std::vector<MapListing> maps = document.listMaps();
        const MapListing* const listed = ByRoom(maps, OwnMap);
        REQUIRE(listed != nullptr);
        REQUIRE(document.openMission(listed->name, true, listed->room));
        REQUIRE(document.readBackNotes.has_value());
        CHECK(*document.readBackNotes == std::vector<std::string>{std::string(MissingPart)});
    }

    const std::vector<uint8_t> archive = BuildFastFile(packed);
    const MCEditorTestGame game("finished-archived");
    game.TakeUnitArchive();
    WriteBytes(game.DataFolder().parent_path() / "MYBASE.FST", std::string(archive.begin(), archive.end()));
    WriteBytes(game.DataFolder() / "savegame" / "mybase.mpk", room);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const std::vector<MapListing> maps = document.listMaps();
    const MapListing* const listed = ByRoom(maps, OwnMap);
    REQUIRE(listed != nullptr);
    REQUIRE(document.openMission(listed->name, true, listed->room));
    // Nothing is read back out of the finished files.
    CHECK(!document.readBackNotes.has_value());
    CHECK_EQ(document.missionText.text, text);
    const std::string mission = MCMissionText(MCReadMission(text).Mission);
    CHECK_EQ(MCMissionText(missionOf(*document.map)), mission);
    const auto script = document.ownScript();
    REQUIRE(script.has_value() && script->has_value());
    CHECK_EQ(std::string((*script)->begin(), (*script)->end()), OwnPart);
    REQUIRE(document.saveAll(game.MapPath("mycopy"), true));
    CHECK_EQ(MCMissionText(MCReadMission(Bytes(game.TextPath("mycopy"))).Mission), mission);
    CHECK_EQ(Bytes(game.DataFolder() / "Missions" / "mycopy_OWN.abi"), OwnPart);

    // The game plays a loose mission of the name instead, which the archive's text says nothing of.
    WriteBytes(game.DataFolder() / "Missions" / "mybase.fit", settings);
    REQUIRE(document.openMission(listed->name, true, listed->room));
    CHECK(document.readBackNotes.has_value());
}

TEST_CASE("Finished map: a mission on another map's ground is never saved as that map's own")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view RoomEnd = ".mpk";
    std::vector<std::pair<std::string, std::string>> files;

    {
        const MCEditorTestGame game("finished-ground");
        TakeMissions(game);
        files = MakeOwnMap(game);
    }

    // Another player's folder has it finished, with a second room on its ground.
    const MCEditorTestGame game("finished-ground-other");
    game.TakeUnitArchive();

    for (const auto& [file, bytes] : files)
    {
        WriteBytes(game.DataFolder() / file, bytes);

        if (file.ends_with(RoomEnd))
        {
            WriteBytes((game.DataFolder() / file).parent_path() / "other.mpk", bytes);
        }
    }

    const std::map<std::string, std::string> before = FilesIn(game.DataFolder());

    for (const char* const verb : {"build", "read"})
    {
        const Ran refused = Run({verb, "other"});
        CHECK_EQ(refused.Code, NotRun);
        CHECK_EQ(refused.Text,
                 "other is on the ground of mybase, which stays as it is. Make a copy to change: --map new "
                 "NAME --from other\n");
    }

    CHECK(FilesIn(game.DataFolder()) == before);

    // The editor's document has no file yet, so Save asks for a name; and its notes go with it.
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const std::vector<MapListing> maps = document.listMaps();
    const auto other = std::ranges::find(maps, "other", &MapListing::room);
    REQUIRE(other != maps.end());
    CHECK_EQ(other->shown(), "other (mybase)");
    // Its ground is the other's too.
    CHECK(!other->mayBeDeleted());
    CHECK(std::ranges::find(maps, OwnMap, &MapListing::room)->mayBeDeleted());
    REQUIRE(document.openMission(OwnMap, true, "other"));
    CHECK(document.missionName().IsEmpty());
    CHECK(document.readBackNotes.has_value());
    const std::optional<bool> made =
        document.makeMap(true, NewMapSettings{.size = 0, .texture = 0, .water = 0, .forest = 0, .hill = 0});
    CHECK(made.has_value() && *made);
    CHECK(!document.readBackNotes.has_value());
}
#endif
