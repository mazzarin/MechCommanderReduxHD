// Port-only (Redux HD): the map editor's document without its windows (MapDocument, in src/mac/CMakeLists.txt's
// mc_editor): the game's own maps and a new one, saved and opened again. Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorTestFiles.h"
#include "EditorTestGame.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorTile.h"
#include "../../MCEditor/EditorUtil.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MapOverlay.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/ObjectLibrary.h"
#include "../../MCEditor/StaticObject.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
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

/// <summary>
/// Hills and water come up all over a new map of 240 tiles: one number of rand's isn't enough for its vertices, and none
/// began in its last 103 rows. A smaller map is the one its seed always made.
/// </summary>
TEST_CASE("Editor core: a new map's hills are all over it, and a seed's map stays the same")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr uint32_t Seed = 7;
    constexpr int32_t LargestStep = 2;
    const MCEditorTestGame game("hills");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    const auto make = [&document](int32_t step)
    {
        seedRandom(Seed);
        const std::optional<bool> made =
            document.makeMap(false, NewMapSettings{.size = step, .texture = 0, .water = 10, .forest = 0, .hill = 30});
        REQUIRE(made.has_value() && *made);
    };

    // The vertices of a row that aren't as high as most of the map.
    const auto uneven = [&document](int32_t row)
    {
        constexpr int32_t Level = 4;
        int32_t count = 0;

        for (int32_t col = 0; col < document.map->maxRow; col++)
        {
            count += document.map->vertexElevation(col, row) != Level ? 1 : 0;
        }

        return count;
    };

    make(LargestStep);
    constexpr int32_t LastRows = 60;

    for (int32_t row = document.map->maxCol - LastRows; row < document.map->maxCol; row++)
    {
        CHECK_EQ(std::format("row {}: {}", row, uneven(row) > 0), std::format("row {}: true", row));
    }

    // FNV-1a of every vertex's height, as made before the larger maps were mended.
    for (const auto& [step, heights] : {std::pair(0, 3337375033U), std::pair(1, 3807469522U)})
    {
        make(step);
        constexpr uint32_t Prime = 16777619;
        uint32_t hash = 2166136261;

        for (int32_t row = 0; row <= document.map->maxCol; row++)
        {
            for (int32_t col = 0; col <= document.map->maxRow; col++)
            {
                hash = (hash ^ static_cast<uint32_t>(document.map->vertexElevation(col, row))) * Prime;
            }
        }

        CHECK_EQ(hash, heights);
    }
}

/// <summary>
/// A save stopped among a map's objects leaves the file without where its blocks begin, or cut short: the map opens with
/// those there are, and says so.
/// </summary>
TEST_CASE("Editor core: a map whose objects weren't all written says so as it opens")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Name = "achilles";
    constexpr size_t TableStart = 8;
    constexpr size_t RecordSize = 11;
    const MCEditorTestGame game("cut-short");
    game.TakeStockMap(Name);
    const std::filesystem::path path = game.TerrainFolder() / std::format("{}.obj", Name);
    const std::string whole = MCEditorTestFiles::Bytes(path);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    // How many objects it opens with, and what it says.
    const auto opened = [&](const std::string& bytes)
    {
        MCEditorTestFiles::WriteBytes(path, bytes);
        REQUIRE(document.openMap(game.MapPath(Name), true));
        return std::pair(document.map->objects.size() + document.map->keptObjects.size(), MCEditorTestGame::Said());
    };

    const auto [all, nothing] = opened(whole);
    CHECK_EQ(nothing, "");
    constexpr std::string_view CutShort =
        "achilles.obj is cut short, as its save was stopped. The map is open with the "
        "objects that are in it: the others are missing.\n";
    uint32_t first = 0;
    std::memcpy(&first, whole.data() + sizeof(uint32_t), sizeof(first));
    REQUIRE(first > TableStart);

    // Stopped before its end: no table yet, and half of the last record.
    std::string stopped = whole.substr(0, first + RecordSize * 20 + RecordSize / 2);
    std::fill(stopped.begin() + TableStart, stopped.begin() + first, '\0');
    const auto [some, said] = opened(stopped);
    CHECK_EQ(said, CutShort);
    CHECK(some < all);
    CHECK_EQ(some, size_t{20});

    // A copy of the whole file cut in the middle, and one short of a few bytes.
    CHECK_EQ(opened(whole.substr(0, first + (whole.size() - first) / RecordSize / 2 * RecordSize)).second, CutShort);
    CHECK_EQ(opened(whole.substr(0, whole.size() - 2)).second, CutShort);
}
#endif
