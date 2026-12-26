// Port-only (Redux HD): the map editor's document without its windows (MapDocument, in src/mac/CMakeLists.txt's
// mc_editor): the game's own maps and a new one, saved and opened again. Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"
#include "EditorTestFiles.h"
#include "MCFileSizeLimit.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorTile.h"
#include "../../MCEditor/EditorPalette.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MapFind.h"
#include "../../MCEditor/MapOverlay.h"
#include "../../MCEditor/MissionText.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/MultiMap.h"
#include "../../MCEditor/Objective.h"
#include "../../MCEditor/ObjectLibrary.h"
#include "../../MCEditor/StaticObject.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    /// <summary>Every file a full save writes of a map.</summary>
    constexpr std::string_view SavedExtensions[] = {".fit", ".elv", ".obj", ".bdg",    ".dat",
                                                    ".gmm", ".pre", ".tga", ".log.tga"};
    /// <summary>The name the maps are saved under.</summary>
    constexpr std::string_view CopyName = "Copied";

    /// <summary>One of the game's maps, and what the editor should take it for.</summary>
    struct StockMap
    {
        std::string_view Name;
        bool Match;
        bool GTiles;
    };

    /// <summary>A match map and a solo map of each tile set.</summary>
    constexpr StockMap StockMaps[] = {
        {"Bakwoods", true, false}, {"Achilles", true, true}, {"m0102", false, false}, {"MX0101", false, true}};

    /// <summary>The ground of <paramref name="map"/>, a line a tile: its corners, its tile and its overlay.</summary>
    std::vector<std::string> GroundOf(const EditorMap& map)
    {
        std::vector<std::string> lines;
        lines.reserve(map.tiles.size());

        for (const EditorTile& tile : map.tiles)
        {
            std::string line = std::format("tile {}:", tile.tileId);

            for (size_t corner = 0; corner < std::size(tile.elevations); corner++)
            {
                line += std::format(" {}/{}", static_cast<int32_t>(tile.elevations[corner]),
                                    static_cast<int32_t>(tile.textures[corner]));
            }

            if (tile.overlay != nullptr)
            {
                const MapOverlay& overlay = *tile.overlay;
                line += std::format(", overlay {} of {} {} {} {}{}", overlay.tileId, overlay.kinds[0], overlay.kinds[1],
                                    overlay.kinds[2], overlay.kinds[3], overlay.damaged ? ", damaged" : "");
            }

            lines.push_back(std::move(line));
        }

        return lines;
    }

    /// <summary>The objects of <paramref name="objects"/>, a line each, in an order of their own.</summary>
    std::vector<std::string> ObjectsOf(const std::list<EditorObject*>& objects)
    {
        std::vector<std::string> lines;
        lines.reserve(objects.size());

        for (const EditorObject* object : objects)
        {
            lines.push_back(
                std::format("{:08x} at {}, {} of side {}", object->id, object->cellCol, object->cellRow, object->side));
        }

        // A map's file lists its objects block by block, whatever order they were put down in.
        std::ranges::sort(lines);
        return lines;
    }

    /// <summary>Checks that two lists of lines are the same, and names the first line that isn't.</summary>
    void CheckSame(std::string_view what, const std::vector<std::string>& before, const std::vector<std::string>& after)
    {
        CHECK_EQ(before.size(), after.size());
        const auto [was, is] = std::ranges::mismatch(before, after);

        if (was != before.end() && is != after.end())
        {
            FAIL_CHECK(std::format("{} {} was \"{}\", is \"{}\"", what, was - before.begin(), *was, *is));
        }
    }

    /// <summary>The smallest new map, flat and empty.</summary>
    constexpr NewMapSettings EmptyGround = {.size = 0, .texture = 0, .water = 0, .forest = 0, .hill = 0};

    /// <summary>Makes <paramref name="document"/> a new match or solo map.</summary>
    void MakeEmptyMap(MapDocument& document, bool match)
    {
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.makeMap(match, EmptyGround).value_or(false));
    }

    /// <summary>A 'Mech put on <paramref name="map"/>.</summary>
    MoverObject& AddMech(EditorMap& map, int32_t col, int32_t row, int32_t side)
    {
        auto* const mech = new MechObject(makeObjectId(0, 0, 0, OBJECT_CLASS_MECH), col, row, side, 0);
        REQUIRE(map.addMover(mech));
        return *mech;
    }

    /// <summary>The problems of <paramref name="kind"/> in <paramref name="document"/>'s map, a line each.</summary>
    std::string ProblemsOf(MapDocument& document, MCMapProblemKind kind)
    {
        std::string lines;

        for (const MCMapProblem& problem : document.findProblems().list)
        {
            lines += problem.Kind == kind ? problem.Sentence + "\n" : "";
        }

        return lines;
    }

    /// <summary>What <paramref name="call"/> threw of a file's (CFileException's cause); none when it threw nothing.</summary>
    template <typename Call> int32_t ThrownBy(const Call& call)
    {
        try
        {
            call();
        }
        catch (CFileException* exception)
        {
            const int32_t cause = exception->m_cause;
            exception->Delete();
            return cause;
        }

        return CFileException::none;
    }
}

/// <summary>
/// The editor opens the game's maps, a match map and a solo map of each tile set, saves each under a new name with every
/// file a map has, and reads the same ground and objects from the copy.
/// </summary>
TEST_CASE("Editor core: the game's maps saved under a new name are read back the same")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    // The editor makes Shapes.pak's path of Shapes90.pak's, which a "90" in the folder's own name is no part of.
    const MCEditorTestGame game("stock90");
    const CString copyPath = game.MapPath(CopyName);

    for (const StockMap& stock : StockMaps)
    {
        game.TakeStockMap(stock.Name);
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMap(game.MapPath(stock.Name), stock.Match));
        REQUIRE(document.map != nullptr);
        CHECK_EQ(document.map->isMatchMap(), stock.Match);
        CHECK_EQ(objectLibrary->gTiles, stock.GTiles);
        const std::vector<std::string> ground = GroundOf(*document.map);
        const std::vector<std::string> objects = ObjectsOf(document.map->objects);
        CHECK(!objects.empty());
        REQUIRE(document.saveAll(copyPath, false));

        for (const std::string_view extension : SavedExtensions)
        {
            const std::filesystem::path file = game.TerrainFolder() / std::format("{}{}", CopyName, extension);
            CHECK(std::filesystem::exists(file) && std::filesystem::file_size(file) > 0);
        }

        MapDocument copy;
        REQUIRE(copy.openMissions() != nullptr);
        REQUIRE(copy.openMap(copyPath, stock.Match));
        REQUIRE(copy.map != nullptr);
        CHECK_EQ(copy.map->maxRow, document.map->maxRow);
        CHECK_EQ(copy.map->maxCol, document.map->maxCol);
        CHECK_EQ(objectLibrary->gTiles, stock.GTiles);
        CheckSame(std::format("{}: tile", stock.Name), ground, GroundOf(*copy.map));
        CheckSame(std::format("{}: object", stock.Name), objects, ObjectsOf(copy.map->objects));
        CHECK_EQ(MCEditorTestGame::Said(), std::string());
    }
}

/// <summary>
/// A new solo map, with a drop zone and an enemy on it and its briefing written, is saved with its mission and opened
/// again from the editor's database as it was.
/// </summary>
TEST_CASE("Editor core: a new map's mission is saved and opened again")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t ZoneCell = 100;
    constexpr int32_t EnemyCell = 200;
    constexpr int32_t EnemySide = 2;
    // The database doesn't keep a drop zone's side: the editor takes the first three it reads for the second side's.
    constexpr int32_t ZoneSide = 2;
    constexpr const char* Title = "A valley of our own";
    const MCEditorTestGame game("made");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const std::optional<bool> made =
        document.makeMap(false, NewMapSettings{.size = 0, .texture = 0, .water = 0, .forest = 1, .hill = 1});
    REQUIRE(made.has_value() && *made);
    CHECK(!document.map->isMatchMap());

    REQUIRE(document.map->addObject(
        new StaticObject(makeObjectId(0, 0, 0, OBJECT_CLASS_DROPZONE), ZoneCell, ZoneCell, ZoneSide)));
    REQUIRE(document.map->addMover(
        new MechObject(makeObjectId(0, 0, 0, OBJECT_CLASS_MECH), EnemyCell, EnemyCell, EnemySide, 0)));
    document.map->missionText.title = Title;
    const std::vector<std::string> ground = GroundOf(*document.map);
    const std::vector<std::string> objects = ObjectsOf(document.map->objects);
    const std::vector<std::string> zones = ObjectsOf(document.map->dropZones);
    const std::vector<std::string> movers = ObjectsOf(document.map->movers);
    const bool saved = document.saveAll(game.MapPath(CopyName), true);
    CHECK_EQ(MCEditorTestGame::Said(), std::string());
    REQUIRE(saved);

    MapDocument again;
    REQUIRE(again.openMissions() != nullptr);
    REQUIRE(again.openMission(CString(std::string(CopyName).c_str()), true));
    CheckSame("tile", ground, GroundOf(*again.map));
    CheckSame("object", objects, ObjectsOf(again.map->objects));
    CheckSame("drop zone", zones, ObjectsOf(again.map->dropZones));
    CheckSame("unit", movers, ObjectsOf(again.map->movers));
    CHECK_EQ(std::string(again.map->missionText.title.GetString()), std::string(Title));
    CHECK_EQ(MCEditorTestGame::Said(), std::string());
}

/// <summary>
/// A new map of each size New Map offers, made, saved and opened again, with the collision grid the game's own maps of its
/// size have (EB-168).
/// </summary>
TEST_CASE("Editor core: a new map of each size is saved with its own collision grid")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    struct Size
    {
        int32_t Step;
        int32_t Tiles;
        std::string_view Grid;
    };

    constexpr Size Sizes[] = {{0, 120, "ul XGridSize =24"}, {1, 180, "ul XGridSize =36"}, {2, 240, "ul XGridSize =48"}};
    constexpr int32_t ZoneSide = 2;
    constexpr int32_t EnemySide = 2;
    constexpr int32_t EnemyAway = 30;
    const MCEditorTestGame game("sizes");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);

    for (const Size& size : Sizes)
    {
        const std::optional<bool> made = document.makeMap(
            false, NewMapSettings{.size = size.Step, .texture = 0, .water = 0, .forest = 0, .hill = 10});
        REQUIRE(made.has_value() && *made);
        CHECK_EQ(document.map->maxRow + 1, size.Tiles);
        const std::string name = std::format("Size{}", size.Tiles);
        document.map->missionText.title = name.c_str();
        // One cell in three is a tile's: a zone in the map's middle, and an enemy past it.
        REQUIRE(document.map->addObject(
            new StaticObject(makeObjectId(0, 0, 0, OBJECT_CLASS_DROPZONE), size.Tiles, size.Tiles, ZoneSide)));
        REQUIRE(document.map->addMover(new MechObject(makeObjectId(0, 0, 0, OBJECT_CLASS_MECH), size.Tiles + EnemyAway,
                                                      size.Tiles, EnemySide, 0)));
        const bool saved = document.saveAll(game.MapPath(name), true);
        CHECK_EQ(MCEditorTestGame::Said(), std::string());
        REQUIRE(saved);
        std::ifstream file(game.DataFolder() / "Missions" / std::format("{}.fit", name));
        const std::string mission(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>{});
        CHECK_EQ(std::format("{}: {}", name, mission.contains(size.Grid)), std::format("{}: true", name));

        MapDocument again;
        REQUIRE(again.openMissions() != nullptr);
        REQUIRE(again.openMission(CString(name.c_str()), false));
        CHECK_EQ(again.map->maxRow, document.map->maxRow);
        CheckSame(name, GroundOf(*document.map), GroundOf(*again.map));
    }
}

TEST_CASE("Editor core: a new map isn't told what a mission needs until it has something of one")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("begun");
    constexpr int32_t TimeLimit = 60;

    for (const bool match : {false, true})
    {
        MapDocument document;
        MakeEmptyMap(document, match);
        const MapProblems fresh = document.findProblems();
        CHECK(!fresh.hasMission);
        CHECK(fresh.list.empty());

        // An objective set, before anything is on the map.
        Objective& objective = *document.map->objectives.front();
        objective.timeLimit = TimeLimit;
        const MapProblems begun = document.findProblems();
        CHECK(begun.hasMission);
        CHECK(!begun.list.empty());
        objective.timeLimit = 0;
        CHECK(!document.findProblems().hasMission);

        // One taken away, and an event.
        std::list<Objective*> taken;
        taken.splice(taken.begin(), document.map->objectives, document.map->objectives.begin());
        CHECK(document.findProblems().hasMission);
        document.map->objectives.splice(document.map->objectives.begin(), taken);
        document.map->events.push_back({.Name = "Reinforce"});
        CHECK(document.findProblems().hasMission);
        document.map->events.clear();

        // A mission's text that says little yet.
        document.missionText.text = "{}";
        CHECK(document.findProblems().hasMission);
    }
}

TEST_CASE("Editor core: a unit's own script is looked for again as it comes and goes")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("own-script");
    const std::filesystem::path script = game.DataFolder() / "Missions" / "Warriors" / "lookout.abl";
    MapDocument document;
    MakeEmptyMap(document, false);
    MoverObject& unit = AddMech(*document.map, 100, 100, MCMapSide::Team2);
    unit.script = "lookout";
    const std::string missing = std::format("{} runs the script \"lookout\", which isn't in "
                                            "Data\\Missions\\Warriors.\n",
                                            objectLibrary->moverName(unit.id));
    const ProblemsState without = document.problemsState();
    CHECK(ProblemsOf(document, MCMapProblemKind::UnscriptedUnit).ends_with(missing));
    CHECK(document.problemsState() == without);

    // Another program's, so the map is as it was.
    MCEditorTestFiles::WriteBytes(script, "module lookout : integer;\n");
    CHECK(document.problemsState() != without);
    CHECK_EQ(ProblemsOf(document, MCMapProblemKind::UnscriptedUnit), "");
    std::filesystem::remove(script);
    CHECK(document.problemsState() == without);
}

TEST_CASE("Editor core: the path an event gives is checked as a unit's own is")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("event-path");
    MapDocument document;
    MakeEmptyMap(document, false);
    MoverObject& unit = AddMech(*document.map, 100, 100, MCMapSide::Team2);
    unit.name = "warden";
    MCMissionOrders orders;
    orders.Path = {{110, 100}, {0, 0}};
    MCEventAction act{.Act = MCEventAct::Orders, .Units = {"warden"}, .Orders = {orders}};
    document.map->events.push_back({.Name = "Reinforce", .Do = {act}});
    const std::string found = ProblemsOf(document, MCMapProblemKind::BlockedPoint);
    CHECK(found.starts_with("The path \"Reinforce\" gives "));
    CHECK(found.ends_with(" has a point at [0, 0], where units can't go.\n"));
    CHECK_EQ(std::ranges::count(found, '\n'), 1);
}

TEST_CASE("Editor core: a third side that fights alongside a team is mended at that team's bays")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("mended");
    constexpr int32_t RepairsAt = 40;
    MapDocument document;
    MakeEmptyMap(document, true);
    MCEditorPlay::PutBuilding(*document.map, "Mech Repair Bay", 150, 150);
    document.map->objects.back()->side = MCMapSide::Team1;
    MoverObject& unit = AddMech(*document.map, 100, 100, MCMapSide::Third);
    unit.repairsAt = RepairsAt;
    auto& match = static_cast<MultiMap&>(*document.map);
    const auto unmended = [&document] { return ProblemsOf(document, MCMapProblemKind::UnmendedUnit); };

    match.thirdSide.Ally = 0;
    CHECK_EQ(unmended(), "");
    match.thirdSide.Ally = 1;
    CHECK(unmended().contains("has no Mech Repair Bay."));
    match.thirdSide.Ally.reset();
    CHECK(unmended().contains("has no Mech Repair Bay."));

    // Its own script says what it does, not its settings.
    unit.script = "lookout";
    CHECK_EQ(unmended(), "");
}

TEST_CASE("Editor core: Find finds a unit by its name in the mission")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("find");
    MapDocument document;
    MakeEmptyMap(document, false);
    AddMech(*document.map, 100, 100, MCMapSide::Team2);
    MoverObject& unit = AddMech(*document.map, 120, 120, MCMapSide::Team2);
    unit.name = "w\u00e4rden";
    MapFind find;
    find.setText("w\xe4rd");
    CHECK(find.update(*document.map, document.mapState(), {}));
    REQUIRE(find.shown() != nullptr);
    CHECK_EQ(find.shown()->piece.Col, 120);
    CHECK_EQ(std::string(find.countText().GetString()), "1 of 1");
}

/// <summary>
/// EB-041 (fixed): the palette loose in the game's folder is read there; the original put the game's folder before its
/// path a second time, and then opened no map.
/// </summary>
TEST_CASE("Editor core: a palette loose in the game's folder is the one used")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("loose-palette");
    // A header of four bytes, and 256 colours of six bits a part.
    constexpr size_t HeaderSize = 4;
    constexpr size_t ColorBytes = 0x300;
    constexpr char Part = 21;
    MCEditorTestFiles::WriteBytes(game.DataFolder() / "palette" / "hb.pal",
                                  std::string(HeaderSize, '\0') + std::string(ColorBytes, Part));
    MapDocument document;
    CHECK_EQ(ThrownBy([&document] { MakeEmptyMap(document, false); }), CFileException::none);
    REQUIRE(editorPalette->bitmapInfo != nullptr);
    const RGBQUAD& color = editorPalette->bitmapInfo->bmiColors[100];
    CHECK_EQ(color.rgbRed, color.rgbGreen);
    CHECK_EQ(color.rgbRed, color.rgbBlue);
    CHECK(color.rgbRed != 0);
    CHECK_EQ(MCEditorTestGame::Said(), std::string());
}

TEST_CASE("Editor core: a file that's closed or can't be read throws, as MFC's does")
{
    std::byte byte{};
    CFile closed;
    CHECK_EQ(ThrownBy([&] { closed.Read(&byte, sizeof(byte)); }), CFileException::invalidFile);
    CHECK_EQ(ThrownBy([&] { closed.Write(&byte, sizeof(byte)); }), CFileException::invalidFile);
    CHECK_EQ(ThrownBy([&] { static_cast<void>(closed.GetLength()); }), CFileException::invalidFile);
    // Closing it again is nothing.
    CHECK_EQ(ThrownBy([&] { closed.Close(); }), CFileException::none);

    // The C library opens a folder to read, and reads nothing of it.
    const std::unique_ptr<std::FILE, decltype(&std::fclose)> folder(
        std::fopen(std::filesystem::temp_directory_path().c_str(), "rb"), &std::fclose);
    REQUIRE(folder != nullptr);
    CStdioFile unreadable(folder.get());
    CString line;
    CHECK_EQ(ThrownBy([&] { static_cast<void>(unreadable.ReadString(line)); }), CFileException::hardIO);
}

/// <summary>A dispatch too short to be written before it's closed fails its save on a full disk (MCFileSizeLimit).</summary>
TEST_CASE_ISOLATED("Editor core: a dispatch the disk has no room for fails its save as it's closed")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("full-disk");
    const std::filesystem::path file = game.DataFolder() / "dispatch.txt";
    constexpr rlim_t FullAt = 64;
    MissionText text;
    text.title = "A valley of our own";
    const auto write = [&] { REQUIRE(text.write(CString(file.c_str()), 0, 0, 0, 0)); };
    CHECK_EQ(ThrownBy(write), CFileException::none);
    REQUIRE(std::filesystem::file_size(file) > FullAt);
    const MCFileSizeLimit full(FullAt);
    REQUIRE(full.Set());
    CHECK(ThrownBy(write) != CFileException::none);
}
#endif
