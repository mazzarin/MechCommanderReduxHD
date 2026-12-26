// Port-only (Redux HD): the map editor's document without its windows (MapDocument, in src/mac/CMakeLists.txt's
// mc_editor): the game's own maps and a new one, saved and opened again; and what its tools change on a map, and an undo
// takes back. Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"
#include "EditorTestFiles.h"
#include "EditorTestGame.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorTile.h"
#include "../../MCEditor/EditorUtil.h"
#include "../../MCEditor/EditorWindow.h"
#include "../../MCEditor/GroundTools.h"
#include "../../MCEditor/GroupAction.h"
#include "../../MCEditor/LinkTool.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MapOverlay.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/ObjectCopy.h"
#include "../../MCEditor/ObjectLibrary.h"
#include "../../MCEditor/Objective.h"
#include "../../MCEditor/PasteTool.h"
#include "../../MCEditor/RotateTool.h"
#include "../../MCEditor/StaticObject.h"
#include "../../MCEditor/TileLibrary.h"
#include "../../MCEditor/UnitBrain.h"
#include "../../MCEditor/UnitRecord.h"
#include "../../MCEditor/VertexTool.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <list>
#include <memory>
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
        OpenedMap(std::string_view name, std::string_view text) : _Game(name)
        {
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

    for (int32_t row = 0; row <= map.maxCol; row++)
    {
        for (int32_t col = 0; col <= map.maxRow; col++)
        {
            map.setVertexSelected(col, row, true);
        }
    }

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
/// A unit turned twice in one stroke turns back at once, and keeps what its settings box changed since, which is no step of
/// its own.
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

        useTileSet(true);
        OpenedMap opened("tools-crack", Workshop);
        CHECK(objectLibrary->gTiles);
        CHECK_EQ(fits(opened.Map(), true), road == OVERLAY_PAVED_ROAD);
        CHECK_EQ(fits(opened.Map(), false), road == OVERLAY_PAVED_ROAD);
        useTileSet(false);
    }

    static_cast<void>(MCEditorTestGame::Said());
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
    constexpr double NoSuchVehicle = 999;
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

    std::filesystem::remove(game.TextPath(CopyName));
    const auto opened = [&game](MapDocument& document)
    {
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(CString(std::string(CopyName).c_str()), true));
        static_cast<void>(MCEditorTestGame::Said());
        return document.map;
    };

    {
        MapDocument document;
        CHECK_EQ(opened(document)->movers.size(), size_t{3});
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
        rows.m_VehicleID = NoSuchVehicle;
        rows.Update();
    }

    MapDocument document;
    const EditorMap& map = *opened(document);
    CHECK_EQ(map.movers.size(), size_t{2});
    CHECK_EQ(map.unlistedUnits, 1);

    for (const EditorObject* unit : map.movers)
    {
        CHECK_EQ(static_cast<const MoverObject*>(unit)->brain->type, int32_t{BRAIN_NULL});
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
