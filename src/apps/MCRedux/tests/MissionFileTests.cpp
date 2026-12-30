// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a mission's text put on a map, and a map's mission as its
// text (MCEditor/MissionFile.h), on the map editor's core without its windows (src/cmake/editor.cmake's mc_editor).
// Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"
#include "EditorTestFiles.h"
#include "EditorTestGame.h"

#include "../../MCEditor/ControlLink.h"
#include "../../MCEditor/EditorFiles.h"
#include "../../MCEditor/EditorMessage.h"
#include "../../MCEditor/MapDelete.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MultiMap.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/Objective.h"
#include "../../MCEditor/OwnScript.h"
#include "../../MCEditor/ObjectLibrary.h"
#include "../../MCEditor/PieceCatalog.h"
#include "../../MCEditor/SaveBackup.h"
#include "../../MCEditor/StaticObject.h"
#include "../../MCEditor/TileLibrary.h"
#include "../../MCEditor/UnitBrain.h"
#include "../../MCEditor/UnitRecord.h"

#include "logistics/MCMapPackage.h"
#include "update/MCUpdateLock.h"

#include <sqlite3.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    /// <summary>
    /// The environment variable that names a folder of an editor's missions with their maps: FitAbl.mdb, its database, and
    /// a folder "terrain" with each one's .fit, .elv and .obj. MissionsWanted: the names of those to try, all by default.
    /// </summary>
    constexpr const char* MissionsVariable = "MC_EDITOR_MISSIONS";
    constexpr const char* MissionsWanted = "MC_EDITOR_MISSION";

    using namespace MCEditorTestFiles;

    /// <summary><paramref name="text"/> with the first <paramref name="from"/> in it, which is there, as <paramref name="to"/>.</summary>
    std::string Replaced(std::string text, std::string_view from, std::string_view to)
    {
        const size_t at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    }

    /// <summary>The mistakes of <paramref name="mistakes"/>, a line each: its line in the text, and what it says.</summary>
    std::string LinesOf(const std::vector<MCTextMistake>& mistakes)
    {
        std::string lines;

        for (const MCTextMistake& mistake : mistakes)
        {
            lines += std::format("{}: {}\n", mistake.At.Line, mistake.What);
        }

        return lines;
    }

    /// <summary>Names the first line in which two texts differ.</summary>
    std::string FirstDifference(const std::string& before, const std::string& after)
    {
        std::istringstream a(before);
        std::istringstream b(after);
        std::string was;
        std::string is;

        for (int line = 1; true; line++)
        {
            const bool hasWas = static_cast<bool>(std::getline(a, was));
            const bool hasIs = static_cast<bool>(std::getline(b, is));

            if (!hasWas && !hasIs)
            {
                return "the same";
            }

            if (hasWas != hasIs || was != is)
            {
                return std::format("line {}: \"{}\" is \"{}\"", line, hasWas ? was : "(none)", hasIs ? is : "(none)");
            }
        }
    }

    /// <summary>Saves the map and its mission at <paramref name="path"/>: whether it did, and what it told.</summary>
    std::string SavedAndSaid(MapDocument& document, const char* path)
    {
        const bool saved = document.saveAll(path, true);
        return std::format("{}\n{}", saved ? "saved" : "not saved", MCEditorTestGame::Said());
    }

    /// <summary>
    /// Mends in <paramref name="map"/>'s mission what its text can't say, as neither makes sense: a side's first objective
    /// waiting for the one before it (the script then names an objective -1), and an area without its Extraction Marker.
    /// </summary>
    void MendMission(EditorMap& map)
    {
        std::map<int32_t, bool> hasFirst;

        for (Objective* objective : map.objectives)
        {
            if (!std::exchange(hasFirst[objective->side], true))
            {
                objective->afterLastAction = 0;
            }
        }

        for (const std::vector<MCMissionObjective>& objectives : missionOf(map).Objectives)
        {
            for (const MCMissionObjective& objective : objectives)
            {
                if (!objective.At.has_value())
                {
                    continue;
                }

                auto marker = std::make_unique<StaticObject>(flagObjectId(), objective.At->Col, objective.At->Row, 0);

                if (map.addObject(marker.get()))
                {
                    static_cast<void>(marker.release());
                }
            }
        }
    }
}

/// <summary>
/// Every mission of an editor's database, opened and saved, then written as text, put from it on its map as it was, and
/// saved again: the same files, byte for byte.
/// </summary>
TEST_CASE("Mission file: an editor's missions are the same after their text (MC_EDITOR_MISSIONS)")
{
    const char* variable = std::getenv(MissionsVariable);

    if (variable == nullptr || !MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::filesystem::path missions = variable;
    std::vector<std::string> names;

    if (const char* wanted = std::getenv(MissionsWanted); wanted != nullptr)
    {
        std::istringstream list(wanted);
        std::copy(std::istream_iterator<std::string>(list), {}, std::back_inserter(names));
    }
    else
    {
        for (const auto& entry : std::filesystem::directory_iterator(missions / "terrain"))
        {
            if (entry.path().extension() == ".elv")
            {
                names.push_back(entry.path().stem().string());
            }
        }
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("missions");
    game.TakeDatabase(missions / "FitAbl.mdb");

    for (const std::string& name : names)
    {
        const auto takeMap = [&]
        {
            for (const std::string_view extension : {".fit", ".elv", ".obj"})
            {
                std::filesystem::copy_file(missions / "terrain" / std::format("{}{}", name, extension),
                                           game.TerrainFolder() / std::format("{}{}", name, extension),
                                           std::filesystem::copy_options::overwrite_existing);
            }
        };

        takeMap();
        MCMissionSource mission;
        std::string text;
        std::map<std::string, std::string> before;
        std::string saved;

        {
            MapDocument document;
            REQUIRE(document.openMissions() != nullptr);

            if (!document.openMission(CString(name.c_str()), false))
            {
                FAIL_CHECK(std::format("{} doesn't open: {}", name, MCEditorTestGame::Said()));
                continue;
            }

            MendMission(*document.map);

            mission = missionOf(*document.map);
            text = MCMissionText(mission);

            if (const char* out = std::getenv("MC_EDITOR_TEXTS"); out != nullptr)
            {
                std::ofstream(std::filesystem::path(out) / (name + std::string(MCMissionSourceSuffix))) << text;
            }

            static_cast<void>(MCEditorTestGame::Said());
            saved = SavedAndSaid(document, game.MapPath(name));
            before = FilesIn(game.DataFolder());
        }

        takeMap();
        const MCMissionReading reading = MCReadMission(text);
        CHECK_EQ(std::format("{}: {}", name, LinesOf(reading.Mistakes)), std::format("{}: ", name));
        CHECK(reading.Mission == mission);
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMap(game.MapPath(name), mission.Kind == MCMissionKind::Match));
        CHECK_EQ(std::format("{}: {}", name, LinesOf(mistakesOnMap(*document.map, reading))),
                 std::format("{}: ", name));
        putMission(*document.map, reading.Mission);
        CHECK_EQ(FirstDifference(text, MCMissionText(missionOf(*document.map))), "the same");
        static_cast<void>(MCEditorTestGame::Said());
        CHECK_EQ(SavedAndSaid(document, game.MapPath(name)), saved);
        const std::map<std::string, std::string> after = FilesIn(game.DataFolder());

        for (const auto& [file, bytes] : before)
        {
            // The tiles the tile library has in use, of every map opened since the program started.
            if (file.ends_with(".pre"))
            {
                continue;
            }

            const auto found = after.find(file);
            const std::string difference =
                found == after.end() ? "isn't written" : FirstDifference(bytes, found->second);
            CHECK_EQ(std::format("{}: {}", file, difference), std::format("{}: the same", file));
        }

        CHECK_EQ(after.size(), before.size());
        static_cast<void>(MCEditorTestGame::Said());
    }
}

namespace
{
    /// <summary>A mission on Achilles, a stock match map, with its own control, turrets and gates.</summary>
    constexpr std::string_view Yard = R"({
  "format": 1,
  "kind": "match",
  "title": "The Yard",
  "description": "Take the plant.",
  "weather": "rain",
  "time limit": 20,
  "teams": { "team 1": { "drop weight": 300 }, "team 2": { "resource points": 50000 } },
  "third side": { "name": "Wardens" },
  "drop zones": { "team 1": [[60, 60], [66, 60], [72, 60]], "team 2": [[300, 60], [306, 60], [312, 60]] },
  "buildings": {
    "yard turrets": {
      "type": "Turret Control", "at": [235, 112], "side": "third side", "controls": ["left turret", "right turret"]
    },
    "left turret": { "type": "Missile Turret", "at": [238, 112] },
    "right turret": { "type": "Missile Turret", "at": [244, 112] },
    "plant": { "type": "Processing Plant", "at": [145, 103] }
  },
  "units": {
    "warden": {
      "type": "Mad Cat W", "at": [164, 118], "side": "third side", "facing": "northwest",
      "orders": { "do": "guard", "target": "plant", "engage": "long" }
    },
    "walker": {
      "type": "Armored Car", "at": [164, 122], "side": "third side",
      "orders": { "do": "patrol loop", "path": [[164, 122], [170, 126]] }
    },
    "taxi": { "type": "Sedan", "at": [166, 126], "side": "team 2", "comes in at": "2:00" }
  },
  "objectives": {
    "team 1": [
      { "do": "destroy buildings", "description": "Destroy the plant", "targets": ["plant"] },
      { "do": "move to area", "at": [120, 120], "radius": 90, "primary": false }
    ],
    "team 2": [{ "do": "destroy all enemies" }]
  },
  "markers": [[90, 90]]
}
)";
    constexpr const char* YardMap = "achilles";

    /// <summary>When each file of <paramref name="folder"/> and the folders in it was written, by their paths there.</summary>
    std::map<std::string, std::filesystem::file_time_type> TimesIn(const std::filesystem::path& folder)
    {
        std::map<std::string, std::filesystem::file_time_type> times;

        for (const auto& [file, bytes] : FilesIn(folder))
        {
            times.emplace(file, std::filesystem::last_write_time(folder / file));
        }

        return times;
    }

    /// <summary>Where a save of the map <paramref name="name"/> keeps the files as they were until it's whole.</summary>
    std::filesystem::path BackupOf(const MCEditorTestGame& game, std::string_view name)
    {
        return game.DatabasePath().parent_path() / "Saving" / name;
    }

    /// <summary>The rows of the editor's missions and what is in them, a line each.</summary>
    std::string RowsOf(MapDocument& document)
    {
        std::string rows;

        for (const char* table : {"NewMissions", "MissionAssignments", "MissionStructures", "Objectives",
                                  "ObjectiveScripting", "PlayerEntryPoints"})
        {
            sqlite3_stmt* query = nullptr;
            REQUIRE_EQ(sqlite3_prepare_v2(document.database.GetHandle(), std::format("SELECT * FROM {}", table).c_str(),
                                          -1, &query, nullptr),
                       SQLITE_OK);

            while (sqlite3_step(query) == SQLITE_ROW)
            {
                rows += table;

                for (int column = 0; column < sqlite3_column_count(query); column++)
                {
                    const auto* const value = reinterpret_cast<const char*>(sqlite3_column_text(query, column));
                    rows += std::format("|{}", value != nullptr ? value : "");
                }

                rows += "\n";
            }

            sqlite3_finalize(query);
        }

        return rows;
    }

    /// <summary>Opens Achilles as it ships, without a mission.</summary>
    void OpenYard(MapDocument& document, const MCEditorTestGame& game)
    {
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMap(game.MapPath(YardMap), true));
        static_cast<void>(MCEditorTestGame::Said());
    }

    /// <summary>The middle cell of the first tile of <paramref name="map"/> with a wall.</summary>
    MCMapCell FirstWall(EditorMap& map)
    {
        for (int32_t tile = 0; tile < map.maxRow * map.maxCol; tile++)
        {
            const MCMapCell at{.Col = tile % map.maxCol * MAP_CELLS_PER_TILE + 1,
                               .Row = tile / map.maxCol * MAP_CELLS_PER_TILE + 1};

            if (map.wallAtCell(at.Col, at.Row) != OVERLAY_NONE)
            {
                return at;
            }
        }

        FAIL("no wall");
        return {};
    }

    /// <summary>The first kind of mines the editor places.</summary>
    uint32_t MineId()
    {
        for (const PieceKind& kind : kindsOf(PiecePage::Buildings))
        {
            for (const Piece& piece : piecesOf(PiecePage::Buildings, kind.value))
            {
                if (MCIsPassedOverOnMap(objectFrame(piece.art.id).fitId))
                {
                    return piece.art.id;
                }
            }
        }

        FAIL("no mines");
        return 0;
    }
}

TEST_CASE("Mission file: a mission's text put on a stock map is saved and opened as it says")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("mission-file");
    game.TakeStockMap(YardMap);
    const MCMissionReading reading = MCReadMission(Yard);
    REQUIRE_EQ(LinesOf(reading.Mistakes), "");
    std::string text;

    {
        MapDocument document;
        OpenYard(document, game);
        REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);
        text = MCMissionText(missionOf(*document.map));
        CHECK_EQ(FirstDifference(MCMissionText(reading.Mission), text), "the same");
        CHECK_EQ(document.map->controlLinks.size(), size_t{1});

        // Put again, it takes the place of itself.
        putMission(*document.map, reading.Mission);
        CHECK_EQ(FirstDifference(text, MCMissionText(missionOf(*document.map))), "the same");
        CHECK_EQ(SavedAndSaid(document, game.MapPath(YardMap)), "saved\n");

        // The editor's database has no place for a match's names: a map opened from it has made ones.
        for (EditorObject* object : document.map->objects)
        {
            object->name.clear();
        }

        for (EditorObject* unit : document.map->movers)
        {
            unit->name.clear();
        }

        text = MCMissionText(missionOf(*document.map));
    }

    // Without its text, the mission is what the database keeps of it.
    std::filesystem::remove(game.TextPath(YardMap));

    {
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(CString(YardMap), true));
        CHECK_EQ(FirstDifference(text, MCMissionText(missionOf(*document.map))), "the same");
        CHECK_EQ(document.map->unlistedUnits, 0);
    }

    // EB-169: a unit of a type the editor doesn't know is left out, and the others and their orders are as they were.
    {
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        UnitRecord units(&document.database);
        units.Open(dbOpenDynaset, nullptr, 0);
        bool isChanged = false;

        for (; !units.IsEOF(); units.MoveNext())
        {
            if (!units.IsFieldNull(&units.m_VehicleID) && !isChanged)
            {
                constexpr long NoVehicle = 99900;
                units.Edit();
                units.m_VehicleID = NoVehicle;
                units.Update();
                isChanged = true;
            }
        }

        REQUIRE(isChanged);
        units.Close();
        REQUIRE(document.openMission(CString(YardMap), true));
        CHECK_EQ(document.map->unlistedUnits, 1);
        CHECK_EQ(document.map->movers.size(), reading.Mission.Units.size() - 1);
        static_cast<void>(MCEditorTestGame::Said());
        document.tellOfHiddenObjects();
        CHECK(MCEditorTestGame::Said().contains("does not know 1 of this mission's units"));
    }
}

/// <summary>
/// A save's warnings wait for an OK, and the map command and a second editor's folder write the same database: a box shown
/// before the rows were all written kept them from it.
/// </summary>
TEST_CASE("Mission file: a save's warnings are shown once it has let go of the missions' database")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-says-after");
    game.TakeStockMap(YardMap);
    MapDocument document;
    OpenYard(document, game);
    // A guard objective, and no time limit.
    const std::string guards = Replaced(Replaced(std::string(Yard), "\"time limit\": 20,", ""),
                                        "\"do\": \"destroy buildings\"", "\"do\": \"guard buildings\"");
    putMission(*document.map, MCReadMission(guards).Mission);
    std::optional<bool> isFree;
    atNextEditorMessage([&] { isFree = sqlite3_get_autocommit(document.database.GetHandle()) != 0; });
    CHECK_EQ(
        SavedAndSaid(document, game.MapPath("mine")),
        "saved\nWarning: This mission contains a guard objective yet no time limit. This mission may never end.\n");
    CHECK(isFree == std::optional(true));
}

TEST_CASE("Mission file: orders that wait for a wall to fall are kept, and a lost text's orders are told of")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("mission-orders");
    game.TakeStockMap(YardMap);
    std::string text;

    {
        MapDocument document;
        OpenYard(document, game);
        const MCMapCell wall = FirstWall(*document.map);
        MCMissionReading reading = MCReadMission(Yard);
        MCMissionUnitSource& walker = reading.Mission.Units[1];
        MCMissionOrders patrol = walker.Orders;
        walker.Orders = {.Do = MCUnitOrder::Sentry, .Until = {.WallDestroyed = wall}};
        walker.Then = {std::move(patrol)};
        text = MCMissionText(reading.Mission);
        reading = MCReadMission(text);
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);
        text = MCMissionText(missionOf(*document.map));
        CHECK_EQ(FirstDifference(MCMissionText(reading.Mission), text), "the same");
        CHECK_EQ(SavedAndSaid(document, game.MapPath(YardMap)), "saved\n");
    }

    const auto open = [](MapDocument& document)
    {
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(CString(YardMap), true));
        static_cast<void>(MCEditorTestGame::Said());
        document.tellOfHiddenObjects();
    };

    {
        MapDocument document;
        open(document);
        CHECK_EQ(MCEditorTestGame::Said(), "");
        CHECK_EQ(FirstDifference(text, MCMissionText(missionOf(*document.map))), "the same");
    }

    std::filesystem::remove(game.TextPath(YardMap));
    MapDocument document;
    open(document);
    CHECK(
        MCEditorTestGame::Said().starts_with("Units whose orders the editor cannot find: 1. Their orders are only in"));
}

namespace
{
    /// <summary>The script a save wrote of the one mission in <paramref name="game"/>: every file of it.</summary>
    std::string ScriptOf(const MCEditorTestGame& game)
    {
        std::string script;

        for (const auto& [file, bytes] : FilesIn(game.DataFolder()))
        {
            std::string name = file;
            std::ranges::transform(name, name.begin(),
                                   [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });

            if (name.ends_with(".abl") || name.ends_with(".abi"))
            {
                script += bytes;
            }
        }

        return script;
    }
}

/// <summary>
/// A match with more primary objectives for team 1 than for team 2: each team wins by its own number of them (EB-167).
/// </summary>
TEST_CASE("Mission file: a match's results count each team's own primary objectives")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("match-results");
    game.TakeStockMap(YardMap);
    const MCMissionReading reading =
        MCReadMission(Replaced(std::string(Yard), "\"primary\": false", "\"primary\": true"));
    REQUIRE_EQ(LinesOf(reading.Mistakes), "");
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, reading.Mission);
    CHECK_EQ(SavedAndSaid(document, game.MapPath(YardMap)), "saved\n");
    const std::string script = ScriptOf(game);
    CHECK(script.contains("if ((VictoryLevel >= 2) AND (ClanVictoryLevel < 1)) then"));
    CHECK(script.contains("if ((ClanVictoryLevel >= 1) AND (VictoryLevel < 2)) then"));
    CHECK(script.contains("if ((ClanVictoryLevel >= 1) AND (VictoryLevel >= 2)) then"));
}

TEST_CASE("Mission file: a map of the game opens out of its archives, and a saved one by its text")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("mission-text");
    game.TakeMapArchive();
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const std::vector<MapListing> maps = document.listMaps();
    const auto listed = std::ranges::find(maps, CString(YardMap), &MapListing::name);
    REQUIRE(listed != maps.end());
    CHECK(!listed->own);

    // The game's own map has no name to be saved under.
    REQUIRE(document.openMission(CString(YardMap), true));
    CHECK(document.GetPathName().IsEmpty());
    CHECK(!document.map->objects.empty());
    CHECK_EQ(MCEditorTestGame::Said(), "");

    constexpr const char* OwnMap = "myyard";
    const auto textOnDisk = [&game] { return Bytes(game.TextPath(OwnMap)); };
    // As another program does: the editor takes the change once the file has stayed as it is.
    const auto writeText = [&game, &document](std::string_view text)
    {
        WriteBytes(game.TextPath(OwnMap), text);
        CHECK(!document.changedOnDisk());
        return document.changedOnDisk();
    };

    putMission(*document.map, MCReadMission(Yard).Mission);
    CHECK_EQ(SavedAndSaid(document, game.MapPath(OwnMap)), "saved\n");
    document.nameDocument(game.MapPath(OwnMap));
    const std::string saved = textOnDisk();
    CHECK_EQ(saved, MCMissionText(missionOf(*document.map)));
    CHECK(!document.changedOnDisk());

    // What a person writes in the file shows on the map, and their comment stays when the editor saves.
    const std::string commented = "// Mine.\n" + Replaced(saved, "\"The Yard\"", "\"The Old Yard\"");
    REQUIRE(writeText(commented));
    REQUIRE(document.takeFromDisk());
    CHECK(!document.changedOnDisk());
    CHECK_EQ(missionOf(*document.map).Title, "The Old Yard");
    CHECK_EQ(SavedAndSaid(document, game.MapPath(OwnMap)), "saved\n");
    CHECK_EQ(textOnDisk(), commented);

    // With a mistake the map stays as it was, the mistake is listed, and a save asks before it writes over the text.
    REQUIRE(writeText(Replaced(commented, "\"guard\"", "\"gaurd\"")));
    CHECK(!document.takeFromDisk());
    CHECK(!document.changedOnDisk());
    CHECK_EQ(document.map->movers.size(), size_t{3});
    const MapProblems problems = document.findProblems();
    REQUIRE(!problems.list.empty());
    CHECK_EQ(problems.list.front().Sentence, "myyard.mission.json, line 35: units, warden, orders: \"do\" can't be "
                                             "\"gaurd\"; did you mean \"guard\"?");
    CHECK_EQ(SavedAndSaid(document, game.MapPath(OwnMap)),
             "saved\nmyyard.mission.json has mistakes, so the map doesn't show what it says.\n\nReplace it with the "
             "mission on the map?\n");
    CHECK(document.missionText.mistakes.empty());

    // Kept over a text with a mistake, a save asks all the same.
    REQUIRE(writeText(Replaced(commented, "\"guard\"", "\"gaurd\"")));
    document.keepOverDisk();
    CHECK(!document.changedOnDisk());
    CHECK(SavedAndSaid(document, game.MapPath(OwnMap)).contains("has mistakes"));

    // A save that stops part way (a folder is in its way here) isn't another program's change.
    const std::filesystem::path objects = game.TerrainFolder() / std::format("{}.obj", OwnMap);
    std::filesystem::remove(objects);
    std::filesystem::create_directory(objects);
    CHECK(!document.saveMap(game.MapPath(OwnMap), true, MissionSave::Full));
    CHECK(!document.changedOnDisk());
    CHECK(!document.changedOnDisk());
    std::filesystem::remove(objects);
    static_cast<void>(MCEditorTestGame::Said());

    // A text written before its map is asked about by a save under its name.
    constexpr const char* TextAlone = "alone";
    WriteBytes(game.TextPath(TextAlone), commented);
    CHECK(
        SavedAndSaid(document, game.MapPath(TextAlone)).contains("alone.mission.json is there already, without a map"));
    deleteMap(document.database, TextAlone);
    document.nameDocument(game.MapPath(OwnMap));

    // Kept over what another program wrote, the map is what the next save writes, without a question.
    REQUIRE(writeText(commented));
    document.keepOverDisk();
    CHECK(!document.changedOnDisk());
    CHECK_EQ(SavedAndSaid(document, game.MapPath(OwnMap)), "saved\n");

    // Deleted, nothing of the map or its mission is left, and the list has the game's own only.
    const auto ownMaps = [&document] { return std::ranges::count(document.listMaps(), true, &MapListing::own); };
    CHECK_EQ(ownMaps(), 1);
    deleteMap(document.database, OwnMap);
    CHECK_EQ(ownMaps(), 0);

    for (const auto& [file, bytes] : FilesIn(game.DataFolder() / "Missions"))
    {
        CHECK_EQ(file, "nothing left");
    }

    MissionRecordSet missions(&document.database);
    missions.Open(dbOpenDynaset, nullptr, 0);
    CHECK(!missions.FindFirst("[MissionName] = 'myyard'"));
}

namespace
{
    /// <summary>
    /// A new single-player mission in <paramref name="document"/>, as small as one can be saved: a drop zone and an enemy.
    /// </summary>
    void MakeSolo(MapDocument& document)
    {
        constexpr int32_t ZoneCell = 100;
        constexpr int32_t EnemyCell = 200;
        constexpr int32_t EnemySide = 2;
        const std::optional<bool> made =
            document.makeMap(false, NewMapSettings{.size = 0, .texture = 0, .water = 0, .forest = 0, .hill = 0});
        REQUIRE(made.has_value() && *made);
        REQUIRE(document.map->addObject(
            new StaticObject(makeObjectId(0, 0, 0, OBJECT_CLASS_DROPZONE), ZoneCell, ZoneCell, EnemySide)));
        REQUIRE(document.map->addMover(
            new MechObject(makeObjectId(0, 0, 0, OBJECT_CLASS_MECH), EnemyCell, EnemyCell, EnemySide, 0)));
        document.map->missionText.title = "The Patrol";
    }

    /// <summary>Whether another program's change of the open map's files shows, once they have stayed as they are.</summary>
    bool ShowsChange(MapDocument& document)
    {
        static_cast<void>(document.changedOnDisk());
        return document.changedOnDisk();
    }

    /// <summary>As <see cref="ShowsChange"/> has it: a byte more in the file, for a map's objects one that isn't read.</summary>
    void ChangeAsAnother(const std::filesystem::path& path)
    {
        WriteBytes(path, Bytes(path) + ' ');
    }
}

/// <summary>
/// A save that can't write one of its files stops before the first: a file the text goes through on its way was looked at by
/// none, and the map saved over then had another's ground and rows with its own mission.
/// </summary>
TEST_CASE("Mission file: a save over another map writes all of it or nothing")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-over");
    game.TakeStockMap(YardMap);
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("other")), "saved\n");
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    document.nameDocument(game.MapPath("mine"));

    std::filesystem::path beside = game.TextPath("other");
    beside += ".new";
    WriteBytes(beside, "");
    std::filesystem::permissions(beside, std::filesystem::perms::owner_read);
    MakeSolo(document);
    const std::map<std::string, std::string> before = FilesIn(game.DataFolder());
    CHECK(SavedAndSaid(document, game.MapPath("other")).starts_with("not saved\nCouldn't write "));
    CHECK(FilesIn(game.DataFolder()) == before);
    std::filesystem::permissions(beside, std::filesystem::perms::owner_all);
}

/// <summary>
/// The editor's own watch sleeps while a box is open, and Save Map Only didn't look: what another program did to the ground
/// is asked about by the save itself. Only what a save wrote is noted as the editor's own.
/// </summary>
TEST_CASE(
    "Mission file: a save asks before it writes over another program's ground, and leaves its other changes noticed")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-ground");
    game.TakeStockMap(YardMap);
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    const CString path = game.MapPath("mine");
    REQUIRE_EQ(SavedAndSaid(document, path), "saved\n");
    document.nameDocument(path);
    const auto question = [](std::string_view file)
    {
        return std::format(
            "saved\nAnother program changed {} after you opened it.\n\nReplace its changes with yours?\n", file);
    };

    for (const std::string_view extension : {".elv", ".obj"})
    {
        const std::string file = std::format("mine{}", extension);
        ChangeAsAnother(game.TerrainFolder() / file);
        CHECK_EQ(SavedAndSaid(document, path), question(file));
        CHECK_EQ(SavedAndSaid(document, path), "saved\n");
        CHECK(!ShowsChange(document));
    }

    // Every one is named, in one question.
    for (const std::filesystem::path& file :
         {game.TerrainFolder() / "mine.elv", game.TerrainFolder() / "mine.obj", game.TextPath("mine")})
    {
        ChangeAsAnother(file);
    }

    CHECK_EQ(SavedAndSaid(document, path), question("mine.elv, mine.obj and mine.mission.json"));
    CHECK_EQ(SavedAndSaid(document, path), "saved\n");

    // Save Map Only: it asks too, and a change of the mission's text, which it doesn't write, is still one.
    ChangeAsAnother(game.TerrainFolder() / "mine.elv");
    ChangeAsAnother(game.TextPath("mine"));
    CHECK(document.saveAll(path, false));
    document.nameDocument(path);
    CHECK_EQ("saved\n" + MCEditorTestGame::Said(), question("mine.elv"));
    CHECK(ShowsChange(document));
    CHECK_EQ(SavedAndSaid(document, path), question("mine.mission.json"));

    // The cell display's working files are beside the map's: what they are written for isn't its change.
    ChangeAsAnother(game.TerrainFolder() / "mine.obj");
    document.buildPathMaps();
    CHECK_EQ(MCEditorTestGame::Said(), "");
    CHECK(ShowsChange(document));

    // Nor is a save under another name.
    CHECK_EQ(SavedAndSaid(document, game.MapPath("other")), "saved\n");
    CHECK(ShowsChange(document));
}

/// <summary>
/// The window looked at the files, then waited for the map command that had the map, and saved over what that one had just
/// written without a question.
/// </summary>
TEST_CASE("Mission file: what another program writes while a save waits isn't saved over")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-waits");
    game.TakeStockMap(YardMap);
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    const CString path = game.MapPath("mine");
    REQUIRE_EQ(SavedAndSaid(document, path), "saved\n");
    document.nameDocument(path);
    const std::filesystem::path elevations = game.TerrainFolder() / "mine.elv";
    const auto asked = [](std::string_view files)
    {
        return std::format("Another program changed {} after you opened it.\n\nReplace its changes with yours?\n",
                           files);
    };

    constexpr std::string_view Refused =
        "Another program changed mine.elv while the save waited. Nothing was saved: save "
        "again to choose whose changes stay.\n";

    // A command has the map as the last question is answered, and writes it before it lets go.
    std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(game.DatabasePath().parent_path(), "mine.lock");
    std::jthread writing;
    ChangeAsAnother(game.TextPath("mine"));
    atNextEditorMessage(
        [&]
        {
            CHECK(other->TryExclusive());
            writing = std::jthread(
                [&]
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(300));
                    ChangeAsAnother(elevations);
                    other.reset();
                });
        });
    CHECK_EQ(SavedAndSaid(document, path), std::format("not saved\n{}{}", asked("mine.mission.json"), Refused));
    writing.join();
    CHECK_EQ(SavedAndSaid(document, path), "saved\n" + asked("mine.elv and mine.mission.json"));

    // A Quick Save and Save Map Only look again too.
    for (const std::function<bool()>& save :
         {std::function([&] { return document.saveWhole(path, true, MissionSave::Quick); }),
          std::function([&] { return document.saveAll(path, false); })})
    {
        ChangeAsAnother(game.TerrainFolder() / "mine.obj");
        atNextEditorMessage([&] { ChangeAsAnother(elevations); });
        CHECK(!save());
        CHECK_EQ(MCEditorTestGame::Said(), std::format("{}{}", asked("mine.obj"), Refused));
        CHECK(save());
        CHECK_EQ(MCEditorTestGame::Said(), asked("mine.elv and mine.obj"));
    }

    // Save Map Only doesn't write the mission's text, whoever changes it.
    ChangeAsAnother(elevations);
    atNextEditorMessage([&] { ChangeAsAnother(game.TextPath("mine")); });
    CHECK(document.saveAll(path, false));
    CHECK_EQ(MCEditorTestGame::Said(), asked("mine.elv"));
}

/// <summary>
/// A recovery copy is kept over the files it was made beside, but not over what another program wrote of them since: that
/// is asked about as any other change.
/// </summary>
TEST_CASE("Mission file: a recovery copy isn't saved over what was changed after it without a question")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-recovered");
    game.TakeStockMap(YardMap);
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    const CString path = game.MapPath("mine");
    REQUIRE_EQ(SavedAndSaid(document, path), "saved\n");
    document.nameDocument(path);

    // The copy is made after the last save, and is of the map as the editor had it.
    const std::filesystem::path copy = game.DataFolder() / "copy.elv";
    WriteBytes(copy, "a copy");
    const FileStamp copied = FileStamp::of(CString(copy.string().c_str()));
    document.keepOverDiskAsOf(copied);
    CHECK(!ShowsChange(document));
    CHECK_EQ(SavedAndSaid(document, path), "saved\n");

    for (const std::filesystem::path& changed : {game.TextPath("mine"), game.TerrainFolder() / "mine.obj"})
    {
        for (const std::filesystem::path& file : {game.TextPath("mine"), game.TerrainFolder() / "mine.obj",
                                                  game.TerrainFolder() / "mine.elv", game.TerrainFolder() / "mine.fit"})
        {
            std::filesystem::last_write_time(file, copied.written);
        }

        ChangeAsAnother(changed);
        std::filesystem::last_write_time(changed, copied.written + std::chrono::seconds(1));
        document.keepOverDiskAsOf(copied);
        CHECK(ShowsChange(document));
        CHECK_EQ(
            SavedAndSaid(document, path),
            std::format("saved\nAnother program changed {} after you opened it.\n\nReplace its changes with yours?\n",
                        changed.filename().string()));
        CHECK(!ShowsChange(document));
    }
}

/// <summary>
/// The letters 1998's editor puts before a match map's name make its briefings another mission's files: cross.txt is team
/// 2's of ross. And a mission saved over one of the other kind left that one's start, which the game went on listing.
/// </summary>
TEST_CASE("Mission file: a save keeps another mission's briefing, and takes the old kind's files away")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-kinds");
    game.TakeStockMap(YardMap);
    const std::filesystem::path missions = game.DataFolder() / "Missions";
    const std::filesystem::path saves = game.SavesFolder();
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    MakeSolo(document);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("cross")), "saved\n");
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("isoss")), "saved\n");
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("plain")), "saved\n");
    // By its row alone, as a mission of 1998's editor is known.
    std::filesystem::remove(game.TextPath("cross"));
    REQUIRE(std::filesystem::exists(saves / "plain.sol"));
    REQUIRE(std::filesystem::exists(missions / "campaignplain.fit"));

    const std::string yard(Yard);
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(yard).Mission);
    const std::map<std::string, std::string> before = FilesIn(game.DataFolder());
    CHECK_EQ(SavedAndSaid(document, game.MapPath("ross")),
             "not saved\ncross.txt is the briefing of cross. Save ross under another name.\n");
    CHECK_EQ(SavedAndSaid(document, game.MapPath("oss")),
             "not saved\nisoss.txt is the briefing of isoss. Save oss under another name.\n");
    CHECK(FilesIn(game.DataFolder()) == before);

    // A match map in a single-player mission's place, and the other way round.
    CHECK_EQ(SavedAndSaid(document, game.MapPath("plain")), "saved\n");
    CHECK(std::filesystem::exists(saves / "plain.mpk"));
    CHECK(std::filesystem::exists(missions / "cplain.txt"));
    CHECK(!std::filesystem::exists(saves / "plain.sol"));
    CHECK(!std::filesystem::exists(missions / "campaignplain.fit"));
    CHECK(!std::filesystem::exists(missions / "plain.txt"));
    CHECK_EQ(SavedAndSaid(document, game.MapPath("ark")), "saved\n");
    MakeSolo(document);
    CHECK_EQ(SavedAndSaid(document, game.MapPath("cark")),
             "not saved\ncark.txt is the briefing of ark. Save cark under another name.\n");
    CHECK_EQ(SavedAndSaid(document, game.MapPath("plain")), "saved\n");
    CHECK(std::filesystem::exists(saves / "plain.sol"));
    CHECK(!std::filesystem::exists(saves / "plain.mpk"));
    CHECK(!std::filesystem::exists(missions / "isplain.txt"));
    CHECK(!std::filesystem::exists(missions / "cplain.txt"));

    // Its text says the new kind before it's built, as one changed by hand does.
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(yard).Mission);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("flip")), "saved\n");
    MakeSolo(document);
    WriteBytes(game.TextPath("flip"), Bytes(game.TextPath("plain")));
    CHECK_EQ(SavedAndSaid(document, game.MapPath("flip")), "saved\n");
    CHECK(std::filesystem::exists(saves / "flip.sol"));
    CHECK(!std::filesystem::exists(saves / "flip.mpk"));
    CHECK(!std::filesystem::exists(missions / "isflip.txt"));
    CHECK(!std::filesystem::exists(missions / "cflip.txt"));

    // Two single-player missions called so are two: deleting one takes nothing of the other's.
    const std::string briefing = Bytes(missions / "cross.txt");
    CHECK(!briefing.empty());
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("ross")), "saved\n");
    deleteMap(document.database, "ross");
    CHECK(!std::filesystem::exists(missions / "ross.txt"));
    CHECK(Bytes(missions / "cross.txt") == briefing);
    // One whose files are gone has its row alone, as a delete by the original's Save box left it: it has no briefing.
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("cgone")), "saved\n");

    for (const auto& [file, bytes] : FilesIn(game.DataFolder()))
    {
        if (std::filesystem::path(file).stem() == "cgone")
        {
            std::filesystem::remove(game.DataFolder() / file);
        }
    }

    OpenYard(document, game);
    putMission(*document.map, MCReadMission(yard).Mission);
    CHECK_EQ(SavedAndSaid(document, game.MapPath("gone")), "saved\n");

    // A match map's two go with it.
    deleteMap(document.database, "ark");
    CHECK(!std::filesystem::exists(missions / "isark.txt"));
    CHECK(!std::filesystem::exists(missions / "cark.txt"));
}

/// <summary>
/// The map maker's own script is written by hand: a mission saved over another asks before its own goes over that one's,
/// and before that one's runs in it.
/// </summary>
TEST_CASE("Mission file: a save over another map asks about the scripts written by hand")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-scripts");
    game.TakeStockMap(YardMap);
    const auto script = [&game](std::string_view name)
    { return game.DataFolder() / "Missions" / std::format("{}_OWN.abi", name); };
    constexpr std::string_view Mine = "function OwnPass;\ncode\n    Flag1 = TRUE;\nendfunction;\n";
    constexpr std::string_view Others = "function OwnStart;\ncode\n    Flag2 = TRUE;\nendfunction;\n";
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("other")), "saved\n");
    // One written before its map is for the mission first saved under its name.
    WriteBytes(script("mine"), Mine);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    document.nameDocument(game.MapPath("mine"));
    const auto calls = [&game](std::string_view name)
    {
        const std::string text = Bytes(game.DataFolder() / "Missions" / std::format("{}.ABL", name));
        return std::pair(text.contains(" OwnStart;"), text.contains(" OwnPass;"));
    };

    CHECK(calls("mine") == std::pair(false, true));

    // A function in a comment isn't there for the game, which would stop at the call of it.
    WriteBytes(script("mine"), std::format("{}/*\n{}*/\n// function OwnPass;\n", Others, Mine));
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    CHECK(calls("mine") == std::pair(true, false));
    WriteBytes(script("mine"), Mine);

    WriteBytes(script("other"), Others);
    CHECK_EQ(SavedAndSaid(document, game.MapPath("other")),
             "saved\nother_OWN.abi is there already, with another script.\n\nReplace it with mine_OWN.abi?\n");
    CHECK(Bytes(script("other")) == Mine);
    CHECK(calls("other") == std::pair(false, true));
    // The same one isn't asked about.
    CHECK_EQ(SavedAndSaid(document, game.MapPath("other")), "saved\n");

    std::filesystem::remove(script("mine"));
    WriteBytes(script("other"), Others);
    CHECK_EQ(SavedAndSaid(document, game.MapPath("other")),
             "saved\nother_OWN.abi, the script of the map you replace, will run in this mission too.\n");
    CHECK(Bytes(script("other")) == Others);
    CHECK(calls("other") == std::pair(true, false));

    // One that's there and can't be read is no reason to write a mission without it.
    WriteBytes(script("mine"), Mine);

    for (const std::string_view name : {"mine", "other"})
    {
        const WithoutRights sealed(script(name), std::filesystem::perms::owner_read);
        const std::string stopped = SavedAndSaid(document, game.MapPath("other"));
        CHECK(stopped.starts_with("not saved\nCouldn't read "));
        CHECK(stopped.ends_with(std::format("{}_OWN.abi.\n", name)));
    }

    CHECK(Bytes(script("other")) == Others);

    // Nor is one that goes unread while the save's questions wait: it's asked for again as it's written.
    const auto mine = [&document]() -> std::string
    {
        const auto own = document.ownScript();

        if (!own.has_value())
        {
            return "unread";
        }

        return own->has_value() ? std::string((*own)->begin(), (*own)->end()) : "none";
    };

    CHECK_EQ(mine(), Mine);
    {
        const WithoutRights sealed(script("mine"), std::filesystem::perms::owner_read);
        CHECK_EQ(mine(), "unread");
    }

    std::filesystem::remove(script("mine"));
    CHECK_EQ(mine(), "none");
}

/// <summary>
/// A save that stops once it has written the ground and the mission puts back what was there: the map saved over had
/// another's ground under its own script, and had lost its start when the two were of different kinds.
/// </summary>
TEST_CASE("Mission file: a save that stops part way leaves the files as they were")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-late");
    game.TakeStockMap(YardMap);
    const std::filesystem::path saves = game.SavesFolder();
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("plain")), "saved\n");
    MakeSolo(document);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    document.nameDocument(game.MapPath("mine"));
    // Its campaign file by its whole path: one in the current folder isn't put back once the program has ended.
    CHECK(std::ranges::contains(document.filesOfSave(game.MapPath("mine"), true, MissionSave::Full),
                                EditorDataPath() + "\\Data\\Missions\\campaignmine.fit", &EditorSaveFile::path));
    const std::map<std::string, std::string> before = FilesIn(game.DataFolder());
    const std::map<std::string, std::filesystem::file_time_type> written = TimesIn(game.DataFolder());

    // The mission's FIT, the last but the script, is to go to a folder that isn't there: a save writes the units anew.
    document.database.Execute("CREATE TRIGGER late AFTER INSERT ON MissionAssignments BEGIN UPDATE NewMissions SET "
                              "MissionFileName = 'none/' || MissionName WHERE MissionID = NEW.MissionID; END");
    document.map->missionText.title = "Another";
    document.map->movers.front()->name = "another";
    const std::string rows = RowsOf(document);

    for (const char* name : {"plain", "mine", "fresh"})
    {
        CHECK_EQ(SavedAndSaid(document, game.MapPath(name)), "not saved\nPath not found\n");
        CHECK(FilesIn(game.DataFolder()) == before);
        // With their times: a map that is packed knows its files by them.
        CHECK(TimesIn(game.DataFolder()) == written);
        CHECK(!ShowsChange(document));
        CHECK(!std::filesystem::exists(BackupOf(game, name)));
        // The rows are the ones before too: none of a map that isn't there.
        CHECK(RowsOf(document) == rows);
    }

    document.database.Execute("DROP TRIGGER late");
    CHECK_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    CHECK_EQ(SavedAndSaid(document, game.MapPath("plain")), "saved\n");
    CHECK(std::filesystem::exists(saves / "plain.sol"));
    CHECK(!std::filesystem::exists(saves / "plain.mpk"));

    CHECK(RowsOf(document) != rows);
    CHECK(!std::filesystem::exists(BackupOf(game, "mine")));

    // One that couldn't be put back, as it can't be read, isn't written over.
    const std::map<std::string, std::string> after = FilesIn(game.DataFolder());
    {
        const WithoutRights sealed(game.TerrainFolder() / "mine.gmm", std::filesystem::perms::owner_read);
        CHECK(SavedAndSaid(document, game.MapPath("mine")).starts_with("not saved\nCouldn't copy "));
    }

    // Nor is any on a disk without room for the copies.
    {
        const FullDisk full(1000);
        CHECK(SavedAndSaid(document, game.MapPath("mine")).starts_with("not saved\nCouldn't copy "));
    }

    CHECK(FilesIn(game.DataFolder()) == after);
}

/// <summary>
/// A program that ended just after a save's rows were kept had the save's files undone under them when the editor next
/// started, and so had a save that was said to be made, when the list of its copies couldn't be taken away. A deleted map
/// came back without its mission.
/// </summary>
TEST_CASE("Mission file: a save or a delete isn't undone once its rows are kept")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    /// <summary>A document whose save can leave a list that is neither deleted nor emptied: a folder with a file.</summary>
    struct StuckDocument : MapDocument
    {
        std::filesystem::path stuck;

        bool writeSave(const CString& path, bool withMission, MissionSave save) override
        {
            const bool isWritten = MapDocument::writeSave(path, withMission, save);

            if (!stuck.empty())
            {
                std::filesystem::remove(stuck);
                std::filesystem::create_directory(stuck);
                WriteBytes(stuck / "held", "");
            }

            return isWritten;
        }
    };

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-rows");
    game.TakeStockMap(YardMap);
    StuckDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    document.nameDocument(game.MapPath("mine"));
    const std::filesystem::path list = BackupOf(game, "mine") / "files.txt";
    // By their names in small letters: one that is put back after it went has the letters it was deleted by.
    const auto filesNow = [&game]
    {
        std::map<std::string, std::string> files;

        for (const auto& [file, bytes] : FilesIn(game.DataFolder()))
        {
            files.emplace(MCMapPackage::Lowered(file), bytes);
        }

        return files;
    };

    const std::map<std::string, std::string> files = filesNow();
    const std::string rows = RowsOf(document);
    // The files that aren't as they were, and "rows" when those aren't.
    const auto changes = [&]
    {
        std::string changed;
        std::map<std::string, std::string> now = filesNow();

        for (const auto& [file, bytes] : files)
        {
            const auto there = now.extract(file);
            changed += there.empty() ? file + " is gone\n" : there.mapped() != bytes ? file + "\n" : "";
        }

        for (const auto& [file, bytes] : now)
        {
            changed += file + " is new\n";
        }

        return changed + (RowsOf(document) != rows ? "rows\n" : "");
    };

    // With its list there it would be undone, so it isn't made; and the copies stay as long as the list does.
    document.map->missionText.title = "Another";
    document.stuck = list;
    const std::string stopped = SavedAndSaid(document, game.MapPath("mine"));
    CHECK(stopped.starts_with("not saved\nCouldn't write "));
    CHECK(
        stopped.ends_with("files.txt.\nCouldn't put mine back as it was. The editor tries again when it next starts or "
                          "opens a map.\n"));
    CHECK_EQ(changes(), "");
    CHECK(std::filesystem::exists(BackupOf(game, "mine") / "text"));
    document.stuck.clear();
    std::filesystem::remove_all(BackupOf(game, "mine"));

    // Called as the rows are kept, which fails with anything but 0.
    std::optional<bool> isListThere;
    int answer = 0;
    std::function<int()> look = [&]
    {
        isListThere = std::filesystem::exists(list);
        return answer;
    };

    const auto called = [](void* function) { return (*static_cast<std::function<int()>*>(function))(); };
    sqlite3_commit_hook(document.database.GetHandle(), called, &look);

    // The list is gone by then, and the files can still be put back.
    answer = 1;
    CHECK(SavedAndSaid(document, game.MapPath("mine")).starts_with("not saved\n"));
    CHECK(isListThere == std::optional(false));
    CHECK_EQ(changes(), "");
    CHECK(!deleteMap(document.database, "mine"));
    CHECK(MCEditorTestGame::Said().starts_with("Couldn't delete mine ("));
    CHECK_EQ(changes(), "");

    answer = 0;
    isListThere.reset();
    CHECK_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    CHECK(isListThere == std::optional(false));
    CHECK(changes().ends_with("rows\n"));
    isListThere.reset();
    CHECK(deleteMap(document.database, "mine"));
    CHECK(isListThere == std::optional(false));
    sqlite3_commit_hook(document.database.GetHandle(), nullptr, nullptr);

    // What was cut short after that stays as it was written.
    const std::filesystem::path text = game.TextPath("mine");
    WriteBytes(text, "before");
    {
        SaveBackup backup("mine");
        REQUIRE(!backup.take({CString(text.c_str())}).has_value());
        WriteBytes(text, "after");
        CHECK(!backup.settle().has_value());
    }

    CHECK(document.openMissions() != nullptr);
    CHECK_EQ(MCEditorTestGame::Said(), "");
    CHECK_EQ(Bytes(text), "after");
    CHECK(!std::filesystem::exists(BackupOf(game, "mine")));
}

/// <summary>
/// The database can roll a save back by itself, as on a full disk: the rows written after that were kept, though the save
/// failed and its files were put back.
/// </summary>
TEST_CASE("Mission file: a save whose rows the database takes back writes no more of them")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-rolled-back");
    game.TakeStockMap(YardMap);
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    document.nameDocument(game.MapPath("mine"));
    const std::map<std::string, std::string> before = FilesIn(game.DataFolder());
    const std::string rows = RowsOf(document);
    document.map->dropZones.front()->cellCol += MAP_CELLS_PER_TILE;

    for (const char* table : {"MissionAssignments", "MissionStructures", "ObjectiveScripting"})
    {
        document.database.Execute(
            std::format("CREATE TRIGGER full BEFORE INSERT ON {} BEGIN SELECT RAISE(ROLLBACK, 'Full'); END", table)
                .c_str());
        const std::string said = SavedAndSaid(document, game.MapPath("mine"));
        CHECK_EQ(std::format("{}: {}", table, said.substr(0, said.find('\n'))), std::format("{}: not saved", table));
        CHECK(said.contains("Full"));
        CHECK_EQ(std::ranges::count(said, '\n'), 2);
        CHECK(RowsOf(document) == rows);
        CHECK(FilesIn(game.DataFolder()) == before);
        document.database.Execute("DROP TRIGGER full");
    }

    CHECK_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    CHECK(RowsOf(document) != rows);
}

/// <summary>
/// A command that was stopped, a crash or a power cut in the middle of a save left the map's files cut short, with nothing
/// to put them back from; for a new map, the name was taken by one that didn't open.
/// </summary>
TEST_CASE("Mission file: a save that was cut short is put back when a map is next opened")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-cut");
    game.TakeStockMap(YardMap);
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    document.nameDocument(game.MapPath("mine"));
    const std::map<std::string, std::string> before = FilesIn(game.DataFolder());
    const std::map<std::string, std::filesystem::file_time_type> written = TimesIn(game.DataFolder());
    const std::filesystem::path elevations = game.TerrainFolder() / "mine.elv";
    const std::filesystem::path added = game.DataFolder() / "Missions" / "Warriors" / "mineOrders.abl";
    constexpr std::string_view Ours = "what the save wrote";
    // Up to where one is when its program ends.
    const auto startSave = [&]
    {
        std::vector<CString> files;
        std::ranges::transform(document.filesOfSave(game.MapPath("mine"), true, MissionSave::Full),
                               std::back_inserter(files), &EditorSaveFile::path);
        SaveBackup backup("mine");
        REQUIRE(!backup.take(files).has_value());
        REQUIRE(backup.noteText(std::string(Ours)));
        WriteBytes(elevations, "cut sh");
        WriteBytes(game.TextPath("mine"), Ours);
        WriteBytes(added, "//  The orders");
        std::filesystem::remove(game.SavesFolder() / "mine.mpk");
    };

    constexpr std::string_view PutBack =
        "The editor stopped before it had written all of mine. Its files are as they were before that.\n";

    startSave();

    // While the program that writes it goes on, the files are its own, and it isn't saved over.
    {
        const std::unique_ptr<MCUpdateLock> other = MCUpdateLock::Open(game.DatabasePath().parent_path(), "mine.lock");
        REQUIRE(other != nullptr);
        REQUIRE(other->TryExclusive());
        const std::map<std::string, std::string> cut = FilesIn(game.DataFolder());
        CHECK(SavedAndSaid(document, game.MapPath("mine"))
                  .contains("Another program is writing mine. Nothing was saved"));
        CHECK(FilesIn(game.DataFolder()) == cut);
        // Nor is it opened, or taken for a change that is finished.
        CHECK(!ShowsChange(document));
        CHECK(!document.openMission("mine", true));
        CHECK_EQ(MCEditorTestGame::Said(), "Another program is writing mine. Open it again when that has finished.\n");
        OpenYard(document, game);
        CHECK(FilesIn(game.DataFolder()) == cut);
    }

    // As the editor starts, with the times the files had.
    CHECK(document.openMissions() != nullptr);
    CHECK_EQ(MCEditorTestGame::Said(), PutBack);
    CHECK(FilesIn(game.DataFolder()) == before);
    CHECK(TimesIn(game.DataFolder()) == written);
    CHECK(!std::filesystem::exists(BackupOf(game, "mine")));
    CHECK(document.openMission("mine", true));
    CHECK_EQ(MCEditorTestGame::Said(), "");

    // As the map itself opens: its text and its ground are of one save.
    startSave();
    CHECK(document.openMission("mine", true));
    CHECK_EQ(MCEditorTestGame::Said(), PutBack);
    CHECK_EQ(document.missionText.text, before.at("Missions/mine.mission.json"));
    CHECK(document.missionText.mistakes.empty());
    CHECK(FilesIn(game.DataFolder()) == before);

    // As the open one's change on the disk is taken, which is none then.
    startSave();
    CHECK(ShowsChange(document));
    CHECK(!document.takeFromDisk());
    CHECK_EQ(MCEditorTestGame::Said(), PutBack);
    CHECK(FilesIn(game.DataFolder()) == before);
    CHECK(!ShowsChange(document));

    // As it opens a map, too, and a text somebody has written since is theirs.
    startSave();
    WriteBytes(game.TextPath("mine"), "theirs");
    CHECK(document.openMap(game.MapPath(YardMap), true));
    CHECK_EQ(MCEditorTestGame::Said(), PutBack);
    CHECK_EQ(Bytes(game.TextPath("mine")), "theirs");
    WriteBytes(game.TextPath("mine"), before.at("Missions/mine.mission.json"));
    CHECK(FilesIn(game.DataFolder()) == before);

    // Stopped as it was put back, it goes on from there.
    startSave();
    std::filesystem::rename(BackupOf(game, "mine") / "0", elevations);
    REQUIRE(Bytes(elevations) == before.at("Terrain/mine.elv"));
    CHECK(document.openMap(game.MapPath(YardMap), true));
    CHECK_EQ(MCEditorTestGame::Said(), PutBack);
    CHECK(FilesIn(game.DataFolder()) == before);

    // A list that can't be read isn't one without files: the copies stay for when it can.
    startSave();
    {
        const WithoutRights sealed(BackupOf(game, "mine") / "files.txt", std::filesystem::perms::owner_read);
        CHECK(document.openMap(game.MapPath(YardMap), true));
        CHECK_EQ(MCEditorTestGame::Said(),
                 "Couldn't put mine back as it was. The editor tries again when it next starts or opens a map.\n");
    }

    CHECK(document.openMap(game.MapPath(YardMap), true));
    CHECK_EQ(MCEditorTestGame::Said(), PutBack);
    CHECK(FilesIn(game.DataFolder()) == before);

    // Nor is a text that can't be read somebody else's. What was put back the first time isn't tried again: a script
    // written by hand since, where the save's was, stays.
    startSave();
    {
        const WithoutRights sealed(game.TextPath("mine"), std::filesystem::perms::owner_read);
        CHECK(document.openMap(game.MapPath(YardMap), true));
        CHECK(MCEditorTestGame::Said().contains("mine.mission.json back as it was."));
    }

    CHECK(!std::filesystem::exists(added));
    WriteBytes(added, "by hand");
    CHECK(document.openMap(game.MapPath(YardMap), true));
    CHECK_EQ(MCEditorTestGame::Said(), PutBack);
    CHECK_EQ(Bytes(added), "by hand");
    std::filesystem::remove(added);
    CHECK(FilesIn(game.DataFolder()) == before);

    // One stopped before all was copied had written nothing.
    startSave();
    std::filesystem::remove(BackupOf(game, "mine") / "files.txt");
    const std::map<std::string, std::string> asItIs = FilesIn(game.DataFolder());
    CHECK(document.openMap(game.MapPath(YardMap), true));
    CHECK_EQ(MCEditorTestGame::Said(), "");
    CHECK(FilesIn(game.DataFolder()) == asItIs);
    CHECK(!std::filesystem::exists(BackupOf(game, "mine")));

    // A list that came with a copied game folder is of files in it, and of the backup's own copies.
    const std::filesystem::path outside = game.DataFolder().parent_path() / ".." / "save-cut-outside.txt";
    WriteBytes(outside, "somebody's");
    const std::filesystem::path taken = game.TerrainFolder() / "taken.elv";

    for (const std::string_view line :
         {"- ../save-cut-outside.txt", "- ..\\save-cut-outside.txt", "- Data\\..\\..\\save-cut-outside.txt",
          "../../../../save-cut-outside.txt Data/Terrain/taken.elv",
          "..\\..\\..\\..\\save-cut-outside.txt Data\\Terrain\\taken.elv"})
    {
        WriteBytes(BackupOf(game, "mine") / "files.txt", std::format("mine\n{}\n", line));
        CHECK(document.openMap(game.MapPath(YardMap), true));
        CHECK_EQ(Bytes(outside), "somebody's");
        CHECK(!std::filesystem::exists(taken));
        WriteBytes(outside, "somebody's");
        std::filesystem::remove(taken);
    }

    std::filesystem::remove(outside);
}

/// <summary>
/// Save As asks to clear the orders of a unit whose wall is gone, and then where to save and of the scripts: they went at
/// the first Yes, though nothing was saved.
/// </summary>
TEST_CASE("Mission file: orders a save asks to clear stay until the save is made")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    /// <summary>A document with what the editor's window checks before it asks for a name.</summary>
    struct WindowDocument : MapDocument
    {
        using MapDocument::checkMission;
        using MapDocument::forgetOrdersToClear;
    };

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-orders");
    game.TakeStockMap(YardMap);
    const auto script = [&game](std::string_view name)
    { return game.DataFolder() / "Missions" / std::format("{}_OWN.abi", name); };
    WindowDocument document;
    OpenYard(document, game);
    putMission(*document.map,
               MCReadMission(Replaced(std::string(Yard), R"("do": "guard", "target": "plant", "engage": "long")",
                                      R"("do": "destroy structure", "target": "plant")"))
                   .Mission);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("other")), "saved\n");
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    document.nameDocument(game.MapPath("mine"));
    WriteBytes(script("mine"), "// Mine\n");
    WriteBytes(script("other"), "// Another's\n");

    // The wall it was to destroy is gone.
    const auto warden = std::ranges::find(document.map->movers, std::string("warden"), &EditorObject::name);
    REQUIRE(warden != document.map->movers.end());
    auto& unit = static_cast<MoverObject&>(**warden);
    const int32_t ordered = unit.brain->type;
    TargetParameter* target = nullptr;

    for (const OrderValue& each : unit.brain->values())
    {
        target = target != nullptr ? target : dynamic_cast<TargetParameter*>(&each.value);
    }

    REQUIRE(target != nullptr);
    constexpr int32_t Bare = 200;
    target->cellCol = Bare;
    target->cellRow = Bare;
    target->objectId = static_cast<int32_t>(WALL_TARGET_ID | 1);
    REQUIRE(unit.brain->goneWall(*document.map) != nullptr);
    constexpr std::string_view Asked = "that is no longer on the map. Clear its orders and save?\n";

    // Yes, and no name given.
    CHECK(document.checkMission(CString()));
    CHECK(MCEditorTestGame::Said().ends_with(Asked));
    document.forgetOrdersToClear();
    CHECK_EQ(unit.brain->type, ordered);

    // Yes, and No to the script: the question isn't asked twice in one save.
    CHECK(document.checkMission(CString()));
    CHECK(MCEditorTestGame::Said().ends_with(Asked));
    answerNextEditorMessage(IDNO);
    CHECK_EQ(SavedAndSaid(document, game.MapPath("other")),
             "not saved\nother_OWN.abi is there already, with another script.\n\nReplace it with mine_OWN.abi?\n");
    CHECK_EQ(unit.brain->type, ordered);

    // Yes, and the save fails as it writes the mission's FIT, whose folder isn't there: they weren't cleared after all.
    document.database.Execute("CREATE TRIGGER late AFTER INSERT ON MissionAssignments BEGIN UPDATE NewMissions SET "
                              "MissionFileName = 'none/' || MissionName WHERE MissionID = NEW.MissionID; END");
    CHECK(SavedAndSaid(document, game.MapPath("mine")).starts_with("not saved\n"));
    CHECK_EQ(unit.brain->type, ordered);
    CHECK(unit.brain->goneWall(*document.map) != nullptr);
    document.database.Execute("DROP TRIGGER late");

    // The next asks again, and clears them.
    const std::string saved = SavedAndSaid(document, game.MapPath("mine"));
    CHECK(saved.starts_with("saved\n"));
    CHECK(saved.ends_with(Asked));
    CHECK(unit.brain->goneWall(*document.map) == nullptr);
}

/// <summary>
/// A delete that can't take a file with it takes none: the ground and the rows went, the editor had no map to delete again,
/// and the game still listed it by its room file.
/// </summary>
TEST_CASE("Mission file: a map with a file that can't be deleted stays whole, and is deleted later")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("delete-kept");
    game.TakeStockMap(YardMap);
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    const std::map<std::string, std::string> before = FilesIn(game.DataFolder());
    const auto isListed = [&document]
    { return std::ranges::contains(document.listMaps(), CString("mine"), &MapListing::name); };
    {
        const WithoutRights sealed(game.SavesFolder() / "mine.mpk", std::filesystem::perms::owner_write);
        CHECK(!deleteMap(document.database, "mine"));
    }

    const std::string said = MCEditorTestGame::Said();
    CHECK(said.starts_with("Couldn't delete "));
    CHECK(said.ends_with("mine.mpk. The map is still in the list.\n"));
    CHECK(FilesIn(game.DataFolder()) == before);
    CHECK(isListed());

    // The files went, and the rows couldn't.
    const std::map<std::string, std::filesystem::file_time_type> written = TimesIn(game.DataFolder());
    const std::string rows = RowsOf(document);
    document.database.Execute(
        "CREATE TRIGGER kept BEFORE DELETE ON NewMissions BEGIN SELECT RAISE(ABORT, 'Kept'); END");
    CHECK(!deleteMap(document.database, "mine"));
    CHECK_EQ(MCEditorTestGame::Said(), "Couldn't delete mine ([NewMissions]: Kept). The map is still in the list.\n");
    CHECK(FilesIn(game.DataFolder()) == before);
    CHECK(TimesIn(game.DataFolder()) == written);
    CHECK(RowsOf(document) == rows);
    document.database.Execute("DROP TRIGGER kept");
    CHECK(deleteMap(document.database, "mine"));
    CHECK_EQ(MCEditorTestGame::Said(), "");
    CHECK(!isListed());
}

/// <summary>
/// A script by hand can have the name a save gives a mission's orders, with units that run it: the map's delete took it.
/// </summary>
TEST_CASE("Mission file: a map's delete leaves a script written by hand, whatever its name")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("delete-script");
    game.TakeStockMap(YardMap);
    const std::filesystem::path script =
        game.DataFolder() / "Missions" / "Warriors" / std::format("{}.abl", ordersScriptOf("mine").GetString());
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    static_cast<MoverObject*>(document.map->movers.front())->script = ordersScriptOf("mine");
    const std::string own = UnitScript();
    WriteBytes(script, own);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    CHECK(deleteMap(document.database, "mine"));
    CHECK_EQ(Bytes(script), own);

    // One that a save wrote goes with it.
    static_cast<MoverObject*>(document.map->movers.front())->script.clear();
    static_cast<MoverObject*>(document.map->movers.front())->repairsAt = 40;
    std::filesystem::remove(script);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    REQUIRE(std::filesystem::exists(script));
    CHECK(deleteMap(document.database, "mine"));
    CHECK(!std::filesystem::exists(script));
}

/// <summary>
/// A script of the map maker's own is read as the game reads it: a mistake in it, or in a file it includes, is a problem of
/// the map until it's mended there, and stops a save of the mission, whose files stay the last save's. The map saves.
/// </summary>
TEST_CASE(
    "Mission file: a mistake in a unit's own script is a problem until it's mended, and only the map saves with it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("script-mistake");
    // The game's own scripts: without its libraries the editor can't tell how any runs.
    game.TakeUnitArchive();
    game.TakeStockMap(YardMap);
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    const CString path = game.MapPath("mine");
    REQUIRE_EQ(SavedAndSaid(document, path), "saved\n");
    const std::filesystem::path missions = game.DataFolder() / "Missions";
    const std::filesystem::path saved = MCEditorTestGame::Found(missions / "mine.fit");
    const std::string mission = Bytes(saved);
    REQUIRE(!mission.empty());

    const auto problem = [&document]
    {
        std::string lines;

        for (const MCMapProblem& found : document.findProblems().list)
        {
            lines += found.Kind == MCMapProblemKind::ScriptMistake ? found.Sentence : "";
        }

        return lines;
    };

    CHECK_EQ(problem(), "");

    // Each as another program writes it: the map is as it was.
    const std::filesystem::path script = missions / "Warriors" / "lookout.abl";
    const std::filesystem::path rules = missions / "Warriors" / "Rules.abi";
    WriteBytes(script, UnitScript("#include_ \"Rules.abi\"\n"));
    static_cast<MoverObject*>(document.map->movers.front())->script = "lookout";
    constexpr std::string_view Missing =
        "The script lookout.abl has a mistake on line 2: the file it includes is missing.";
    CHECK_EQ(problem(), Missing);
    const ProblemsState missing = document.problemsState();
    WriteBytes(rules, "const\n    LAST = 5\n");
    CHECK(document.problemsState() != missing);
    const std::string wrong = problem();
    CHECK(wrong.starts_with("The script "));
    CHECK(wrong != Missing);

    CHECK_EQ(SavedAndSaid(document, path),
             std::format("not saved\n{}\nCorrect the script, then save again. Save Map Only "
                         "saves the map without it.\n",
                         wrong));
    CHECK_EQ(Bytes(saved), mission);
    CHECK(document.saveAll(path, false));
    CHECK_EQ(MCEditorTestGame::Said(), "");

    WriteBytes(rules, "const\n    LAST = 5;\n");
    CHECK_EQ(problem(), "");
    CHECK_EQ(SavedAndSaid(document, path), "saved\n");
    CHECK(Bytes(saved) != mission);
}

/// <summary>
/// The movement map needs Teditor\template.fit: without it a save wrote the .dat and the .gmm of a map where nothing is in
/// the way, over the good ones, and said it had saved.
/// </summary>
TEST_CASE("Mission file: a save without the movement map's table fails and leaves the files as they were")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("save-template");
    game.TakeStockMap(YardMap);
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, MCReadMission(Yard).Mission);
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    document.nameDocument(game.MapPath("mine"));
    const std::map<std::string, std::string> before = FilesIn(game.DataFolder());
    const std::filesystem::path table = game.DatabasePath().parent_path() / "template.fit";
    const std::string rows = Bytes(table);
    REQUIRE(!rows.empty());
    std::filesystem::remove(table);
    const std::string refused = SavedAndSaid(document, game.MapPath("mine"));
    CHECK(refused.starts_with("not saved\n"));
    CHECK(refused.contains("template.fit"));
    CHECK(FilesIn(game.DataFolder()) == before);
    WriteBytes(table, rows);
    CHECK_EQ(SavedAndSaid(document, game.MapPath("mine")), "saved\n");
    CHECK_EQ(Bytes(game.TerrainFolder() / "mine.gmm"), before.at("Terrain/mine.gmm"));
}

/// <summary>
/// A map in the other terrain set, one of whose files isn't there, didn't open; asked for again, it opened with the set of
/// the map before.
/// </summary>
TEST_CASE("Mission file: a map whose terrain set couldn't be loaded isn't opened in another set")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("terrain-set");
    game.TakeStockMap(YardMap);

    for (const char* extension : {".elv", ".obj"})
    {
        std::filesystem::copy_file(game.TerrainFolder() / std::format("{}{}", YardMap, extension),
                                   game.TerrainFolder() / std::format("greens{}", extension));
    }

    const std::string settings = Bytes(game.TerrainFolder() / std::format("{}.fit", YardMap));
    WriteBytes(game.TerrainFolder() / "greens.fit", Replaced(settings, "\"GTiles\"", "\"Tiles\""));
    // The set's tiles, but for one file.
    const std::filesystem::path tiles = game.DataFolder() / "tiles";
    const std::filesystem::path all = std::filesystem::read_symlink(tiles);
    std::filesystem::path missing;
    std::filesystem::remove(tiles);
    std::filesystem::create_directory(tiles);

    for (const auto& entry : std::filesystem::directory_iterator(all))
    {
        std::string name = entry.path().filename().string();
        std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        if (name == "tiles90.pak")
        {
            missing = entry.path();
            continue;
        }

        std::filesystem::create_symlink(entry.path(), tiles / entry.path().filename());
    }

    REQUIRE(!missing.empty());
    MapDocument document;
    OpenYard(document, game);

    for (int tried = 0; tried < 2; tried++)
    {
        CHECK(!document.openMap(game.MapPath("greens"), true));
        CHECK(MCEditorTestGame::Said().contains("iles90.pak"));
        CHECK(document.map == nullptr);
    }

    std::filesystem::create_symlink(missing, tiles / missing.filename());
    CHECK(document.openMap(game.MapPath("greens"), true));
    CHECK(!objectLibrary->gTiles);
    CHECK_EQ(MCEditorTestGame::Said(), "");
    // The one before opens in its own again.
    CHECK(document.openMap(game.MapPath(YardMap), true));
    CHECK(objectLibrary->gTiles);
}

/// <summary>
/// A building obeys one control: with two, the last to be read had it. It may stop with either of two power stations, as on
/// some of 1998's own maps.
/// </summary>
TEST_CASE("Mission file: a building has one control at the most, and may have two power stations")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "match",
  "title": "Links",
  "description": "What a turret has.",
  "drop zones": { "team 1": [[60, 60], [66, 60], [72, 60]], "team 2": [[300, 60], [306, 60], [312, 60]] },
  "buildings": {
    "one": { "type": "Turret Control", "at": [200, 120], "side": "team 1", "controls": ["gun"] },
    "two": { "type": "Main Power", "at": [220, 120], "controls": ["one"] },
    "three": { "type": "Main Power", "at": [240, 120], "controls": ["one", "gun"] },
    "four": { "type": "Turret Control", "at": [260, 120], "side": "team 2", "controls": [] },
    "gun": { "type": "Missile Turret", "at": [280, 120] }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
    CHECK_EQ(MCEditorPlay::MistakesOf(Text), "");
    CHECK_EQ(MCEditorPlay::MistakesOf(MCEditorPlay::With(Text, "[] }", "[\"gun\"] }")),
             "11: gun: one controls it already, and a building can have only one control\n");
}

TEST_CASE("Mission file: what a text says that isn't on its map is named with its line")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("mission-file");
    game.TakeStockMap(YardMap);
    MapDocument document;
    OpenYard(document, game);

    const auto mistakesWith = [&document](std::string_view from, std::string_view to)
    {
        const MCMissionReading reading = MCReadMission(Replaced(std::string(Yard), from, to));
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        return LinesOf(mistakesOnMap(*document.map, reading));
    };

    CHECK_EQ(mistakesWith("\"Armored Car\"", "\"Armoured Car\""),
             "25: walker: there is no \"Armoured Car\"; did you mean \"Armored Car\"?\n");
    CHECK_EQ(mistakesWith("\"Mad Cat W\"", "\"Mad Cat\""),
             "21: warden: there is no \"Mad Cat\": a 'Mech's type has its variant, \"Mad Cat A\", \"Mad Cat W\" or "
             "\"Mad Cat J\"\n");
    CHECK_EQ(mistakesWith("\"Armored Car\"", "\"Elemental\""),
             "25: walker: only a solo mission can have an Elemental\n");
    CHECK_EQ(mistakesWith("[164, 122], \"side\"", "[164, 118], \"side\""),
             "25: walker: warden is at [164, 118] already\n");
    CHECK_EQ(mistakesWith("[166, 126]", "[166, 400]"),
             "28: taxi: [166, 400] is off the map, which has 357 columns and 357 rows\n");
    CHECK_EQ(mistakesWith("\"at\": [145, 103]", "\"at\": [145, 103], \"side\": \"team 1\""),
             "17: plant: a \"Processing Plant\" can't have a side, unless it has salvage or an objective or an event "
             "takes it\n");
    CHECK_EQ(mistakesWith("\"at\": [238, 112]", "\"at\": [238, 112], \"side\": \"team 1\""),
             "15: left turret: its side is that of yard turrets, which controls it\n");
    // Another of its type stands there: a mission can be about either.
    CHECK_EQ(mistakesWith("\"at\": [145, 103]", "\"at\": [150, 103]"), "");
    CHECK_EQ(mistakesWith("\"at\": [145, 103]", "\"at\": [146, 103]"),
             "17: plant: no \"Processing Plant\" stands at [146, 103]; the nearest is at [145, 103]\n");
    CHECK_EQ(mistakesWith("[\"left turret\", \"right turret\"]", "[\"left turret\", \"plant\"]"),
             "13: yard turrets: a \"Turret Control\" can't control a \"Processing Plant\" (plant)\n");
    CHECK_EQ(
        mistakesWith("\"do\": \"guard\", \"target\": \"plant\"", "\"do\": \"destroy structure\", \"wall\": [1, 1]"),
        "22: warden: there is no wall at [1, 1]\n");
    CHECK_EQ(mistakesWith("[[90, 90]]", "[[90, 90], [90, 700]]"),
             "37: a marker: [90, 700] is off the map, which has 357 columns and 357 rows\n");
    // Its next order would never come.
    CHECK_EQ(mistakesWith("\"do\": \"patrol loop\",",
                          "\"do\": \"patrol loop\", \"until\": { \"captured\": \"left turret\" },"),
             "26: walker: a \"Missile Turret\" can't be captured\n");
    CHECK_EQ(
        mistakesWith("\"do\": \"patrol loop\",", "\"do\": \"patrol loop\", \"until\": { \"captured\": \"plant\" },"),
        "");
    // Of the units, the game lets vehicles be captured.
    CHECK_EQ(
        mistakesWith("\"do\": \"patrol loop\",", "\"do\": \"patrol loop\", \"until\": { \"captured\": \"taxi\" },"),
        "");
    CHECK_EQ(
        mistakesWith("\"do\": \"patrol loop\",", "\"do\": \"patrol loop\", \"until\": { \"captured\": \"warden\" },"),
        "26: walker: a \"Mad Cat W\" can't be captured\n");

    // An event's.
    const auto mistakesOfEvent = [&mistakesWith](std::string_view when, std::string_view act)
    {
        return mistakesWith(
            "\"markers\":",
            std::format("\"events\": {{ \"one\": {{ \"when\": {}, \"do\": {} }} }}, \"markers\":", when, act));
    };

    constexpr std::string_view AtOnce = R"({ "time": "0:01" })";
    constexpr std::string_view Alarm = R"({ "alarm": "on" })";
    CHECK_EQ(mistakesOfEvent(AtOnce, R"({ "orders": { "do": "none", "until": { "captured": "left turret" } },
                                          "for": "walker" })"),
             "37: one: a \"Missile Turret\" can't be captured\n");

    // What falls once counts once.
    CHECK_EQ(mistakesOfEvent(R"({ "destroyed": ["plant", "left turret", "plant"], "at least": 2 })", Alarm),
             "37: one: plant is named twice\n");
    const MCMapCell wall = FirstWall(*document.map);
    CHECK_EQ(mistakesOfEvent(std::format(R"({{ "destroyed": [[{0}, {1}], "plant", [{2}, {1}]], "at least": 2 }})",
                                         wall.Col, wall.Row, wall.Col + 1),
                             Alarm),
             std::format("37: one: [{0}, {1}] and [{2}, {1}] are the same wall or bridge\n", wall.Col, wall.Row,
                         wall.Col + 1));

    // The game has no object for a mine, and gives its number to the next thing on its tile.
    const MCMapCell mines{.Col = 150, .Row = 150};
    REQUIRE(document.map->addObject(new StaticObject(MineId(), mines.Col, mines.Row, 0)));
    const auto mistakesOfMines = [&](std::string_view when, std::string_view act)
    {
        const MCMissionReading reading = MCReadMission(Replaced(
            Replaced(std::string(Yard), "\"plant\": {",
                     std::format("\"mines\": {{ \"type\": \"{}\", \"at\": [{}, {}] }}, \"plant\": {{",
                                 objectTypeName(MineId()), mines.Col, mines.Row)),
            "\"markers\":",
            std::format("\"events\": {{ \"one\": {{ \"when\": {}, \"do\": {} }} }}, \"markers\":", when, act)));
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        return LinesOf(mistakesOnMap(*document.map, reading));
    };

    const std::string noTarget = std::format("37: one: mines: a \"{}\" can't be a target\n", objectTypeName(MineId()));
    CHECK_EQ(mistakesOfMines(AtOnce, R"({ "destroy": "mines" })"), noTarget);
    CHECK_EQ(mistakesOfMines(R"({ "damaged": "mines", "to": 50 })", Alarm), noTarget);
    // Its place is one all the same.
    CHECK_EQ(mistakesOfMines(R"({ "near": "mines", "who": "team 1" })", Alarm), "");
}

/// <summary>
/// A name with an accent is UTF-8 in the mission's text and Windows' letters in the map, its .FIT and its boxes.
/// </summary>
TEST_CASE("Mission file: the third side's name keeps its accents, and so does a unit's script")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("mission-accents");
    game.TakeStockMap(YardMap);
    std::string text =
        Replaced(Replaced(std::string(Yard), "\"Wardens\"", "\"L\u00e9gion\""), "\"comes in at\": \"2:00\"",
                 "\"comes in at\": \"2:00\", \"script\": \"\u00e9t\u00e9\"");
    const MCMissionReading reading = MCReadMission(text);
    REQUIRE_EQ(LinesOf(reading.Mistakes), "");
    MapDocument document;
    OpenYard(document, game);
    putMission(*document.map, reading.Mission);
    CHECK_EQ(static_cast<const MultiMap&>(*document.map).thirdSide.Name, "L\xe9gion");
    CHECK_EQ(static_cast<const MoverObject&>(*document.map->movers.back()).script, "\xe9t\xe9");
    text = MCMissionText(missionOf(*document.map));
    CHECK_EQ(FirstDifference(MCMissionText(reading.Mission), text), "the same");

    // No script can have that name, there or not: a map package's names are plain letters.
    const std::filesystem::path warriors = game.DataFolder() / "Missions" / "Warriors";
    std::filesystem::create_directories(warriors);
    WriteBytes(warriors / std::filesystem::path(u8"\u00e9t\u00e9.abl"), "module Summer : integer;\n");
    CHECK_EQ(
        SavedAndSaid(document, game.MapPath(YardMap)),
        "not saved\nA Sedan runs the script \"\xe9t\xe9\". A script's name can have only the letters A to Z, numbers, "
        "spaces, \"-\", \".\" and \"_\".\n");
    static_cast<MoverObject&>(*document.map->movers.back()).script.clear();
    text = MCMissionText(missionOf(*document.map));
    REQUIRE_EQ(SavedAndSaid(document, game.MapPath(YardMap)), "saved\n");
    CHECK(Bytes(MCEditorTestGame::Found(game.DataFolder() / "Missions" / std::format("{}.fit", YardMap)))
              .contains("\"L\xe9gion\""));

    MapDocument again;
    REQUIRE(again.openMissions() != nullptr);
    REQUIRE(again.openMission(CString(YardMap), true));
    CHECK_EQ(FirstDifference(text, MCMissionText(missionOf(*again.map))), "the same");
}

/// <summary>
/// A building its author named as the editor names one it needs a name for, and that nothing is about, stays in the text;
/// a name the editor gave goes with what it was for.
/// </summary>
TEST_CASE("Mission file: a building named by its author stays, however its name looks")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("mission-names");
    game.TakeStockMap(YardMap);
    const std::string text = Replaced(
        std::string(Yard), "\"at\": [145, 103] }",
        "\"at\": [145, 103] }, \"Processing Plant 7\": { \"type\": \"Processing Plant\", \"at\": [150, 103] }");
    const MCMissionReading reading = MCReadMission(text);
    REQUIRE_EQ(LinesOf(reading.Mistakes), "");

    {
        MapDocument document;
        OpenYard(document, game);
        REQUIRE_EQ(LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);
        CHECK_EQ(FirstDifference(MCMissionText(reading.Mission), MCMissionText(missionOf(*document.map))), "the same");
        CHECK_EQ(SavedAndSaid(document, game.MapPath(YardMap)), "saved\n");
    }

    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMission(CString(YardMap), true));
    CHECK_EQ(FirstDifference(MCMissionText(reading.Mission), MCMissionText(missionOf(*document.map))), "the same");

    // The plant named as the editor would, for the objective and the guard that are about it: without them it goes.
    MCMissionSource used = MCReadMission(Yard).Mission;
    constexpr std::string_view Made = "Processing Plant 1";
    std::ranges::find(used.Buildings, "plant", &MCMissionBuilding::Name)->Name = Made;
    used.Units[0].Orders.Target = Made;
    used.Objectives[0][0].Targets = {std::string(Made)};
    putMission(*document.map, used);
    CHECK(missionOf(*document.map).FindBuilding(Made).has_value());
    document.map->removeObjective(document.map->objectives.front());
    static_cast<MoverObject&>(*document.map->movers.front()).resetBrain();
    CHECK(!missionOf(*document.map).FindBuilding(Made).has_value());
}
#endif
