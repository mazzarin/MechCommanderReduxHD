#include "stdafx.h"
#include "EditorMap.h"
#include "DialogTheme.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <limits>
#include <sstream>
#include <tuple>
#include "ControlLink.h"
#include "DaoDatabase.h"
#include "DropZoneRecord.h"
#include "EditorObject.h"
#include "EditorPalette.h"
#include "MapMarker.h"
#include "MapOverlay.h"
#include "MissionRecordSet.h"
#include "MoverObject.h"
#include "Objective.h"
#include "ObjectiveMainRecord.h"
#include "ObjectLibrary.h"
#include "OwnScript.h"
#include "StaticObject.h"
#include "StructureLink.h"
#include "StructureRecord.h"
#include "TileLibrary.h"
#include "ai/move.h"
#include "UnitBrain.h"
#include "UnitRecord.h"
#include "X87Extended.h"
#include "lib/packet.h"
#include "mission/MCOrdersScript.h"
#include "network/MCMapNeeds.h"
#include "network/MCMapUnits.h"
#include "vfx/vfxtile.h"
#include "EditorFiles.h"
#include "EditorPath.h"

namespace
{
    /// <summary>Where a unit of the mission's rows stands, and its place in its group.</summary>
    struct RowPlace
    {
        int32_t col = 0;
        int32_t row = 0;
        int32_t x = 0;
        int32_t y = 0;
        int32_t rotation = 0;
        int32_t forceGroup = 0;
        int32_t role = 0;
    };

    /// <summary>The view projection (0x005287f4): the rows give view x, view y and depth.</summary>
    inline constexpr float VIEW_MATRIX[3][3] = {{0.707107008f, -0.707107008f, 0.0f},
                                                {0.405580014f, 0.405580014f, -0.819151998f},
                                                {0.579227984f, 0.579227984f, 0.573575974f}};
    /// <summary>The view direction viewToMap moves along (0x004fea9c, 0x004fea98): the depth row.</summary>
    inline constexpr float VIEW_DIRECTION_XY = 0.579227984f;
    inline constexpr float VIEW_DIRECTION_Z = 0.573575974f;
    /// <summary>How far behind the view plane viewToMap starts its ray.</summary>
    inline constexpr double VIEW_RAY_START = 100.0;
    /// <summary>How many rows either side of the pointer's in a column findNearestVertex looks at first.</summary>
    inline constexpr double NEAR_ROWS = 4.0;
    /// <summary>The most a vertex's view position is rounded by, and a little more.</summary>
    inline constexpr double ROUNDED_OFF = 2.0;
    /// <summary>Added to a double to leave its value, rounded to the nearest integer, in the low word.</summary>
    inline constexpr double ROUNDING_MAGIC = 6755399441055744.0;
    /// <summary>The map sides (in tiles, less one) from which a mission counts as large, and as the largest.</summary>
    inline constexpr int32_t LARGE_MAP_ROWS = 0x78;
    inline constexpr int32_t LARGEST_MAP_ROWS = 0xb4;
    /// <summary>
    /// The single-player mission's most turrets, drop zones and players. Port-only (Redux HD): a match's number of
    /// turrets; 1998's was 200, which nothing in the game asks for.
    /// </summary>
    inline constexpr int32_t SINGLE_MAX_TURRETS = MCMapLimit::Turrets;
    inline constexpr int32_t SINGLE_MAX_DROP_ZONES = 3;
    inline constexpr int32_t SINGLE_MAX_PLAYERS = 1;
    /// <summary>The fallback step to a neighbour vertex outside the map.</summary>
    inline constexpr int32_t EDGE_STEP = 5;
    /// <summary>The cut-off corners: tiles within this distance of a corner point.</summary>
    inline constexpr double CORNER_RADIUS_SQUARED = 1690000.0;
    /// <summary>The corner test's units: 128 per tile, the centre 64 per tile from an edge.</summary>
    inline constexpr double CORNER_TILE = 128.0;
    inline constexpr double CORNER_HALF_TILE = 64.0;
    /// <summary>The tile width while objects are placed (the game's tile width).</summary>
    inline constexpr int32_t OBJECT_TILE_WIDTH = 0x9e;
    /// <summary>The overlay number of no overlay in a .elv file.</summary>
    inline constexpr int16_t ELV_NO_OVERLAY = 0x29;
    /// <summary>Tiles of a .elv block side less one: the map's tile count is blocks * 20 - 1.</summary>
    inline constexpr uint32_t ELV_BLOCK_DIVISOR = MAP_BLOCK_TILES - 1;

    /// <summary>
    /// The integer the x87 code reads from the low word of <paramref name="value"/> + 1.5 * 2^52: the sum rounds to 64
    /// bits, then to a double as it is stored (so it rounds twice).
    /// </summary>
    int32_t roundToInt(const X87Extended& value)
    {
        const double sum = (value + X87Extended(ROUNDING_MAGIC)).toDouble();
        int64_t bits;
        std::memcpy(&bits, &sum, sizeof(bits));
        return static_cast<int32_t>(bits);
    }

    /// <summary>One view coordinate of map position (x, y, z): the dot product with a row of the matrix.</summary>
    int32_t viewCoordinate(int32_t x, int32_t y, int32_t z, const float (&row)[3])
    {
        return roundToInt(X87Extended(z) * X87Extended(row[2]) + X87Extended(y) * X87Extended(row[1]) +
                          X87Extended(x) * X87Extended(row[0]));
    }

    /// <summary>How far to the left of a vertex in the view the next one in its column is.</summary>
    double rowWidth()
    {
        return -static_cast<double>(VIEW_MATRIX[0][1]) * tileWorldHeight;
    }

    /// <summary>One coordinate of viewToMap's ray start: view x and y along a column, then back from the view plane.</summary>
    float rayStart(int32_t viewX, int32_t viewY, int32_t column)
    {
        return (X87Extended(viewX) * X87Extended(VIEW_MATRIX[0][column]) +
                X87Extended(viewY) * X87Extended(VIEW_MATRIX[1][column]) -
                X87Extended(VIEW_MATRIX[2][column]) * X87Extended(VIEW_RAY_START))
            .toFloat();
    }

    /// <summary>A neighbour's corner textures, water where its corner is at elevation 0.</summary>
    void neighbourTextures(const EditorTile& tile, uint8_t* textures)
    {
        for (int32_t i = 0; i < 4; i++)
        {
            textures[i] = tile.elevations[i] == 0 ? static_cast<uint8_t>(TEXTURE_WATER) : tile.textures[i];
        }
    }

    /// <summary>Whether a texture is one whose tiles take their corner textures from the neighbours.</summary>
    bool isPavedTexture(uint8_t texture)
    {
        return texture == TEXTURE_CONC || texture == TEXTURE_CROP;
    }

    /// <summary>How far the object passes look around an object's cell for a drawn tile.</summary>
    inline constexpr int32_t OBJECT_TILE_REACH = 8;
    /// <summary>Added to a cell's doubled column or row to reach its centre in half cells.</summary>
    inline constexpr float CELL_CENTRE = 1.0f;
    /// <summary>Half a cell, in cells.</summary>
    inline constexpr double HALF = 0.5;

    /// <summary>Whether tile <paramref name="index"/> of the drawn-tile bits was drawn.</summary>
    bool isTileDrawn(const std::vector<uint32_t>& bits, int32_t index)
    {
        const int32_t word = index >> 3;

        // Original behaviour (EB-050): an object within 8 cells of the map's top or left edge, or of the end of the
        // bits, tests words outside them (the map's other fields); the port counts those tiles as not drawn.
        if (word < 0 || static_cast<size_t>(word) >= bits.size())
        {
            return false;
        }

        return (bits[static_cast<size_t>(word)] & (1u << (index & 7))) != 0;
    }

    /// <summary>
    /// The frame whose bounds the boxes use: a mover's, a drop zone's by the id's frame field (always the first drop
    /// zone's: a zone's id keeps its kind in the type field), another object's.
    /// </summary>
    const ObjectFrame& boxFrame(uint32_t id)
    {
        const int32_t objectClass = objectIdClass(id);

        if (isMoverClass(objectClass))
        {
            return objectLibrary->moverGroups[objectIdGroup(id)].types[objectIdType(id)].frames[objectIdFrame(id)];
        }

        if (objectClass == OBJECT_CLASS_DROPZONE)
        {
            return objectLibrary->dropZones[objectIdFrame(id)];
        }

        return objectLibrary->objectGroups[objectIdGroup(id)].types[objectIdType(id)].frames[objectIdFrame(id)];
    }

    /// <summary>
    /// <paramref name="object"/>'s frame bounds at zoom level <paramref name="zoom"/>, each moved out by
    /// <paramref name="margin"/> (scaled too); an edge at 0 moves out to the negative side.
    /// </summary>
    void boxBounds(const EditorObject& object, int32_t zoom, int32_t margin, int32_t (&bounds)[4])
    {
        const ObjectFrame& frame = boxFrame(object.id);

        for (int32_t i = 0; i < 4; i++)
        {
            const int32_t edge = frame.bounds[i] >> zoom;
            bounds[i] = edge > 0 ? (margin >> zoom) + edge : edge - (margin >> zoom);
        }
    }

    /// <summary>
    /// The map position the boxes take for an object on cell (<paramref name="col"/>, <paramref name="row"/>): its
    /// centre, the column through a float.
    /// </summary>
    void boxCentre(int32_t col, int32_t row, int32_t* x, int32_t* y)
    {
        using X = X87Extended;
        const X halfCell = X(tileWorldWidth) / X(MAP_CELLS_PER_TILE) * X(HALF);
        const X across = X(col) * halfCell;
        const X down = X(row) * halfCell;
        *x = static_cast<int32_t>(X((across + across + halfCell).toFloat()).truncate());
        *y = static_cast<int32_t>((down + down + halfCell).truncate());
    }

    /// <summary>The object takes one of its tile's numbers in play (<see cref="MCStructurePartId"/>).</summary>
    bool takesNumber(const EditorObject& object)
    {
        return !MCIsPassedOverOnMap(objectLibrary->objectGroups[objectIdGroup(object.id)]
                                        .types[objectIdType(object.id)]
                                        .frames[objectIdFrame(object.id)]
                                        .fitId);
    }

    /// <summary>Whether <paramref name="object"/> is one of the map's file, not a unit or a drop zone.</summary>
    bool isTerrainObject(const EditorObject& object)
    {
        const int32_t objectClass = objectIdClass(object.id);
        return !isMoverClass(objectClass) && objectClass != OBJECT_CLASS_DROPZONE;
    }
}

int32_t gridLineColor = 0xff;
int32_t selectedTileColor = 10;

EditorMap::EditorMap(int32_t maxRow, int32_t maxCol) : maxRow(maxRow), maxCol(maxCol)
{
    const int32_t tileCount = maxRow * maxCol;
    tiles.resize(static_cast<size_t>(tileCount));
    const double halfHeight = maxCol * CORNER_HALF_TILE;

    for (int32_t row = 0; row < maxCol; row++)
    {
        for (int32_t col = 0; col < maxRow; col++)
        {
            const double y = static_cast<float>(row * CORNER_TILE - maxRow * CORNER_HALF_TILE);
            const double x = static_cast<float>(maxRow * CORNER_HALF_TILE - col * CORNER_TILE);
            const double xBelow = x - halfHeight;
            const double yBelow = y - halfHeight;
            const double xAbove = x + halfHeight;
            const double yAbove = y + halfHeight;

            if (xBelow * xBelow + y * y <= CORNER_RADIUS_SQUARED || x * x + yBelow * yBelow <= CORNER_RADIUS_SQUARED ||
                xAbove * xAbove + y * y <= CORNER_RADIUS_SQUARED || x * x + yAbove * yAbove <= CORNER_RADIUS_SQUARED)
            {
                getTile(col, row)->inCorner = true;
            }
        }
    }

    // Empty movement maps until a save or Toggle Cells builds them from the terrain.
    scenarioMap = new ScenarioMap();
    globalMap = new GlobalMap();
    cellGrid.assign(static_cast<size_t>(tileCount) * MAP_CELLS_PER_TILE * MAP_CELLS_PER_TILE, nullptr);
    objectives.push_back(new Objective(OBJECTIVE_DESTROY_ALL));
}

EditorMap::~EditorMap()
{
    for (EditorObject* object : objects)
    {
        delete object;
    }

    for (Objective* objective : objectives)
    {
        delete objective;
    }

    for (EditorObject* object : dropZones)
    {
        delete object;
    }

    for (EditorObject* mover : movers)
    {
        delete mover;
    }

    for (ControlLink* link : controlLinks)
    {
        delete link;
    }

    if (scenarioMap != nullptr)
    {
        scenarioMap->destroy();
        delete scenarioMap;
    }

    if (globalMap != nullptr)
    {
        globalMap->destroy();
        delete globalMap;
    }
}

EditorTile* EditorMap::getTile(int32_t col, int32_t row)
{
    return const_cast<EditorTile*>(std::as_const(*this).getTile(col, row));
}

const EditorTile* EditorMap::getTile(int32_t col, int32_t row) const
{
    if (col < 0 || col >= maxRow || row < 0 || row >= maxCol)
    {
        return nullptr;
    }

    return &tiles[static_cast<size_t>(maxRow * row + col)];
}

int32_t EditorMap::regionOf(int32_t col, int32_t row)
{
    const auto halfAcross = static_cast<int32_t>(static_cast<uint32_t>(maxRow) >> 1);
    const auto halfDown = static_cast<int32_t>(static_cast<uint32_t>(maxCol) >> 1);
    int32_t count = 0;
    int32_t first;
    int32_t second;

    if (static_cast<uint32_t>(row) < static_cast<uint32_t>(halfDown) + 1)
    {
        first = halfAcross + row;
        second = halfDown - row;
    }
    else
    {
        first = row - halfAcross;
        second = halfDown * 3 - row;
    }

    if (first > col)
    {
        count = 1;
    }
    else if (first == col)
    {
        return REGION_EDGE;
    }

    if (second > col)
    {
        count++;
    }
    else if (second == col)
    {
        return REGION_EDGE;
    }

    if (count != 1)
    {
        return REGION_OUTSIDE;
    }

    return getTile(col, row)->inCorner ? REGION_OUTSIDE : REGION_INSIDE;
}

bool EditorMap::getVertex(int32_t col, int32_t row, int32_t* x, int32_t* y, int32_t* z)
{
    if (col < 0 || row < 0 || maxRow < col || maxCol < row)
    {
        return false;
    }

    *x = tileWorldWidth * col;
    *y = tileWorldHeight * row;
    const EditorTile* tile = getTile(col, row);
    int32_t corner = 0;

    if (tile == nullptr)
    {
        if (col == maxRow)
        {
            if (row == maxCol)
            {
                tile = getTile(col - 1, row - 1);
                corner = 3;
            }
            else
            {
                tile = getTile(col - 1, row);
                corner = 1;
            }
        }
        else
        {
            if (row != maxCol)
            {
                return false;
            }

            tile = getTile(col, row - 1);
            corner = 2;
        }

        if (tile == nullptr)
        {
            return false;
        }
    }

    *z = tile->elevations[corner] * elevationScale;
    return true;
}

void EditorMap::mapToView(int32_t x, int32_t y, int32_t z, int32_t* viewX, int32_t* viewY)
{
    *viewX = viewCoordinate(x, y, z, VIEW_MATRIX[0]);
    *viewY = viewCoordinate(x, y, z, VIEW_MATRIX[1]);
}

bool EditorMap::findNearestVertex(int32_t viewX, int32_t viewY, int32_t* col, int32_t* row, int32_t* offsetX,
                                  int32_t* offsetY)
{
    // Port: the original looks at every vertex of the map, each time. A vertex's height moves it down the view alone, so
    // one further off across the view than another is far can't be the nearest.
    const double reach = NEAR_ROWS * rowWidth() - ROUNDED_OFF;
    int32_t nearCol = 0;
    int32_t nearRow = 0;

    if (findNearestVertexWithin(NEAR_ROWS, viewX, viewY, &nearCol, &nearRow, offsetX, offsetY) &&
        std::hypot(*offsetX, *offsetY) < reach)
    {
        *col = nearCol;
        *row = nearRow;
        return true;
    }

    return findNearestVertexWithin(std::numeric_limits<double>::infinity(), viewX, viewY, col, row, offsetX, offsetY);
}

bool EditorMap::findNearestVertexWithin(double rows, int32_t viewX, int32_t viewY, int32_t* col, int32_t* row,
                                        int32_t* offsetX, int32_t* offsetY)
{
    *offsetX = 0x7fffffff;
    *offsetY = 0x7fffffff;
    // The original keeps the best distance as a float, so the comparisons are against its rounded value.
    float best = static_cast<float>(*offsetX);
    bool found = false;

    // From the table only while the map stands still: between drawings it can be behind the ground, and bringing it up to
    // date goes over the whole map.
    const auto viewOf = [this](int32_t c, int32_t r) -> POINT
    {
        if (holdsVertexViews)
        {
            const VertexView& view = vertexViews[static_cast<size_t>(c) * (maxCol + 1) + r];
            return {view.x, view.y};
        }

        int32_t x = 0;
        int32_t y = 0;
        int32_t z = 0;
        getVertex(c, r, &x, &y, &z);
        int32_t viewed[2];
        mapToView(x, y, z, &viewed[0], &viewed[1]);
        return {viewed[0], viewed[1]};
    };

    for (int32_t c = 0; c <= maxRow; c++)
    {
        // The row at viewX in this column.
        const double middle = (static_cast<double>(VIEW_MATRIX[0][0]) * tileWorldWidth * c - viewX) / rowWidth();
        const auto first = static_cast<int32_t>(std::clamp(std::ceil(middle - rows), 0.0, maxCol + 1.0));
        const auto last =
            static_cast<int32_t>(std::clamp(std::floor(middle + rows), -1.0, static_cast<double>(maxCol)));

        for (int32_t r = first; r <= last; r++)
        {
            const POINT vertex = viewOf(c, r);
            const auto vertexX = static_cast<int32_t>(vertex.x);
            const auto vertexY = static_cast<int32_t>(vertex.y);
            const int32_t distance = (vertexY - viewY) * (vertexY - viewY) + (vertexX - viewX) * (vertexX - viewX);

            if (static_cast<double>(distance) < best)
            {
                *offsetX = viewX - vertexX;
                *offsetY = viewY - vertexY;
                best = static_cast<float>(distance);
                *col = c;
                found = true;
                *row = r;
            }
        }
    }

    return found;
}

void EditorMap::updateVertexViews()
{
    vertexViews.resize(static_cast<size_t>(maxRow + 1) * (maxCol + 1));

    // Row by row, as the tiles lie in memory.
    for (int32_t r = 0; r <= maxCol; r++)
    {
        for (int32_t c = 0; c <= maxRow; c++)
        {
            int32_t x = 0;
            int32_t y = 0;
            int32_t z = 0;
            getVertex(c, r, &x, &y, &z);
            VertexView& view = vertexViews[static_cast<size_t>(c) * (maxCol + 1) + r];

            if (view.place.x != x || view.place.y != y || view.height != z)
            {
                mapToView(x, y, z, &view.x, &view.y);
                view.place = {x, y};
                view.height = z;
            }
        }
    }
}

RECT EditorMap::outlineReach(const POINT& cell, int32_t highest)
{
    // View x grows with the column and falls with the row; view y grows with both and falls with the height.
    constexpr double SLACK = 2.0;
    const double cellWidth = static_cast<double>(tileWorldWidth) / MAP_CELLS_PER_TILE;
    const double left = cell.x * cellWidth;
    const double top = cell.y * cellWidth;
    const double right = left + cellWidth;
    const double bottom = top + cellWidth;
    const auto view = [](double x, double y, double z, const float (&row)[3])
    { return x * row[0] + y * row[1] + z * row[2]; };
    return {static_cast<LONG>(std::floor(view(left, bottom, 0.0, VIEW_MATRIX[0]) - SLACK)),
            static_cast<LONG>(std::floor(view(left, top, highest, VIEW_MATRIX[1]) - SLACK)),
            static_cast<LONG>(std::ceil(view(right, top, 0.0, VIEW_MATRIX[0]) + SLACK)),
            static_cast<LONG>(std::ceil(view(right, bottom, 0.0, VIEW_MATRIX[1]) + SLACK))};
}

void EditorMap::viewToMap(int32_t viewX, int32_t viewY, int32_t* x, int32_t* y, int32_t* z)
{
    // The ray's start, stored as floats.
    const float startX = rayStart(viewX, viewY, 0);
    const float startY = rayStart(viewX, viewY, 1);
    const float startZ = rayStart(viewX, viewY, 2);
    // Original behaviour: the vertex search writes into the view coordinates' slots, so without a vertex these stay
    // the view position, and the vertex stays unset when that isn't one.
    int32_t col = viewX;
    int32_t row = viewY;
    int32_t offsetX = 0;
    int32_t offsetY = 0;
    findNearestVertex(viewX, viewY, &col, &row, &offsetX, &offsetY);
    int32_t vx = 0;
    int32_t vy = 0;
    int32_t vz = 0;
    getVertex(col, row, &vx, &vy, &vz);
    // The plane is the vertex and the two neighbours on the side of the offset.
    int32_t ax = 0;
    int32_t ay = 0;
    int32_t az = 0;
    int32_t bx = 0;
    int32_t by = 0;
    int32_t bz = 0;
    const auto neighbour =
        [&](int32_t c, int32_t r, int32_t* nx, int32_t* ny, int32_t* nz, int32_t stepX, int32_t stepY)
    {
        if (!getVertex(c, r, nx, ny, nz))
        {
            *nx = vx + stepX;
            *ny = vy + stepY;
            *nz = vz;
        }
    };

    if (std::abs(offsetX) > std::abs(offsetY))
    {
        if (offsetX > 0)
        {
            neighbour(col, row - 1, &ax, &ay, &az, 0, -EDGE_STEP);
            neighbour(col + 1, row, &bx, &by, &bz, EDGE_STEP, 0);
        }
        else
        {
            neighbour(col - 1, row, &ax, &ay, &az, -EDGE_STEP, 0);
            neighbour(col, row + 1, &bx, &by, &bz, 0, EDGE_STEP);
        }
    }
    else if (offsetY > 0)
    {
        neighbour(col, row + 1, &ax, &ay, &az, 0, EDGE_STEP);
        neighbour(col + 1, row + 1, &bx, &by, &bz, EDGE_STEP, 0);
    }
    else
    {
        neighbour(col - 1, row, &ax, &ay, &az, -EDGE_STEP, 0);
        neighbour(col - 1, row - 1, &bx, &by, &bz, 0, -EDGE_STEP);
    }

    // The plane's normal and constant, in 32-bit arithmetic as the original (the products may wrap; the results fit).
    const auto wrap = [](int64_t value) { return static_cast<int32_t>(value); };
    const int32_t normalX = wrap(static_cast<int64_t>(vz - az) * by + static_cast<int64_t>(az - bz) * vy +
                                 static_cast<int64_t>(bz - vz) * ay);
    const int32_t normalY = wrap(static_cast<int64_t>(ax - bx) * vz + static_cast<int64_t>(bx - vx) * az +
                                 static_cast<int64_t>(vx - ax) * bz);
    const int32_t normalZ = wrap(static_cast<int64_t>(vy - ay) * bx + static_cast<int64_t>(ay - by) * vx +
                                 static_cast<int64_t>(by - vy) * ax);
    const int32_t constant =
        wrap(-(static_cast<int64_t>(wrap(static_cast<int64_t>(bz) * ay - static_cast<int64_t>(by) * az)) * vx +
               static_cast<int64_t>(wrap(static_cast<int64_t>(az) * vy - static_cast<int64_t>(vz) * ay)) * bx +
               static_cast<int64_t>(wrap(static_cast<int64_t>(by) * vz - static_cast<int64_t>(bz) * vy)) * ax));
    // In x87 extended precision, as the original.
    using X = X87Extended;
    const X numerator = X(constant) + X(startZ) * X(normalZ) + X(startY) * X(normalY) + X(startX) * X(normalX);
    const X denominator = (X(normalY) + X(normalX)) * X(VIEW_DIRECTION_XY) + X(normalZ) * X(VIEW_DIRECTION_Z);
    const X distance = (numerator / denominator).abs();
    const X alongXY = distance * X(VIEW_DIRECTION_XY);
    *x = static_cast<int32_t>((alongXY + X(startX)).truncate());
    *y = static_cast<int32_t>((alongXY + X(startY)).truncate());
    *z = static_cast<int32_t>((distance * X(VIEW_DIRECTION_Z) + X(startZ)).truncate());
}

bool EditorMap::getVertexView(int32_t col, int32_t row, int32_t* viewX, int32_t* viewY)
{
    int32_t x;
    int32_t y;
    int32_t z;

    if (!getVertex(col, row, &x, &y, &z))
    {
        return false;
    }

    mapToView(x, y, z, viewX, viewY);
    return true;
}

int32_t EditorMap::terrainHeight(int32_t x, int32_t y)
{
    int32_t col = x / tileWorldWidth;
    int32_t row = y / tileWorldHeight;
    const int32_t offsetX = x % tileWorldWidth;
    const int32_t offsetY = y % tileWorldHeight;
    // Original behaviour: a vertex outside the map leaves its values unset; the port's are 0.
    int32_t x0 = 0;
    int32_t y0 = 0;
    int32_t z0 = 0;
    int32_t x1 = 0;
    int32_t y1 = 0;
    int32_t z1 = 0;
    int32_t x2 = 0;
    int32_t y2 = 0;
    int32_t z2 = 0;
    getVertex(col, row, &x0, &y0, &z0);

    if (offsetX > offsetY)
    {
        col++;
        getVertex(col, row, &x1, &y1, &z1);
        row++;
    }
    else
    {
        row++;
        getVertex(col + 1, row, &x1, &y1, &z1);
    }

    getVertex(col, row, &x2, &y2, &z2);
    // The plane through the three vertices, in 32-bit arithmetic as the original (the products may wrap).
    const auto wrap = [](int64_t value) { return static_cast<int32_t>(value); };
    const auto mul = [&](int32_t a, int32_t b) { return wrap(static_cast<int64_t>(a) * b); };
    const int32_t constant =
        wrap(-(static_cast<int64_t>(mul(x0, wrap(static_cast<int64_t>(mul(y1, z2)) - mul(y2, z1)))) +
               mul(x2, wrap(static_cast<int64_t>(mul(z1, y0)) - mul(z0, y1))) +
               mul(x1, wrap(static_cast<int64_t>(mul(y2, z0)) - mul(z2, y0)))));
    const int32_t normalY = wrap(static_cast<int64_t>(mul(x1 - x2, z0)) + mul(x2 - x0, z1) + mul(x0 - x1, z2));
    const int32_t normalX = wrap(static_cast<int64_t>(mul(z2 - z0, y1)) + mul(z0 - z1, y2) + mul(z1 - z2, y0));
    const int32_t normalZ = wrap(static_cast<int64_t>(mul(y1 - y2, x0)) + mul(y0 - y1, x2) + mul(y2 - y0, x1));

    if (normalZ == 0)
    {
        // The original divides by zero: the masked x87 gives infinity or NaN, which __ftol turns into the integer
        // indefinite, whose low word is 0.
        return 0;
    }

    using X = X87Extended;
    const X numerator = X(constant) + X(normalY) * X(y) + X(normalX) * X(x);
    return static_cast<int32_t>((numerator / (X(0) - X(normalZ))).truncate());
}

bool EditorMap::drawTerrain(const POINT& origin, uint8_t* buffer, int32_t width, int32_t height, bool gridlines,
                            int32_t zoom)
{
    const uint8_t* amber = editorPalette->amberTint;
    const uint8_t* brighter = editorPalette->brighter;
    std::fill(visibleTiles.begin(), visibleTiles.end(), 0);
    int32_t firstCol = 0x7fffffff;
    int32_t firstRow = 0x7fffffff;
    int32_t lastCol = -1;
    int32_t lastRow = -1;
    updateVertexViews();
    const auto viewOf = [this](int32_t col, int32_t row) -> const VertexView&
    { return vertexViews[static_cast<size_t>(col) * (maxCol + 1) + row]; };

    const int32_t outline = gridlines ? gridLineColor : VFX_NO_OUTLINE;
    EditorTile* tile = tiles.data();

    for (int32_t row = 0; row < maxCol; row++)
    {
        const int32_t rowBits = row * MAP_VISIBLE_ROW;

        for (int32_t col = 0; col < maxRow; col++, tile++)
        {
            const VertexView& view = viewOf(col, row);
            const int32_t region = regionOf(col, row);
            const uint8_t* xlat = tile->highlighted ? brighter : (region != REGION_INSIDE ? amber : nullptr);
            const int32_t x = view.x - origin.x;
            const int32_t y = view.y - origin.y;
            const uint32_t drawn =
                tile->drawArt(buffer, width, height, x, y, xlat, tile->selected ? selectedTileColor : outline, zoom);

            if (tile->overlay != nullptr)
            {
                tile->overlay->draw(buffer, width, height, x + 3, y - 3, xlat, zoom);
            }

            if (drawn != VFX_TILE_OUTSIDE)
            {
                const int32_t bit = rowBits + col;
                visibleTiles[static_cast<size_t>(bit >> 3)] |= 1u << (bit & 7);
                firstCol = (std::min)(firstCol, col);
                firstRow = (std::min)(firstRow, row);
                lastCol = (std::max)(lastCol, col);
                lastRow = (std::max)(lastRow, row);
            }
        }
    }

    // The selected tiles again, over their neighbours. Original behaviour (EB-052): the last drawn row and column are
    // left out.
    for (int32_t row = firstRow; row < lastRow; row++)
    {
        for (int32_t col = firstCol; col < lastCol; col++)
        {
            EditorTile* selected = getTile(col, row);

            if (!selected->selected)
            {
                continue;
            }

            const uint8_t* xlat = selected->highlighted ? brighter : nullptr;
            const VertexView& view = viewOf(col, row);
            const int32_t x = view.x - origin.x;
            const int32_t y = view.y - origin.y;
            selected->drawArt(buffer, width, height, x, y, xlat, selectedTileColor, zoom);

            if (selected->overlay != nullptr)
            {
                selected->overlay->draw(buffer, width, height, x + 3, y - 3, xlat, zoom);
            }
        }
    }

    // The objects whose cell, or a cell 8 up-left or down-right of it, lies on a drawn tile.
    const float halfCell =
        (X87Extended(tileWorldWidth) / X87Extended(MAP_CELLS_PER_TILE) * X87Extended(HALF)).toFloat();

    // Returns whether the object was drawn.
    const auto drawObject = [&](EditorObject& object)
    {
        const int32_t col = object.cellCol;
        const int32_t row = object.cellRow;
        const auto tileIndex = [](int32_t r, int32_t c)
        { return r / MAP_CELLS_PER_TILE * MAP_VISIBLE_ROW + c / MAP_CELLS_PER_TILE; };

        if (!isTileDrawn(visibleTiles, tileIndex(row - OBJECT_TILE_REACH, col - OBJECT_TILE_REACH)) &&
            !isTileDrawn(visibleTiles, tileIndex(row + OBJECT_TILE_REACH, col + OBJECT_TILE_REACH)) &&
            !isTileDrawn(visibleTiles, tileIndex(row, col)))
        {
            return false;
        }

        using X = X87Extended;
        const auto centre = [&](int32_t cell)
        { return static_cast<int32_t>(((X(cell) + X(cell) + X(CELL_CENTRE)) * X(halfCell)).truncate()); };

        const int32_t x = centre(col);
        const int32_t y = centre(row);
        int32_t objectViewX;
        int32_t objectViewY;
        mapToView(x, y, terrainHeight(x, y), &objectViewX, &objectViewY);
        object.draw(buffer, width, height, objectViewX - origin.x, objectViewY - origin.y, zoom);
        return true;
    };

    for (EditorObject* object : dropZones)
    {
        drawObject(*object);
    }

    for (EditorObject* object : objects)
    {
        drawObject(*object);
    }

    for (EditorObject* object : movers)
    {
        if (drawObject(*object))
        {
            static_cast<MoverObject*>(object)->brain->drawParameters(*this, origin, buffer, width, height, zoom);
        }
    }

    for (Objective* objective : objectives)
    {
        objective->draw(*this, origin, buffer, width, height, zoom);
    }

    return true;
}

RECT EditorMap::objectBox(const EditorObject& object, int32_t zoom, int32_t margin)
{
    int32_t bounds[4];
    boxBounds(object, zoom, margin, bounds);
    int32_t x;
    int32_t y;
    boxCentre(object.cellCol, object.cellRow, &x, &y);
    int32_t viewX;
    int32_t viewY;
    mapToView(x, y, terrainHeight(x, y), &viewX, &viewY);
    return {bounds[0] + viewX, bounds[1] + viewY, bounds[2] + viewX, bounds[3] + viewY};
}

RECT EditorMap::tileBox(int32_t col, int32_t row, int32_t zoom, int32_t margin)
{
    const int32_t left = col / MAP_CELLS_PER_TILE * tileWorldWidth;
    const int32_t top = row / MAP_CELLS_PER_TILE * tileWorldHeight;
    const int32_t height = terrainHeight(left + tileWorldWidth / 2, top + tileWorldHeight / 2);
    RECT box = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};

    for (const POINT corner : {POINT{left, top}, POINT{left + tileWorldWidth, top}, POINT{left, top + tileWorldHeight},
                               POINT{left + tileWorldWidth, top + tileWorldHeight}})
    {
        int32_t viewX = 0;
        int32_t viewY = 0;
        mapToView(corner.x, corner.y, height, &viewX, &viewY);
        const POINT view = {viewX, viewY};
        box.left = (std::min)(box.left, view.x);
        box.top = (std::min)(box.top, view.y);
        box.right = (std::max)(box.right, view.x);
        box.bottom = (std::max)(box.bottom, view.y);
    }

    const int32_t out = margin >> zoom;
    InflateRect(&box, out, out);
    return box;
}

bool EditorMap::addMark(MapMarker* marker, int32_t x, int32_t y)
{
    for (const MapMark& mark : marks)
    {
        if (mark.marker == marker && mark.x == x && mark.y == y)
        {
            return false;
        }
    }

    marks.push_back({x, y, marker});
    return true;
}

bool EditorMap::clearMarks()
{
    // The original deletes a marker once per mark; one marked at several places is deleted once here.
    std::vector<MapMarker*> markers;

    for (const MapMark& mark : marks)
    {
        if (std::find(markers.begin(), markers.end(), mark.marker) == markers.end())
        {
            markers.push_back(mark.marker);
        }
    }

    for (MapMarker* marker : markers)
    {
        delete marker;
    }

    marks.clear();
    return true;
}

bool EditorMap::removeMark(MapMarker* marker, int32_t x, int32_t y)
{
    const size_t count = marks.size();

    if (x == MARK_ANYWHERE || y == MARK_ANYWHERE)
    {
        marks.remove_if([&](const MapMark& mark) { return mark.marker == marker; });
    }
    else
    {
        // The marker isn't compared here: every mark at the position goes.
        marks.remove_if([&](const MapMark& mark) { return mark.x == x && mark.y == y; });
    }

    return marks.size() != count;
}

bool EditorMap::canPlace(const EditorObject& object)
{
    const int32_t col = object.cellCol;
    const int32_t row = object.cellRow;

    if (!isCellInGrid(col, row))
    {
        return true;
    }

    // EB-146 fixed: the original refuses a cell another object's edge covers as well, though the game has any number of
    // objects there: a map opened lost what stood on one (a turret or unit by a turned gate control), and an area's flag
    // wasn't placed.
    // Port: the original also refuses a cell with a mech or vehicle one down-right. The tools keep off that cell
    // themselves (footprintFree); here it would only lose what is turned, or brought back by an undo.
    // EB-147 fixed: an area's flag shares its cell with what stands there. In the original the area had no flag, or kept
    // the building there from being placed again once turned.
    if (isAreaFlag(object.id))
    {
        return areaFlagAt(col, row) == nullptr;
    }

    const EditorObject* there = objectAtCell(col, row);
    return there == nullptr || there->cellCol != col || there->cellRow != row || isAreaFlag(there->id);
}

bool EditorMap::isCellInGrid(int32_t col, int32_t row) const
{
    return col >= 0 && col < maxRow * MAP_CELLS_PER_TILE && row >= 0 && row < maxCol * MAP_CELLS_PER_TILE;
}

void EditorMap::insertSorted(std::list<EditorObject*>& list, EditorObject* object, bool inOrder)
{
    const auto isAfter = [object](const EditorObject* other)
    {
        return object->cellRow < other->cellRow ||
               (other->cellRow == object->cellRow && object->cellCol < other->cellCol);
    };

    // Port: in a list in order, the same place is found from the end: a map's objects are read in nearly that order, and
    // from the start each was compared with every one before it.
    if (inOrder)
    {
        auto place = list.end();

        while (place != list.begin() && isAfter(*std::prev(place)))
        {
            --place;
        }

        list.insert(place, object);
        return;
    }

    list.insert(std::find_if(list.begin(), list.end(), isAfter), object);
}

void EditorMap::insertSorted(std::list<EditorObject*>& list, std::vector<EditorObject*> group)
{
    const auto isBefore = [](const EditorObject* one, const EditorObject* other)
    { return std::tie(one->cellRow, one->cellCol) < std::tie(other->cellRow, other->cellCol); };

    std::ranges::stable_sort(group, isBefore);
    auto next = group.begin();

    for (auto place = list.begin(); place != list.end() && next != group.end(); ++place)
    {
        for (; next != group.end() && isBefore(*next, *place); ++next)
        {
            list.insert(place, *next);
        }
    }

    list.insert(list.end(), next, group.end());
}

bool EditorMap::takeCells(EditorObject& object)
{
    if (!canPlace(object))
    {
        return false;
    }

    setFootprintCells(object.id, object.cellCol, object.cellRow, &object);

    if (objectIdClass(object.id) == OBJECT_CLASS_TURRET)
    {
        turretCount++;
    }

    return true;
}

bool EditorMap::addMover(MoverObject* mover)
{
    if (!takeCells(*mover))
    {
        return false;
    }

    insertSorted(movers, mover);
    return true;
}

bool EditorMap::addMoverNear(MoverObject& mover)
{
    constexpr int32_t Furthest = 8;
    const MCMapCell at{.Col = mover.cellCol, .Row = mover.cellRow};
    std::vector<MCMapCell> cells;

    for (int32_t col = -Furthest; col <= Furthest; col++)
    {
        for (int32_t row = -Furthest; row <= Furthest; row++)
        {
            cells.push_back({.Col = col, .Row = row});
        }
    }

    std::ranges::stable_sort(cells, {},
                             [](const MCMapCell& cell) { return cell.Col * cell.Col + cell.Row * cell.Row; });
    return std::ranges::any_of(cells,
                               [&](const MCMapCell& cell)
                               {
                                   mover.cellCol = at.Col + cell.Col;
                                   mover.cellRow = at.Row + cell.Row;
                                   return isCellInGrid(mover.cellCol, mover.cellRow) && addMover(&mover);
                               });
}

MCUnitShift EditorMap::shiftOf(const MoverObject& mover, int32_t x, int32_t y, int32_t rotation) const
{
    int32_t col = 0;
    int32_t row = 0;
    worldToCell(x, y, &col, &row);

    if (!isCellInGrid(col, row))
    {
        return {};
    }

    int32_t middleX = 0;
    int32_t middleY = 0;
    cellToWorld(mover.cellCol, mover.cellRow, &middleX, &middleY);
    // From a stranger's file: any numbers.
    const int64_t shiftX = static_cast<int64_t>(x) - middleX;
    const int64_t shiftY = static_cast<int64_t>(y) - middleY;

    if (std::abs(shiftX) > MCMissionLimit::Shift || std::abs(shiftY) > MCMissionLimit::Shift)
    {
        return {};
    }

    constexpr int32_t WholeTurn = MoverObject::WHOLE_TURN;
    const int32_t turned = (rotation % WholeTurn + WholeTurn) % WholeTurn;
    return {.X = static_cast<int32_t>(shiftX),
            .Y = static_cast<int32_t>(shiftY),
            .Rotation = turned - MoverObject::facingOf(rotation)};
}

bool EditorMap::addObject(EditorObject* object, bool reading)
{
    if (!takeCells(*object))
    {
        return false;
    }

    if (objectIdClass(object->id) == OBJECT_CLASS_DROPZONE)
    {
        dropZones.push_back(object);
    }
    else
    {
        insertSorted(objects, object, reading);
    }

    return true;
}

void EditorMap::addToLists(const std::vector<EditorObject*>& group, const std::vector<size_t>& places)
{
    for (std::list<EditorObject*>* list : {&objects, &movers, &dropZones})
    {
        std::vector<EditorObject*> own;
        auto next = list->begin();
        size_t at = 0;

        for (size_t i = 0; i < group.size(); i++)
        {
            if (&listOf(*group[i]) != list)
            {
                continue;
            }

            if (i >= places.size())
            {
                own.push_back(group[i]);
                continue;
            }

            for (; at < places[i] && next != list->end(); at++)
            {
                ++next;
            }

            next = list->insert(next, group[i]);
        }

        if (list == &dropZones)
        {
            list->insert(list->end(), own.begin(), own.end());
        }
        else
        {
            insertSorted(*list, std::move(own));
        }
    }
}

bool EditorMap::readElevations(CArchive& archive)
{
    const uint8_t newTexture = TileLibrary::getDefaultTexture();
    // The paved tiles, whose corner textures come from their neighbours once all are read.
    std::list<std::pair<int32_t, int32_t>> pavedTiles;
    const auto blocks = static_cast<int32_t>(static_cast<uint32_t>(maxRow) / ELV_BLOCK_DIVISOR);
    // Original behaviour: a tile whose shape isn't found keeps the textures and heights the last one left here.
    uint8_t textures[4] = {};
    uint8_t heights[4] = {};

    for (int32_t blockRow = 0; blockRow < blocks; blockRow++)
    {
        for (int32_t blockCol = 0; blockCol < blocks; blockCol++)
        {
            for (int32_t r = 0; r < MAP_BLOCK_TILES; r++)
            {
                const int32_t row = blockRow * MAP_BLOCK_TILES + r;
                int32_t col = blockCol * MAP_BLOCK_TILES;

                for (int32_t i = 0; i < MAP_BLOCK_TILES; i++, col++)
                {
                    BYTE elevationByte;
                    BYTE unused;
                    WORD skipped;
                    WORD tileWord;
                    WORD overlayWord;
                    archive >> elevationByte >> unused >> skipped >> tileWord >> overlayWord;
                    auto elevation = static_cast<uint8_t>(elevationByte - 1);
                    EditorTile* tile = getTile(col, row);
                    EditorTile* upLeft = getTile(col - 1, row - 1);
                    EditorTile* up = getTile(col, row - 1);
                    EditorTile* left = getTile(col - 1, row);

                    if (upLeft != nullptr)
                    {
                        upLeft->elevations[3] = elevation;
                    }

                    if (left != nullptr)
                    {
                        left->elevations[1] = elevation;
                    }

                    if (up != nullptr)
                    {
                        up->elevations[2] = elevation;
                    }

                    if (tile == nullptr)
                    {
                        continue;
                    }

                    const auto tileId = static_cast<int16_t>(tileWord);
                    tileLibrary->getTileShape(tileId, textures, heights);
                    elevation = static_cast<uint8_t>(elevation - heights[0]);

                    if (!isPavedTexture(textures[0]))
                    {
                        for (int32_t corner = 0; corner < 4; corner++)
                        {
                            tile->textures[corner] = textures[corner] == TEXTURE_RUFF
                                                         ? static_cast<uint8_t>(TEXTURE_GRASS)
                                                         : textures[corner];
                        }
                    }
                    else
                    {
                        if (textures[0] == TEXTURE_CONC)
                        {
                            tile->concIndex = 0;
                        }
                        else if (textures[0] == TEXTURE_CROP)
                        {
                            tile->cropIndex = 0;
                        }

                        // At the front: the second pass walks them last read first.
                        pavedTiles.emplace_front(col, row);
                        uint8_t corner1 = newTexture;
                        uint8_t corner0 = newTexture;

                        if (upLeft != nullptr)
                        {
                            neighbourTextures(*upLeft, textures);

                            if (!isPavedTexture(textures[3]))
                            {
                                corner1 = textures[3];
                            }

                            if (!isPavedTexture(textures[2]))
                            {
                                corner0 = textures[2];
                            }

                            if (corner1 == TEXTURE_RUFF)
                            {
                                corner1 = TEXTURE_GRASS;
                            }

                            if (corner0 == TEXTURE_RUFF)
                            {
                                corner0 = TEXTURE_GRASS;
                            }
                        }

                        tile->textures[1] = corner1;
                        tile->textures[0] = corner0;
                        uint8_t corner2 = newTexture;

                        if (left != nullptr)
                        {
                            neighbourTextures(*left, textures);

                            if (!isPavedTexture(textures[1]))
                            {
                                corner2 = textures[1];
                            }
                        }

                        tile->textures[2] = corner2;
                    }

                    for (int32_t corner = 0; corner < 4; corner++)
                    {
                        tile->elevations[corner] = heights[corner] + elevation;
                    }

                    tile->tileId = tileId;
                    std::fill(std::begin(tile->zoomArt), std::end(tile->zoomArt), nullptr);
                    const auto overlayId = static_cast<int16_t>(overlayWord);

                    if (overlayId != ELV_NO_OVERLAY)
                    {
                        int32_t kinds[4];
                        bool damaged = false;

                        if (tileLibrary->findOverlay(overlayId, kinds, &damaged))
                        {
                            tile->overlay = new MapOverlay(kinds, overlayId, damaged);
                        }
                        else if (tileLibrary->hasArt(overlayId))
                        {
                            // EB-210 fixed: the original drops one that its list of tiles has no kinds for, as where a dirt
                            // road ends at a paved one: a saved map had a gap there. It stays, of no kind on any corner.
                            std::ranges::fill(kinds, static_cast<int32_t>(OVERLAY_NONE));
                            tile->overlay = new MapOverlay(kinds, overlayId, false);
                        }
                    }

                    for (uint8_t& texture : tile->textures)
                    {
                        if (texture == TEXTURE_RUFF)
                        {
                            texture = TEXTURE_GRASS;
                        }
                    }
                }
            }
        }
    }

    for (const auto& [col, row] : pavedTiles)
    {
        EditorTile* tile = getTile(col, row);
        const EditorTile* below = getTile(col, row + 1);
        const EditorTile* right = getTile(col + 1, row);

        if (below != nullptr)
        {
            neighbourTextures(*below, textures);
            tile->textures[2] = textures[0];
            tile->textures[3] = textures[1];
        }
        else
        {
            tile->textures[3] = newTexture;
        }

        if (right != nullptr)
        {
            neighbourTextures(*right, textures);
            tile->textures[1] = textures[0];
            tile->textures[3] = textures[2];
        }
    }

    return true;
}

bool EditorMap::readObjects(int32_t count, int32_t blocksPerRow, CArchive& archive)
{
    const int32_t savedWidth = tileWorldWidth;
    const int32_t savedHeight = tileWorldHeight;
    tileWorldWidth = OBJECT_TILE_WIDTH;
    tileWorldHeight = OBJECT_TILE_WIDTH;

    // Port: the vertices' view positions looked through once for every object's search (findNearestVertex), however the
    // reading ends.
    struct HeldVertexViews
    {
        EditorMap& map;

        explicit HeldVertexViews(EditorMap& owner) : map(owner)
        {
            map.updateVertexViews();
            map.holdsVertexViews = true;
        }

        ~HeldVertexViews() { map.holdsVertexViews = false; }

        HeldVertexViews(const HeldVertexViews&) = delete;
        HeldVertexViews& operator=(const HeldVertexViews&) = delete;
    } const heldWhileReading(*this);
    const X87Extended halfCell = X87Extended(OBJECT_TILE_WIDTH) / X87Extended(MAP_CELLS_PER_TILE * 2);
    const float cellSize = (halfCell + halfCell).toFloat();
    // Original behaviour: the result is only ever set false; it stays uninitialized otherwise.
    bool result = true;
    // Original behaviour: an object on a vertex outside the map keeps the view position of the one before.
    int32_t vertexViewX = 0;
    int32_t vertexViewY = 0;

    for (int32_t i = 0; i < count; i++)
    {
        int16_t objectNum;
        int16_t offsetX;
        int16_t offsetY;
        int16_t vertex;
        int16_t block;
        BYTE damage;
        archive >> objectNum >> offsetX >> offsetY >> vertex >> block >> damage;
        const uint32_t id = objectIdOfFitId(objectNum);
        const int32_t vertexCol = vertex % MAP_BLOCK_TILES + block % blocksPerRow * MAP_BLOCK_TILES;
        const int32_t vertexRow = vertex / MAP_BLOCK_TILES + block / blocksPerRow * MAP_BLOCK_TILES;
        int32_t x;
        int32_t y;
        int32_t z;

        if (getVertex(vertexCol, vertexRow, &x, &y, &z))
        {
            mapToView(x, y, z, &vertexViewX, &vertexViewY);
        }

        viewToMap(vertexViewX + offsetX, vertexViewY + offsetY, &x, &y, &z);
        const auto cellCol = static_cast<int32_t>((X87Extended(x) / X87Extended(cellSize)).truncate());
        const auto cellRow = static_cast<int32_t>((X87Extended(y) / X87Extended(cellSize)).truncate());
        const bool unknown = id == NO_OBJECT_ID;
        // A block or a vertex that no map has, which a damaged file can hold, isn't kept: a save goes by the blocks.
        const bool isPlaced = block >= 0 && block < blocksPerRow * blocksPerRow && vertex >= 0 &&
                              vertex < MAP_BLOCK_TILES * MAP_BLOCK_TILES;
        // One off the map, which a damaged file can hold, stopped the save at its block: the objects after it were lost.
        const bool onMap = cellCol >= 0 && cellCol < (maxRow + 1) * MAP_CELLS_PER_TILE && cellRow >= 0 &&
                           cellRow < (maxCol + 1) * MAP_CELLS_PER_TILE;

        if (!unknown && onMap)
        {
            // The original leaves an object that can't be placed allocated; the port frees it.
            auto object = std::make_unique<StaticObject>((damage & OBJECT_LOOK_MASK) | id, cellCol, cellRow, 0);
            // EB-209 fixed: the original leaves this out and writes 10, none, for every building: a map of the game's own
            // lost the aprons and tracks round its hangars.
            object->groundTile = damage >> OBJECT_GROUND_TILE_SHIFT;

            if (addObject(object.get(), true))
            {
                if (!isMatchMap() && isPlaced)
                {
                    filePlaces.insert_or_assign(placedObject(*object),
                                                FilePlace{.block = block,
                                                          .vertex = vertex,
                                                          .offsetX = offsetX,
                                                          .offsetY = offsetY,
                                                          .heights = heightsBy(cellCol, cellRow, block, vertex)});
                }

                object.release();
                numbersInFile.add(objectNum, block, vertex, std::pair(cellCol, cellRow));
                continue;
            }
        }

        numbersInFile.add(objectNum, block, vertex, std::nullopt);

        // EB-144 fixed: the original drops both kinds without a word, so a map saved again lost them (108 of the 1946
        // objects of the match map Starbase).
        result = result && !unknown;

        if (isPlaced)
        {
            keptObjects.push_back({.fitId = objectNum,
                                   .offsetX = offsetX,
                                   .offsetY = offsetY,
                                   .block = block,
                                   .vertex = vertex,
                                   .flags = damage,
                                   .id = unknown ? std::nullopt : std::optional(id),
                                   .cellCol = cellCol,
                                   .cellRow = cellRow,
                                   .over = std::nullopt,
                                   .first = objectStandingAt(cellCol, cellRow) == nullptr});
        }
    }

    std::ranges::stable_sort(keptObjects, {},
                             [](const KeptObject& kept) { return std::tuple(kept.block, kept.cellRow, kept.cellCol); });

    for (KeptObject& kept : keptObjects)
    {
        kept.over = coverAt(kept.cellCol, kept.cellRow);
    }

    tileWorldHeight = savedHeight;
    tileWorldWidth = savedWidth;
    return result;
}

uint8_t EditorMap::sizeStep() const
{
    // EB-168 (fixed): the original gave every map past the smallest 1, so a 240-tile map saved by the editor got a
    // 180-tile one's collision grid (36 cells a side where the game's own have 48).
    return maxRow >= LARGEST_MAP_ROWS ? 2 : maxRow >= LARGE_MAP_ROWS ? 1 : 0;
}

SingleMap::SingleMap(int32_t maxRow, int32_t maxCol) : EditorMap(maxRow, maxCol)
{
}

int32_t SingleMap::maxTurrets()
{
    return SINGLE_MAX_TURRETS;
}

int32_t SingleMap::maxDropZones()
{
    return SINGLE_MAX_DROP_ZONES;
}

int32_t SingleMap::maxPlayers()
{
    return SINGLE_MAX_PLAYERS;
}

MissionSettings SingleMap::settings() const
{
    return {artillerySmall, artilleryLarge,   artillerySensor, artilleryCamera,
            timeLimit,      playerForceLimit, resourcePoints,  noUller};
}

void SingleMap::setSettings(const MissionSettings& settings)
{
    artillerySmall = settings.artillerySmall;
    artilleryLarge = settings.artilleryLarge;
    artillerySensor = settings.artillerySensor;
    artilleryCamera = settings.artilleryCamera;
    timeLimit = settings.timeLimit;
    playerForceLimit = settings.playerForceLimit;
    resourcePoints = settings.resourcePoints;
    noUller = settings.noUller;
}

EditorObject* EditorMap::objectAtCell(int32_t col, int32_t row) const
{
    if (!isCellInGrid(col, row))
    {
        return nullptr;
    }

    return cellGrid[static_cast<size_t>(maxRow * MAP_CELLS_PER_TILE * row + col)];
}

EditorObject* EditorMap::objectStandingAt(int32_t col, int32_t row) const
{
    const auto standsThere = [&](const EditorObject* object)
    { return object->cellCol == col && object->cellRow == row && isTerrainObject(*object); };

    // An object's own cell is its own in the grid (setFootprintCells). One off the grid is only in the list.
    if (isCellInGrid(col, row))
    {
        EditorObject* object = objectAtCell(col, row);
        return object != nullptr && standsThere(object) ? object : nullptr;
    }

    const auto found = std::ranges::find_if(objects, standsThere);
    return found != objects.end() ? *found : nullptr;
}

EditorObject* EditorMap::areaFlagAt(int32_t col, int32_t row) const
{
    const auto found =
        std::ranges::find_if(objects, [&](const EditorObject* object)
                             { return object->cellCol == col && object->cellRow == row && isAreaFlag(object->id); });
    return found != objects.end() ? *found : nullptr;
}

void EditorMap::addAreaFlag(int32_t col, int32_t row)
{
    auto flag = std::make_unique<StaticObject>(flagObjectId(), col, row, 0);

    if (addObject(flag.get()))
    {
        // The map's now.
        static_cast<void>(flag.release());
    }
}

std::optional<EditorMap::Cover> EditorMap::coverAt(int32_t col, int32_t row) const
{
    const EditorObject* object = objectStandingAt(col, row);

    if (object == nullptr)
    {
        object = objectAtCell(col, row);
    }

    if (object == nullptr || !isTerrainObject(*object))
    {
        return std::nullopt;
    }

    return Cover{.group = objectIdGroup(object->id),
                 .type = objectIdType(object->id),
                 .cellCol = object->cellCol,
                 .cellRow = object->cellRow};
}

bool EditorMap::isStillThere(const KeptObject& kept) const
{
    if (!kept.over.has_value())
    {
        return !coverAt(kept.cellCol, kept.cellRow).has_value();
    }

    // The grid can't say: a cell two footprints cover is the last one's, and nobody's once either goes.
    const EditorObject* over = objectStandingAt(kept.over->cellCol, kept.over->cellRow);
    const EditorObject* own = objectStandingAt(kept.cellCol, kept.cellRow);
    return over != nullptr && objectIdGroup(over->id) == kept.over->group &&
           objectIdType(over->id) == kept.over->type && (own == nullptr || own == over);
}

int32_t EditorMap::keptNumbers(int32_t block, int32_t vertex, const EditorObject* object) const
{
    return static_cast<int32_t>(std::ranges::count_if(keptObjects,
                                                      [&](const KeptObject& kept)
                                                      {
                                                          return kept.block == block && kept.vertex == vertex &&
                                                                 !MCIsPassedOverOnMap(kept.fitId) &&
                                                                 (object == nullptr || isBefore(kept, *object)) &&
                                                                 isStillThere(kept);
                                                      }));
}

bool EditorMap::isBefore(const KeptObject& kept, const EditorObject& object)
{
    const std::pair cell(kept.cellRow, kept.cellCol);
    const std::pair objectCell(object.cellRow, object.cellCol);
    return cell < objectCell || (cell == objectCell && kept.first);
}

EditorObject* EditorMap::objectAt(int32_t col, int32_t row)
{
    if (!isCellInGrid(col, row))
    {
        return nullptr;
    }

    if (EditorObject* object = objectAtCell(col, row); object != nullptr)
    {
        return object;
    }

    EditorObject* below = objectAtCell(col + 1, row + 1);
    return below != nullptr && isMoverClass(objectIdClass(below->id)) ? below : nullptr;
}

EditorObject* EditorMap::moverAt(int32_t col, int32_t row)
{
    EditorObject* object = objectAt(col, row);
    return object != nullptr && isMoverClass(objectIdClass(object->id)) ? object : nullptr;
}

MCMapCell EditorMap::cellFrom(const MCMapCell& at, const MCUnitShift& shift) const
{
    if (shift == MCUnitShift{})
    {
        return at;
    }

    int32_t x = 0;
    int32_t y = 0;
    MCMapCell cell;
    cellToWorld(at.Col, at.Row, &x, &y);
    worldToCell(x + shift.X, y + shift.Y, &cell.Col, &cell.Row);
    return cell;
}

const MoverObject* EditorMap::moverNumbered(int32_t side, int32_t forceGroup, int32_t role) const
{
    for (const EditorObject* const object : movers)
    {
        const auto& mover = static_cast<const MoverObject&>(*object);

        if (mover.side == side && mover.forceGroup == forceGroup && mover.role == role)
        {
            return &mover;
        }
    }

    return nullptr;
}

void EditorMap::blockVertex(const EditorObject& object, int32_t* block, int32_t* vertex) const
{
    if (const std::optional<FilePlace> place = filePlaceOf(object); place.has_value())
    {
        *block = place->block;
        *vertex = place->vertex;
        return;
    }

    tileBlockVertex(object.cellCol / MAP_CELLS_PER_TILE, object.cellRow / MAP_CELLS_PER_TILE, block, vertex);
}

EditorMap::PlacedObject EditorMap::placedObject(const EditorObject& object)
{
    return {object.cellCol, object.cellRow, objectIdGroup(object.id), objectIdType(object.id)};
}

std::array<int32_t, 5> EditorMap::heightsBy(int32_t cellCol, int32_t cellRow, int32_t block, int32_t vertex) const
{
    const int32_t col = cellCol / MAP_CELLS_PER_TILE;
    const int32_t row = cellRow / MAP_CELLS_PER_TILE;
    const auto blocksPerRow = static_cast<int32_t>(static_cast<uint32_t>(maxRow + 1) / MAP_BLOCK_TILES);
    return {vertexElevation(col, row), vertexElevation(col + 1, row), vertexElevation(col, row + 1),
            vertexElevation(col + 1, row + 1),
            vertexElevation(vertex % MAP_BLOCK_TILES + block % blocksPerRow * MAP_BLOCK_TILES,
                            vertex / MAP_BLOCK_TILES + block / blocksPerRow * MAP_BLOCK_TILES)};
}

std::optional<EditorMap::FilePlace> EditorMap::filePlaceOf(const EditorObject& object) const
{
    const auto place = filePlaces.find(placedObject(object));

    if (place == filePlaces.end() ||
        place->second.heights != heightsBy(object.cellCol, object.cellRow, place->second.block, place->second.vertex))
    {
        return std::nullopt;
    }

    return place->second;
}

int32_t EditorMap::wallAtCell(int32_t col, int32_t row)
{
    if (!isCellInGrid(col, row))
    {
        return OVERLAY_NONE;
    }

    const EditorTile* tile = getTile(col / MAP_CELLS_PER_TILE, row / MAP_CELLS_PER_TILE);
    const MapOverlay* overlay = tile != nullptr ? tile->overlay : nullptr;
    return overlay == nullptr ? OVERLAY_NONE : standingWallKind(*overlay);
}

int32_t EditorMap::standingWallKind(const MapOverlay& overlay)
{
    return overlay.damaged ? OVERLAY_NONE : wallKind(overlay);
}

int32_t EditorMap::wallKind(const MapOverlay& overlay)
{
    if (!overlay.isBuilding())
    {
        return OVERLAY_NONE;
    }

    // The game makes the building its first corner's kind (EditorMap::writeBuildings).
    const auto* const kind = std::ranges::find_if(overlay.kinds, [](int32_t corner) { return corner != OVERLAY_NONE; });

    if (kind == std::end(overlay.kinds))
    {
        return OVERLAY_NONE;
    }

    switch (*kind)
    {
        case OVERLAY_WALL:
        case OVERLAY_LIGHT_WALL:
        case OVERLAY_HEAVY_WALL:
        case OVERLAY_BRIDGE:
        case OVERLAY_RAIL_BRIDGE:
            return *kind;
        default:
            return OVERLAY_NONE;
    }
}

int32_t EditorMap::wallPartId(int32_t col, int32_t row) const
{
    const int32_t tileCol = col / MAP_CELLS_PER_TILE;
    const int32_t tileRow = row / MAP_CELLS_PER_TILE;
    int32_t block = 0;
    int32_t vertex = 0;
    tileBlockVertex(tileCol, tileRow, &block, &vertex);
    const auto onTile =
        std::ranges::count_if(objects,
                              [&](const EditorObject* object)
                              {
                                  int32_t objectBlock = 0;
                                  int32_t objectVertex = 0;
                                  blockVertex(*object, &objectBlock, &objectVertex);
                                  return objectBlock == block && objectVertex == vertex && takesNumber(*object);
                              });
    return MCStructurePartId(block, vertex, static_cast<int32_t>(onTile) + keptNumbers(block, vertex, nullptr));
}

void EditorMap::tileBlockVertex(int32_t tileCol, int32_t tileRow, int32_t* block, int32_t* vertex) const
{
    const int32_t blockCol = tileCol / MAP_BLOCK_TILES;
    const int32_t blockRow = tileRow / MAP_BLOCK_TILES;
    const auto blocksPerRow = static_cast<int32_t>(static_cast<uint32_t>(maxRow + 1) / MAP_BLOCK_TILES);
    *block = blocksPerRow * blockRow + blockCol;
    *vertex = (tileRow - MAP_BLOCK_TILES * blockRow - blockCol) * MAP_BLOCK_TILES + tileCol;
}

void EditorMap::structureIndex(const EditorObject& object, int32_t* block, int32_t* vertex, int32_t* number) const
{
    blockVertex(object, block, vertex);
    *number = keptNumbers(*block, *vertex, &object);

    for (const EditorObject* other : objects)
    {
        int32_t otherBlock;
        int32_t otherVertex;
        blockVertex(*other, &otherBlock, &otherVertex);

        if (otherBlock == *block && otherVertex == *vertex)
        {
            if (other == &object)
            {
                *number = (std::min)(*number, MCStructurePartIdsPerTile - 1);
                return;
            }

            // EB-142 fixed: the original counts the mines too, which the game passes over, so an order on a building
            // with a mine before it on its tile went to another number.
            *number += takesNumber(*other) ? 1 : 0;
        }
    }
}

int32_t EditorMap::objectPartId(const EditorObject& object) const
{
    int32_t block = 0;
    int32_t vertex = 0;
    int32_t number = 0;
    structureIndex(object, &block, &vertex, &number);
    return MCStructurePartId(block, vertex, number);
}

std::vector<int32_t> EditorMap::repairBaysFor(int32_t moverClass) const
{
    std::vector<int32_t> bays;

    for (const EditorObject* object : objects)
    {
        if (objectLibrary->isRepairBayFor(object->id, moverClass))
        {
            bays.push_back(objectPartId(*object));
        }
    }

    return bays;
}

EditorObject* EditorMap::structureAt(long block, long vertex, long number) const
{
    long count = 0;

    for (EditorObject* object : objects)
    {
        int32_t objectBlock;
        int32_t objectVertex;
        blockVertex(*object, &objectBlock, &objectVertex);

        if (objectBlock == block && objectVertex == vertex && takesNumber(*object))
        {
            if (count + keptNumbers(objectBlock, objectVertex, object) == number)
            {
                return object;
            }

            count++;
        }
    }

    return nullptr;
}

EditorObject* EditorMap::structureInFile(int32_t partId) const
{
    const std::optional<FileNumbers::Cell> cell = numbersInFile.cellOf(partId);
    return cell.has_value() ? objectStandingAt(cell->first, cell->second) : nullptr;
}

EditorObject* EditorMap::structureOfOldNumber(int32_t partId) const
{
    const std::optional<FileNumbers::Cell> cell = numbersInFile.cellOfOld(partId);
    return cell.has_value() ? objectStandingAt(cell->first, cell->second) : nullptr;
}

void EditorMap::cellToWorld(int32_t col, int32_t row, int32_t* x, int32_t* y) const
{
    using X = X87Extended;
    // A cell is 128/3 map units; the map's centre is its origin.
    constexpr double HALF_CELL = 0.5;
    constexpr double CELL_UNITS = 128.0 / 3.0;
    constexpr double TILE_UNITS = 128.0;
    const auto alongX = static_cast<int32_t>(((X(col) + X(HALF_CELL)) * X(CELL_UNITS)).truncate());
    *x = static_cast<int32_t>((X(alongX) - X((maxRow + 1) >> 1) * X(TILE_UNITS)).truncate());
    const auto alongY = static_cast<int32_t>(((X(row) + X(HALF_CELL)) * X(CELL_UNITS)).truncate());
    *y = -static_cast<int32_t>((X(alongY) - X((maxCol + 1) >> 1) * X(TILE_UNITS)).truncate());
}

void EditorMap::worldToCell(int32_t x, int32_t y, int32_t* col, int32_t* row) const
{
    // The original computes these in doubles and floor(); every step is exact.
    constexpr int32_t TILE_UNITS = 128;
    constexpr double CELLS_PER_UNIT = 3.0 / 128.0;
    const int32_t alongX = ((maxRow + 1) >> 1) * TILE_UNITS + x;
    *col = static_cast<int32_t>(std::floor(alongX * CELLS_PER_UNIT));
    const int32_t alongY = ((maxCol + 1) >> 1) * TILE_UNITS - y;
    *row = static_cast<int32_t>(std::floor(alongY * CELLS_PER_UNIT));
}

bool EditorMap::loadMissionData(DaoDatabase& database, long missionId)
{
    bool loaded = loadAssignments(database, missionId);

    for (Objective* objective : objectives)
    {
        delete objective;
    }

    objectives.clear();
    ObjectiveMainRecord record(&database);
    record.Open(dbOpenDynaset, nullptr, 0);
    CString filter;
    filter.Format("[MissionID] = %d", missionId);

    try
    {
        if (record.FindFirst(filter))
        {
            do
            {
                Objective* objective = loadObjective(database, record.m_MissionID, record.m_Objective, *this);

                // EB-069 fixed: the original sets the name and priority of a null objective (one that didn't load);
                // the port only notes the failure.
                if (objective == nullptr)
                {
                    loaded = false;
                }
                else
                {
                    objective->name = record.m_Description;
                    objective->primary = record.m_Priority != 1;
                    // Whole seconds and no less than none: what the mission's text has.
                    objective->timeLimit = static_cast<int32_t>((std::max)(record.m_TimeLeft, 0.0f));
                    objective->reward = static_cast<int32_t>((std::max)(record.m_ResourcePoints, 0L));
                    objectives.push_back(objective);
                    objective->side = record.m_Alignment;
                }
            } while (record.FindNext(filter));
        }
    }
    catch (DaoException* e)
    {
        CString format;
        format.LoadString(IDS_A_DATABASE_QUERY_FAILED);
        CString text;
        text.Format(format, static_cast<LPCTSTR>(e->m_strDescription));
        CString caption;
        caption.LoadString(IDS_MCEDITOR);
        showMessageBox(text, caption, MB_OK);
        e->Delete();
    }

    return loadStructureLinks(database, missionId) && loaded;
}

bool EditorMap::loadAssignments(DaoDatabase& database, long missionId)
{
    MissionRecordSet mission(&database);
    mission.Open(dbOpenDynaset, nullptr, 0);
    CString filter;
    filter.Format("[MissionID] = %ld", missionId);
    mission.FindFirst(filter);
    CString path = EditorDataPath();
    path += "\\Data\\Missions\\Warriors\\";
    CString warriorPath = path;
    warriorPath += mission.m_ScriptFileName;
    warriorPath += ".fit";
    // Port-only (Redux HD): a map last saved by a Quick Save has that save's orders in a file apart, numbered as the
    // rows it wrote are (writeUnits); the warrior FIT is numbered as the last full save's.
    FileIn warriors(static_cast<LPCTSTR>(QuickOrdersPath(mission.m_ScriptFileName)));

    // A warrior FIT that doesn't open leaves the stream failed: every orders read fails.
    if (!warriors.is_open())
    {
        warriors.open(static_cast<LPCTSTR>(warriorPath));
    }

    UnitRecord unit(&database);
    CString sql;
    sql.Format("SELECT * FROM [MissionAssignments] WHERE [MissionID] = %ld%s", missionId, MCUnitRowsOrder.data());

    // The record's position in cells: the coordinates are map units with the map's centre as origin, y up.
    const auto unitCell = [&](int32_t* col, int32_t* row)
    {
        const auto y = static_cast<int32_t>(unit.m_YCoordinate);
        const auto alongX =
            static_cast<int32_t>(((maxRow + 1) >> 1) * 128.0 + static_cast<int32_t>(unit.m_XCoordinate));
        *col = static_cast<int32_t>(std::floor(alongX * (3.0 / 128.0)));
        const auto alongY = static_cast<int32_t>(((maxCol + 1) >> 1) * 128.0 - y);
        *row = static_cast<int32_t>(std::floor(alongY * (3.0 / 128.0)));
    };

    try
    {
        unit.Open(dbOpenDynaset, sql, 0);
        unit.MoveFirst();
        // Port-only (Redux HD): where each row's unit stands. One that joins the player is in the row of the place that the
        // game puts it in (writeUnits), and stands in the one that has its own.
        std::vector<RowPlace> standing;
        std::vector<size_t> joining;
        std::vector<bool> areVehicles;

        while (!unit.IsEOF())
        {
            RowPlace& place = standing.emplace_back();
            unitCell(&place.col, &place.row);
            place.x = static_cast<int32_t>(unit.m_XCoordinate);
            place.y = static_cast<int32_t>(unit.m_YCoordinate);
            place.rotation = static_cast<int32_t>(unit.m_Rotation);
            place.forceGroup = static_cast<int32_t>(unit.m_ForceGroup - 1.0);
            place.role = static_cast<int32_t>(unit.m_Role);

            if (MCUnitSideOf(static_cast<LPCTSTR>(unit.m_Alignment)) == MCMapSide::Player)
            {
                joining.push_back(standing.size() - 1);
                areVehicles.push_back(unit.IsFieldNull(&unit.m_MechID) != FALSE);
            }

            unit.MoveNext();
        }

        const std::vector<RowPlace> written = standing;
        const std::vector<size_t> places = MCJoiningPlaces(areVehicles);

        for (size_t i = 0; i < joining.size(); i++)
        {
            standing[joining[i]] = written[joining[places[i]]];
        }

        unit.MoveFirst();
        // The variant of the last mech read, for a mech whose id doesn't give one.
        int32_t variant = 1;
        // Port: the unit each row made, null for none, as the orders are read in a second pass. The original looks for it on
        // the row's cell, where another may stand.
        std::vector<MoverObject*> made;

        while (!unit.IsEOF())
        {
            const RowPlace& place = standing[made.size()];
            // Port-only (Redux HD): "Third" is a match map's third side.
            const int32_t listed = MCUnitSideOf(static_cast<LPCTSTR>(unit.m_Alignment));
            const int32_t side = listed == MCMapSide::Player ? MCMapSide::Team1 : listed;
            const bool isMech = !unit.IsFieldNull(&unit.m_MechID);
            const auto type = static_cast<int32_t>(isMech ? unit.m_MechID : unit.m_VehicleID);
            // Port-only (Redux HD): a solo mission's can be between two cells or ways (MCUnitShift), and several at one place.
            const bool isSolo = !isMatchMap();
            const uint32_t frame =
                objectLibrary->findMoverFrame(type, isSolo ? MoverObject::facingOf(place.rotation) : place.rotation);

            // EB-169 fixed: the original makes a unit of a type the library doesn't have, or that faces a way its art
            // doesn't, all the same, and stops working as it reads its art. The port leaves it out, and says so
            // (MapDocument::openMission).
            if (frame == ObjectLibrary::NoFrame)
            {
                unlistedUnits++;
                made.push_back(nullptr);
                unit.MoveNext();
                continue;
            }

            MoverObject* mover;

            if (isMech)
            {
                char digits[0x20];
                _itoa(type, digits, 10);
                const char variantDigit = digits[3];

                if (variantDigit == '1')
                {
                    variant = 0;
                }
                else if (variantDigit == '3')
                {
                    variant = 2;
                }
                else if (variantDigit == '4')
                {
                    variant = 1;
                }

                mover = new MechObject(frame, place.col, place.row, side, variant);
            }
            else
            {
                mover = new VehicleObject(frame, place.col, place.row, side);
            }

            mover->forceGroup = place.forceGroup;
            mover->role = place.role;
            // EB-135 fixed: the original read no unit's Exists and saved every unit in play, so a unit a 1998 mission
            // brought in by its script was in play from the start once the editor saved it. Port-only (Redux HD): with
            // the time it comes in at, if the editor's script brings it in.
            mover->entryTime = MCUnitEntryOf(unit.m_Exists != FALSE, unit.m_Active != FALSE, unit.m_EntryTime);
            mover->joinsPlayer = listed == MCMapSide::Player;
            mover->setPilot(database, static_cast<long>(unit.m_MWID));

            // Original behaviour (EB-072: the port deletes it): a unit that can't be placed stays allocated.
            if (!(isSolo ? addMoverNear(*mover) : addMover(mover)))
            {
                delete mover;
                mover = nullptr;
            }
            else if (isSolo)
            {
                mover->setShift(shiftOf(*mover, place.x, place.y, place.rotation));
            }

            made.push_back(mover);
            unit.MoveNext();
        }

        unit.MoveFirst();
        int32_t warrior = 1;

        for (MoverObject* const mover : made)
        {
            UnitBrain* brain = readBrain(unit.m_BrainFile, warriors, *this, warrior);

            // EB-073 fixed: the original stores the orders in the unit on the record's cell without checking there is
            // one, and keeps a null when the orders don't read (drawing then calls through it); the port skips a
            // missing unit and keeps a unit's orders when its new ones don't read.
            if (mover != nullptr && brain != nullptr)
            {
                delete mover->brain;
                mover->brain = brain;
            }
            else
            {
                delete brain;

                if (mover != nullptr && isOrdersScript(unit.m_BrainFile))
                {
                    unreadOrders++;
                }
            }

            warrior++;
            unit.MoveNext();
        }
    }
    catch (DaoException* e)
    {
        e->Delete();
    }

    return true;
}

bool EditorMap::loadStructureLinks(DaoDatabase& database, long missionId)
{
    StructureLink links(&database);
    links.Open(dbOpenDynaset, nullptr, 0);
    CString filter;
    filter.Format("[MissionID] = %ld", missionId);
    CString linkFilter;
    StructureRecord structures(&database);
    structures.Open(dbOpenDynaset, nullptr, 0);
    bool loaded = true;

    if (!structures.FindFirst(filter))
    {
        return loaded;
    }

    do
    {
        EditorObject* structure = structureAt(structures.m_Block, structures.m_Vertex, structures.m_Number);

        // EB-074 fixed: the original sets the side of a structure that isn't on the map through a null object; the
        // port counts it as not loaded.
        if (structure == nullptr)
        {
            loaded = false;
        }
        else
        {
            structure->side = structures.m_Alignment;
        }

        linkFilter.Format("[StructureID] = %ld", structures.m_StructureID);

        if (!links.FindFirst(linkFilter))
        {
            continue;
        }

        if (structure == nullptr)
        {
            loaded = false;
            continue;
        }

        ControlLink* link = nullptr;

        for (ControlLink* existing : controlLinks)
        {
            if (existing->isFor(*structure))
            {
                link = existing;
                break;
            }
        }

        // A new set is kept unless an equal one exists (the original then fills it and leaves it allocated; the port
        // fills it and frees it).
        bool keep = true;

        if (link == nullptr)
        {
            link = new ControlLink(*structure);

            for (const ControlLink* existing : controlLinks)
            {
                if (existing->equals(*link))
                {
                    keep = false;
                    break;
                }
            }

            if (keep)
            {
                controlLinks.push_back(link);
            }
        }

        do
        {
            EditorObject* target = structureAt(links.m_Block, links.m_Vertex, links.m_Number);

            if (target == nullptr)
            {
                loaded = false;
                continue;
            }

            if (ControlLink::controls(objectLibrary->linkClass(structure->id), objectIdClass(target->id)))
            {
                link->addLinked(*target);

                // What a power station feeds keeps its own side.
                if (ControlLink::givesSide(objectLibrary->linkClass(structure->id)))
                {
                    target->side = structures.m_Alignment;
                }
            }
        } while (links.FindNext(linkFilter));

        if (!keep)
        {
            delete link;
        }
    } while (structures.FindNext(filter));

    dropFedTwice();
    return loaded;
}

void EditorMap::dropFedTwice()
{
    for (ControlLink* station : controlLinks)
    {
        if (!station->isPower())
        {
            continue;
        }

        for (const ControlLink* control : controlLinks)
        {
            const EditorObject* const structure = objectCoveringCell(control->cellCol, control->cellRow);

            if (control->isPower() || structure == nullptr || !station->isLinked(*structure))
            {
                continue;
            }

            for (const LinkedStructure& linked : control->linked)
            {
                if (const EditorObject* fed = objectCoveringCell(linked.cellCol, linked.cellRow); fed != nullptr)
                {
                    station->removeLinked(*fed);
                }
            }
        }
    }
}

bool EditorMap::loadDropZones(DaoDatabase& database, long missionId)
{
    DropZoneRecord record(&database);
    record.Open(dbOpenDynaset, nullptr, 0);
    CString filter;
    filter.Format("[MissionID] = %ld", missionId);
    int32_t count = 0;

    if (record.FindFirst(filter))
    {
        do
        {
            int32_t col;
            int32_t row;
            worldToCell(record.m_PlayerEntryPointX, record.m_PlayerEntryPointY, &col, &row);
            // The first three are the second side's (drop zone frame 0), the rest the first side's (frame 1).
            const int32_t side = count < 3 ? 2 : 1;
            const uint32_t id = static_cast<uint32_t>((side != 2 ? 1 : 0) << 16) | OBJECT_CLASS_DROPZONE << 1;
            // The original's drop zones have a class of their own (0x004feb00) that adds nothing to a StaticObject.
            auto* zone = new StaticObject(id, col, row, side);
            // "Diamond" is the start value (writeDropZones).
            const auto square =
                std::ranges::find(MCMissionWords::Ways, std::string_view(static_cast<LPCTSTR>(record.m_Formation)));

            const bool isNamed = square != MCMissionWords::Ways.end();
            MCDropZoneFormation formation;

            if (!isMatchMap())
            {
                formation.Rest = DropZoneRecord::placesOf(static_cast<LPCTSTR>(record.m_Formation));
                MCScriptPlace middle;
                cellToWorld(col, row, &middle.X, &middle.Y);
                formation.First = {.X = static_cast<int32_t>(record.m_PlayerEntryPointX) - middle.X,
                                   .Y = static_cast<int32_t>(record.m_PlayerEntryPointY) - middle.Y};
                formation.Units = std::clamp(static_cast<int32_t>(record.m_Slots), 1, MCDropZone::Units);
            }

            if (const std::optional<int32_t> facing = MCDropZone::WayOf(record.m_Rotation);
                (isNamed || formation.Rest.has_value()) && facing.has_value())
            {
                formation.Facing = *facing;
                formation.Square = isNamed ? static_cast<int32_t>(square - MCMissionWords::Ways.begin()) : 0;
            }

            zone->form(formation);

            // The original leaves a zone that can't be placed allocated; the port frees it.
            if (!addObject(zone))
            {
                delete zone;
            }

            count++;
        } while (record.FindNext(filter));
    }

    record.Close();
    return true;
}

bool SingleMap::loadMission(DaoDatabase& database, const CString& name)
{
    MissionRecordSet mission(&database);
    mission.Open(dbOpenDynaset, nullptr, 0);
    CString filter;
    filter.Format("[MissionName] = '%s'", static_cast<LPCTSTR>(name));

    if (!mission.FindFirst(filter))
    {
        return false;
    }

    artillerySensor = mission.m_ArtillerySensor;
    artilleryCamera = mission.m_ArtilleryCamera;
    artilleryLarge = mission.m_ArtilleryLarge;
    timeLimit = mission.m_TimeLimit;
    artillerySmall = mission.m_ArtillerySmall;
    playerForceLimit = mission.m_PlayerForceLimit;
    timeOfDay = MissionTimeOfDayOf(mission.m_TimeOfDay);
    weather = MissionWeatherOf(mission.m_Weather).value;
    const long missionId = mission.m_MissionID;
    mission.Close();

    const CString savePath = EditorDataPath() + "\\Data\\Savegame\\" + name + ".sol";
    CString textPath = EditorDataPath();
    textPath += "\\Data\\Missions\\";
    textPath += name + ".txt";
    missionText.read(textPath);

    constexpr int32_t SAVE_PACKETS = 0x32;
    constexpr std::streamsize LINE_SIZE = 0x100;
    PacketFile save;
    bool foundUller = false;

    // EB-075 fixed: the original reads the save's packets whether or not it opened; the port keeps the defaults.
    if (save.open(savePath, READ, SAVE_PACKETS) == NO_ERR)
    {
        // The two packets are FIT text: the purchase state, then the inventory.
        const auto packetText = [&](int32_t packet)
        {
            const std::vector<uint8_t> text = PacketBytes(save, packet);
            return std::istringstream(std::string(text.begin(), text.end()));
        };

        std::istringstream points = packetText(0);
        char line[LINE_SIZE];

        while (!points.fail() && !points.bad())
        {
            points.getline(line, LINE_SIZE);

            if (std::strstr(line, "numPoints") != nullptr)
            {
                auto i = static_cast<ptrdiff_t>(std::strlen(line)) - 1;

                while (i >= 0 && (std::isdigit(static_cast<unsigned char>(line[i])) != 0 ||
                                  std::isspace(static_cast<unsigned char>(line[i])) != 0))
                {
                    i--;
                }

                resourcePoints = std::atol(line + i + 1);
            }
        }

        std::istringstream inventory = packetText(1);

        while (!inventory.fail() && !inventory.bad())
        {
            inventory.getline(line, LINE_SIZE);

            if (std::strstr(line, "Uller") != nullptr)
            {
                foundUller = true;
                break;
            }
        }
    }

    noUller = !foundUller;
    loadMissionData(database, missionId);
    loadDropZones(database, missionId);
    return true;
}
