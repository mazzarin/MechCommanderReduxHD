// Port-only (Redux HD): the map editor's document without its windows (MapDocument, in src/cmake/editor.cmake's
// mc_editor): the game's own maps and a new one, saved and opened again; and what its tools change on a map, and an undo
// takes back. Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorGlobalMap.h"
#include "EditorPlayedMap.h"
#include "EditorTestFiles.h"
#include "EditorTestGame.h"
#include "MCFileSizeLimit.h"

#include "../../MCEditor/DropZoneEdit.h"
#include "../../MCEditor/DamageTool.h"
#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorPalette.h"
#include "../../MCEditor/EditorTile.h"
#include "../../MCEditor/EditorUtil.h"
#include "../../MCEditor/EditorWindow.h"
#include "../../MCEditor/GameFiles.h"
#include "../../MCEditor/GroundTools.h"
#include "../../MCEditor/GroupAction.h"
#include "../../MCEditor/HillTool.h"
#include "../../MCEditor/LinkTool.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MapFind.h"
#include "../../MCEditor/MapOverlay.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MissionText.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/MultiMap.h"
#include "../../MCEditor/ObjectCopy.h"
#include "../../MCEditor/ObjectLibrary.h"
#include "../../MCEditor/ObjectSettingsAction.h"
#include "../../MCEditor/Objective.h"
#include "../../MCEditor/PasteTool.h"
#include "../../MCEditor/PlaceObjectTool.h"
#include "../../MCEditor/RotateTool.h"
#include "../../MCEditor/SprayTreesTool.h"
#include "../../MCEditor/StaticObject.h"
#include "../../MCEditor/TakenReferences.h"
#include "../../MCEditor/TileLibrary.h"
#include "../../MCEditor/UnitBrain.h"
#include "../../MCEditor/UnitRecord.h"
#include "../../MCEditor/VertexTool.h"
#include "../../MCEditor/lib/ffile.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <random>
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
                // A corner at height 0 is water, whatever was there before it was lowered; a file has it so.
                const int32_t texture = tile.elevations[corner] == 0 ? TEXTURE_WATER : tile.textures[corner];
                line += std::format(" {}/{}", static_cast<int32_t>(tile.elevations[corner]), texture);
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

    /// <summary>What the tools' tests work on: a level, dry map with a little of each kind.</summary>
    constexpr std::string_view Workshop = R"({
  "format": 1,
  "kind": "solo",
  "title": "Workshop",
  "drop zones": [[60, 60]],
  "buildings": {
    "first": { "type": "Processing Plant", "at": [160, 200] },
    "second": { "type": "Processing Plant", "at": [160, 250] },
    "control": { "type": "Turret Control", "at": [220, 200], "side": "enemy", "controls": ["gun"] },
    "gun": { "type": "Laser Turret", "at": [235, 200], "side": "enemy" },
    "other control": { "type": "Turret Control", "at": [220, 230], "side": "enemy" },
    "other gun": { "type": "Laser Turret", "at": [235, 230], "side": "enemy" }
  },
  "units": {
    "prey": { "type": "Sedan", "at": [250, 100], "side": "enemy", "orders": { "do": "none" } }
  },
  "objectives": [
    { "do": "destroy buildings", "targets": ["first"] },
    { "do": "destroy units", "targets": ["prey"], "primary": false }
  ]
}
)";

    /// <summary>A map of a text's mission, open in a game folder of its own.</summary>
    class OpenedMap
    {
    public:
        /// <summary>Makes the map of <paramref name="text"/>'s mission, in Port Arthur's terrain or Cermak's.</summary>
        OpenedMap(std::string_view name, std::string_view text, bool isCermak = false) : _Game(name)
        {
            useTileSet(isCermak);
            const MCMissionReading reading = MCReadMission(text);
            REQUIRE_EQ(MCEditorPlay::LinesOf(reading.Mistakes), "");
            MCEditorPlay::MakeMap(Document, reading.Mission);
            REQUIRE_EQ(MCEditorPlay::LinesOf(mistakesOnMap(*Document.map, reading)), "");
            putMission(*Document.map, reading.Mission);
        }

        EditorMap& Map() { return *Document.map; }

        /// <summary>The object named so; null for none on the map.</summary>
        EditorObject* Find(std::string_view name)
        {
            for (const std::list<EditorObject*>* list : {&Map().objects, &Map().movers})
            {
                const auto found = std::ranges::find(*list, name, &EditorObject::name);

                if (found != list->end())
                {
                    return *found;
                }
            }

            return nullptr;
        }

        EditorObject& Get(std::string_view name)
        {
            EditorObject* object = Find(name);
            REQUIRE(object != nullptr);
            return *object;
        }

        /// <summary>All there is on it, a line each.</summary>
        std::vector<std::string> Contents()
        {
            std::vector<std::string> lines = GroundOf(Map());

            for (const std::list<EditorObject*>* list : {&Map().objects, &Map().dropZones, &Map().movers})
            {
                std::ranges::copy(ObjectsOf(*list), std::back_inserter(lines));
            }

            std::ranges::transform(Map().objectives, std::back_inserter(lines),
                                   [](const Objective* objective) { return std::string(objective->name.GetString()); });
            return lines;
        }

    private:
        MCEditorTestGame _Game;

    public:
        MapDocument Document;
    };

    /// <summary>Where a click on the middle of a cell is, on the whole map's picture.</summary>
    POINT ViewOf(EditorMap& map, int32_t col, int32_t row)
    {
        const auto middle = [](int32_t cell) { return (2 * cell + 1) * tileWorldWidth / (2 * MAP_CELLS_PER_TILE); };

        const int32_t x = middle(col);
        const int32_t y = middle(row);
        int32_t viewX = 0;
        int32_t viewY = 0;
        map.mapToView(x, y, map.terrainHeight(x, y), &viewX, &viewY);
        int32_t clickedCol = 0;
        int32_t clickedRow = 0;
        REQUIRE(map.viewToCell(viewX, viewY, &clickedCol, &clickedRow));
        REQUIRE_EQ(std::pair(clickedCol, clickedRow), std::pair(col, row));
        return {viewX, viewY};
    }

    POINT ViewOf(EditorMap& map, const EditorObject& object)
    {
        return ViewOf(map, object.cellCol, object.cellRow);
    }

    /// <summary>The middle of a tile, as <see cref="ViewOf"/> says.</summary>
    POINT ViewOfTile(EditorMap& map, const POINT& tile)
    {
        return ViewOf(map, tile.x * MAP_CELLS_PER_TILE + 1, tile.y * MAP_CELLS_PER_TILE + 1);
    }

    POINT TileOf(const EditorObject& object)
    {
        return {object.cellCol / MAP_CELLS_PER_TILE, object.cellRow / MAP_CELLS_PER_TILE};
    }

    /// <summary>Selects the corners of <paramref name="tile"/> alone.</summary>
    void SelectCorners(EditorMap& map, const POINT& tile)
    {
        map.selectedVertices.clear();

        for (const int32_t down : {0, 1})
        {
            for (const int32_t across : {0, 1})
            {
                map.setVertexSelected(tile.x + across, tile.y + down, true);
            }
        }
    }

    void SelectAllCorners(EditorMap& map)
    {
        map.selectedVertices.clear();

        for (int32_t row = 0; row <= map.maxCol; row++)
        {
            for (int32_t col = 0; col <= map.maxRow; col++)
            {
                map.setVertexSelected(col, row, true);
            }
        }
    }

    /// <summary>
    /// Lays <paramref name="kind"/> over <paramref name="tile"/>, on as many of its corners as there is a picture for.
    /// </summary>
    void Lay(EditorTile& tile, int32_t kind)
    {
        for (int32_t corners = 15; corners > 0; corners--)
        {
            int32_t kinds[4];

            for (int32_t corner = 0; corner < 4; corner++)
            {
                kinds[corner] = (corners >> corner & 1) != 0 ? kind : OVERLAY_NONE;
            }

            if (tile.hasOverlayFor(kinds, false))
            {
                REQUIRE(tile.setOverlay(kinds, false));
                return;
            }
        }

        FAIL(std::format("no overlay of kind {}", kind));
    }

    constexpr int32_t RaiseStep = 1;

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

    /// <summary>A palette file's colours, of three parts of six bits each.</summary>
    constexpr size_t PaletteColors = 256;
    constexpr size_t PaletteColorBytes = 3 * PaletteColors;

    /// <summary>
    /// Puts a palette of one grey loose in <paramref name="game"/>'s folder: its header of four bytes, and
    /// <paramref name="colorBytes"/> of its colours' bytes.
    /// </summary>
    void WriteLoosePalette(const MCEditorTestGame& game, size_t colorBytes)
    {
        constexpr size_t HeaderSize = 4;
        constexpr char Part = 21;
        MCEditorTestFiles::WriteBytes(game.DataFolder() / "palette" / "hb.pal",
                                      std::string(HeaderSize, '\0') + std::string(colorBytes, Part));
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
/// A copy of a campaign's map has the ground tile of each of its buildings (a hangar's apron, the tracks round it) and the
/// places where a dirt road ends at a paved one, which the editor's list of tiles has no kinds for.
/// </summary>
TEST_CASE("Editor core: a copy keeps the ground under its buildings and where a dirt road ends at a paved one")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Campaign = "m0102";
    constexpr int32_t DirtMeetsPaved = 3572;
    constexpr int32_t DirtMeetsPavedLast = 3575;
    const MCEditorTestGame game("aprons");
    game.TakeStockMap(Campaign);
    const auto path = [&game](std::string_view map, std::string_view extension)
    { return game.TerrainFolder() / std::format("{}{}", map, extension); };

    // How many of the map's objects have each type and ground tile.
    const auto groundTiles = [&path](std::string_view map)
    {
        constexpr size_t RecordSize = 11;
        const std::string bytes = MCEditorTestFiles::Bytes(path(map, ".obj"));
        uint32_t at = 0;
        std::memcpy(&at, bytes.data() + sizeof(uint32_t), sizeof(at));
        std::map<std::pair<int16_t, int32_t>, int32_t> counts;

        for (; at + RecordSize <= bytes.size(); at += RecordSize)
        {
            int16_t type = 0;
            std::memcpy(&type, bytes.data() + at, sizeof(type));
            ++counts[{type, static_cast<uint8_t>(bytes[at + RecordSize - 1]) >> OBJECT_GROUND_TILE_SHIFT}];
        }

        return counts;
    };

    // The places in the file of the overlays that join the two roads.
    const auto roadEnds = [&path](std::string_view map)
    {
        constexpr size_t VertexSize = 8;
        constexpr size_t OverlayAt = 6;
        const std::string bytes = MCEditorTestFiles::Bytes(path(map, ".elv"));
        uint32_t first = 0;
        std::memcpy(&first, bytes.data() + sizeof(uint32_t), sizeof(first));
        std::map<size_t, int16_t> found;

        for (size_t at = first; at + VertexSize <= bytes.size(); at += VertexSize)
        {
            int16_t overlay = 0;
            std::memcpy(&overlay, bytes.data() + at + OverlayAt, sizeof(overlay));

            if (overlay >= DirtMeetsPaved && overlay <= DirtMeetsPavedLast)
            {
                found.emplace(at, overlay);
            }
        }

        return found;
    };

    const auto tiles = groundTiles(Campaign);
    const auto ends = roadEnds(Campaign);
    CHECK(std::ranges::count_if(tiles, [](const auto& entry)
                                { return entry.first.second != EditorObject::NO_GROUND_TILE; }) > 0);
    CHECK_EQ(ends.size(), size_t{4});
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(game.MapPath(Campaign), false));
    REQUIRE(document.saveAll(game.MapPath(CopyName), false));
    CHECK(groundTiles(CopyName) == tiles);
    CHECK(roadEnds(CopyName) == ends);
    CHECK_EQ(MCEditorTestGame::Said(), std::string());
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
        std::ifstream file(MCEditorTestGame::Found(game.DataFolder() / "Missions" / std::format("{}.fit", name)));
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
/// A height that would flood the unit an objective is about, answered with No: the ground is as it was, whichever tool
/// lowers it, and nothing is there to undo.
/// </summary>
TEST_CASE("Editor tools: a No to losing an objective keeps its unit and the ground under it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-no", Workshop);
    EditorMap& map = opened.Map();
    const std::vector<std::string> before = opened.Contents();
    const POINT tile = TileOf(opened.Get("prey"));
    VertexTool heights(RaiseStep, TEXTURE_NONE, true, 0);
    heights.begin(map);
    SelectCorners(map, tile);
    answerNextEditorMessage(IDNO);
    heights.setSelectedElevation(map, 0);
    CHECK(heights.isRefused);
    CHECK(heights.end() == nullptr);
    CheckSame("height box: line", before, opened.Contents());

    WaterTool water;
    water.begin(map);
    SelectCorners(map, tile);
    map.getTile(tile.x, tile.y)->selected = true;
    answerNextEditorMessage(IDNO);
    CHECK(!water.applyToSelection(map, RaiseStep));
    CHECK(water.end() == nullptr);
    CheckSame("water: line", before, opened.Contents());
    CHECK(!MCEditorTestGame::Said().empty());

    // A Yes takes it, with its objective, and one undo brings both back.
    heights.begin(map);
    SelectCorners(map, tile);
    heights.setSelectedElevation(map, 0);
    CHECK(!heights.isRefused);
    const std::unique_ptr<EditorAction> action(heights.end());
    REQUIRE(action != nullptr);
    CHECK(opened.Find("prey") == nullptr);
    CHECK_EQ(map.objectives.size(), size_t{1});
    CHECK(action->undo());
    CheckSame("undo: line", before, opened.Contents());
}

/// <summary>
/// Concrete is laid at one height. A No to what the change takes off, here a unit on the next tile, whose slope down to
/// the water levels out into a shore, leaves the ground as it was and nothing to undo.
/// </summary>
TEST_CASE("Editor tools: a No as concrete is laid takes its heights back")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-no-concrete", Workshop);
    EditorMap& map = opened.Map();
    const POINT edge = TileOf(opened.Get("prey"));
    const POINT slope = {edge.x - 1, edge.y - 1};
    VertexTool heights(RaiseStep, TEXTURE_NONE, true, 0);
    heights.begin(map);

    for (const POINT& low : {edge, slope})
    {
        SelectCorners(map, low);
        heights.setSelectedElevation(map, 1);
    }

    heights.moveVertex(map, edge.x, edge.y, RaiseStep);
    const std::unique_ptr<EditorAction> shaped(heights.end());
    REQUIRE(opened.Find("prey") != nullptr);
    constexpr int32_t DownToTheWater[4] = {2, 1, 1, 0};
    map.getTile(edge.x, edge.y)->setElevations(DownToTheWater);
    map.getTile(slope.x, slope.y)->selected = true;
    static_cast<void>(MCEditorTestGame::Said());
    const std::vector<std::string> before = opened.Contents();

    for (const uint8_t texture : {uint8_t{TEXTURE_CONC}, uint8_t{TEXTURE_CROP}})
    {
        ConcreteTool concrete(texture, 1);
        concrete.begin(map);
        answerNextEditorMessage(IDNO);
        CHECK(!concrete.applyToSelection(map, 0));
        CHECK(concrete.end() == nullptr);
        CheckSame("line", before, opened.Contents());
    }

    CHECK(!MCEditorTestGame::Said().empty());
}

/// <summary>
/// The whole map set under water asks about the units and buildings there, as a part of it does: a No keeps the ground, a
/// Yes takes them off, and an undo brings all of it back.
/// </summary>
TEST_CASE("Editor tools: the whole map flooded asks about what stands on it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-flood", Workshop);
    EditorMap& map = opened.Map();
    const std::vector<std::string> before = opened.Contents();
    SelectAllCorners(map);
    VertexTool heights(RaiseStep, TEXTURE_NONE, true, 0);
    heights.begin(map);
    answerNextEditorMessage(IDNO);
    heights.setSelectedElevation(map, 0);
    CHECK(heights.isRefused);
    CHECK(heights.end() == nullptr);
    CheckSame("refused: line", before, opened.Contents());

    heights.begin(map);
    heights.setSelectedElevation(map, 0);
    CHECK(!heights.isRefused);
    const std::unique_ptr<EditorAction> action(heights.end());
    REQUIRE(action != nullptr);
    CHECK(!MCEditorTestGame::Said().empty());
    CHECK(map.movers.empty());
    CHECK(map.objects.empty());
    CHECK(map.objectives.empty());
    CHECK(action->undo());
    CheckSame("undone: line", before, opened.Contents());
}

/// <summary>Make Hilly on low ground asks about the unit it would put in the water, and a No ends the drag.</summary>
TEST_CASE("Editor tools: hills made on low ground ask about the unit they flood")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr uint32_t Seeds = 20;
    OpenedMap opened("tools-hills", Workshop);
    EditorMap& map = opened.Map();
    const POINT at = TileOf(opened.Get("prey"));
    EditorTile& tile = *map.getTile(at.x, at.y);
    VertexTool heights(RaiseStep, TEXTURE_NONE, true, 0);
    heights.begin(map);
    SelectCorners(map, at);
    heights.setSelectedElevation(map, 1);
    map.selectedVertices.clear();
    const std::unique_ptr<EditorAction> lowered(heights.end());
    REQUIRE(lowered != nullptr);
    static_cast<void>(takeDragEnded());
    const POINT pressed = ViewOfTile(map, at);
    HillTool hills(false);
    bool isFlooded = false;

    for (uint32_t seed = 1; !isFlooded && seed <= Seeds; seed++)
    {
        seedRandom(seed);
        hills.begin(map);
        answerNextEditorMessage(IDNO);
        const bool isDone = hills.apply(map, pressed.x, pressed.y, 0);
        isFlooded = tile.hasTexture(TEXTURE_WATER);
        CHECK_EQ(isDone, !isFlooded);

        if (const std::unique_ptr<EditorAction> made(hills.end()); made != nullptr)
        {
            CHECK(!isFlooded);
            CHECK(made->undo());
        }

        CHECK(!tile.hasTexture(TEXTURE_WATER));
    }

    CHECK(isFlooded);
    CHECK(takeDragEnded());
    CHECK(opened.Find("prey") != nullptr);
    CHECK_EQ(map.objectives.size(), size_t{2});
    CHECK(!MCEditorTestGame::Said().empty());
}

/// <summary>
/// A height set where the ground has it already leaves a lake's bridge, and small hills undone bring back the concrete they
/// were made on, whichever corners moved.
/// </summary>
TEST_CASE("Editor tools: a corner that stays leaves its tiles' bridge and concrete")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr POINT Lake = {20, 20};
    constexpr POINT Yard = {50, 60};
    constexpr uint32_t Seeds = 12;
    OpenedMap opened("tools-stay", Workshop);
    EditorMap& map = opened.Map();
    WaterTool water;
    water.begin(map);
    const POINT pressed = ViewOfTile(map, Lake);
    CHECK(water.apply(map, pressed.x, pressed.y, 0));
    const std::unique_ptr<EditorAction> flooded(water.end());
    EditorTile& bridge = *map.getTile(Lake.x, Lake.y);
    REQUIRE(bridge.hasTexture(TEXTURE_WATER));
    Lay(bridge, OVERLAY_BRIDGE);
    VertexTool heights(RaiseStep, TEXTURE_NONE, true, 0);
    heights.begin(map);
    SelectCorners(map, Lake);
    heights.setSelectedElevation(map, bridge.elevations[0]);
    CHECK(heights.end() == nullptr);
    CHECK(bridge.overlay != nullptr);

    ConcreteTool concrete(TEXTURE_CONC, 1);
    concrete.begin(map);
    const POINT laid = ViewOfTile(map, Yard);
    CHECK(concrete.apply(map, laid.x, laid.y, 0));
    const std::unique_ptr<EditorAction> paved(concrete.end());
    const EditorTile& yard = *map.getTile(Yard.x, Yard.y);
    const int32_t look = yard.concIndex;
    REQUIRE(look != -1);

    for (uint32_t seed = 1; seed <= Seeds; seed++)
    {
        seedRandom(seed);
        heights.begin(map);
        SelectCorners(map, Yard);
        heights.makeHilly(map);

        if (const std::unique_ptr<EditorAction> made(heights.end()); made != nullptr)
        {
            CHECK(made->undo());
        }

        CHECK_EQ(std::format("{}: {}", seed, yard.concIndex), std::format("{}: {}", seed, look));
    }

    CHECK_EQ(MCEditorTestGame::Said(), "");
}

/// <summary>Concrete and crops lowered to height 0 are water, which takes the unit on them.</summary>
TEST_CASE("Editor tools: concrete and crops lowered under water are gone")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    for (const uint8_t texture : {uint8_t{TEXTURE_CONC}, uint8_t{TEXTURE_CROP}})
    {
        OpenedMap opened("tools-sunk", Workshop);
        EditorMap& map = opened.Map();
        const POINT at = TileOf(opened.Get("prey"));
        const POINT pressed = ViewOfTile(map, at);
        const EditorTile& tile = *map.getTile(at.x, at.y);
        ConcreteTool concrete(texture, 1);
        concrete.begin(map);
        CHECK(concrete.apply(map, pressed.x, pressed.y, 0));
        const std::unique_ptr<EditorAction> laid(concrete.end());
        const std::vector<std::string> before = opened.Contents();
        VertexTool heights(RaiseStep, TEXTURE_NONE, true, 0);
        heights.begin(map);
        SelectCorners(map, at);
        heights.setSelectedElevation(map, 1);
        CHECK(tile.hasTexture(texture));
        heights.setSelectedElevation(map, 0);
        CHECK(!tile.hasTexture(texture));
        CHECK(tile.hasTexture(TEXTURE_WATER));
        CHECK(opened.Find("prey") == nullptr);
        const std::unique_ptr<EditorAction> action(heights.end());
        REQUIRE(action != nullptr);
        CHECK(action->undo());
        CHECK(tile.hasTexture(texture));
        CheckSame("line", before, opened.Contents());
    }

    static_cast<void>(MCEditorTestGame::Said());
}

/// <summary>
/// A unit at the water's edge, as an old map can have it, stays when the ground changes elsewhere (EB-217). Its own ground
/// changed takes it off.
/// </summary>
TEST_CASE("Editor tools: a unit at the water's edge stays when the ground changes elsewhere")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr POINT Far = {30, 20};
    constexpr int32_t OneWet[4] = {0, 1, 1, 1};
    OpenedMap opened("tools-edge", Workshop);
    EditorMap& map = opened.Map();
    const POINT at = TileOf(opened.Get("prey"));
    map.getTile(at.x, at.y)->setElevations(OneWet);
    REQUIRE(map.getTile(at.x, at.y)->hasTexture(TEXTURE_WATER));
    // Its neighbours' corners aren't its own: the hills below ask for slopes that no tile has, one of them this (EB-221).
    constexpr uint8_t TooSteep[4] = {3, 1, 0, 1};
    uint8_t grounds[4];
    std::ranges::fill(grounds, TileLibrary::getDefaultTexture());
    CHECK_EQ(tileLibrary->pickTile(grounds, TooSteep, -1), NO_TILE);
    CHECK(!tileLibrary->hasTile(grounds, TooSteep));

    // Nor is one taken for another slope, which has the same number: a corner 3 up beside another, 0 0 0 3 and 0 0 1 0.
    constexpr uint8_t Slope[4] = {0, 0, 1, 0};
    CHECK(tileLibrary->hasTile(grounds, Slope));

    for (size_t corner = 0; corner < std::size(Slope); corner++)
    {
        uint8_t steep[4] = {0, 0, 0, 0};
        steep[corner] = 3;
        CHECK_EQ(tileLibrary->pickTile(grounds, steep, -1), NO_TILE);
        CHECK(!tileLibrary->hasTile(grounds, steep));
    }

    // So it is with what is on the ground, which has corners one step up at most: 0 0 0 3 is not 0 0 1 1.
    const auto overlaysOn = [](const uint8_t (&slope)[4])
    {
        constexpr uint32_t Layouts = 1u << std::size(slope);
        int32_t found = 0;

        for (int32_t kind = OVERLAY_WALL; kind < OVERLAY_KINDS; kind++)
        {
            for (uint32_t layout = 1; kind != OVERLAY_ROUGH && layout < Layouts; layout++)
            {
                int32_t kinds[std::size(slope)];

                for (size_t corner = 0; corner < std::size(slope); corner++)
                {
                    kinds[corner] = (layout & 1u << corner) != 0 ? kind : OVERLAY_NONE;
                }

                found += tileLibrary->findOverlayTile(kinds, slope, false) != nullptr;
            }
        }

        return found;
    };

    CHECK(overlaysOn({0, 0, 1, 1}) > 0);
    CHECK_EQ(overlaysOn({0, 0, 0, 3}), 0);

    VertexTool heights(RaiseStep, TEXTURE_NONE, true, 0);

    for (const bool isHilly : {true, false})
    {
        heights.begin(map);
        SelectCorners(map, Far);

        if (isHilly)
        {
            // The first draws from 1 move a corner.
            seedRandom(1);
            heights.makeHilly(map);
        }
        else
        {
            heights.setSelectedElevation(map, 9);
        }

        const std::unique_ptr<EditorAction> action(heights.end());
        REQUIRE(action != nullptr);
        CHECK(opened.Find("prey") != nullptr);
    }

    CHECK_EQ(MCEditorTestGame::Said(), "");
    heights.begin(map);
    SelectCorners(map, at);
    heights.setSelectedElevation(map, 0);
    const std::unique_ptr<EditorAction> flooded(heights.end());
    CHECK(opened.Find("prey") == nullptr);
    static_cast<void>(MCEditorTestGame::Said());
}

/// <summary>
/// The whole map set to the height it has already is no change: its concrete, crops and walls stay (EB-218). Set to another,
/// its walls stay, and a bridge over a lake. Set under water, it keeps no wall (EB-219) but every bridge, a bank's too, and an
/// undo brings the wall back.
/// </summary>
TEST_CASE("Editor tools: the whole map set to its own height keeps what is laid on it, and one flooded keeps no wall")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr POINT Laid = {30, 20};
    constexpr POINT Walled = {34, 20};
    constexpr POINT ShoreWalled = {36, 24};
    constexpr uint8_t Shore[4] = {TEXTURE_GRASS, TEXTURE_GRASS, TEXTURE_WATER, TEXTURE_WATER};
    constexpr POINT Bridged = {38, 20};
    constexpr POINT DryBridged = {42, 20};
    constexpr POINT BankBridged = {46, 20};
    constexpr int32_t Bank[4] = {1, 1, 0, 0};
    constexpr uint8_t Lake[4] = {TEXTURE_WATER, TEXTURE_WATER, TEXTURE_WATER, TEXTURE_WATER};
    OpenedMap opened("tools-level", Workshop);
    EditorMap& map = opened.Map();
    VertexTool heights(RaiseStep, TEXTURE_NONE, true, 0);
    heights.begin(map);
    SelectAllCorners(map);
    heights.setSelectedElevation(map, 7);
    const std::unique_ptr<EditorAction> levelled(heights.end());
    REQUIRE(levelled != nullptr);
    ConcreteTool concrete(TEXTURE_CONC, 1);
    concrete.begin(map);
    const POINT pressed = ViewOfTile(map, Laid);
    REQUIRE(concrete.apply(map, pressed.x, pressed.y, 0));
    const std::unique_ptr<EditorAction> poured(concrete.end());
    REQUIRE(map.getTile(Laid.x, Laid.y)->concIndex != -1);
    Lay(*map.getTile(Walled.x, Walled.y), OVERLAY_HEAVY_WALL);
    map.getTile(Bridged.x, Bridged.y)->setTextures(Lake);
    map.getTile(ShoreWalled.x, ShoreWalled.y)->setTextures(Shore);
    Lay(*map.getTile(ShoreWalled.x, ShoreWalled.y), OVERLAY_HEAVY_WALL);
    REQUIRE(map.getTile(ShoreWalled.x, ShoreWalled.y)->overlay != nullptr);
    Lay(*map.getTile(Bridged.x, Bridged.y), OVERLAY_BRIDGE);
    Lay(*map.getTile(DryBridged.x, DryBridged.y), OVERLAY_BRIDGE);
    std::vector<std::string> before = opened.Contents();

    heights.begin(map);
    heights.setSelectedElevation(map, 7);
    CHECK(heights.end() == nullptr);
    CheckSame("same height: line", before, opened.Contents());

    heights.begin(map);
    heights.setSelectedElevation(map, 8);
    const std::unique_ptr<EditorAction> higher(heights.end());
    REQUIRE(higher != nullptr);
    CHECK(map.getTile(Walled.x, Walled.y)->overlay != nullptr);
    CHECK(map.getTile(Bridged.x, Bridged.y)->hasTexture(TEXTURE_WATER));
    CHECK(map.getTile(Bridged.x, Bridged.y)->overlay != nullptr);
    CHECK(higher->undo());
    CheckSame("higher undone: line", before, opened.Contents());

    map.getTile(BankBridged.x, BankBridged.y)->setElevations(Bank);
    Lay(*map.getTile(BankBridged.x, BankBridged.y), OVERLAY_BRIDGE);

    for (const POINT& bridged : {Bridged, DryBridged, BankBridged})
    {
        REQUIRE(map.getTile(bridged.x, bridged.y)->overlay != nullptr);
    }

    before = opened.Contents();
    heights.begin(map);
    heights.setSelectedElevation(map, 0);
    const std::unique_ptr<EditorAction> flooded(heights.end());
    REQUIRE(flooded != nullptr);
    CHECK(map.getTile(Walled.x, Walled.y)->overlay == nullptr);
    CHECK(map.getTile(ShoreWalled.x, ShoreWalled.y)->overlay == nullptr);

    for (const POINT& bridged : {Bridged, DryBridged, BankBridged})
    {
        CHECK(map.getTile(bridged.x, bridged.y)->hasTexture(TEXTURE_WATER));
        CHECK(map.getTile(bridged.x, bridged.y)->overlay != nullptr);
    }

    CHECK(flooded->undo());
    CheckSame("undone: line", before, opened.Contents());
    static_cast<void>(MCEditorTestGame::Said());
}

/// <summary>The height box's Apply twice on the whole map is one step, which an undo takes back to before the first.</summary>
TEST_CASE("Editor tools: the whole map's height set twice is undone to what it was")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-whole", Workshop);
    EditorMap& map = opened.Map();
    const std::vector<std::string> before = GroundOf(map);
    VertexTool heights(RaiseStep, TEXTURE_NONE, true, 0);
    heights.begin(map);
    SelectAllCorners(map);

    for (const int32_t height : {9, 7})
    {
        heights.setSelectedElevation(map, height);
    }

    const std::unique_ptr<EditorAction> action(heights.end());
    REQUIRE(action != nullptr);
    CHECK(GroundOf(map) != before);
    CHECK(action->undo());
    CheckSame("tile", before, GroundOf(map));
}

/// <summary>
/// A forest over the whole map goes in one step, and comes back in one, as does everything erased at once: what stood
/// there keeps its place among the objects, which gives the units their numbers, and the trees go in by their cells.
/// </summary>
TEST_CASE("Editor tools: a forest over the whole map is undone, redone, erased and brought back in its order")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-forest", Workshop);
    EditorMap& map = opened.Map();
    const std::vector<std::string> before = opened.Contents();
    const size_t stood = map.objects.size();

    for (int32_t col = 0; col < map.maxRow; col++)
    {
        for (int32_t row = 0; row < map.maxCol; row++)
        {
            map.getTile(col, row)->selected = true;
        }
    }

    SprayTreesTool spray;
    spray.begin(map);
    CHECK(spray.spraySelection(map));
    const std::unique_ptr<EditorAction> planting(spray.end());
    REQUIRE(planting != nullptr);
    CHECK(map.objects.size() > stood + 1000);
    CHECK(std::ranges::is_sorted(map.objects, {}, [](const EditorObject* object)
                                 { return std::pair(object->cellRow, object->cellCol); }));
    CHECK(std::ranges::all_of(map.objects, [&map](EditorObject* object) { return map.findLike(*object) == object; }));
    const std::vector<std::string> forest = opened.Contents();
    CHECK(planting->undo());
    CheckSame("undone: line", before, opened.Contents());
    CHECK(planting->redo());
    CheckSame("redone: line", forest, opened.Contents());

    std::vector<EditorObject*> everything(map.objects.begin(), map.objects.end());
    everything.insert(everything.end(), map.movers.begin(), map.movers.end());
    ObjectsAction erasing("", &map, true);
    CHECK(erasing.takeOff(everything));
    CHECK(map.objects.empty());
    CHECK(map.movers.empty());
    CHECK(erasing.undo());
    CheckSame("brought back: line", forest, opened.Contents());
    static_cast<void>(MCEditorTestGame::Said());
}

/// <summary>
/// A stroke that comes back to ground it changed already, as beside a hill it raised, is undone to what was there before
/// it, concrete and crops too: each tool in turn, over what the ones before it left.
/// </summary>
TEST_CASE("Editor tools: a stroke over ground it changed itself is undone to what it was")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr uint32_t Rounds = 6;
    constexpr int32_t Presses = 14;
    constexpr POINT Corner = {40, 40};
    constexpr int32_t Across = 7;
    constexpr int32_t LowerStep = -1;
    const MCEditorTestGame game("tools-again");
    MapDocument document;
    MakeEmptyMap(document, true);
    EditorMap& map = *document.map;
    const auto ground = [&map]
    {
        std::vector<std::string> lines = GroundOf(map);

        for (size_t tile = 0; tile < lines.size(); tile++)
        {
            lines[tile] += std::format(", concrete {}, crop {}", map.tiles[tile].concIndex, map.tiles[tile].cropIndex);
        }

        return lines;
    };

    TextureTool dirt(TEXTURE_DIRT, 0);
    ConcreteTool concrete(TEXTURE_CONC, 1);
    ConcreteTool crops(TEXTURE_CROP, 1);
    VertexTool raise(RaiseStep, TEXTURE_GRASS, true, 0);
    VertexTool lower(LowerStep, TEXTURE_GRASS, true, 0);
    HillTool hills(false);
    HillTool flatten(true);
    CliffTool cliff;
    WaterTool water;
    const std::pair<std::string_view, EditorTool*> tools[] = {
        {"dirt", &dirt},   {"concrete", &concrete}, {"hills", &hills},     {"crops", &crops}, {"raise", &raise},
        {"cliff", &cliff}, {"lower", &lower},       {"flatten", &flatten}, {"water", &water}};
    std::mt19937 places(1);
    seedRandom(1);
    int32_t changes = 0;

    for (uint32_t round = 0; round < Rounds; round++)
    {
        for (const auto& [name, tool] : tools)
        {
            const std::vector<std::string> before = ground();
            tool->begin(map);

            for (int32_t press = 0; press < Presses; press++)
            {
                const auto middle = [&places](int32_t first)
                { return (2 * (first + static_cast<int32_t>(places() % Across)) + 1) * tileWorldWidth / 2; };

                const int32_t x = middle(Corner.x);
                const int32_t y = middle(Corner.y);
                int32_t viewX = 0;
                int32_t viewY = 0;
                map.mapToView(x, y, map.terrainHeight(x, y), &viewX, &viewY);
                static_cast<void>(tool->apply(map, viewX, viewY, 0));
            }

            const std::unique_ptr<EditorAction> action(tool->end());

            if (action == nullptr)
            {
                CheckSame("tile", before, ground());
                continue;
            }

            changes++;
            const std::string what = std::format("round {}, {}: tile", round, name);
            const std::vector<std::string> after = ground();
            CHECK(action->undo());
            CheckSame(what, before, ground());
            CHECK(action->redo());
            CheckSame(what, after, ground());
        }
    }

    CHECK(changes > static_cast<int32_t>(Rounds));
    CHECK_EQ(MCEditorTestGame::Said(), "");
}

/// <summary>
/// The corner nearest to the pointer, which is looked for near it first, is the first of the nearest of them all, as in the
/// original's search: over the map, on its edges and off it, at each zoom's size of a tile.
/// </summary>
TEST_CASE("Editor tools: the corner under the pointer is the nearest of the whole map's")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    struct View
    {
        POINT Vertex;
        POINT At;
    };

    constexpr int32_t TileSizes[] = {158, 79, 39};
    constexpr int32_t Steps = 24;
    constexpr int32_t Beyond = 3;
    OpenedMap opened("tools-corner", Workshop);
    EditorMap& map = opened.Map();
    // A cliff in the middle, whose corners are far up the view from where the ground's would be.
    VertexTool heights(RaiseStep, TEXTURE_NONE, false, 0);
    heights.begin(map);
    map.selectedVertices.push_back({map.maxRow / 2, map.maxCol / 2});
    heights.setSelectedElevation(map, 30);
    const std::unique_ptr<EditorAction> action(heights.end());
    const std::pair<int32_t, int32_t> before = {tileWorldWidth, tileWorldHeight};
    size_t different = 0;

    for (const int32_t size : TileSizes)
    {
        tileWorldWidth = size;
        tileWorldHeight = size;
        std::vector<View> views;

        for (int32_t col = 0; col <= map.maxRow; col++)
        {
            for (int32_t row = 0; row <= map.maxCol; row++)
            {
                int32_t x = 0;
                int32_t y = 0;
                int32_t z = 0;
                REQUIRE(map.getVertex(col, row, &x, &y, &z));
                int32_t viewX = 0;
                int32_t viewY = 0;
                map.mapToView(x, y, z, &viewX, &viewY);
                views.push_back({{col, row}, {viewX, viewY}});
            }
        }

        const int32_t side = size * map.maxRow;

        for (int32_t i = -Beyond; i <= Steps + Beyond; i++)
        {
            for (int32_t j = -Beyond; j <= Steps + Beyond; j++)
            {
                // Uneven steps, so that the points are anywhere in a tile.
                const POINT at = {side * i / Steps - side * j / Steps + i,
                                  (side * i / Steps + side * j / Steps) / 2 + j};
                const auto distance = [&at](const View& view)
                {
                    const int64_t across = view.At.x - at.x;
                    const int64_t down = view.At.y - at.y;
                    return across * across + down * down;
                };

                const POINT nearest = std::ranges::min_element(views, {}, distance)->Vertex;
                int32_t col = -1;
                int32_t row = -1;
                int32_t offsetX = 0;
                int32_t offsetY = 0;
                REQUIRE(map.findNearestVertex(at.x, at.y, &col, &row, &offsetX, &offsetY));
                different += col != nearest.x || row != nearest.y ? 1 : 0;
            }
        }
    }

    std::tie(tileWorldWidth, tileWorldHeight) = before;
    CHECK_EQ(different, size_t{0});
}

/// <summary>
/// Two buildings lost in one use, the first with its objective, whose place another has taken since: the undo says so and
/// changes nothing, not even for the second.
/// </summary>
TEST_CASE("Editor tools: an undo that can't bring back everything brings back nothing")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-whole-undo", Workshop);
    EditorMap& map = opened.Map();
    const auto addAnother = [&map]
    {
        auto* const added = new Objective(OBJECTIVE_DESTROY_ALL);
        added->side = map.objectives.front()->side;
        REQUIRE(map.addObjective(added));
        return added;
    };

    while (map.objectives.size() < MAX_SIDE_OBJECTIVES)
    {
        addAnother();
    }

    const std::vector<std::string> before = opened.Contents();
    VertexTool heights(RaiseStep, TEXTURE_NONE, true, 0);
    heights.begin(map);

    for (const std::string_view building : {"first", "second"})
    {
        SelectCorners(map, TileOf(opened.Get(building)));
        heights.setSelectedElevation(map, 0);
        CHECK(opened.Find(building) == nullptr);
    }

    const std::unique_ptr<EditorAction> action(heights.end());
    REQUIRE(action != nullptr);
    Objective* const replacement = addAnother();
    const std::vector<std::string> flooded = opened.Contents();
    CHECK(!action->undo());
    CHECK(!action->refusal.IsEmpty());
    CheckSame("refused: line", flooded, opened.Contents());

    REQUIRE(map.removeObjective(replacement));
    CHECK(action->undo());
    CheckSame("undone: line", before, opened.Contents());
}

/// <summary>
/// A unit turned twice in one stroke turns back at once, and keeps what else is another of it.
/// </summary>
TEST_CASE("Editor tools: undoing a rotation turns the unit back and nothing else")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t EntryTime = 180;
    OpenedMap opened("tools-rotate", Workshop);
    EditorMap& map = opened.Map();
    const uint32_t before = opened.Get("prey").id;
    RotateTool rotate(RaiseStep);
    rotate.begin(map);
    rotate.rotateObject(map, opened.Get("prey"));
    const uint32_t once = opened.Get("prey").id;
    rotate.rotateObject(map, opened.Get("prey"));
    const uint32_t twice = opened.Get("prey").id;
    REQUIRE(once != before && twice != once && twice != before);
    const std::unique_ptr<EditorAction> action(rotate.end());
    static_cast<MoverObject&>(opened.Get("prey")).entryTime = EntryTime;

    CHECK(action->undo());
    CHECK_EQ(opened.Get("prey").id, before);
    CHECK_EQ(static_cast<MoverObject&>(opened.Get("prey")).entryTime, EntryTime);
    CHECK(action->redo());
    CHECK_EQ(opened.Get("prey").id, twice);
    CHECK_EQ(static_cast<MoverObject&>(opened.Get("prey")).entryTime, EntryTime);
    CHECK(action->undo());
    CHECK_EQ(opened.Get("prey").id, before);
}

/// <summary>
/// A drop zone's facing and square are one step to undo and do again, and go with it as it's copied and pasted. Nothing
/// changes for what it has already, or for what is no way.
/// </summary>
TEST_CASE("Editor tools: how a drop zone's units stand is changed, undone and pasted")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr MCDropZoneFormation Start{};
    constexpr MCDropZoneFormation West{.Facing = 1, .Square = 4};
    OpenedMap opened("tools-zones",
                     MCEditorPlay::With(Workshop, R"("drop zones": [[60, 60]])",
                                        R"MAP("drop zones": [[60, 60], { "at": [70, 60], "facing": "east" }])MAP"));
    EditorMap& map = opened.Map();
    CHECK(selectedDropZones(map).empty());
    CHECK((sharedFormation({}) == DropZoneChoice{}));
    std::ranges::for_each(map.dropZones, [](EditorObject* zone) { zone->selected = true; });
    const std::vector<EditorObject*> zones = selectedDropZones(map);
    REQUIRE_EQ(zones.size(), size_t{2});
    const auto formations = [&map]
    {
        std::vector<MCDropZoneFormation> all;
        std::ranges::transform(map.dropZones, std::back_inserter(all), &EditorObject::formation);
        return all;
    };

    const std::vector<MCDropZoneFormation> before = {Start, {.Facing = 2}};
    CHECK(formations() == before);
    CHECK((sharedFormation(zones) == DropZoneChoice{.square = 0}));
    CHECK(formDropZones("Zones", map, zones, {}) == nullptr);
    CHECK(formDropZones("Zones", map, zones, {.square = 0}) == nullptr);
    CHECK(formDropZones("Zones", map, zones, {.facing = 8}) == nullptr);
    CHECK(formDropZones("Zones", map, zones, {.facing = 1, .square = -1}) == nullptr);
    CHECK(formations() == before);
    const std::unique_ptr<EditorAction> action =
        formDropZones("Zones", map, zones, {.facing = West.Facing, .square = West.Square});
    REQUIRE(action != nullptr);
    CHECK((formations() == std::vector{West, West}));
    CHECK((sharedFormation(zones) == DropZoneChoice{.facing = West.Facing, .square = West.Square}));
    CHECK(action->undo());
    CHECK(formations() == before);
    CHECK(action->redo());
    CHECK((formations() == std::vector{West, West}));

    // A solo mission has three at most.
    constexpr POINT There = {50, 60};
    PasteTool paste(map, std::make_shared<ObjectCopy>(map, std::vector<EditorObject*>{zones.front()}), "Paste", true);
    paste.begin(map);
    const POINT at = ViewOfTile(map, There);
    CHECK(paste.apply(map, at.x, at.y, 0));
    const std::unique_ptr<EditorAction> pasted(paste.end());
    REQUIRE(pasted != nullptr);
    CHECK_EQ(MCEditorTestGame::Said(), "");
    CHECK((formations() == std::vector{West, West, West}));
    CHECK(pasted->undo());
    CHECK(pasted->redo());
    CHECK((formations() == std::vector{West, West, West}));

    // One of a finished mission's, between two cells and with its units in a line: a new square is in place of the line, and
    // one that is moved starts in the middle of its cell.
    const MCDropZoneFormation line{
        .Units = 2, .First = {.X = 17, .Y = -3}, .Rest = MCDropZone::Square{{{0, -200}, {0, -400}, {0, -600}}}};
    EditorObject& zone = *zones.front();
    zone.form(line);
    REQUIRE(formDropZones("Zones", map, {&zone}, {.facing = West.Facing, .square = line.Square}) != nullptr);
    CHECK((zone.standing() ==
           MCDropZoneFormation{.Facing = West.Facing, .Units = 2, .First = line.First, .Rest = line.Rest}));
    CHECK_EQ(map.dropZonePlaces(zone).size(), size_t{2});
    CHECK_EQ(map.dropZonePlaces(zone)[1].Y - map.dropZonePlaces(zone)[0].Y, -200);
    REQUIRE(formDropZones("Zones", map, {&zone}, {.square = West.Square}) != nullptr);
    CHECK((zone.standing() ==
           MCDropZoneFormation{.Facing = West.Facing, .Square = West.Square, .Units = 2, .First = line.First}));
    zone.cellCol++;
    CHECK(zone.standing().First == MCDropZone::Offset{});
    zone.cellCol--;
    CHECK(zone.standing().First == line.First);

    // Pasted into a match, whose zones take four in a square, it has only what those have.
    zone.form({.Facing = West.Facing, .Units = line.Units, .First = line.First, .Rest = line.Rest});
    const auto copy = std::make_shared<ObjectCopy>(map, std::vector<EditorObject*>{&zone});
    MapDocument match;
    MakeEmptyMap(match, true);
    PasteTool intoMatch(*match.map, copy, "Paste", false);
    intoMatch.begin(*match.map);
    const POINT middle = ViewOfTile(*match.map, There);
    CHECK(intoMatch.apply(*match.map, middle.x, middle.y, 0));
    const std::unique_ptr<EditorAction> placed(intoMatch.end());
    REQUIRE(placed != nullptr);
    REQUIRE_EQ(match.map->dropZones.size(), size_t{1});
    CHECK((match.map->dropZones.front()->standing() == MCDropZoneFormation{.Facing = West.Facing}));
}

/// <summary>A turret and then its control unlinked in one stroke are linked again by one undo.</summary>
TEST_CASE("Editor tools: a turret and its control unlinked together are linked again by an undo")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-unlink", Workshop);
    EditorMap& map = opened.Map();
    const EditorObject& control = opened.Get("control");
    const EditorObject& gun = opened.Get("gun");
    REQUIRE(map.controlLinkFor(control) != nullptr);
    REQUIRE(map.controlLinkFor(control)->isLinked(gun));
    LinkTool unlink(opened.Document, false);
    unlink.begin(map);

    for (const EditorObject* object : {&gun, &control})
    {
        const POINT at = ViewOf(map, *object);
        CHECK(unlink.apply(map, at.x, at.y, 0));
    }

    const std::unique_ptr<EditorAction> action(unlink.end());
    REQUIRE(action != nullptr);
    CHECK(map.controlLinkFor(control) == nullptr);

    for (int32_t time = 0; time < 2; time++)
    {
        CHECK(action->undo());
        REQUIRE(map.controlLinkFor(control) != nullptr);
        CHECK(map.controlLinkFor(control)->isLinked(gun));
        CHECK(action->redo());
        CHECK(map.controlLinkFor(control) == nullptr);
    }
}

/// <summary>The control clicked, the click undone, then a turret: the turret is the control's all the same.</summary>
TEST_CASE("Editor tools: a turret linked after an undo is its control's")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-link", Workshop);
    EditorMap& map = opened.Map();
    const EditorObject& control = opened.Get("other control");
    const EditorObject& gun = opened.Get("other gun");
    LinkTool link(opened.Document, true);
    link.begin(map);
    const POINT first = ViewOf(map, control);
    CHECK(link.apply(map, first.x, first.y, 0));
    const std::unique_ptr<EditorAction> started(link.end());
    REQUIRE(started != nullptr);
    CHECK(started->undo());
    REQUIRE(map.controlLinkFor(control) == nullptr);

    link.begin(map);
    const POINT second = ViewOf(map, gun);
    CHECK(link.apply(map, second.x, second.y, 0));
    const std::unique_ptr<EditorAction> action(link.end());
    REQUIRE(action != nullptr);
    REQUIRE(map.controlLinkFor(control) != nullptr);
    CHECK(map.controlLinkFor(control)->isLinked(gun));
    CHECK(map.controlLinkFor(gun) == nullptr);
    CHECK(action->undo());
    CHECK(map.controlLinkFor(control) == nullptr);
}

namespace
{
    /// <summary>
    /// A plant that stands still, with a turret that has a control too, one that has none, a sensor tower and a sensor
    /// control; and a power station with the turret control.
    /// </summary>
    constexpr std::string_view Power = R"MAP({
  "format": 1,
  "kind": "match",
  "title": "Power",
  "description": "Plants and what they feed.",
  "drop zones": { "team 1": [[60, 60], [66, 60], [72, 60]], "team 2": [[300, 60], [306, 60], [312, 60]] },
  "buildings": {
    "station": { "type": "Main Power", "at": [140, 120], "side": "team 2", "controls": ["guns"] },
    "guns": { "type": "Turret Control", "at": [140, 150], "side": "third side", "controls": ["gun one", "gun two"] },
    "plant": {
      "type": "Auxiliary Power (Off)", "at": [200, 120], "side": "third side",
      "controls": ["gun one", "lone gun", "mast", "sensors"]
    },
    "sensors": { "type": "Sensor Control", "at": [200, 150], "side": "team 1", "controls": ["far mast"] },
    "gun one": { "type": "Missile Turret", "at": [150, 160] },
    "gun two": { "type": "Missile Turret", "at": [156, 160] },
    "far mast": { "type": "Sensor Tower", "at": [220, 160] },
    "lone gun": { "type": "Missile Turret", "at": [210, 130], "side": "team 2" },
    "mast": { "type": "Sensor Tower", "at": [220, 130] }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)MAP";

    using Cells = std::set<std::pair<int32_t, int32_t>>;

    /// <summary>The cells of what is linked to the building at <paramref name="col"/>, <paramref name="row"/>.</summary>
    Cells LinkedTo(EditorMap& map, int32_t col, int32_t row)
    {
        const EditorObject* const control = map.objectCoveringCell(col, row);
        REQUIRE(control != nullptr);
        const ControlLink* const link = map.controlLinkFor(*control);
        Cells cells;

        for (const LinkedStructure& linked : link != nullptr ? link->linked : std::list<LinkedStructure>())
        {
            cells.emplace(linked.cellCol, linked.cellRow);
        }

        return cells;
    }
}

/// <summary>
/// What a power station feeds by itself, whether that has a control or not, is kept in the mission's rows, and no more: what
/// a control in its set has is written with them. A plant that stands still is a power station with links.
/// </summary>
TEST_CASE("Map editor: a power station's turrets and sensors are linked again as they were when the map is opened")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr const char* Name = "power";
    const MCEditorTestGame game("editor-power");
    const MCMissionReading reading = MCReadMission(Power);
    REQUIRE_EQ(MCEditorPlay::LinesOf(reading.Mistakes), "");
    {
        MapDocument document;
        MCEditorPlay::MakeMap(document, reading.Mission);
        REQUIRE_EQ(MCEditorPlay::LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);
        CHECK(missionOf(*document.map).Buildings.size() == reading.Mission.Buildings.size());
        REQUIRE(document.saveAll(game.MapPath(Name), true));
        REQUIRE_EQ(MCEditorTestGame::Said(), "");
    }

    std::filesystem::remove(game.DataFolder() / "Missions" / "power.mission.json");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMission(CString(Name), true));
    EditorMap& map = *document.map;
    CHECK((LinkedTo(map, 140, 120) == Cells{{140, 150}}));
    CHECK((LinkedTo(map, 140, 150) == Cells{{150, 160}, {156, 160}}));
    CHECK((LinkedTo(map, 200, 120) == Cells{{150, 160}, {210, 130}, {220, 130}, {200, 150}}));
    CHECK((LinkedTo(map, 200, 150) == Cells{{220, 160}}));
    // Each on its own side, but for what a control has.
    CHECK_EQ(map.objectCoveringCell(210, 130)->side, MCMapSide::Team2);
    CHECK_EQ(map.objectCoveringCell(150, 160)->side, MCMapSide::Third);
    CHECK_EQ(map.objectCoveringCell(200, 120)->side, MCMapSide::Third);
}

/// <summary>
/// A control's new side is that of what it controls too; a power station's is its own alone, whatever is linked to it. Each is
/// one step to undo, and none when nothing changes.
/// </summary>
TEST_CASE("Editor tools: a building's new side goes to what it controls, not to what it gives power to")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-sides", Power);
    EditorMap& map = opened.Map();
    const auto sides = [&opened]
    {
        std::map<std::string, int32_t> all;

        for (const char* const name :
             {"station", "guns", "gun one", "gun two", "plant", "lone gun", "mast", "sensors", "far mast"})
        {
            all.emplace(name, opened.Get(name).side);
        }

        return all;
    };

    // The building, and those that go to Team 1 with it.
    const std::pair<const char*, std::vector<const char*>> changes[] = {
        {"station", {"station"}}, {"plant", {"plant"}}, {"guns", {"guns", "gun one", "gun two"}}};

    for (const auto& [name, changed] : changes)
    {
        const std::map<std::string, int32_t> before = sides();
        std::map<std::string, int32_t> after = before;
        std::ranges::for_each(changed, [&after](const char* one) { after[one] = MCMapSide::Team1; });
        const std::unique_ptr<EditorAction> action = giveSide(map, opened.Get(name), MCMapSide::Team1);
        REQUIRE(action != nullptr);
        CHECK(sides() == after);
        CHECK(giveSide(map, opened.Get(name), MCMapSide::Team1) == nullptr);
        CHECK(action->undo());
        CHECK(sides() == before);
        CHECK(action->redo());
        CHECK(sides() == after);
        CHECK(action->undo());
    }
}

/// <summary>A turret linked to a power plant keeps its control and its side; each link is undone and unlinked by itself.</summary>
TEST_CASE("Editor tools: a turret has a control and a power station")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-plant", MCEditorPlay::With(Workshop, R"("control": {)",
                                                       R"MAP("plant": { "type": "Main Power (Off)", "at": [200, 150] },
    "control": {)MAP"));
    EditorMap& map = opened.Map();
    const EditorObject& plant = opened.Get("plant");
    const EditorObject& gun = opened.Get("gun");
    const EditorObject& control = opened.Get("control");
    const int32_t side = gun.side;
    CHECK(!map.isPlantInUse(plant));
    LinkTool link(opened.Document, true);
    link.begin(map);

    for (const EditorObject* object : {&plant, &gun})
    {
        const POINT at = ViewOf(map, *object);
        CHECK(link.canApply(map, at.x, at.y, 0));
        CHECK(link.apply(map, at.x, at.y, 0));
    }

    const std::unique_ptr<EditorAction> linking(link.end());
    REQUIRE(linking != nullptr);
    const auto has = [&](const EditorObject& one)
    { return map.controlLinkFor(one) != nullptr && map.controlLinkFor(one)->isLinked(gun); };
    CHECK(has(plant));
    CHECK(has(control));
    CHECK(map.isPlantInUse(plant));
    CHECK_EQ(gun.side, side);
    CHECK(linking->undo());
    CHECK(!has(plant));
    CHECK(has(control));
    CHECK(linking->redo());
    CHECK(has(plant));
    CHECK_EQ(gun.side, side);

    // A click takes one of the two links, the next the other; one undo has both again.
    LinkTool unlink(opened.Document, false);
    unlink.begin(map);
    const POINT at = ViewOf(map, gun);
    CHECK(unlink.canApply(map, at.x, at.y, 0));
    CHECK(unlink.apply(map, at.x, at.y, 0));
    CHECK(has(plant) != has(control));
    const POINT away = ViewOf(map, 100, 100);
    CHECK(!unlink.canApply(map, away.x, away.y, 0));
    CHECK(unlink.canApply(map, at.x, at.y, 0));
    CHECK(unlink.apply(map, at.x, at.y, 0));
    CHECK(!has(plant));
    CHECK(!has(control));
    CHECK(!unlink.canApply(map, at.x, at.y, 0));
    const std::unique_ptr<EditorAction> unlinking(unlink.end());
    REQUIRE(unlinking != nullptr);
    CHECK(unlinking->undo());
    CHECK(has(plant));
    CHECK(has(control));
}

/// <summary>
/// A turret control given to a power station and then to another is the second's alone, though its own set of turrets comes
/// before theirs; undone and done again too.
/// </summary>
TEST_CASE("Editor tools: a turret control given to another power station leaves the first")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::string text =
        MCEditorPlay::With(Workshop, R"("control": {)", R"("main": { "type": "Main Power", "at": [200, 150] },
    "spare": { "type": "Main Power", "at": [240, 150] },
    "control": {)");
    OpenedMap opened("tools-power", text);
    EditorMap& map = opened.Map();
    const EditorObject& control = opened.Get("control");
    REQUIRE(map.controlLinkFor(control) != nullptr);
    const auto isLinked = [&](std::string_view station)
    {
        const ControlLink* const links = map.controlLinkFor(opened.Get(station));
        return links != nullptr && links->isLinked(control);
    };

    std::vector<std::unique_ptr<EditorAction>> actions;

    for (const std::string_view station : {"main", "spare"})
    {
        LinkTool link(opened.Document, true);
        link.begin(map);

        for (const EditorObject* object : {&std::as_const(opened.Get(station)), &control})
        {
            const POINT at = ViewOf(map, *object);
            CHECK(link.apply(map, at.x, at.y, 0));
        }

        actions.emplace_back(link.end());
        REQUIRE(actions.back() != nullptr);
        CHECK(isLinked(station));
    }

    CHECK(!isLinked("main"));
    CHECK(actions.back()->undo());
    CHECK(isLinked("main"));
    CHECK(!isLinked("spare"));
    CHECK(actions.back()->redo());
    CHECK(!isLinked("main"));
    CHECK(isLinked("spare"));
    CHECK(map.controlLinkFor(control)->isLinked(opened.Get("gun")));
}

/// <summary>
/// A turret taken first is linked to the control clicked next, and leaves every power station that fed it for the one
/// clicked, though a finished map can have it in two; a click on the control it has already is no step. The line from it
/// starts there after a zoom too.
/// </summary>
TEST_CASE("Editor tools: a turret taken first goes to one control and one power station")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::string text =
        MCEditorPlay::With(Workshop, R"("control": {)", R"("main": { "type": "Main Power", "at": [200, 150] },
    "spare": { "type": "Main Power", "at": [240, 150] },
    "third": { "type": "Main Power", "at": [280, 150] },
    "control": {)");
    OpenedMap opened("tools-turret-first", text);
    EditorMap& map = opened.Map();
    const EditorObject& gun = opened.Get("gun");
    // As a finished map can have it, which the Link tool doesn't make.
    const std::array<std::string_view, 2> Stations = {"main", "spare"};

    for (const std::string_view station : Stations)
    {
        auto* const links = new ControlLink(opened.Get(station));
        links->addLinked(gun);
        REQUIRE(map.addControlLink(links));
    }

    const auto linkGunTo = [&](std::string_view control)
    {
        LinkTool link(opened.Document, true);
        link.begin(map);
        link.take(map, gun, false);
        const POINT at = ViewOf(map, opened.Get(control));
        CHECK(link.canApply(map, at.x, at.y, 0));
        CHECK(link.apply(map, at.x, at.y, 0));
        return std::unique_ptr<EditorAction>(link.end());
    };

    const auto has = [&](std::string_view control)
    {
        const ControlLink* const links = map.controlLinkFor(opened.Get(control));
        return links != nullptr && links->isLinked(gun);
    };

    CHECK(linkGunTo("control") == nullptr);
    const std::unique_ptr<EditorAction> linking = linkGunTo("third");
    REQUIRE(linking != nullptr);
    CHECK(has("third"));
    CHECK(has("control"));
    CHECK(!has("main"));
    CHECK(!has("spare"));
    CHECK(linking->undo());
    CHECK(!has("third"));
    CHECK(has("main"));
    CHECK(has("spare"));

    LinkTool link(opened.Document, true);
    link.take(map, gun, false);
    REQUIRE_EQ(map.marks.size(), size_t{1});
    const POINT start = {map.marks.front().x, map.marks.front().y};
    const std::pair<int32_t, int32_t> before = {tileWorldWidth, tileWorldHeight};
    tileWorldWidth /= 2;
    tileWorldHeight /= 2;
    link.track(map, 0, 0, 0);
    std::tie(tileWorldWidth, tileWorldHeight) = before;
    REQUIRE_EQ(map.marks.size(), size_t{1});
    CHECK(map.marks.front().x != start.x);
}

/// <summary>
/// The pointer moves a little on a building while the button is held: that is one click (EB-214). A control structure is
/// taken and not let go again, and a turret loses one of its two links. A control structure clicked is no step to undo.
/// </summary>
TEST_CASE("Editor tools: a click that moves on a building links and unlinks once")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::string text =
        MCEditorPlay::With(Workshop, R"("control": {)", R"("main": { "type": "Main Power", "at": [200, 150] },
    "control": {)");
    OpenedMap opened("tools-one-click", text);
    EditorMap& map = opened.Map();
    const EditorObject& gun = opened.Get("gun");
    const auto clickMoving = [&map](LinkTool& tool, const EditorObject& structure)
    {
        const POINT at = ViewOf(map, structure);

        for (const int32_t moved : {0, 1, 2})
        {
            CHECK(tool.canApply(map, at.x + moved, at.y, 0));
            CHECK(tool.apply(map, at.x + moved, at.y, 0));
        }
    };

    LinkTool link(opened.Document, true);
    link.begin(map);
    clickMoving(link, opened.Get("control"));
    CHECK(link.end() == nullptr);
    CHECK_EQ(map.marks.size(), size_t{1});
    link.begin(map);
    clickMoving(link, opened.Get("control"));
    CHECK(link.end() == nullptr);
    CHECK(map.marks.empty());

    link.begin(map);
    clickMoving(link, opened.Get("main"));
    clickMoving(link, gun);
    const std::unique_ptr<EditorAction> linking(link.end());
    REQUIRE(linking != nullptr);
    const auto has = [&](std::string_view control)
    {
        const ControlLink* const links = map.controlLinkFor(opened.Get(control));
        return links != nullptr && links->isLinked(gun);
    };

    CHECK(has("main"));
    CHECK(has("control"));

    LinkTool unlink(opened.Document, false);
    unlink.begin(map);
    clickMoving(unlink, gun);
    const std::unique_ptr<EditorAction> unlinking(unlink.end());
    REQUIRE(unlinking != nullptr);
    CHECK(has("main") != has("control"));
}

/// <summary>
/// Repair with an intact building among those selected: Undo and Redo leave that one as it is (EB-215).
/// </summary>
TEST_CASE("Editor tools: Repair done again leaves an intact building as it is")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-repair", Workshop);
    EditorMap& map = opened.Map();
    EditorObject& intact = opened.Get("gun");
    EditorObject& broken = opened.Get("other gun");
    const uint32_t whole = intact.id;
    broken.setDestroyed(true);
    const uint32_t wreck = broken.id;
    REQUIRE(wreck != whole);
    // An area's flag on the wreck's own cell keeps its look too.
    map.addAreaFlag(broken.cellCol, broken.cellRow);
    const EditorObject* const flag = map.areaFlagAt(broken.cellCol, broken.cellRow);
    REQUIRE(flag != nullptr);
    const uint32_t flagLook = flag->id;
    intact.selected = true;
    broken.selected = true;

    DamageTool repair(false);
    repair.begin(map);
    CHECK(repair.applyToSelection(map, 0));
    const std::unique_ptr<EditorAction> action(repair.end());
    REQUIRE(action != nullptr);
    CHECK_EQ(broken.id, whole);
    CHECK(action->undo());
    CHECK_EQ(broken.id, wreck);
    CHECK_EQ(intact.id, whole);
    CHECK_EQ(flag->id, flagLook);
    CHECK(action->redo());
    CHECK_EQ(broken.id, whole);
    CHECK_EQ(intact.id, whole);
    CHECK_EQ(flag->id, flagLook);
}

/// <summary>
/// Rotate with a drop zone among what's selected, which can't turn: the zones keep their order (EB-216), that of their
/// teams' units.
/// </summary>
TEST_CASE("Editor tools: a turn leaves the drop zones in their order")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-turn-zones", MCEditorPlay::With(Workshop, R"("drop zones": [[60, 60]])",
                                                            R"MAP("drop zones": [[60, 60], [70, 60]])MAP"));
    EditorMap& map = opened.Map();
    REQUIRE_EQ(map.dropZones.size(), size_t{2});
    const std::list<EditorObject*> zones = map.dropZones;
    EditorObject& unit = opened.Get("prey");
    const uint32_t before = unit.id;
    unit.selected = true;
    map.dropZones.front()->selected = true;

    RotateTool rotate(RaiseStep);
    rotate.begin(map);
    CHECK(rotate.applyToSelection(map, 0));
    const std::unique_ptr<EditorAction> action(rotate.end());
    REQUIRE(action != nullptr);
    CHECK(opened.Get("prey").id != before);
    CHECK(map.dropZones == zones);
    CHECK(action->undo());
    CHECK_EQ(opened.Get("prey").id, before);
    CHECK(map.dropZones == zones);
}

/// <summary>
/// An undo between the two clicks can put another building in the place of the one taken, one of its kind too: that one
/// isn't linked, and the next click is a first one again.
/// </summary>
TEST_CASE("Editor tools: a building taken to link, gone before the next click, isn't linked")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::string text = MCEditorPlay::With(
        Workshop, R"("control": {)", R"("sensors": { "type": "Sensor Control", "at": [200, 150], "side": "allied" },
    "missiles": { "type": "Missile Turret", "at": [200, 170], "side": "allied" },
    "control": {)");
    OpenedMap opened("tools-taken-gone", text);
    EditorMap& map = opened.Map();
    const EditorObject& control = opened.Get("control");
    const EditorObject* there = &opened.Get("other gun");

    for (const std::string_view name : {"sensors", "missiles"})
    {
        LinkTool link(opened.Document, true);
        link.begin(map);
        link.take(map, *there, false);

        std::unique_ptr<EditorObject> another(opened.Get(name).clone());
        another->cellCol = there->cellCol;
        another->cellRow = there->cellRow;
        REQUIRE(another->side != control.side);
        const int32_t side = another->side;
        REQUIRE(map.removeObject(*there, false));
        there = another.get();
        REQUIRE(map.addObject(another.release()));

        const POINT at = ViewOf(map, control);
        CHECK(link.apply(map, at.x, at.y, 0));
        const std::unique_ptr<EditorAction> action(link.end());
        CHECK_EQ(there->side, side);
        REQUIRE(map.controlLinkFor(control) != nullptr);
        CHECK(!map.controlLinkFor(control)->isLinked(*there));
        // A laser turret for the missile turret to come after: what was linked is of the same kind then.
        std::unique_ptr<EditorObject> laser(opened.Get("gun").clone());
        laser->cellCol = there->cellCol;
        laser->cellRow = there->cellRow;
        REQUIRE(map.removeObject(*there, false));
        there = laser.get();
        REQUIRE(map.addObject(laser.release()));
    }
}

/// <summary>
/// What a new side of a unit's takes with it: each objective about it, not the first alone, and the orders of the units that
/// aim at it. They are found without a change to the map, and go together.
/// </summary>
TEST_CASE("Editor tools: a unit's side goes with every objective and order about it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    std::string text = MCEditorPlay::With(Workshop, R"("prey": {)",
                                          R"("hunter": { "type": "Bulldog", "at": [200, 100], "side": "allied",
      "orders": { "do": "destroy unit", "target": "prey" } },
    "watcher": { "type": "Bulldog", "at": [180, 100], "side": "allied", "orders": { "do": "none" } },
    "prey": {)");
    text = MCEditorPlay::With(text, R"("primary": false })", R"("primary": false },
    { "do": "guard units", "targets": ["watcher"], "primary": false },
    { "do": "capture units", "targets": ["prey"], "primary": false })");
    OpenedMap opened("tools-side", text);
    EditorMap& map = opened.Map();
    const auto orders = [&opened](std::string_view unit)
    { return static_cast<const MoverObject&>(opened.Get(unit)).brain->type; };

    const std::vector<std::string> before = opened.Contents();
    const LostReferences lost = map.referencesTo(opened.Get("prey"));
    CHECK((lost.objectives ==
           std::vector<Objective*>{*std::next(map.objectives.begin()), *std::prev(map.objectives.end())}));
    CHECK((lost.units == std::vector<MoverObject*>{static_cast<MoverObject*>(&opened.Get("hunter"))}));
    CheckSame("line", before, opened.Contents());
    CHECK_EQ(orders("hunter"), int32_t{BRAIN_KILL});

    TakenReferences taken;
    taken.take(map, lost);
    CHECK_EQ(map.objectives.size(), size_t{2});
    CHECK_EQ(orders("hunter"), int32_t{BRAIN_ATTACK});
    CHECK_EQ(orders("watcher"), int32_t{BRAIN_NULL});
    const LostReferences none = map.referencesTo(opened.Get("prey"));
    CHECK(none.objectives.empty());
    CHECK(none.units.empty());

    taken.putBack(map);
    CheckSame("put back: line", before, opened.Contents());
    CHECK_EQ(orders("hunter"), int32_t{BRAIN_KILL});
    CHECK_EQ(MCEditorTestGame::Said(), "");
}

/// <summary>
/// A lake pasted level with the ground beside a wall and a bridge: its shore takes the wall off, as the water tool does,
/// and leaves the bridge, which crosses water.
/// </summary>
TEST_CASE("Editor tools: a pasted lake's shore takes a wall off, but no bridge")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr POINT Lake = {20, 20};
    constexpr POINT There = {50, 60};
    OpenedMap opened("tools-lake", Workshop);
    EditorMap& map = opened.Map();
    WaterTool water;
    water.begin(map);
    const POINT pressed = ViewOfTile(map, Lake);
    CHECK(water.apply(map, pressed.x, pressed.y, 0));
    const std::unique_ptr<EditorAction> flooded(water.end());
    const auto wet = std::ranges::find_if(map.tiles, [](const EditorTile& tile)
                                          { return std::ranges::count(tile.textures, uint8_t{TEXTURE_WATER}) == 4; });
    REQUIRE(wet != map.tiles.end());
    EditorTile& wall = *map.getTile(There.x - 1, There.y);
    EditorTile& bridge = *map.getTile(There.x + 1, There.y);
    REQUIRE_EQ(static_cast<int32_t>(wet->elevations[0]), static_cast<int32_t>(wall.elevations[0]));
    Lay(wall, OVERLAY_HEAVY_WALL);
    Lay(bridge, OVERLAY_BRIDGE);
    wet->selected = true;
    PasteTool paste(map, std::make_shared<ObjectCopy>(map, std::vector<EditorObject*>{}), "Paste", true);
    paste.begin(map);
    const POINT at = ViewOfTile(map, There);
    CHECK(paste.canApply(map, at.x, at.y, 0));
    CHECK(paste.apply(map, at.x, at.y, 0));
    const std::unique_ptr<EditorAction> action(paste.end());
    REQUIRE(action != nullptr);
    CHECK_EQ(MCEditorTestGame::Said(), "");
    CHECK(wall.hasTexture(TEXTURE_WATER));
    CHECK(wall.overlay == nullptr);
    CHECK(bridge.hasTexture(TEXTURE_WATER));
    CHECK(bridge.overlay != nullptr);
    CHECK(action->undo());
    CHECK(wall.overlay != nullptr);
}

/// <summary>
/// A unit copied on a dirt road: in Cermak's terrain the same road is a crack in the ground, where a click puts no unit, so
/// a paste doesn't either, with the ground or without.
/// </summary>
TEST_CASE("Editor tools: a unit on a dirt road isn't pasted into a crack of the other terrain")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr POINT There = {50, 60};

    for (const int32_t road : {int32_t{OVERLAY_DIRT_ROAD}, int32_t{OVERLAY_PAVED_ROAD}})
    {
        std::shared_ptr<const ObjectCopy> copy;
        const auto fits = [&copy, There](EditorMap& map, bool withGround)
        {
            PasteTool paste(map, copy, "Paste", withGround);
            paste.begin(map);
            const POINT at = ViewOfTile(map, There);
            const bool canApply = paste.canApply(map, at.x, at.y, 0);
            CHECK(paste.end() == nullptr);
            return canApply;
        };

        {
            OpenedMap opened("tools-road", Workshop);
            EditorObject& unit = opened.Get("prey");
            const POINT tile = TileOf(unit);
            Lay(*opened.Map().getTile(tile.x, tile.y), road);
            opened.Map().getTile(tile.x, tile.y)->selected = true;
            copy = std::make_shared<ObjectCopy>(opened.Map(), std::vector<EditorObject*>{&unit});
            CHECK(fits(opened.Map(), true));
            CHECK(fits(opened.Map(), false));
        }

        OpenedMap opened("tools-crack", Workshop, /*isCermak=*/true);
        CHECK(objectLibrary->gTiles);
        CHECK_EQ(fits(opened.Map(), true), road == OVERLAY_PAVED_ROAD);
        CHECK_EQ(fits(opened.Map(), false), road == OVERLAY_PAVED_ROAD);
    }

    static_cast<void>(MCEditorTestGame::Said());
}

/// <summary>
/// Where a dirt road ends at a paved one, which the list of tiles has no kinds for: a paste without its ground puts it down
/// on ground of the same slope, which is the one it has a look for.
/// </summary>
TEST_CASE("Editor tools: a road's end is pasted without its ground, on the same slope alone")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t DirtMeetsPaved = 3572;
    constexpr POINT From = {20, 20};
    constexpr POINT There = {50, 60};
    OpenedMap opened("tools-road-end", Workshop);
    EditorMap& map = opened.Map();
    constexpr std::array<int32_t, 4> NoKinds = {OVERLAY_NONE, OVERLAY_NONE, OVERLAY_NONE, OVERLAY_NONE};
    EditorTile& from = *map.getTile(From.x, From.y);
    EditorTile& there = *map.getTile(There.x, There.y);
    REQUIRE(from.overlay == nullptr);
    REQUIRE(there.overlay == nullptr);
    from.overlay = new MapOverlay(NoKinds.data(), DirtMeetsPaved, false);
    from.selected = true;
    const auto copy = std::make_shared<ObjectCopy>(map, std::vector<EditorObject*>{});
    const POINT at = ViewOfTile(map, There);
    const auto fits = [&]
    {
        PasteTool tried(map, copy, "Paste", false);
        tried.begin(map);
        const bool canApply = tried.canApply(map, at.x, at.y, 0);
        CHECK(tried.end() == nullptr);
        return canApply;
    };

    // Not up a slope, nor over water.
    there.elevations[1]++;
    CHECK(!fits());
    there.elevations[1]--;
    const uint8_t ground = std::exchange(there.textures[0], uint8_t{TEXTURE_WATER});
    CHECK(!fits());
    there.textures[0] = ground;
    static_cast<void>(MCEditorTestGame::Said());

    PasteTool paste(map, copy, "Paste", false);
    paste.begin(map);
    CHECK(paste.canApply(map, at.x, at.y, 0));
    CHECK(paste.apply(map, at.x, at.y, 0));
    const std::unique_ptr<EditorAction> action(paste.end());
    REQUIRE(action != nullptr);
    REQUIRE(there.overlay != nullptr);
    CHECK_EQ(there.overlay->tileId, DirtMeetsPaved);
    CHECK(action->undo());
    CHECK(there.overlay == nullptr);
    CHECK_EQ(MCEditorTestGame::Said(), "");
}

/// <summary>A pick on the map gives back what was selected before it (DreditorView).</summary>
TEST_CASE("Editor tools: what is selected on a map is selected again as it was")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenedMap opened("tools-selection", Workshop);
    EditorMap& map = opened.Map();
    REQUIRE(map.objects.size() > 1);
    REQUIRE(!map.dropZones.empty());
    REQUIRE(!map.movers.empty());
    const POINT tile = TileOf(opened.Get("prey"));
    map.selectTiles({tile});
    map.objects.front()->selected = true;
    map.dropZones.front()->selected = true;
    map.movers.front()->selected = true;
    const MapSelection before = map.selection();
    CHECK_EQ(before.objects.size(), 3U);
    CHECK_EQ(before.tiles.size(), 1U);
    CHECK_EQ(before.vertices.size(), 4U);

    map.deselectAll();
    CHECK(map.selection().objects.empty());
    CHECK(map.selection().tiles.empty());
    // Another selected meanwhile isn't after.
    map.objects.back()->selected = true;
    map.select(before);
    CHECK(map.objects.front()->selected);
    CHECK(map.dropZones.front()->selected);
    CHECK(map.movers.front()->selected);
    CHECK(!map.objects.back()->selected);
    CHECK(map.getTile(tile.x, tile.y)->selected);
    CHECK(map.tilesSelected);
    CHECK_EQ(map.selectedVertices.size(), 4U);

    map.deselectAll();
    map.select(map.selection());
    CHECK(!map.tilesSelected);
}

/// <summary>Bare ground copied around a unit doesn't matter to a paste without the ground: it may be off the map.</summary>
TEST_CASE("Editor tools: a paste without its ground fits where only bare ground would be off the map")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t Around = 6;
    constexpr POINT There = {4, 60};
    OpenedMap opened("tools-edge", Workshop);
    EditorMap& map = opened.Map();
    EditorObject& unit = opened.Get("prey");
    const POINT middle = TileOf(unit);

    for (int32_t row = middle.y - Around; row <= middle.y + Around; row++)
    {
        for (int32_t col = middle.x - Around; col <= middle.x + Around; col++)
        {
            map.getTile(col, row)->selected = true;
        }
    }

    const auto copy = std::make_shared<ObjectCopy>(map, std::vector<EditorObject*>{&unit});
    const std::vector<std::string> ground = GroundOf(map);
    const POINT at = ViewOfTile(map, There);
    PasteTool whole(map, copy, "Paste", true);
    whole.begin(map);
    CHECK(!whole.canApply(map, at.x, at.y, 0));
    CHECK(whole.end() == nullptr);
    CHECK(!MCEditorTestGame::Said().empty());

    PasteTool bare(map, copy, "Paste", false);
    bare.begin(map);
    REQUIRE(bare.canApply(map, at.x, at.y, 0));
    CHECK(bare.apply(map, at.x, at.y, 0));
    const std::unique_ptr<EditorAction> action(bare.end());
    REQUIRE(action != nullptr);
    CHECK_EQ(map.movers.size(), size_t{2});
    CheckSame("tile", ground, GroundOf(map));
    CHECK(action->undo());
    CHECK_EQ(map.movers.size(), size_t{1});
    CHECK_EQ(MCEditorTestGame::Said(), "");
}

/// <summary>
/// A mission without its text, read from the editor's database: an Elemental is there, and a unit of a type the editor
/// doesn't have is left out without its orders going to the unit beside it.
/// </summary>
TEST_CASE("Editor core: a unit the database names wrongly leaves the others as they are")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    // The enemy's rows are read after the allies', and the cell of one that isn't there is looked for one further on too.
    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "solo",
  "title": "Units",
  "drop zones": [[60, 60]],
  "units": {
    "friend": { "type": "Bulldog", "at": [101, 101], "side": "allied", "orders": { "do": "none" } },
    "jumper": { "type": "Elemental", "at": [150, 101], "side": "allied", "orders": { "do": "none" } },
    "stranger": { "type": "Bulldog", "at": [100, 100], "side": "enemy", "orders": { "do": "go to", "path": [[120, 120]] } }
  },
  "objectives": [{ "do": "destroy all enemies" }]
}
)";
    // The second is the Sedan's number but for the digit that is a 'Mech's variant.
    constexpr double NoSuchVehicles[] = {999, 31590};
    const MCEditorTestGame game("wrong-unit");
    {
        const MCMissionReading reading = MCReadMission(Text);
        REQUIRE_EQ(MCEditorPlay::LinesOf(reading.Mistakes), "");
        MapDocument document;
        MCEditorPlay::MakeMap(document, reading.Mission);
        REQUIRE_EQ(MCEditorPlay::LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);
        REQUIRE(document.saveAll(game.MapPath(CopyName), true));
        CHECK_EQ(MCEditorTestGame::Said(), "");
    }

    // From its rows: with neither its text nor the files the game plays.
    std::filesystem::remove(game.TextPath(CopyName));
    REQUIRE(std::filesystem::remove(game.DataFolder() / "Missions" / std::format("{}.fit", CopyName)));
    const auto opened = [&game](MapDocument& document)
    {
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(CString(std::string(CopyName).c_str()), true));
        static_cast<void>(MCEditorTestGame::Said());
        return document.map;
    };

    for (const double vehicle : NoSuchVehicles)
    {
        MapDocument document;
        CHECK_EQ(opened(document)->movers.size(), vehicle == NoSuchVehicles[0] ? size_t{3} : size_t{2});
        CHECK(std::ranges::any_of(document.map->movers, [](const EditorObject* unit)
                                  { return std::string_view(objectTypeName(unit->id)) == "Elemental"; }));

        // The mission saved last has the highest number; the database has the game's own too.
        long mission = 0;
        MissionRecordSet missions(&document.database);
        missions.Open(dbOpenDynaset, "SELECT * FROM [NewMissions]", 0);

        for (; !missions.IsEOF(); missions.MoveNext())
        {
            mission = (std::max)(mission, missions.m_MissionID);
        }

        CString stranger;
        stranger.Format("SELECT * FROM [MissionAssignments] WHERE [MissionID] = %ld AND [Alignment] = 'Clan'", mission);
        UnitRecord rows(&document.database);
        rows.Open(dbOpenDynaset, stranger, 0);
        REQUIRE(!rows.IsEOF());
        rows.Edit();
        rows.m_VehicleID = vehicle;
        rows.Update();
        rows.Close();

        MapDocument again;
        const EditorMap& map = *opened(again);
        CHECK_EQ(map.movers.size(), size_t{2});
        CHECK_EQ(map.unlistedUnits, 1);

        for (const EditorObject* unit : map.movers)
        {
            CHECK_EQ(static_cast<const MoverObject*>(unit)->brain->type, int32_t{BRAIN_NULL});
        }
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
        "The last save of this map stopped before its end, so achilles.obj is not complete. The map is open, but some "
        "of its objects are missing.\n";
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
    MCEditorTestFiles::WriteBytes(script, MCEditorTestFiles::UnitScript());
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
    CHECK(found.starts_with("In the event \"Reinforce\", the path of a "));
    CHECK(found.ends_with(" has a point at [0, 0], where units can't go.\n"));
    CHECK_EQ(std::ranges::count(found, '\n'), 1);

    // An event's orders do nothing to a unit that runs its own script: they are another's, or nobody's.
    unit.script = "lookout";
    CHECK_EQ(ProblemsOf(document, MCMapProblemKind::BlockedPoint), "");
    AddMech(*document.map, 120, 120, MCMapSide::Team2).name = "second";
    document.map->events.front().Do.front().Units.push_back("second");
    CHECK_EQ(std::ranges::count(ProblemsOf(document, MCMapProblemKind::BlockedPoint), '\n'), 1);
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

/// <summary>
/// The units' orders that no brain of 1998's can do go in a script a save writes, by a name a script of the map maker's
/// own can have too: the save stops before it writes a file.
/// </summary>
TEST_CASE("Editor core: a save doesn't write the units' orders over a script somebody wrote")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "solo",
  "title": "Units",
  "drop zones": [[60, 60]],
  "units": {
    "scripted": { "type": "Bulldog", "at": [100, 100], "side": "enemy", "script": "CopiedOrders" },
    "mended": { "type": "Bulldog", "at": [120, 120], "side": "enemy", "orders": { "do": "guard" }, "repairs at": 40 }
  },
  "objectives": [{ "do": "destroy all enemies" }]
}
)";
    const std::string own = MCEditorTestFiles::UnitScript();
    const MCEditorTestGame game("taken-orders");
    // Named in letters of its own, which are one file's name to the game.
    const std::filesystem::path script = game.DataFolder() / "Missions" / "Warriors" / "copiedOrders.abl";
    MCEditorTestFiles::WriteBytes(script, own);
    const MCMissionReading reading = MCReadMission(Text);
    REQUIRE_EQ(MCEditorPlay::LinesOf(reading.Mistakes), "");
    MapDocument document;
    MCEditorPlay::MakeMap(document, reading.Mission);
    putMission(*document.map, reading.Mission);

    CHECK(!document.saveAll(game.MapPath(CopyName), true));
    CHECK_EQ(MCEditorTestGame::Said(),
             "The orders of this mission need the name CopiedOrders.abl, but a different script "
             "has it. Give that script a different name.\n");
    CHECK_EQ(MCEditorTestFiles::Bytes(script), own);
    CHECK(!std::filesystem::exists(std::filesystem::path(game.MapPath(CopyName).GetString())));

    // With no orders that need it, it stays as it is.
    for (EditorObject* const unit : document.map->movers)
    {
        static_cast<MoverObject*>(unit)->repairsAt = 0;
    }

    CHECK(document.saveAll(game.MapPath(CopyName), true));
    CHECK_EQ(MCEditorTestGame::Said(), "");
    CHECK_EQ(MCEditorTestFiles::Bytes(script), own);

    // One that a save wrote is written again.
    std::filesystem::remove(script);

    for (EditorObject* const unit : document.map->movers)
    {
        static_cast<MoverObject*>(unit)->script.clear();
        static_cast<MoverObject*>(unit)->repairsAt = 40;
    }

    CHECK(document.saveAll(game.MapPath(CopyName), true));
    CHECK(document.saveAll(game.MapPath(CopyName), true));
    CHECK_EQ(MCEditorTestGame::Said(), "");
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
    WriteLoosePalette(game, PaletteColorBytes);
    MapDocument document;
    CHECK_EQ(ThrownBy([&document] { MakeEmptyMap(document, false); }), CFileException::none);
    REQUIRE(editorPalette->bitmapInfo != nullptr);
    const RGBQUAD& color = editorPalette->bitmapInfo->bmiColors[100];
    CHECK_EQ(color.rgbRed, color.rgbGreen);
    CHECK_EQ(color.rgbRed, color.rgbBlue);
    CHECK(color.rgbRed != 0);
    CHECK_EQ(MCEditorTestGame::Said(), std::string());
}

/// <summary>
/// The fade table is in the archive whether the palette is loose or not, and what is read with it once a run of the editor,
/// the 'Mechs' tonnages, gives a new one its pilot.
/// </summary>
TEST_CASE("Editor core: a new 'Mech's pilot is the same with a loose palette as without")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("loose-palette-pilots");
    const auto pilotsOf = []
    {
        MechTonnages.clear();
        MapDocument document;
        MakeEmptyMap(document, false);
        std::string pilots;

        for (const ObjectGroup& group : objectLibrary->moverGroups)
        {
            for (const ObjectType& type : group.types)
            {
                const uint32_t id = type.frames.front().slots[0].id;

                if (objectIdClass(id) == OBJECT_CLASS_MECH)
                {
                    pilots += std::format("{}", static_cast<int32_t>(MechObject(id, 0, 0, MCMapSide::Team2, 0).rank));
                }
            }
        }

        return pilots;
    };

    const std::string archived = pilotsOf();
    // Green, and up by their weight.
    REQUIRE(archived.contains('1') && archived.contains('4'));
    WriteLoosePalette(game, PaletteColorBytes);
    CHECK_EQ(pilotsOf(), archived);
    CHECK_EQ(MCEditorTestGame::Said(), std::string());
}

TEST_CASE("Editor core: of a loose palette cut short, the archive's is the one used")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("cut-palette");
    const auto colorsOf = []
    {
        MapDocument document;
        MakeEmptyMap(document, false);
        REQUIRE(editorPalette->bitmapInfo != nullptr);
        const auto* const colors = reinterpret_cast<const char*>(editorPalette->bitmapInfo->bmiColors);
        return std::string(colors, PaletteColors * sizeof(RGBQUAD));
    };

    const std::string archived = colorsOf();

    // Its header alone, and all but its last byte.
    for (const size_t left : {size_t{0}, PaletteColorBytes - 1})
    {
        WriteLoosePalette(game, left);
        CHECK(colorsOf() == archived);
    }

    CHECK_EQ(MCEditorTestGame::Said(), std::string());
}

/// <summary>An archive cut short, or whose directory can't be, gives the files it does have. (The original took it at its word.)</summary>
TEST_CASE("Editor core: a damaged archive gives only the files it has")
{
    constexpr std::string_view Text = "whole";
    constexpr const char* Whole = "data\\whole.txt";
    constexpr const char* Cut = "data\\cut.txt";
    constexpr const char* Wrong = "data\\wrong.txt";
    constexpr int32_t Files = 3;
    constexpr auto At = static_cast<int32_t>(sizeof(int32_t) + Files * sizeof(FILEENTRY));
    constexpr auto Size = static_cast<int32_t>(Text.size());
    const MCScratchFolder folder("mc_editor", "damaged-archive");
    const std::filesystem::path path = folder.Path() / "damaged.fst";
    const auto write = [&](int32_t count)
    {
        std::string bytes(reinterpret_cast<const char*>(&count), sizeof(count));

        for (FILEENTRY entry : {FILEENTRY{.offset = At, .size = Size, .realSize = Size},
                                FILEENTRY{.offset = At, .size = Size + 1, .realSize = Size + 1},
                                FILEENTRY{.offset = At, .size = Size, .realSize = -1}})
        {
            const char* const name = entry.realSize < 0 ? Wrong : entry.size == Size ? Whole : Cut;
            std::ranges::copy(std::string_view(name), entry.name);
            bytes.append(reinterpret_cast<const char*>(&entry), sizeof(entry));
        }

        MCEditorTestFiles::WriteBytes(path, bytes.append(Text));
    };

    write(Files);
    CHECK(archivedFile(path, "DATA\\Whole.txt") == std::vector<uint8_t>(Text.begin(), Text.end()));
    CHECK(!archivedFile(path, Cut).has_value());
    CHECK(!archivedFile(path, Wrong).has_value());
    FastFile archive;
    REQUIRE_EQ(archive.open(path.c_str()), NO_ERR);
    CHECK(archive.openFast(Whole) != -1);
    CHECK_EQ(archive.openFast(Cut), -1);
    CHECK_EQ(archive.openFast(Wrong), -1);
    archive.close();

    // More files than it has room for, and fewer than none.
    for (const int32_t count : {std::numeric_limits<int32_t>::max(), -1})
    {
        write(count);
        CHECK(!archivedFile(path, Whole).has_value());
        REQUIRE_EQ(archive.open(path.c_str()), NO_ERR);
        CHECK_EQ(archive.openFast(Whole), -1);
        archive.close();
    }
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

void WriteEditorGlobalMap(std::string_view map, const std::filesystem::path& path)
{
    REQUIRE(MCEditorTestGame::HasEditor());
    const MCEditorTestGame game("global-map");
    // Out of the archive, with the map's own movement map.
    game.TakeMapArchive();
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(EditorDataPath() + std::format("\\Data\\Terrain\\{}.fit", map).c_str(), true));
    REQUIRE(document.saveAll(game.MapPath(CopyName), false));
    std::filesystem::copy_file(game.TerrainFolder() / std::format("{}.gmm", CopyName), path);
}
#endif
