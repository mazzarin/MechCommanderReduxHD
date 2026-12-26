// Port-only (Redux HD): the map editor's window of the systems without MFC (src/apps/MCEditor/window), run unseen by a
// script: its panes' places, Set Height, and the tactical map in Redux HD's look. Built as EditorWindowTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"

#include "../../MCEditor/EditorHdPictures.h"
#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorPath.h"
#include "../../MCEditor/HdTacticalMap.h"
#include "../../MCEditor/HeightEdit.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MapFeaturesModel.h"
#include "../../MCEditor/MapView.h"
#include "../../MCEditor/TacticalMapShape.h"
#include "../../MCEditor/TypedNumber.h"
#include "../../MCEditor/window/EditorSettings.h"
#include "../../MCEditor/window/MainWindow.h"
#include "terrain/MCMapPictureParts.h"

#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <format>
#include <iterator>
#include <ranges>
#include <thread>
#include <vector>

namespace
{
    using namespace MCEditorWindowRun;

    const std::string Tactical(PaneLayout::TACTICAL);
    const std::string Features(PaneLayout::FEATURES);
    const std::string Problems(PaneLayout::PROBLEMS);

    /// <summary>The window's middle with the panes of a first start, and with Problems too.</summary>
    const PaneLayout::Room FirstRoom{.width = 1200.0f, .height = 800.0f, .shown = {Tactical, Features}};
    const PaneLayout::Room FullRoom{.width = 1200.0f, .height = 800.0f, .shown = {Tactical, Features, Problems}};

    /// <summary>The panes of a side, from the top or the left, in a word each.</summary>
    std::string PanesAt(const PaneLayout& layout, PaneSide side)
    {
        std::string text;

        for (const PaneLayout::Pane& pane : layout.sides()[static_cast<size_t>(side)].panes)
        {
            text += (text.empty() ? "" : " ") + pane.id;
        }

        return text;
    }

    PaneRect Rect(int32_t left, int32_t top, int32_t width, int32_t height)
    {
        return {static_cast<float>(left), static_cast<float>(top), static_cast<float>(width),
                static_cast<float>(height)};
    }

    PaneLayout::Spot At(PaneSide side, size_t index)
    {
        return {.side = side, .index = index};
    }

    PaneRect RectOf(const PaneLayout& layout, const PaneLayout::Room& room, const std::string& pane)
    {
        const std::optional<PaneRect> rect = layout.placed(room).rectOf(pane);
        REQUIRE(rect.has_value());
        return *rect;
    }

    /// <summary>Whether the map and the panes shown fill <paramref name="room"/>, none over another.</summary>
    bool FillsRoom(const PaneLayout& layout, const PaneLayout::Room& room)
    {
        const PaneLayout::Placed placed = layout.placed(room);
        std::vector<PaneRect> rects = {placed.map};
        std::ranges::copy(placed.panes | std::views::transform(&PaneLayout::PlacedPane::rect),
                          std::back_inserter(rects));
        float area = 0.0f;

        for (const PaneRect& a : rects)
        {
            area += a.width * a.height;

            for (const PaneRect& b : rects)
            {
                if (&a != &b && a.left < b.left + b.width && b.left < a.left + a.width && a.top < b.top + b.height &&
                    b.top < a.top + a.height)
                {
                    return false;
                }
            }
        }

        return placed.panes.size() == room.shown.size() && area == room.width * room.height;
    }
}

/// <summary>
/// A first start has Windows' places. A pane closed leaves its room to the others there, the last of a side to the map,
/// and has its size again when it's opened. An edge dragged leaves every pane and the map their least, also in a window
/// too small for the sizes kept.
/// </summary>
TEST_CASE("Editor window: the panes have their places round the map, and their edges move them")
{
    const PaneLayout first;
    CHECK(FillsRoom(first, FirstRoom));
    CHECK(FillsRoom(first, FullRoom));
    CHECK(first.placed(FirstRoom).map == Rect(0, 0, 880, 800));
    CHECK(RectOf(first, FirstRoom, Tactical) == Rect(880, 0, 320, 250));
    CHECK(RectOf(first, FirstRoom, Features) == Rect(880, 250, 320, 550));
    CHECK(RectOf(first, FullRoom, Problems) == Rect(0, 633, 880, 167));

    PaneLayout::Room room = FirstRoom;
    room.shown = {Tactical};
    CHECK(RectOf(first, room, Tactical) == Rect(880, 0, 320, 800));
    room.shown = {};
    CHECK(first.placed(room).map == Rect(0, 0, 1200, 800));
    CHECK(first.placed(room).dividers.empty());

    const PaneLayout::Divider column{.side = PaneSide::Right, .before = {}};
    const PaneLayout::Divider between{.side = PaneSide::Right, .before = Tactical};
    const PaneLayout::Divider row{.side = PaneSide::Bottom, .before = {}};
    CHECK(column.isMovedAcross());
    CHECK(!between.isMovedAcross());
    CHECK(!row.isMovedAcross());
    const PaneLayout wider =
        first.resized(FullRoom, column, -100.0f).resized(FullRoom, between, 150.0f).resized(FullRoom, row, -33.0f);
    CHECK(RectOf(wider, FullRoom, Tactical) == Rect(780, 0, 420, 400));
    CHECK(RectOf(wider, FullRoom, Features) == Rect(780, 400, 420, 400));
    CHECK(RectOf(wider, FullRoom, Problems) == Rect(0, 600, 780, 200));

    constexpr float Far = 5000.0f;

    for (const PaneLayout::Divider& divider : {column, between, row})
    {
        for (const float by : {-Far, Far})
        {
            const PaneLayout moved = first.resized(FullRoom, divider, by);
            CHECK(FillsRoom(moved, FullRoom));

            for (const PaneLayout::PlacedPane& pane : moved.placed(FullRoom).panes)
            {
                CHECK(pane.rect.width >= 260.0f);
                CHECK(pane.rect.height >= 90.0f);
            }

            CHECK(moved.placed(FullRoom).map.width >= 260.0f);
            CHECK(moved.placed(FullRoom).map.height >= 160.0f);
        }
    }

    const PaneLayout::Room small{.width = 320.0f, .height = 200.0f, .shown = FullRoom.shown};
    CHECK(FillsRoom(wider, small));
    CHECK(wider.placed(small).map.width >= 260.0f);
    CHECK(wider.placed(small).map.height >= 160.0f);
}

/// <summary>
/// A pane dropped on another goes before or after it, and near a side of the map to that side; over itself and in the
/// map's middle it stays. The first of a side has its own size, and another half of the larger one beside it at most.
/// </summary>
TEST_CASE("Editor window: a pane dragged by its caption goes where it's dropped")
{
    const PaneLayout first;
    CHECK(first.spotAt(FullRoom, Tactical, 1000.0f, 100.0f) == std::nullopt);
    CHECK(first.spotAt(FullRoom, Tactical, 440.0f, 300.0f) == std::nullopt);
    CHECK(first.spotAt(FullRoom, Tactical, -5.0f, 300.0f) == std::nullopt);
    CHECK(first.spotAt(FullRoom, Tactical, 1000.0f, 700.0f) == At(PaneSide::Right, 1));
    CHECK(first.spotAt(FullRoom, Tactical, 1000.0f, 300.0f) == At(PaneSide::Right, 0));
    CHECK(first.spotAt(FullRoom, Tactical, 20.0f, 300.0f) == At(PaneSide::Left, 0));
    CHECK(first.spotAt(FullRoom, Tactical, 440.0f, 10.0f) == At(PaneSide::Top, 0));
    CHECK(first.spotAt(FullRoom, Tactical, 800.0f, 700.0f) == At(PaneSide::Bottom, 1));
    CHECK(first.spotAt(FullRoom, Problems, 870.0f, 300.0f) == At(PaneSide::Right, 1));

    const PaneLayout under = first.moved(FirstRoom, Tactical, {PaneSide::Right, 1});
    CHECK_EQ(PanesAt(under, PaneSide::Right), "features tactical");
    CHECK(RectOf(under, FirstRoom, Features) == Rect(880, 0, 320, 550));
    CHECK(RectOf(under, FirstRoom, Tactical) == Rect(880, 550, 320, 250));

    const PaneLayout left = first.moved(FirstRoom, Tactical, {PaneSide::Left, 0});
    CHECK(RectOf(left, FirstRoom, Tactical) == Rect(0, 0, 320, 800));
    CHECK(left.placed(FirstRoom).map == Rect(320, 0, 560, 800));

    const PaneLayout top = first.moved(FirstRoom, Tactical, {PaneSide::Top, 0});
    CHECK(RectOf(top, FirstRoom, Tactical) == Rect(0, 0, 880, 250));

    const PaneLayout beside = first.moved(FullRoom, Tactical, {PaneSide::Bottom, 1});
    CHECK_EQ(PanesAt(beside, PaneSide::Bottom), "problems tactical");
    CHECK(RectOf(beside, FullRoom, Problems) == Rect(0, 633, 560, 167));
    CHECK(RectOf(beside, FullRoom, Tactical) == Rect(560, 633, 320, 167));

    for (const PaneLayout& layout : {under, left, top, beside})
    {
        CHECK(FillsRoom(layout, FullRoom));
        CHECK(PaneLayout::of(layout.sides()) == layout);
    }

    // One closed keeps its place among the others for the next time it's opened.
    PaneLayout::Room closed = FirstRoom;
    closed.shown = {Features};
    CHECK(first.moved(closed, Tactical, {PaneSide::Left, 0}) == first);
    CHECK_EQ(PanesAt(first.moved(closed, Features, {PaneSide::Left, 0}), PaneSide::Right), "tactical");
}

/// <summary>
/// The panes' edges and captions by the pointer, Escape in the middle of a drag, and the button in a pane's corner: the
/// next start has them as they were left. Places kept that can't be are a first start's.
/// </summary>
TEST_CASE_ISOLATED("Editor window: the panes dragged larger, moved and closed are so the next time")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-panes");
    const WindowOptions options{.settings = game.DataFolder().parent_path() / EditorSettings::FILE_NAME};
    const auto keptBy = [&](const std::string& script)
    {
        CHECK_EQ(SaidBy(game, script, options), "");
        return EditorSettings::read(options.settings);
    };

    const auto sideOf = [](const EditorSettings& kept, PaneSide side)
    { return kept.layout.sides()[static_cast<size_t>(side)]; };

    // Taken back in the middle, and dropped where it was.
    CHECK(keptBy("press #divider-1\n"
                 "move 600,400\n"
                 "key Esc\n"
                 "release 600,400\n"
                 "press #tactical-caption\n"
                 "move 20,400\n"
                 "key Esc\n"
                 "release 20,400\n"
                 "drag #tactical-caption to #tactical-view\n")
              .layout == PaneLayout());

    const EditorSettings wider = keptBy("drag #divider-1 to 780,400\n"
                                        "drag #divider-tactical to 900,440\n");
    const PaneLayout::Side right = sideOf(wider, PaneSide::Right);
    CHECK_EQ(PanesAt(wider.layout, PaneSide::Right), "tactical features");
    // From the edge's middle to the point, to the pixel.
    CHECK(std::abs(right.breadth - 420) <= 1);
    CHECK(right.panes.front().length > 350);

    const EditorSettings moved = keptBy("drag #tactical-caption to 20,400\n"
                                        "click #features-close\n"
                                        "expect class #features hidden\n"
                                        "expect menu on View > Map Features Palette\n"
                                        "menu View > Problems\n"
                                        "expect menu checked View > Problems\n");
    CHECK_EQ(PanesAt(moved.layout, PaneSide::Left), "tactical");
    CHECK_EQ(PanesAt(moved.layout, PaneSide::Right), "features");
    CHECK_EQ(sideOf(moved, PaneSide::Right).breadth, right.breadth);
    CHECK(!moved.panes.at(Features));
    CHECK(moved.panes.at(Problems));

    const EditorSettings last = keptBy("expect class #features hidden\n"
                                       "expect menu checked View > Tactical Map\n"
                                       "menu View > Map Features Palette\n"
                                       "drag #problems-caption to #tactical-caption\n");
    CHECK_EQ(PanesAt(last.layout, PaneSide::Left), "problems tactical");
    CHECK_EQ(PanesAt(last.layout, PaneSide::Bottom), "");
    CHECK(last.panes.at(Features));

    for (const std::string_view damaged :
         {R"({"panePlaces": 7})", R"({"panePlaces": {"left": [], "right": {"size": 300, "panes": 5}}})",
          // A pane twice, one unknown, one missing, and sizes that can't be.
          R"({"panePlaces": {"left": {"size": 320, "panes": [{"pane": "tactical", "size": 250}]},
              "right": {"size": 320, "panes": [{"pane": "tactical", "size": 250}, {"pane": "features", "size": 560}]},
              "top": {"size": 167, "panes": []}, "bottom": {"size": 167, "panes": []}}})",
          R"({"panePlaces": {"left": {"size": 320, "panes": [{"pane": "tacticl", "size": 250}]},
              "right": {"size": 320, "panes": [{"pane": "problems", "size": 250}, {"pane": "features", "size": 560}]},
              "top": {"size": 167, "panes": []}, "bottom": {"size": 167, "panes": []}}})",
          R"({"panePlaces": {"left": {"size": 320, "panes": [{"pane": "tactical", "size": -3}]},
              "right": {"size": 99999999999, "panes": [{"pane": "problems", "size": 250}, {"pane": "features", "size": "5"}]},
              "top": {"size": 167, "panes": []}, "bottom": {"size": 167, "panes": []}}})"})
    {
        MCTest::Scope named(damaged);
        MCEditorTestFiles::WriteBytes(options.settings, damaged);
        CHECK(EditorSettings::read(options.settings) == EditorSettings());
    }
}

/// <summary>A number typed in a box, and what MFC says of one that can't be.</summary>
TEST_CASE("Editor window: a number typed is taken from its range alone")
{
    constexpr int32_t Most = 128;
    CHECK(checkedNumber(" 12 ") == 12);
    CHECK(checkedNumber("-3") == -3);

    for (const char* typed : {"", "x", "1.5", "7 8", "99999999999"})
    {
        MCTest::Scope named(typed);
        CHECK(!checkedNumber(typed).has_value());
        CHECK_EQ(std::string(checkedNumber(typed, 0, Most).error().GetString()), "Enter an integer.");
    }

    CHECK(checkedNumber("0", 0, Most) == 0);
    CHECK(checkedNumber("128", 0, Most) == Most);

    for (const char* typed : {"-1", "129"})
    {
        CHECK_EQ(std::string(checkedNumber(typed, 0, Most).error().GetString()), "Enter an integer between 0 and 128.");
    }
}

namespace
{
    /// <summary>How many of the map's vertices are <paramref name="height"/> high.</summary>
    int32_t VerticesAt(EditorMap& map, int32_t height)
    {
        int32_t count = 0;

        for (int32_t row = 0; row <= map.maxRow; row++)
        {
            for (int32_t col = 0; col <= map.maxCol; col++)
            {
                count += map.vertexElevation(col, row) == height ? 1 : 0;
            }
        }

        return count;
    }

    /// <summary>Selects a tile's four corners, away from the map's buildings.</summary>
    constexpr std::string_view SelectTile = "expect class #tool-1303 off\n"
                                            "click #tool-1200\n"
                                            "click cell 180,180\n"
                                            "click #tool-1303\n";
}

/// <summary>
/// Set Height: Apply shows a height and the box stays, Cancel takes all of it back, and OK keeps it as one change. A height
/// that can't be is refused.
/// </summary>
TEST_CASE_ISOLATED("Editor window: Set Height tries a height, keeps it as one change or takes it back")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t Height = 12;
    const MCEditorTestGame game("window-height");
    MakeOwnMap(game);
    const std::string open = std::format("menu File > Open...\ntype {}\nkey Enter\n", OwnMap) + std::string(SelectTile);
    RunWindow(game,
              open + "type 20\n"
                     "click #apply\n"
                     "click #height\n"
                     "key Cmd+A\n"
                     "type 30\n"
                     "click #apply\n"
                     "expect value #height 30\n"
                     "key Esc\n"
                     "expect menu off Edit > Undo\n"
                     "click #tool-1303\n"
                     "type 129\n"
                     "answer ok\n"
                     "key Enter\n"
                     "expect message between 0 and 128\n"
                     "answer ok\n"
                     "click #apply\n"
                     "expect message between 0 and 128\n"
                     "type 12\n"
                     "click #apply\n"
                     "click #ok\n"
                     "expect menu on Edit > Undo\n"
                     "menu Edit > Undo\n"
                     "expect menu off Edit > Undo\n"
                     "menu Edit > Redo\n"
                     "key Cmd+S\n",
              "message: Enter an integer between 0 and 128.\n"
              "message: Enter an integer between 0 and 128.\n");

    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(game.MapPath(OwnMap), true));
    CHECK_EQ(VerticesAt(*document.map, Height), 4);
    CHECK_EQ(VerticesAt(*document.map, 20) + VerticesAt(*document.map, 30), 0);

    // The box says the average of what's selected. One that can't be changes nothing, a slope neither.
    document.map->selectedVertices.clear();

    for (int32_t row = 0; row <= document.map->maxRow; row++)
    {
        for (int32_t col = 0; col <= document.map->maxCol; col++)
        {
            if (document.map->vertexElevation(col, row) == Height)
            {
                document.map->selectedVertices.push_back({col, row});
            }
        }
    }

    HeightEdit edit(*document.map);
    CHECK_EQ(edit.height(), Height);
    CHECK_EQ(edit.apply("14").value_or(false), true);
    CHECK_EQ(VerticesAt(*document.map, 14), 4);
    edit.takeBack();
    CHECK_EQ(VerticesAt(*document.map, Height), 4);

    const POINT corner = document.map->selectedVertices.front();
    document.map->selectedVertices.push_back({corner.x - 1, corner.y - 1});
    HeightEdit slope(*document.map);
    CHECK(slope.height() < Height);

    for (const char* typed : {"129", "200", "-1", "", "high"})
    {
        CHECK(!slope.apply(typed).has_value());
        CHECK_EQ(VerticesAt(*document.map, Height), 4);
    }

    slope.takeBack();
}

/// <summary>
/// The tactical map is Redux HD's a moment after a map opens and after each change. One being drawn of a map that goes
/// never shows, and a map that can't be drawn has none.
/// </summary>
TEST_CASE_ISOLATED("Editor window: the tactical map is drawn as Redux HD shows it, and again after a change")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-tactical");
    MakeOwnMap(game);
    RunWindow(game, std::format("menu File > Open...\ntype {}\nkey Enter\nwait tactical\n", OwnMap) +
                        std::string(SelectTile) +
                        "type 40\n"
                        "key Enter\n"
                        "wait tactical\n"
                        "menu View > Tactical Map\n"
                        "menu View > Tactical Map\n"
                        "wait tactical\n");

    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(game.MapPath(OwnMap), true));
    const SIZE size = tacticalMapSize(*document.map);
    std::atomic<int32_t> done = 0;
    HdTacticalMap map;
    CHECK(map.isStale());
    const auto draw = [&]
    {
        const int32_t before = done;
        REQUIRE(map.start(document, size, [&done] { ++done; }));
        CHECK(map.isBusy());
        CHECK(!map.isStale());

        while (done == before)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        CHECK(map.isDone());
    };

    draw();
    CHECK(map.take());
    CHECK(!map.isBusy());
    CHECK(!map.isDone());
    REQUIRE(map.isDrawn());
    CHECK_EQ(map.picture().size.cx * size.cy, map.picture().size.cy * size.cx);
    CHECK(map.picture().size.cx >= size.cx * 2);
    CHECK_EQ(map.picture().pixels.size(),
             static_cast<size_t>(map.picture().size.cx) * static_cast<size_t>(map.picture().size.cy));

    map.mapChanged();
    CHECK(map.isDrawn());
    CHECK(map.isStale());
    draw();
    map.drop();
    CHECK(!map.take());
    CHECK(!map.isDrawn());
    CHECK(map.isStale());
}

namespace
{
    /// <summary>What the tactical map shows of a kind of ground: its mean colour, over the middles of its tiles.</summary>
    struct GroundColour
    {
        double red = 0.0;
        double green = 0.0;
        double blue = 0.0;
        /// <summary>How many tiles it's of.</summary>
        int32_t tiles = 0;

        void add(uint32_t pixel)
        {
            constexpr uint32_t Channel = 0xff;
            red += pixel >> 16 & Channel;
            green += pixel >> 8 & Channel;
            blue += pixel & Channel;
            ++tiles;
        }

        GroundColour mean() const { return {red / tiles, green / tiles, blue / tiles, tiles}; }
        double brightness() const { return red + green + blue; }
    };

    /// <summary>The colours of a map's plain ground, water, woods and roads.</summary>
    struct GroundColours
    {
        GroundColour plain;
        GroundColour water;
        GroundColour woods;
        GroundColour roads;
    };

    /// <summary>The colours <paramref name="picture"/> has where <paramref name="map"/> has each kind of ground.</summary>
    GroundColours ColoursIn(const HdMap& picture, const MCMapPictures::MCMapData& map)
    {
        using Ground = MCMapPictures::MCTileTable::MCGround;
        using Overlay = MCMapPictures::MCTileTable::MCOverlay;
        // Read here by the file's own name, whatever the editor makes of it.
        const std::string csv = MCEditorTestFiles::Bytes(MCFileSystem::GameRoot() / "teditor" / "Tiles.csv");
        const MCMapPictures::MCTileTable table = MCMapPictures::MCTileTable::Read(csv);
        REQUIRE(!table.Empty());
        const MCMapPictureParts::MCFrame frame = MCMapPictureParts::Framed(
            map, {picture.size.cx / MCMapPictures::Scale, picture.size.cy / MCMapPictures::Scale});
        GroundColours colours;

        for (int32_t tile = 0; tile < map.Tiles * map.Tiles; tile++)
        {
            const auto at = static_cast<size_t>(tile);
            const auto corners = table.Texture(map.Textures[at]).Corners;
            const auto sides = table.Overlay(map.Overlays[at]).Sides;
            const MCMapPictureParts::MCPoint point =
                frame.OutputPoint(tile % map.Tiles + 0.5, static_cast<double>(tile / map.Tiles) + 0.5);
            const auto x = static_cast<int32_t>(point.X);
            const auto y = static_cast<int32_t>(point.Y);

            if (x < 0 || y < 0 || x >= picture.size.cx || y >= picture.size.cy)
            {
                continue;
            }

            const auto isAll = [](const auto& among, auto kind)
            { return std::ranges::all_of(among, [kind](auto one) { return one == kind; }); };
            const auto isRoad = [&sides](size_t side)
            { return sides[side] == Overlay::PavedRoad && sides[side + 2] == Overlay::PavedRoad; };
            const uint32_t pixel =
                picture.pixels[static_cast<size_t>(y) * static_cast<size_t>(picture.size.cx) + static_cast<size_t>(x)];

            if (isAll(sides, Overlay::Forest))
            {
                colours.woods.add(pixel);
            }
            else if (isRoad(0) || isRoad(1))
            {
                colours.roads.add(pixel);
            }
            else if (isAll(sides, Overlay::None) && isAll(corners, Ground::Water))
            {
                colours.water.add(pixel);
            }
            else if (isAll(sides, Overlay::None) && isAll(corners, Ground::Other))
            {
                colours.plain.add(pixel);
            }
        }

        return {colours.plain.mean(), colours.water.mean(), colours.woods.mean(), colours.roads.mean()};
    }
}

/// <summary>
/// The tactical map of a map with a lake, woods and roads shows them. Without the table that says which tiles they are, or
/// with an empty one, there's no HD map, rather than one of plain grass.
/// </summary>
TEST_CASE_ISOLATED("Editor window: the tactical map shows the map's water, woods and roads")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Name = "bakwoods";
    constexpr int32_t LeastTiles = 20;
    constexpr double DarkerThanGrass = 0.8;
    const MCEditorTestGame game("window-tactical-ground");
    game.TakeStockMap(Name);
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(game.MapPath(Name), true));
    const SIZE size = tacticalMapSize(*document.map);
    HdTacticalMap map;
    REQUIRE(map.start(document, size, [] {}));
    REQUIRE(map.take());
    REQUIRE(map.isDrawn());
    const auto data = document.mapNow();
    REQUIRE(data.has_value());
    const GroundColours colours = ColoursIn(map.picture(), *data);

    for (const GroundColour& colour : {colours.plain, colours.water, colours.woods, colours.roads})
    {
        CHECK(colour.tiles >= LeastTiles);
    }

    // Grass is green, a lake is blue, woods are darker than grass, and a road is nearly grey.
    CHECK(colours.plain.blue < colours.plain.red);
    CHECK(colours.water.blue > colours.water.green);
    CHECK(colours.water.blue > colours.water.red);
    CHECK(colours.woods.brightness() < colours.plain.brightness() * DarkerThanGrass);
    CHECK(colours.roads.green - colours.roads.blue < (colours.plain.green - colours.plain.blue) / 2.0);

    const CString table = document.tileTablePath();
    CHECK(readTileTable(table).has_value());
    const std::filesystem::path file = filePath(table);
    REQUIRE(std::filesystem::is_regular_file(file));

    for (const char* wrong : {"can't be read", "lists no tiles"})
    {
        MCTest::Scope named(wrong);

        // Missing first, then empty.
        if (std::filesystem::exists(file))
        {
            std::filesystem::remove(file);
        }
        else
        {
            MCEditorTestFiles::WriteBytes(file, "");
        }

        const auto read = readTileTable(table);
        REQUIRE(!read.has_value());
        CHECK_EQ(read.error(), std::format("{} {}", table.GetString(), wrong));
        // The drawing's thread reads it: what was drawn before goes as that one is taken.
        map.mapChanged();
        REQUIRE(map.start(document, size, [] {}));
        CHECK(!map.isStale());
        CHECK(map.take());
        CHECK(!map.isDrawn());
    }
}

namespace
{
    /// <summary>Counts what Map Features asks of the view: a walk over what is selected, each.</summary>
    class CountedTaker final : public PieceTaker
    {
    public:
        void takePiece(UINT command) override { _picked = command; }
        void takeBuilding(int32_t, int32_t) override {}
        void takeUnit(int32_t, int32_t) override {}

        CommandState stateOfPiece(UINT command) override
        {
            Asked++;
            return {.isChecked = command == _picked};
        }

        size_t Asked = 0;

    private:
        UINT _picked = 0;
    };
}

/// <summary>A pick asks of the page's pieces once, and what shows the matches after it asks of those that show alone.</summary>
TEST_CASE("Editor window: a pick in Map Features asks of each piece once")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("features-asked");
    game.TakeStockMap("Achilles");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(game.MapPath("Achilles"), true));
    CountedTaker taker;
    MapFeaturesModel model(taker);
    model.start(true);
    const auto isFirst = [](size_t match) { return match == 0; };

    const uint64_t before = model.version();
    taker.Asked = 0;
    model.pick(1);
    CHECK_EQ(taker.Asked, model.tiles().size());
    CHECK(model.tiles()[1].isPicked);
    // The picture's frame moves with it.
    CHECK(model.version() != before);

    taker.Asked = 0;
    model.updateFound(isFirst);
    CHECK_EQ(taker.Asked, size_t{0});
    model.search("concrete");
    REQUIRE(model.found().size() > 1);
    taker.Asked = 0;
    model.updateFound(isFirst);
    CHECK_EQ(taker.Asked, size_t{1});
    taker.Asked = 0;
    model.update(isFirst);
    CHECK_EQ(taker.Asked, model.tiles().size() + 1);
}

namespace
{
    /// <summary>An element that counts how often its window is laid out.</summary>
    class LaidOut final : public Rml::Element
    {
    public:
        static constexpr char Tag[] = "laid-out";
        static inline int32_t Times = 0;

        explicit LaidOut(const Rml::String& tag) : Rml::Element(tag) {}

    protected:
        void OnLayout() override { Times++; }
    };
}

/// <summary>
/// With a map open and nothing happening the window's text and boxes stay as they are: nothing sets a place or size again
/// that has the whole window laid out for it.
/// </summary>
TEST_CASE_ISOLATED("Editor window: nothing is laid out again while nothing happens")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr int32_t Rounds = 100;
    const MCEditorTestGame game("window-idle");
    MakeOwnMap(game);
    std::string script = std::format("menu File > Open...\ntype {0}\nkey Enter\nexpect title {0}\n", OwnMap);

    for (int32_t i = 0; i < Rounds; i++)
    {
        script += "hold none\n";
    }

    // The library asks for it until it ends, after the window.
    static Rml::ElementInstancerGeneric<LaidOut> instancer;
    RunWindow(game, script, {},
              [](MainWindow& window)
              {
                  Rml::Factory::RegisterElementInstancer(LaidOut::Tag, &instancer);
                  Rml::ElementDocument* document = window.find("status-text")->GetOwnerDocument();
                  document->AppendChild(document->CreateElement(LaidOut::Tag));
              });
    CHECK(LaidOut::Times > 0);
    // Opening the map does it some times, and what comes in its own time, as the problems found.
    CHECK(LaidOut::Times < Rounds);
}
#endif
