#include "stdafx.h"
#include "EditorMap.h"
#include "ControlLink.h"
#include "EditorObject.h"
#include "LinkTool.h"
#include "MapMarker.h"
#include "Objective.h"
#include "ObjectLibrary.h"
#include "TileLibrary.h"
#include "X87Extended.h"
#include "ai/move.h"
#include "network/MCMapUnits.h"

#include <ranges>

// What the map draws through a device context, over the picture EditorMap.cpp draws of its terrain and objects: the
// footprints and cells, the marks, the selected vertices and the boxes. Apart from it so that the map itself builds
// without Windows' drawing (mc_editor).

namespace
{
    /// <summary>The cell display's colours: blocked cells red, cells that block sight cyan, doors yellow.</summary>
    inline constexpr COLORREF BLOCKED_CELL_COLOR = RGB(0xff, 0, 0);
    inline constexpr COLORREF SIGHT_CELL_COLOR = RGB(0, 0xff, 0xff);
    inline constexpr COLORREF DOOR_COLOR = RGB(0xff, 0xff, 0);
    /// <summary>A scenario map tile's cell bits: per cell, passable and see-through, from bit 14.</summary>
    inline constexpr int32_t PASSABLE_CELL_BIT = 14;
    inline constexpr int32_t SEE_THROUGH_CELL_BIT = 15;
    /// <summary>A global map door's first direction: the door runs down or across.</summary>
    inline constexpr char DOOR_VERTICAL = 1;
    inline constexpr char DOOR_HORIZONTAL = 2;

    /// <summary>Added to a cell's column or row to reach its far edge.</summary>
    inline constexpr float CELL_CENTRE = 1.0f;
    /// <summary>How far a cell's outline lies in from its edges, in map units.</summary>
    inline constexpr float CELL_OUTLINE_INSET = 2.0f;
    /// <summary>The highest terrain a cell outline is drawn on.</summary>
    inline constexpr int32_t CELL_OUTLINE_TOP = 0x80;
    /// <summary>The footprint outlines' colour (cyan).</summary>
    inline constexpr COLORREF FOOTPRINT_COLOR = RGB(0, 0xff, 0xff);

    /// <summary>The colours of the boxes around objects on a side: side 2's, the others'.</summary>
    inline constexpr COLORREF SIDE_2_BOX_COLOR = RGB(0, 0xff, 0);
    inline constexpr COLORREF OTHER_SIDE_BOX_COLOR = RGB(0xff, 0, 0);
    /// <summary>
    /// Port-only (Redux HD): the box of a match map's third side, the deep orange the game's map draws it in against
    /// the player (MCTacticalMap::ThirdSideEnemyColor).
    /// </summary>
    inline constexpr COLORREF THIRD_SIDE_BOX_COLOR = RGB(244, 116, 0);
    /// <summary>A side's box: arm length and margin.</summary>
    inline constexpr int32_t SIDE_BOX_SIZE = 8;
    inline constexpr int32_t SIDE_BOX_MARGIN = 4;
    /// <summary>A selected object's box: colour, arm length and margin.</summary>
    inline constexpr COLORREF SELECTION_COLOR = RGB(0xff, 0xff, 0);
    inline constexpr int32_t SELECTION_BOX_SIZE = 0xc;
    inline constexpr int32_t SELECTION_BOX_MARGIN = 8;
    /// <summary>The length of the ticks on a selected object's sides.</summary>
    inline constexpr int32_t SELECTION_TICK = 8;
    /// <summary>How far a vertex may lie outside the view and still be marked.</summary>
    inline constexpr int32_t VERTEX_MARK_SLACK = 2;
    /// <summary>How far right of its vertex a vertex's square is drawn.</summary>
    inline constexpr int32_t VERTEX_MARK_OFFSET = 7;
    /// <summary>Half the side of a vertex's square.</summary>
    inline constexpr int32_t VERTEX_MARK_HALF = 3;
}

COLORREF vertexMarkColor = RGB(0xff, 0xff, 0);
bool showVertexHeights = true;
COLORREF linkLineColor = RGB(0x8b, 0x8d, 0xd1);

bool EditorMap::drawFootprints(const POINT& origin, HDC dc, int32_t width, int32_t height, bool cells, int32_t zoom)
{
    constexpr int32_t FOOTPRINT_SIDE = 8;
    constexpr int32_t FOOTPRINT_CENTRE = 4;
    const RECT area = {origin.x, origin.y, origin.x + width, origin.y + height};
    // Port-only (Redux HD): those out of view are left out, where the original outlines every building of the map.
    const auto drawIfSeen = [&](const POINT& cell)
    {
        const RECT reach = outlineReach(cell, CELL_OUTLINE_TOP);
        RECT seen;

        if (IntersectRect(&seen, &reach, &area) != FALSE)
        {
            drawCellOutline(dc, cell, origin, zoom);
        }
    };

    std::list<POINT> covered;

    for (const EditorObject* object : objects)
    {
        const uint64_t footprint = frameFootprint(objectFrame(object->id));

        for (int32_t r = 0; r < FOOTPRINT_SIDE; r++)
        {
            for (int32_t c = 0; c < FOOTPRINT_SIDE; c++)
            {
                if ((footprint >> (r * FOOTPRINT_SIDE + c) & 1) != 0)
                {
                    covered.push_back({c + object->cellCol - FOOTPRINT_CENTRE, r + object->cellRow - FOOTPRINT_CENTRE});
                }
            }
        }
    }

    HPEN pen = CreatePen(PS_SOLID, 0, FOOTPRINT_COLOR);
    HGDIOBJ oldPen = SelectObject(dc, pen);

    for (const POINT& cell : covered)
    {
        drawIfSeen(cell);
    }

    SelectObject(dc, oldPen);
    DeleteObject(pen);

    // With cells: the drawn tiles' cells the scenario map blocks (red) and blocks the sight through (cyan), then the
    // global map's doors (yellow). Toggle Cells builds both maps before it turns cells on; the original reads the
    // scenario map's tiles without testing that it has any.
    if (!cells || scenarioMap->map == nullptr)
    {
        return true;
    }

    HPEN blockedPen = CreatePen(PS_SOLID, 0, BLOCKED_CELL_COLOR);
    HPEN sightPen = CreatePen(PS_SOLID, 0, SIGHT_CELL_COLOR);
    oldPen = SelectObject(dc, blockedPen);

    for (int32_t row = 0; row < maxRow; row++)
    {
        for (int32_t col = 0; col < maxRow; col++)
        {
            const int32_t index = row * MAP_VISIBLE_ROW + col;

            if ((visibleTiles[static_cast<size_t>(index >> 3)] & 1u << (index & 7)) == 0)
            {
                continue;
            }

            const uint32_t tileCells = scenarioMap->map[scenarioMap->width * row + col].cells;

            for (int32_t cellCol = 0; cellCol < MAP_CELLS_PER_TILE; cellCol++)
            {
                for (int32_t cellRow = 0; cellRow < MAP_CELLS_PER_TILE; cellRow++)
                {
                    // Each cell has two bits from bit 14 on: passable and see-through.
                    const int32_t shift = cellCol * 2 + cellRow * 6;
                    const POINT cell = {MAP_CELLS_PER_TILE * col + cellCol, MAP_CELLS_PER_TILE * row + cellRow};

                    if ((tileCells >> (shift + PASSABLE_CELL_BIT) & 1) == 0)
                    {
                        SelectObject(dc, blockedPen);
                        drawIfSeen(cell);
                    }

                    if ((tileCells >> (shift + SEE_THROUGH_CELL_BIT) & 1) == 0)
                    {
                        SelectObject(dc, sightPen);
                        drawIfSeen(cell);
                    }
                }
            }
        }
    }

    SelectObject(dc, oldPen);
    DeleteObject(blockedPen);
    DeleteObject(sightPen);
    HPEN doorPen = CreatePen(PS_SOLID, 0, DOOR_COLOR);
    oldPen = SelectObject(dc, doorPen);
    const int32_t cellSize = tileWorldWidth / MAP_CELLS_PER_TILE;

    for (int32_t i = 0; i < globalMap->numDoors; i++)
    {
        // The door's cells as a quadrangle on the terrain: from its first cell's corner, its length across (a
        // horizontal door) or down (a vertical one). The original goes through floats, exactly.
        const GlobalMapDoor& door = globalMap->doors[i];
        const int32_t across = door.direction[0] == DOOR_HORIZONTAL ? door.length : 1;
        const int32_t down = door.direction[0] == DOOR_VERTICAL ? door.length : 1;
        const int32_t left = door.col * tileWorldWidth + door.cellC * cellSize;
        const int32_t top = door.row * tileWorldHeight + door.cellR * cellSize;
        const int32_t right = left + across * cellSize;
        const int32_t bottom = top + down * cellSize;
        const POINT mapCorners[4] = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
        POINT corners[5];

        for (int32_t c = 0; c < 4; c++)
        {
            int32_t viewX = 0;
            int32_t viewY = 0;
            mapToView(mapCorners[c].x, mapCorners[c].y, terrainHeight(mapCorners[c].x, mapCorners[c].y), &viewX,
                      &viewY);
            corners[c] = {viewX - origin.x, viewY - origin.y};
        }

        corners[4] = corners[0];
        Polyline(dc, corners, 5);
    }

    SelectObject(dc, oldPen);
    DeleteObject(doorPen);
    return true;
}

void EditorMap::drawCellOutline(HDC dc, const POINT& cell, const POINT& origin, [[maybe_unused]] int32_t zoom)
{
    using X = X87Extended;
    const X cellSize((X(tileWorldWidth) / X(MAP_CELLS_PER_TILE)).toFloat());
    const X inset(CELL_OUTLINE_INSET);
    const X one(CELL_CENTRE);
    const auto nearEdge = [&](int32_t index) { return static_cast<int32_t>((X(index) * cellSize + inset).truncate()); };
    const auto farEdge = [&](int32_t index)
    { return static_cast<int32_t>(((X(index) + one) * cellSize - inset).truncate()); };

    const int32_t left = nearEdge(cell.x);
    const int32_t top = nearEdge(cell.y);
    const int32_t right = farEdge(cell.x);
    const int32_t bottom = farEdge(cell.y);
    const int32_t corners[4][2] = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
    POINT points[5];

    for (int32_t i = 0; i < 4; i++)
    {
        const int32_t z = terrainHeight(corners[i][0], corners[i][1]);

        if (z < 0 || z > CELL_OUTLINE_TOP)
        {
            return;
        }

        int32_t x;
        int32_t y;
        mapToView(corners[i][0], corners[i][1], z, &x, &y);
        points[i] = {x, y};
    }

    points[4] = points[0];

    for (POINT& point : points)
    {
        point.x -= origin.x;
        point.y -= origin.y;
    }

    Polyline(dc, points, 5);
}

bool EditorMap::drawMarks(const POINT& origin, HDC dc, int32_t width, int32_t height, int32_t zoom, bool links)
{
    bool marksDrawn = true;

    for (const MapMark& mark : marks)
    {
        if (!mark.marker->draw(dc, width, height, mark.x - origin.x, mark.y - origin.y, zoom))
        {
            marksDrawn = false;
        }
    }

    const bool drawn = drawVertexMarks(origin, dc, width, height) && marksDrawn;

    const auto colorOf = [](const EditorObject& object)
    {
        return object.side == MCMapSide::Team1   ? SIDE_2_BOX_COLOR
               : object.side == MCMapSide::Third ? THIRD_SIDE_BOX_COLOR
                                                 : OTHER_SIDE_BOX_COLOR;
    };

    // The objects, then the drop zones (one iterator runs through both lists), then the movers.
    const auto drawBoxes = [&](const EditorObject& object)
    {
        if (object.side != 0)
        {
            drawObjectBox(origin, dc, object, zoom, colorOf(object), SIDE_BOX_SIZE, SIDE_BOX_MARGIN);
        }

        if (object.selected)
        {
            drawSelectionBox(origin, dc, object, zoom);
        }
    };

    for (const EditorObject* object : objects)
    {
        drawBoxes(*object);
    }

    for (const EditorObject* object : dropZones)
    {
        drawBoxes(*object);
        drawZoneUnits(origin, dc, *object, colorOf(*object));
    }

    for (const EditorObject* mover : movers)
    {
        drawBoxes(*mover);
    }

    for (Objective* objective : objectives)
    {
        objective->drawMarks(*this, origin, dc, width, height, false, zoom);
    }

    if (links)
    {
        using X = X87Extended;
        const float cellSize = (X(tileWorldWidth) / X(MAP_CELLS_PER_TILE)).toFloat();
        const auto toMap = [&](int32_t cell) { return static_cast<int32_t>((X(cell) * X(cellSize)).truncate()); };

        for (const ControlLink* link : controlLinks)
        {
            POINT cell;
            link->getCell(&cell);
            const int32_t startX = toMap(cell.x);
            const int32_t startY = toMap(cell.y);
            int32_t startViewX;
            int32_t startViewY;
            mapToView(startX, startY, terrainHeight(startX, startY), &startViewX, &startViewY);
            const int32_t count = link->linkedCount();
            std::vector<POINT> cells(static_cast<size_t>(count));
            link->getLinkedCells(cells.data(), count);

            for (POINT& target : cells)
            {
                target.x = toMap(target.x);
                target.y = toMap(target.y);
                int32_t viewX;
                int32_t viewY;
                mapToView(target.x, target.y, terrainHeight(target.x, target.y), &viewX, &viewY);
                const int32_t x = startViewX - origin.x;
                const int32_t y = startViewY - origin.y;
                HPEN pen = CreatePen(PS_DASH, 1, linkLineColor);
                HGDIOBJ oldPen = SelectObject(dc, pen);
                MoveToEx(dc, x, y, nullptr);
                LineTo(dc, viewX - startViewX + x, viewY - startViewY + y);
                SelectObject(dc, oldPen);
                DeleteObject(pen);
            }
        }
    }

    return drawn;
}

bool EditorMap::drawVertexMarks(const POINT& origin, HDC dc, int32_t width, int32_t height)
{
    bool drawn = true;
    const COLORREF oldColor = SetBkColor(dc, vertexMarkColor);
    const int oldMode = SetBkMode(dc, TRANSPARENT);
    // Original behaviour: a vertex outside the map keeps the view position of the one before, and the first one the
    // old background mode in both coordinates.
    int32_t viewX = oldMode;
    int32_t viewY = oldMode;

    for (const POINT& vertex : selectedVertices)
    {
        if (!getVertexView(vertex.x, vertex.y, &viewX, &viewY))
        {
            drawn = false;
        }

        if (viewX < origin.x - VERTEX_MARK_SLACK || viewX > origin.x + width + VERTEX_MARK_SLACK ||
            viewY < origin.y - VERTEX_MARK_SLACK || viewY > origin.y + height + VERTEX_MARK_SLACK)
        {
            continue;
        }

        const int32_t x = viewX + VERTEX_MARK_OFFSET - origin.x;
        const int32_t y = viewY - origin.y;
        const RECT square = {x - VERTEX_MARK_HALF, y - VERTEX_MARK_HALF, x + VERTEX_MARK_HALF, y + VERTEX_MARK_HALF};
        ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &square, nullptr, 0, nullptr);

        if (showVertexHeights)
        {
            // Original behaviour: the elevation is read without testing the vertex (left unset outside the map; the
            // port's is 0).
            int32_t mapX = 0;
            int32_t mapY = 0;
            int32_t mapZ = 0;
            getVertex(vertex.x, vertex.y, &mapX, &mapY, &mapZ);
            char text[256];
            _itoa_s(mapZ / elevationScale, text, 10);
            TextOutA(dc, x + VERTEX_MARK_HALF, y + VERTEX_MARK_HALF, text, static_cast<int>(std::strlen(text)));
        }
    }

    SetBkColor(dc, oldColor);
    SetBkMode(dc, oldMode);
    return drawn;
}

void EditorMap::drawZoneUnits(const POINT& origin, HDC dc, const EditorObject& zone, COLORREF color)
{
    // In the world's units, of which a tile's side has 128: the arrow's half length, and its head's.
    constexpr double TILE_UNITS = 128.0;
    constexpr double ARROW_HALF = 22.0;
    constexpr double ARROW_HEAD = 14.0;
    constexpr double HALF_CELL = 0.5;
    const double unit = tileWorldWidth / TILE_UNITS;
    const double cell = static_cast<double>(tileWorldWidth) / MAP_CELLS_PER_TILE;
    const MCDropZoneFormation formation = zone.standing();
    const MCDropZone::Step& way = MCDropZone::Steps[static_cast<size_t>(formation.Facing)];
    const double length = std::hypot(way.Columns, way.Rows);
    // Along the map's columns and rows, from the zone's place.
    const auto toView = [&](double across, double down)
    {
        const auto x = static_cast<int32_t>((zone.cellCol + HALF_CELL) * cell + across * unit);
        const auto y = static_cast<int32_t>((zone.cellRow + HALF_CELL) * cell + down * unit);
        int32_t viewX = 0;
        int32_t viewY = 0;
        mapToView(x, y, terrainHeight(x, y), &viewX, &viewY);
        return POINT{viewX - origin.x, viewY - origin.y};
    };

    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);

    const auto drawArrow = [&](const MCDropZone::Offset& fromFirst)
    {
        const MCDropZone::Offset at{.X = formation.First.X + fromFirst.X, .Y = formation.First.Y + fromFirst.Y};
        // Forward along the way it faces, and to its side.
        const auto point = [&](double forward, double aside)
        {
            return toView(at.X + (way.Columns * forward - way.Rows * aside) / length,
                          -at.Y + (way.Rows * forward + way.Columns * aside) / length);
        };

        const std::array<POINT, 5> arrow = {point(-ARROW_HALF, 0), point(ARROW_HALF, 0),
                                            point(ARROW_HALF - ARROW_HEAD, ARROW_HEAD), point(ARROW_HALF, 0),
                                            point(ARROW_HALF - ARROW_HEAD, -ARROW_HEAD)};
        Polyline(dc, arrow.data(), static_cast<int>(arrow.size()));
    };

    drawArrow({});
    std::ranges::for_each(formation.Places() | std::views::take(formation.Units - 1), drawArrow);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void drawBoxCorners(HDC dc, const RECT& box, int32_t arm, COLORREF color, int32_t width)
{
    const POINT topLeft[3] = {{box.left + arm, box.top}, {box.left, box.top}, {box.left, box.top + arm}};
    const POINT bottomLeft[3] = {{box.left, box.bottom - arm}, {box.left, box.bottom}, {box.left + arm, box.bottom}};
    const POINT topRight[3] = {{box.right - arm, box.top}, {box.right, box.top}, {box.right, box.top + arm}};
    const POINT bottomRight[3] = {
        {box.right, box.bottom - arm}, {box.right, box.bottom}, {box.right - arm, box.bottom}};
    HPEN pen = CreatePen(PS_SOLID, width, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    Polyline(dc, topLeft, 3);
    Polyline(dc, bottomLeft, 3);
    Polyline(dc, topRight, 3);
    Polyline(dc, bottomRight, 3);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

bool EditorMap::drawObjectBox(const POINT& origin, HDC dc, const EditorObject& object, int32_t zoom, COLORREF color,
                              int32_t size, int32_t margin)
{
    RECT box = objectBox(object, zoom, margin);
    OffsetRect(&box, -origin.x, -origin.y);
    drawBoxCorners(dc, box, size >> zoom, color);
    return true;
}

void EditorMap::drawTileBox(const POINT& origin, HDC dc, int32_t col, int32_t row, int32_t zoom, COLORREF color,
                            int32_t size, int32_t margin)
{
    RECT box = tileBox(col, row, zoom, margin);
    OffsetRect(&box, -origin.x, -origin.y);
    drawBoxCorners(dc, box, size >> zoom, color);
}

bool EditorMap::drawSelectionBox(const POINT& origin, HDC dc, const EditorObject& object, int32_t zoom)
{
    drawObjectBox(origin, dc, object, zoom, SELECTION_COLOR, SELECTION_BOX_SIZE, SELECTION_BOX_MARGIN);
    const RECT box = objectBox(object, zoom, SELECTION_BOX_MARGIN);
    const int32_t tick = SELECTION_TICK >> zoom;
    const int32_t left = box.left - origin.x;
    const int32_t right = box.right - origin.x;
    const int32_t top = ((box.bottom - box.top) >> 1) - (tick >> 1) - origin.y + box.top;
    const POINT leftTick[2] = {{left, top}, {left, top + tick}};
    const POINT rightTick[2] = {{right, top + tick}, {right, top}};
    HPEN pen = CreatePen(PS_SOLID, 1, SELECTION_COLOR);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    Polyline(dc, leftTick, 2);
    Polyline(dc, rightTick, 2);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
    return true;
}

bool LinkMarker::draw(HDC dc, [[maybe_unused]] int32_t width, [[maybe_unused]] int32_t height, int32_t x, int32_t y,
                      [[maybe_unused]] int32_t zoom)
{
    HPEN pen = CreatePen(PS_DASH, 1, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    MoveToEx(dc, x, y, nullptr);
    LineTo(dc, dx + x, dy + y);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
    return true;
}
