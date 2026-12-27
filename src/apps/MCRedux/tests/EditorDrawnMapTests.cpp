// Port-only (Redux HD): the map's picture in the map editor's view (src/apps/MCEditor/MapView.h): kept while nothing it
// shows changes, drawn again as soon as something does, and always what the map's own functions draw. Built as
// EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorTestGame.h"

#include "../../MCEditor/ControlLink.h"
#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorPalette.h"
#include "../../MCEditor/EditorWindow.h"
#include "../../MCEditor/FindModel.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MapView.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/Objective.h"
#include "../../MCEditor/Parameter.h"
#include "../../MCEditor/StaticObject.h"
#include "../../MCEditor/UndoList.h"
#include "../../MCEditor/resource.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace
{
    constexpr size_t Colors = 256;
    /// <summary>What the view clears its bitmap to.</summary>
    constexpr uint8_t Background = 0x10;

    /// <summary>A view of a map without a window, whose pointer the test moves.</summary>
    class ViewWithoutWindow final
        : public MapView
        , private EditorWindowHost
    {
    public:
        explicit ViewWithoutWindow(MapDocument& document) : _Document(document)
        {
            Resize(FirstWidth, FirstHeight);
            setEditorWindowHost(static_cast<EditorWindowHost&>(*this));
            _Find.open(*this, document);
            cursorInView = true;
            scrollToMiddle();
        }

        ~ViewWithoutWindow() override
        {
            setEditorWindowHost(std::nullopt);
            putAwayTool();
        }

        void Resize(int32_t width, int32_t height)
        {
            bitsWidth = width;
            bitsHeight = height;
        }

        void Move(const POINT& cursor)
        {
            _Cursor = cursor;
            moveTo(cursor, 0);
        }

        void Press(const POINT& cursor)
        {
            _Cursor = cursor;
            press(cursor, 0);
        }

        /// <summary>The bitmap as the view draws it into one with something else in it.</summary>
        std::vector<uint8_t> Drawn()
        {
            std::vector<uint8_t> pixels(static_cast<size_t>(bitsWidth) * bitsHeight, Other);
            bits = pixels.data();
            HDC__ canvas(bits, bitsWidth, bitsHeight, {editorPalette->bitmapInfo->bmiColors, Colors});
            drawMap(&canvas);
            bits = nullptr;
            return pixels;
        }

        /// <summary>The same drawn whole by the map's own functions, as the original does for every movement.</summary>
        std::vector<uint8_t> DrawnWhole()
        {
            std::vector<uint8_t> pixels(static_cast<size_t>(bitsWidth) * bitsHeight, Background);
            HDC__ canvas(pixels.data(), bitsWidth, bitsHeight, {editorPalette->bitmapInfo->bmiColors, Colors});
            const bool links = toolCommand == ID_TOOLS_LINK_BUILDINGS || toolCommand == ID_TOOLS_UNLINK_BUILDINGS;
            const int32_t zoom = zoomLevel();
            map()->drawTerrain(origin, pixels.data(), bitsWidth, bitsHeight, gridlines, zoom);
            map()->drawMarks(origin, &canvas, bitsWidth, bitsHeight, zoom, links);
            _Find.drawMarks(origin, &canvas, {bitsWidth, bitsHeight}, zoom);

            if (gridlines)
            {
                map()->drawFootprints(origin, &canvas, bitsWidth, bitsHeight, showCells, zoom);
            }

            bits = pixels.data();
            drawToolCursor();
            bits = nullptr;
            return pixels;
        }

        EditorMap& Map() const { return *map(); }
        const POINT& Origin() const { return origin; }
        /// <summary>A point of the window over the middle of <paramref name="object"/>'s cell.</summary>
        POINT PointOf(const EditorObject& object) const
        {
            const RECT box = map()->objectBox(object, zoomLevel(), 0);
            return {(box.left + box.right) / 2 - origin.x, (box.top + box.bottom) / 2 - origin.y};
        }

        POINT scrollPosition() override { return _Scroll.position; }

        using MapView::command;
        using MapView::stateOf;
        bool toolsPaused() const override { return IsPaused; }
        void endDrag() override { MapView::endDrag(); }

        static constexpr int32_t FirstWidth = 640;
        static constexpr int32_t FirstHeight = 400;
        /// <summary>How many times the map's picture was drawn.</summary>
        int32_t Pictures = 0;
        /// <summary>Whether a box about a unit is open, which holds the tools off.</summary>
        bool IsPaused = false;
        /// <summary>How many times a command was refused with a sound.</summary>
        int32_t Refusals = 0;
        FindModel _Find;

    protected:
        MapDocument& mapDocument() const override { return _Document; }
        CSize mapArea() const override { return {bitsWidth, bitsHeight}; }
        bool cursorOnMap(POINT& cursor) const override
        {
            cursor = _Cursor;
            return true;
        }

        void centreCursor() override {}
        void redraw() override {}
        void redrawNow() override {}
        void holdMouse(bool) override {}
        void showScroll(const ViewScroll& scroll) override { _Scroll = scroll; }
        void showOnTactical(const RECT&) override {}
        void mapChanged() override {}
        void playClickSound() override {}
        void playWrongSound() override { Refusals++; }
        void tell(const CString&) override {}
        void drawMoreMarks(const POINT& viewOrigin, HDC dc, const SIZE& size, int32_t zoom) override
        {
            Pictures++;
            _Find.drawMarks(viewOrigin, dc, size, zoom);
        }

        void addMoreMarks(DrawnState& state) override
        {
            _Find.update();
            _Find.addMarks(state);
        }

        int32_t pickedLook() const override { return -1; }
        int32_t overlayOf(UINT) const override { return -1; }

    private:
        static constexpr uint8_t Other = 0xee;

        CPoint pointer() const override { return _Cursor; }
        int32_t pixelScale() const override { return 1; }
        void scroll(const POINT& delta) override { scrollBy(delta); }
        void zoom(bool zoomIn, const POINT& centre) override
        {
            zoomed(zoomIn);
            centreOn(centre);
        }

        MapDocument& _Document;
        ViewScroll _Scroll;
        POINT _Cursor = {200, 200};
    };

    /// <summary>The map's vertex nearest a view position as the original looks for it: each projected again.</summary>
    POINT NearestVertex(EditorMap& map, const POINT& at)
    {
        POINT nearest = {-1, -1};
        auto best = static_cast<float>((std::numeric_limits<int32_t>::max)());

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
                const int32_t distance = (viewY - at.y) * (viewY - at.y) + (viewX - at.x) * (viewX - at.x);

                if (static_cast<double>(distance) < best)
                {
                    best = static_cast<float>(distance);
                    nearest = {col, row};
                }
            }
        }

        return nearest;
    }
}

/// <summary>
/// A movement of the pointer that changes nothing on the map draws only its tool's cursor, over the picture kept. Whatever
/// the map shows has it drawn again as it changes, once, and it's always the same as one drawn whole.
/// </summary>
TEST_CASE("Map editor: the map is drawn again as what it shows changes, and not as the pointer moves")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("drawn-map");
    game.TakeStockMap("Achilles");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(game.MapPath("Achilles"), true));
    ViewWithoutWindow view(document);
    EditorMap& map = view.Map();
    REQUIRE(map.objects.size() > 1);
    // The view is over a building that a tool can be used on.
    EditorObject& building = *map.objects.front();
    view.scrollBy({view.PointOf(building).x - ViewWithoutWindow::FirstWidth / 2,
                   view.PointOf(building).y - ViewWithoutWindow::FirstHeight / 2});
    const POINT onBuilding = view.PointOf(building);
    const POINT beside = {onBuilding.x + 1, onBuilding.y + 1};
    constexpr POINT Away = {90, 310};
    EditorObject& other = **std::next(map.objects.begin());
    Objective& objective = *map.objectives.front();
    auto* path = new PathParameter();
    path->points.emplace_back(PARAMETER_LOCATION);
    auto* target = new TargetParameter(PARAMETER_STRUCTURE, true);
    objective.setParameter(PARAMETER_SLOTS - 1, path);
    objective.setParameter(PARAMETER_SLOTS - 2, target);
    auto* mech = new MechObject(makeObjectId(0, 0, 0, OBJECT_CLASS_MECH), building.cellCol + 9, building.cellRow,
                                MCMapSide::Team1, 0);
    auto* zone = new StaticObject(OBJECT_CLASS_DROPZONE << 1, building.cellCol, building.cellRow + 9, MCMapSide::Team1);
    const COLORREF markColor = vertexMarkColor;
    const COLORREF lineColor = linkLineColor;

    struct Step
    {
        const char* Name;
        std::function<void()> Do;
        /// <summary>How many times the map is drawn for it.</summary>
        int32_t Pictures = 1;
    };

    const std::vector<Step> steps = {
        {"first", [] {}},
        {"again", [] {}, 0},
        {"pointer", [&] { view.Move(Away); }, 0},
        {"pointer on a building", [&] { view.Move(onBuilding); }, 0},
        {"scroll", [&] { view.scrollBy({30, 0}); }},
        {"scroll back", [&] { view.scrollBy({-30, 0}); }},
        {"no grid", [&] { view.command(ID_VIEW_GRIDLINES); }},
        {"grid", [&] { view.command(ID_VIEW_GRIDLINES); }},
        {"cells", [&] { view.command(ID_TOGGLE_CELLS); }},
        {"pointer over cells", [&] { view.Move(Away); }, 0},
        {"no cells", [&] { view.command(ID_TOGGLE_CELLS); }},
        {"smaller", [&] { view.command(ID_VIEW_ZOOM_OUT); }},
        {"larger", [&] { view.command(ID_VIEW_ZOOM_IN); }},
        {"window", [&] { view.Resize(ViewWithoutWindow::FirstWidth + 40, ViewWithoutWindow::FirstHeight); }},
        {"everything selected", [&] { view.command(ID_SELECT_ALL); }},
        {"nothing selected", [&] { view.command(ID_KEY_ESCAPE); }},
        {"a building's side", [&] { building.side = MCMapSide::Team2; }},
        {"a building selected", [&] { building.selected = true; }},
        {"a building let go", [&] { building.selected = false; }},
        {"drop zone", [&] { REQUIRE(map.addObject(zone)); }},
        {"its facing", [&] { zone->formation.Facing = 3; }},
        {"its square", [&] { zone->formation.Square = 4; }},
        {"vertex",
         [&]
         {
             map.setVertexSelected(building.cellCol / MAP_CELLS_PER_TILE, building.cellRow / MAP_CELLS_PER_TILE, true);
         }},
        {"no heights", [] { showVertexHeights = false; }},
        {"heights", [] { showVertexHeights = true; }},
        {"mark's colour", [] { vertexMarkColor = RGB(0, 0xff, 0); }},
        {"mark's colour back", [&] { vertexMarkColor = markColor; }},
        {"ground raised", [&] { view.command(ID_RAISE); }},
        {"raising undone", [&] { view.command(ID_UNDO); }},
        {"vertex let go", [&] { view.command(ID_KEY_ESCAPE); }},
        {"tile under a brush", [&] { map.getTile(building.cellCol / 3, building.cellRow / 3)->highlighted = true; }},
        {"brush gone", [&] { map.getTile(building.cellCol / 3, building.cellRow / 3)->highlighted = false; }},
        {"grid's colour", [] { gridLineColor++; }},
        {"grid's colour back", [] { gridLineColor--; }},
        {"palette", [] { editorPalette->bitmapInfo->bmiColors[Background].rgbRed ^= 1; }},
        {"palette back", [] { editorPalette->bitmapInfo->bmiColors[Background].rgbRed ^= 1; }},
        {"link tool", [&] { view.command(ID_TOOLS_LINK_BUILDINGS); }},
        {"pointer with it", [&] { view.Move(beside); }, 0},
        {"link",
         [&]
         {
             map.controlLinks.push_back(new ControlLink(building));
             map.controlLinks.back()->linked.push_back({other.id, other.cellCol, other.cellRow});
         }},
        {"links' colour", [] { linkLineColor = RGB(0xff, 0xff, 0xff); }},
        {"links' colour back", [&] { linkLineColor = lineColor; }},
        {"no link tool", [&] { view.command(ID_KEY_ESCAPE); }},
        {"found", [&] { view._Find.look(objectTypeName(building.id)); }},
        {"pointer over what's found", [&] { view.Move(Away); }, 0},
        {"next found", [&] { view._Find.step(1); }},
        {"nothing found", [&] { view._Find.look(""); }},
        {"unit", [&] { REQUIRE(map.addMover(mech)); }},
        {"its colours", [&] { mech->paintScheme++; }},
        {"path's flag",
         [&]
         {
             LocationParameter& point = path->points.front();
             map.cellToWorld(building.cellCol, building.cellRow, &point.x, &point.y);
         }},
        {"target",
         [&]
         {
             target->cellCol = building.cellCol;
             target->cellRow = building.cellRow;
             target->objectId = static_cast<int32_t>(building.id);
         }},
        {"erase tool", [&] { view.command(ID_TOOLS_ERASE); }, 0},
        {"dragged to a building",
         [&]
         {
             view.Press(Away);
             view.Move(onBuilding);
             view.endDrag();
         }},
        {"erasing undone", [&] { view.command(ID_UNDO); }},
    };

    for (const Step& step : steps)
    {
        const int32_t before = view.Pictures;
        step.Do();
        const std::vector<uint8_t> drawn = view.Drawn();
        CHECK_EQ(std::format("{}: {}", step.Name, view.Pictures - before),
                 std::format("{}: {}", step.Name, step.Pictures));
        const std::vector<uint8_t> whole = view.DrawnWhole();
        const auto different = std::ranges::count_if(std::views::zip(drawn, whole), [](const auto& pair)
                                                     { return std::get<0>(pair) != std::get<1>(pair); });
        CHECK_EQ(std::format("{}: {} pixels differ", step.Name, different),
                 std::format("{}: 0 pixels differ", step.Name));
    }
}

/// <summary>
/// The buildings' outlines and the cells at the edge of the view are the part there of a larger view's: only what can't be
/// in view is left out.
/// </summary>
TEST_CASE("Map editor: the footprints and cells at the view's edge are drawn")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("drawn-footprints");
    game.TakeStockMap("Achilles");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(game.MapPath("Achilles"), true));
    document.buildPathMaps();
    EditorMap& map = *document.map;
    constexpr int32_t Margin = 200;
    constexpr int32_t Width = 320;
    constexpr int32_t Height = 200;
    constexpr int32_t WholeWidth = Width + Margin * 2;
    constexpr int32_t WholeHeight = Height + Margin * 2;
    // Some of the map's thousands, spread over it.
    constexpr size_t Every = 50;
    size_t index = 0;
    size_t lines = 0;

    for (const EditorObject* object : map.objects)
    {
        if (index++ % Every != 0)
        {
            continue;
        }

        const RECT box = map.objectBox(*object, 0, 0);
        const POINT origin = {box.right, box.bottom};
        const auto draw = [&](const POINT& from, int32_t width, int32_t height)
        {
            // The cells are those of the tiles drawn.
            std::vector<uint8_t> pixels(static_cast<size_t>(width) * height);
            map.drawTerrain({origin.x - Margin, origin.y - Margin},
                            std::vector<uint8_t>(static_cast<size_t>(WholeWidth) * WholeHeight).data(), WholeWidth,
                            WholeHeight, false, 0);
            HDC__ canvas(pixels.data(), width, height, {editorPalette->bitmapInfo->bmiColors, Colors});
            map.drawFootprints(from, &canvas, width, height, true, 0);
            return pixels;
        };

        const std::vector<uint8_t> part = draw(origin, Width, Height);
        const std::vector<uint8_t> whole = draw({origin.x - Margin, origin.y - Margin}, WholeWidth, WholeHeight);
        bool isSame = true;

        for (int32_t y = 0; y < Height; y++)
        {
            const auto row = part.begin() + static_cast<ptrdiff_t>(y) * Width;
            isSame = isSame && std::equal(row, row + Width,
                                          whole.begin() + static_cast<ptrdiff_t>(y + Margin) * WholeWidth + Margin);
            lines +=
                static_cast<size_t>(std::ranges::count_if(row, row + Width, [](uint8_t pixel) { return pixel != 0; }));
        }

        CHECK(isSame);
    }

    CHECK(lines > 0);
}

/// <summary>The place under the pointer is the original's, after the ground under it rose too.</summary>
TEST_CASE("Map editor: the vertex nearest the pointer is the one the original finds")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("nearest-vertex");
    game.TakeStockMap("Achilles");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(game.MapPath("Achilles"), true));
    EditorMap& map = *document.map;
    constexpr int32_t Risen = 9;

    for (const bool isRaised : {false, true})
    {
        if (isRaised)
        {
            for (EditorTile& tile : map.tiles)
            {
                const int32_t height = tile.elevations[0] + Risen;
                const int32_t heights[4] = {height, height, height, height};
                std::ranges::copy(heights, tile.elevations);
            }
        }

        for (const POINT at : {POINT{0, 0}, POINT{0, 4000}, POINT{-3000, 3111}, POINT{2222, 5005}, POINT{-9000, 12000}})
        {
            int32_t col = 0;
            int32_t row = 0;
            int32_t offsetX = 0;
            int32_t offsetY = 0;
            REQUIRE(map.findNearestVertex(at.x, at.y, &col, &row, &offsetX, &offsetY));
            const POINT expected = NearestVertex(map, at);
            CHECK_EQ(std::format("{},{}: {},{}", at.x, at.y, col, row),
                     std::format("{},{}: {},{}", at.x, at.y, expected.x, expected.y));
        }
    }
}

/// <summary>
/// An open box about a unit holds on to it, so no command changes the selected part of the map meanwhile: the ground's
/// height or kind can take the unit off the map, and the box would write to one that is gone.
/// </summary>
TEST_CASE("Map editor: the selected ground isn't changed while a unit's settings are open")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("held-selection");
    game.TakeStockMap("Achilles");
    MapDocument document;
    REQUIRE(document.openMissions() != nullptr);
    REQUIRE(document.openMap(game.MapPath("Achilles"), true));
    ViewWithoutWindow view(document);
    const EditorMap& map = view.Map();
    view.command(ID_SELECT_ALL);
    REQUIRE(!map.selectedVertices.empty());
    REQUIRE(map.tilesSelected);
    REQUIRE(view.stateOf(IDS_ASSIGN_A_SPECIFIC_HEIGHT).isEnabled);
    const auto heights = [&map]
    {
        std::vector<int32_t> found;

        for (const EditorTile& tile : map.tiles)
        {
            found.insert(found.end(), std::begin(tile.elevations), std::end(tile.elevations));
        }

        return found;
    };

    const std::vector<int32_t> before = heights();
    view.IsPaused = true;
    CHECK(!view.stateOf(IDS_ASSIGN_A_SPECIFIC_HEIGHT).isEnabled);

    for (const UINT id : {ID_RAISE, ID_LOWER, ID_TOOLS_FLATTEN, ID_TOOLS_MAKE_HILLY, ID_TERRAIN_WATER,
                          ID_TOOLS_SPRAY_TREES, ID_TOOLS_DAMAGE})
    {
        const int32_t refusals = view.Refusals;
        view.command(id);
        CHECK_EQ(std::format("{}: {}", id, view.Refusals), std::format("{}: {}", id, refusals + 1));
        CHECK(!undoList->canUndo());
    }

    CHECK(heights() == before);

    // Closed again, they work.
    view.IsPaused = false;
    view.command(ID_RAISE);
    CHECK(undoList->canUndo());
    CHECK(heights() != before);
}

#endif // !_WIN32
