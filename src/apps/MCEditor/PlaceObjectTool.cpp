#include "stdafx.h"
#include "PlaceObjectTool.h"
#include "GroupAction.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorPalette.h"
#include "EditorUtil.h"
#include "EditorWindow.h"
#include "MapOverlay.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "StaticObject.h"
#include "TileLibrary.h"
#include "X87Extended.h"
#include "resource.h"

#include <ranges>

namespace
{
    /// <summary>Where the object's hot spot is in the cursor image.</summary>
    inline constexpr int32_t IMAGE_HOT_X = 0xa0;
    inline constexpr int32_t IMAGE_HOT_Y = 0x78;
    /// <summary>The colour index of a transparent cursor pixel.</summary>
    inline constexpr uint8_t TRANSPARENT_PIXEL = 0xff;
    /// <summary>The footprint's side; the object's own cell is at (4, 4) in it.</summary>
    inline constexpr int32_t FOOTPRINT_SIDE = 8;
    inline constexpr int32_t FOOTPRINT_CENTRE = 4;
    /// <summary>The <c>tileSetStringOffset</c> of the terrain set whose dirt roads take no objects.</summary>
    inline constexpr int32_t ROADLESS_TILE_SET = 0x32;
    /// <summary>A cell's place within its tile: the first and last of the three.</summary>
    inline constexpr int32_t FIRST_CELL = 0;
    inline constexpr int32_t LAST_CELL = 2;
    /// <summary>The zoom level of the palette icons, which have no second shape.</summary>
    inline constexpr int32_t ICON_ZOOM = 2;

    /// <summary>
    /// Whether a corner of <paramref name="tile"/> has <paramref name="texture"/> (water also where a corner is at
    /// elevation 0); a concrete or crop tile has only its own texture, on every corner.
    /// </summary>
    /// <remarks>The editor's loops over the corners, which stop at the first on a concrete or crop tile.</remarks>
    bool hasTexture(const EditorTile& tile, uint8_t texture)
    {
        for (int32_t i = 0; i < 4; i++)
        {
            if (tile.concIndex != -1)
            {
                return texture == TEXTURE_CONC;
            }

            if (tile.cropIndex != -1)
            {
                return texture == TEXTURE_CROP;
            }

            if (tile.textures[i] == texture || (tile.elevations[i] == 0 && texture == TEXTURE_WATER))
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>
    /// Whether <paramref name="tile"/>'s terrain takes an object of <paramref name="frame"/>: no water (unless it
    /// stands in the air), no cliff, and no corner steeper than its slope.
    /// </summary>
    bool terrainAllows(const EditorTile& tile, const ObjectFrame& frame)
    {
        if (!frame.airTerrain && hasTexture(tile, TEXTURE_WATER))
        {
            return false;
        }

        if (hasTexture(tile, TEXTURE_CLIFF))
        {
            return false;
        }

        uint8_t heights[4];
        tile.getHeights(heights);

        for (const uint8_t height : heights)
        {
            if (height > frame.slope)
            {
                return false;
            }
        }

        return true;
    }

    /// <summary>Whether <paramref name="kind"/> is a wall's (OverlayKind), which a gate goes into.</summary>
    bool isWallKind(int32_t kind)
    {
        return kind == OVERLAY_WALL || kind == OVERLAY_HEAVY_WALL || kind == OVERLAY_LIGHT_WALL;
    }

    /// <summary>
    /// What an undo or redo finds on cell (<paramref name="col"/>, <paramref name="row"/>) for
    /// <paramref name="recorded"/>: an area's flag for a flag, as another object may stand there with it.
    /// </summary>
    EditorObject* findRecorded(EditorMap& map, const EditorObject& recorded, int32_t col, int32_t row)
    {
        return isAreaFlag(recorded.id) ? map.areaFlagAt(col, row) : map.objectAt(col, row);
    }

    /// <summary>Moves a gate's cell to the middle cell of its tile.</summary>
    void centreInTile(int32_t* col, int32_t* row)
    {
        for (int32_t* cell : {col, row})
        {
            if (*cell % MAP_CELLS_PER_TILE == FIRST_CELL)
            {
                (*cell)++;
            }
            else if (*cell % MAP_CELLS_PER_TILE == LAST_CELL)
            {
                (*cell)--;
            }
        }
    }
}

ObjectsAction::ObjectsAction(const std::string& name, EditorMap* map, bool erase)
    : TileAction(name, map), erase(erase), objectMap(map)
{
}

ObjectsAction::~ObjectsAction()
{
    forgetObjects();
}

bool ObjectsAction::redo()
{
    // The tiles last: a step that couldn't be done is asked for again (EB-157), and they are swapped each time.
    return (erase ? removeRecorded() : placeRecorded()) && TileAction::redo();
}

bool ObjectsAction::undo()
{
    return (erase ? placeRecorded() : removeRecorded()) && TileAction::undo();
}

bool ObjectsAction::isRecorded(const EditorObject& object) const
{
    // Port: one a stroke turns more than once has one record, of how it was before the first. In the original each turn has its
    // own, and an undo, which swaps them in the same order, leaves it turned.
    const auto [first, last] = _byCell.equal_range(cellKey(object.cellCol, object.cellRow));
    return std::ranges::any_of(std::ranges::subrange(first, last) | std::views::values,
                               [this, &object](const EditorObject* recorded)
                               { return replace ? object.isLike(*recorded) : object.isSameAs(*recorded); });
}

void ObjectsAction::addRecord(EditorObject* object)
{
    objects.push_back(object);
    _byCell.emplace(cellKey(object->cellCol, object->cellRow), object);
}

void ObjectsAction::forgetObjects()
{
    for (EditorObject* recorded : objects)
    {
        delete recorded;
    }

    objects.clear();
    _byCell.clear();
}

void ObjectsAction::recordObject(EditorObject& object)
{
    if (!isRecorded(object))
    {
        addRecord(object.clone());
    }
}

bool ObjectsAction::removeRecorded()
{
    refusal.Empty();

    if (replace)
    {
        swapRecorded();
        return true;
    }

    std::vector<EditorObject*> group;

    for (const EditorObject* object : objects)
    {
        // One that isn't there is off the map already.
        if (EditorObject* onMap = objectMap->findLike(*object); onMap != nullptr)
        {
            group.push_back(onMap);
        }
    }

    return takeFromMap(group);
}

bool ObjectsAction::takeOff(const std::vector<EditorObject*>& group)
{
    if (!takeFromMap(group))
    {
        return false;
    }

    for (EditorObject* object : _taken.back()->objects)
    {
        addRecord(object->clone());
    }

    return true;
}

bool ObjectsAction::takeFromMap(const std::vector<EditorObject*>& group)
{
    // EB-157 fixed: a No keeps them all, as the step isn't done then, so every question comes before the first goes. The
    // original asks about each as it goes, and takes the others off.
    // EB-162 fixed: they are kept with what referred to them, as a cut's are. The original's undo brings back the objects
    // alone: a control structure without its links, a target without the objective or the orders that aimed at it.
    auto taken = std::make_unique<GroupAction>(name, objectMap, true);

    for (EditorObject* object : group)
    {
        taken->recordObject(*object);
    }

    if (!taken->takeOff())
    {
        return false;
    }

    _taken.push_back(std::move(taken));
    return true;
}

bool ObjectsAction::placeRecorded()
{
    refusal.Empty();

    if (replace)
    {
        swapRecorded();
        return true;
    }

    // All of them or none: a use that took them off one after the other is one step.
    std::vector<const GroupAction*> taken;
    std::ranges::transform(_taken, std::back_inserter(taken), &std::unique_ptr<GroupAction>::get);

    if (!GroupAction::canPutBack(*objectMap, taken, refusal))
    {
        return false;
    }

    while (!_taken.empty())
    {
        if (!_taken.back()->putBack(false))
        {
            refusal = _taken.back()->refusal;
            return false;
        }

        _taken.pop_back();
    }

    return true;
}

void ObjectsAction::swapRecorded()
{
    for (EditorObject* recorded : objects)
    {
        // Original behaviour: no object on the recorded cell is a crash; the port leaves the record.
        EditorObject* current = objectMap->findLike(*recorded);

        if (current == nullptr)
        {
            continue;
        }

        // Port: only the way it is turned. The original puts the recorded one there whole, so a unit lost what its settings
        // box, which is no step to undo, had changed since.
        std::unique_ptr<EditorObject> turned(current->clone());
        const int32_t frames =
            static_cast<int32_t>(objectIdFrame(recorded->id)) - static_cast<int32_t>(objectIdFrame(turned->id));
        turned->cycleFrame(frames);
        recorded->cycleFrame(-frames);
        // EB-163 fixed: what refers to it stays, as when it was turned. The original asks about it, and undoes its links.
        objectMap->removeAnyObject(*current, false);

        if (objectMap->placeAnyObject(turned.get()))
        {
            // The map's now.
            static_cast<void>(turned.release());
        }
    }
}

MoveObjectsAction::MoveObjectsAction(EditorMap* map) : ObjectsAction("", map, false)
{
}

bool MoveObjectsAction::redo()
{
    auto destination = destinations.begin();

    for (EditorObject* recorded : objects)
    {
        EditorObject* current = findRecorded(*objectMap, *recorded, recorded->cellCol, recorded->cellRow);

        if (current == nullptr)
        {
            return false;
        }

        if (current->isSameAs(*recorded))
        {
            objectMap->moveObject(*current, destination->x, destination->y);
        }

        ++destination;
    }

    return true;
}

bool MoveObjectsAction::undo()
{
    auto destination = destinations.begin();

    for (EditorObject* recorded : objects)
    {
        if (EditorObject* current = findRecorded(*objectMap, *recorded, destination->x, destination->y);
            current != nullptr)
        {
            objectMap->moveObject(*current, recorded->cellCol, recorded->cellRow);
        }

        ++destination;
    }

    return true;
}

PlaceObjectTool::PlaceObjectTool(uint32_t id, int32_t side, bool erase) : id(id), erase(erase), side(side)
{
    if (erase)
    {
        return;
    }

    ShapeSlot* slot = objectLibrary->getShapeSlot(id);

    if (slot == nullptr)
    {
        return;
    }

    std::memset(image, TRANSPARENT_PIXEL, sizeof(image));

    if (slot->shape == nullptr)
    {
        slot->shape = objectLibrary->getShape(slot->id);
    }

    drawShape(image, IMAGE_WIDTH, IMAGE_HEIGHT, slot->shape, 0, IMAGE_HOT_X, IMAGE_HOT_Y);

    if (slot->delta)
    {
        drawShape(image, IMAGE_WIDTH, IMAGE_HEIGHT, slot->shape, 1, IMAGE_HOT_X, IMAGE_HOT_Y);
    }

    for (uint8_t& pixel : image)
    {
        if (pixel != TRANSPARENT_PIXEL)
        {
            pixel = editorPalette->greenTint[pixel];
        }
    }
}

bool PlaceObjectTool::begin(EditorMap& map)
{
    std::string name;

    if (!erase)
    {
        name = objectTypeName(id);
    }
    else
    {
        CString text;
        text.LoadString(ID_ERASE_OVERLAYS);
        name = static_cast<LPCTSTR>(text);
    }

    action = new ObjectsAction(name, &map, erase);
    active = true;
    return true;
}

EditorAction* PlaceObjectTool::end()
{
    if (action != nullptr && action->objects.empty())
    {
        delete action;
        action = nullptr;
    }

    EditorAction* result = action;
    action = nullptr;
    active = false;
    return result;
}

bool PlaceObjectTool::apply(EditorMap& map, int32_t x, int32_t y, [[maybe_unused]] ToolKeys keys)
{
    int32_t col = 0;
    int32_t row = 0;

    if (!map.viewToCell(x, y, &col, &row))
    {
        return false;
    }

    if (!erase)
    {
        static_cast<void>(placeAt(map, col, row));
        return true;
    }

    makeWayForGate(map, col, row);
    EditorObject* object = map.objectAt(col, row);

    if (object == nullptr)
    {
        return false;
    }

    if (!action->takeOff({object}))
    {
        // The user kept the object: the drag ends.
        endViewDrag();
    }

    return true;
}

bool PlaceObjectTool::placeAt(EditorMap& map, int32_t col, int32_t row)
{
    makeWayForGate(map, col, row);
    auto object = std::make_unique<StaticObject>(id, col, row, side);

    if (!map.addObject(object.get()))
    {
        return false;
    }

    action->recordObject(*object.release());
    return true;
}

void PlaceObjectTool::makeWayForGate(EditorMap& map, int32_t& col, int32_t& row)
{
    if (objectIdClass(id) == OBJECT_CLASS_GATE)
    {
        clearWalls(map, *action, col, row);
        centreInTile(&col, &row);
    }
}

bool PlaceObjectTool::applyAgain(EditorMap& map, int32_t x, int32_t y, ToolKeys keys)
{
    if (!erase)
    {
        erase = true;
        action->erase = true;
        apply(map, x, y, keys);
        erase = !erase;
    }

    // The original returns what was left in a register.
    return true;
}

bool PlaceObjectTool::canApply(EditorMap& map, int32_t x, int32_t y, [[maybe_unused]] ToolKeys keys)
{
    int32_t col = 0;
    int32_t row = 0;

    if (!map.viewToCell(x, y, &col, &row))
    {
        return false;
    }

    return canPlaceAt(map, col, row);
}

bool PlaceObjectTool::canApplyAgain(EditorMap& map, int32_t x, int32_t y, ToolKeys keys)
{
    if (erase)
    {
        return false;
    }

    erase = true;
    const bool result = canApply(map, x, y, keys);
    erase = !erase;
    return result;
}

bool PlaceObjectTool::hasTarget(EditorMap& map)
{
    if (!erase)
    {
        return false;
    }

    for (const std::list<EditorObject*>* list : {&map.objects, &map.dropZones, &map.movers})
    {
        for (const EditorObject* object : *list)
        {
            if (object->selected)
            {
                return true;
            }
        }
    }

    return false;
}

const uint8_t* PlaceObjectTool::cursorImage(EditorMap& map, const POINT& position, POINT* topLeft, SIZE* size,
                                            int32_t zoom)
{
    if (erase || id == 0xffffffff)
    {
        return nullptr;
    }

    return drawCursor(map, position, topLeft, size, zoom, editorPalette->greenTint);
}

const uint8_t* PlaceObjectTool::notAllowedImage(EditorMap& map, const POINT& position, POINT* topLeft, SIZE* size,
                                                int32_t zoom)
{
    if (erase || id == 0xffffffff)
    {
        return nullptr;
    }

    return drawCursor(map, position, topLeft, size, zoom, editorPalette->redTint);
}

bool PlaceObjectTool::footprintFree(EditorMap& map, uint32_t id, int32_t col, int32_t row, const EditorObject* ignored)
{
    const uint64_t footprint = frameFootprint(objectFrame(id));

    for (int32_t r = 0; r < FOOTPRINT_SIDE; r++)
    {
        for (int32_t c = 0; c < FOOTPRINT_SIDE; c++)
        {
            const bool centre = c == FOOTPRINT_CENTRE && r == FOOTPRINT_CENTRE;

            if ((footprint >> (r * FOOTPRINT_SIDE + c) & 1) == 0 && !centre)
            {
                continue;
            }

            const EditorObject* other = map.objectAt(col + c - FOOTPRINT_CENTRE, row + r - FOOTPRINT_CENTRE);

            if (other != nullptr && other != ignored)
            {
                return false;
            }
        }
    }

    return true;
}

int32_t PlaceObjectTool::objectsOnTile(EditorMap& map, int32_t tileCol, int32_t tileRow, const EditorObject* ignored)
{
    std::vector<const EditorObject*> found;

    for (int32_t r = 0; r < MAP_CELLS_PER_TILE; r++)
    {
        for (int32_t c = 0; c < MAP_CELLS_PER_TILE; c++)
        {
            const EditorObject* object =
                map.objectCoveringCell(tileCol * MAP_CELLS_PER_TILE + c, tileRow * MAP_CELLS_PER_TILE + r);

            if (object != nullptr && object != ignored && !std::ranges::contains(found, object))
            {
                found.push_back(object);
            }
        }
    }

    return static_cast<int32_t>(found.size());
}

int32_t PlaceObjectTool::dropZonesOf(const EditorMap& map, int32_t side)
{
    return static_cast<int32_t>(
        std::ranges::count_if(map.dropZones, [side](const EditorObject* zone) { return zone->side == side; }));
}

void PlaceObjectTool::drawSlot(const ToolCanvas& canvas, ShapeSlot& slot, int32_t x, int32_t y, const uint8_t* tint)
{
    const uint8_t* shape = objectLibrary->slotShape(slot, canvas.zoom);

    if (shape == nullptr)
    {
        return;
    }

    for (int32_t i = 0; i < (slot.delta && canvas.zoom != ICON_ZOOM ? 2 : 1); i++)
    {
        if (tint != nullptr)
        {
            drawShapeRemapped(canvas.bits, canvas.width, canvas.height, shape, i, x, y, tint);
        }
        else
        {
            drawShape(canvas.bits, canvas.width, canvas.height, shape, i, x, y);
        }
    }
}

void PlaceObjectTool::clearWalls(EditorMap& map, TileAction& tiles, int32_t col, int32_t row)
{
    const int32_t tileCol = col / MAP_CELLS_PER_TILE;
    const int32_t tileRow = row / MAP_CELLS_PER_TILE;
    EditorTile* tile = map.getTile(tileCol, tileRow);
    tiles.recordTile(tileCol, tileRow, *tile);

    // EB-078 fixed: the original goes on reading the corners of the overlay it has deleted.
    if (tile->overlay != nullptr && std::ranges::any_of(tile->overlay->kinds, isWallKind))
    {
        delete tile->overlay;
        tile->overlay = nullptr;
    }
}

bool PlaceObjectTool::overlayBlocks(int32_t kind)
{
    return kind == OVERLAY_FOREST || kind == OVERLAY_BRIDGE || isWallKind(kind) ||
           (kind == OVERLAY_DIRT_ROAD && tileSetStringOffset == ROADLESS_TILE_SET);
}

bool PlaceObjectTool::terrainTakes(const EditorTile& tile, uint32_t id)
{
    const bool paved = tile.concIndex != -1 || tile.cropIndex != -1;
    return !(objectIdClass(id) == OBJECT_CLASS_SPRAY_CAN && paved) && terrainAllows(tile, objectFrame(id));
}

bool PlaceObjectTool::overlayTakes(std::span<const int32_t> kinds, uint32_t id)
{
    // A gate goes into a wall.
    const bool gate = objectIdClass(id) == OBJECT_CLASS_GATE;
    return std::ranges::none_of(kinds,
                                [gate](int32_t kind) { return overlayBlocks(kind) && !(gate && isWallKind(kind)); });
}

bool PlaceObjectTool::groundTakes(const EditorTile& tile, uint32_t id)
{
    return terrainTakes(tile, id) && (tile.overlay == nullptr || overlayTakes(tile.overlay->kinds, id));
}

bool PlaceObjectTool::canPlaceAt(EditorMap& map, int32_t col, int32_t row)
{
    if (erase)
    {
        return true;
    }

    const int32_t tileCol = col / MAP_CELLS_PER_TILE;
    const int32_t tileRow = row / MAP_CELLS_PER_TILE;
    const int32_t objectClass = objectIdClass(id);

    // Port: a gate is looked at where apply puts it. The original looked at the cell clicked.
    if (objectClass == OBJECT_CLASS_GATE)
    {
        centreInTile(&col, &row);
    }

    // Original behaviour: the caller keeps the cell on the grid, so the tile exists.
    if (!groundTakes(*map.getTile(tileCol, tileRow), id))
    {
        return false;
    }

    StaticObject probe(id, col, row, side);

    if (map.isPlaceable(probe))
    {
        return footprintFree(map, id, col, row, nullptr) &&
               objectsOnTile(map, tileCol, tileRow, nullptr) <= MAX_TILE_OBJECTS;
    }

    if (!active)
    {
        return false;
    }

    if (objectClass == OBJECT_CLASS_TURRET && map.turretCount >= map.maxTurrets())
    {
        CString text;
        text.Format(IDS_THE_MAXIMUM_NUMBER_OF, map.maxTurrets());
        showError(text);
    }
    else if (objectClass == OBJECT_CLASS_DROPZONE)
    {
        if (dropZonesOf(map, side) >= DROP_ZONES_PER_SIDE)
        {
            CString text;
            text.Format(IDS_A_PLAYER_MAY_ONLY, DROP_ZONES_PER_SIDE);
            showError(text);
        }
    }

    return false;
}

bool PlaceObjectTool::eraseSelected(EditorMap& map)
{
    if (!erase)
    {
        return true;
    }

    std::vector<EditorObject*> selected;

    for (const std::list<EditorObject*>* list : {&map.objects, &map.dropZones, &map.movers})
    {
        for (EditorObject* object : *list)
        {
            if (object->selected)
            {
                selected.push_back(object);
            }
        }
    }

    action->takeOff(selected);
    return true;
}

bool PlaceObjectTool::stepFrame(int32_t delta)
{
    if (erase)
    {
        return false;
    }

    // Only a type with another look steps.
    StaticObject probe(id, 0, 0, side);
    uint32_t nextId = probe.id;
    const ShapeSlot* next = objectLibrary->stepFrame(1, &nextId);

    if (next == nullptr || next == probe.shapeSlot)
    {
        return false;
    }

    ShapeSlot* slot = objectLibrary->stepFrame(delta, &id);

    if (slot == nullptr)
    {
        return false;
    }

    std::memset(image, TRANSPARENT_PIXEL, sizeof(image));
    drawSlot({image, IMAGE_WIDTH, IMAGE_HEIGHT, {}, 0}, *slot, IMAGE_HOT_X, IMAGE_HOT_Y, nullptr);
    return true;
}

POINT PlaceObjectTool::cellCentreView(EditorMap& map, int32_t col, int32_t row, std::optional<int32_t> height)
{
    // The cells' half size, kept as a float.
    const float halfCell =
        (X87Extended(tileWorldWidth) / (X87Extended(MAP_CELLS_PER_TILE) + X87Extended(MAP_CELLS_PER_TILE))).toFloat();
    // The cell's centre on the map, then in the view.
    const int32_t centreX =
        static_cast<int32_t>(((X87Extended(col * 2) + X87Extended(1.0f)) * X87Extended(halfCell)).truncate());
    const int32_t centreY =
        static_cast<int32_t>(((X87Extended(row * 2) + X87Extended(1.0f)) * X87Extended(halfCell)).truncate());
    int32_t viewX = 0;
    int32_t viewY = 0;
    map.mapToView(centreX, centreY, height ? *height : map.terrainHeight(centreX, centreY), &viewX, &viewY);
    return {viewX, viewY};
}

const uint8_t* PlaceObjectTool::drawCursor(EditorMap& map, const POINT& position, POINT* topLeft, SIZE* size,
                                           int32_t zoom, const uint8_t* tint)
{
    size->cx = IMAGE_WIDTH;
    size->cy = IMAGE_HEIGHT;
    int32_t mapX = 0;
    int32_t mapY = 0;
    int32_t mapZ = 0;
    map.viewToMap(position.x, position.y, &mapX, &mapY, &mapZ);
    const X87Extended cellSize = X87Extended(tileWorldWidth) / X87Extended(MAP_CELLS_PER_TILE);
    int32_t col = static_cast<int32_t>((X87Extended(mapX) / cellSize).truncate());
    int32_t row = static_cast<int32_t>((X87Extended(mapY) / cellSize).truncate());

    if (objectIdClass(id) == OBJECT_CLASS_GATE)
    {
        centreInTile(&col, &row);
    }

    if (col < 0 || row < 0 || col >= map.maxRow * MAP_CELLS_PER_TILE || row >= map.maxCol * MAP_CELLS_PER_TILE)
    {
        return nullptr;
    }

    *topLeft = cellCentreView(map, col, row);
    ShapeSlot* slot = objectLibrary->getShapeSlot(id);

    if (slot != nullptr)
    {
        std::memset(image, TRANSPARENT_PIXEL, sizeof(image));
        drawSlot({image, IMAGE_WIDTH, IMAGE_HEIGHT, {}, zoom}, *slot, IMAGE_HOT_X, IMAGE_HOT_Y, nullptr);

        for (uint8_t& pixel : image)
        {
            if (pixel != TRANSPARENT_PIXEL)
            {
                pixel = tint[pixel];
            }
        }
    }

    return image;
}

MoveObjectsTool::MoveObjectsTool() : PlaceObjectTool(0, 0, false)
{
    id = 0xffffffff;
}

bool MoveObjectsTool::begin(EditorMap& map)
{
    dragging = true;
    action = new MoveObjectsAction(&map);
    return true;
}

EditorAction* MoveObjectsTool::end()
{
    dragging = false;

    if (object != nullptr)
    {
        if (action->isRecorded(*object))
        {
            delete action;
            action = nullptr;
        }
        else
        {
            static_cast<MoveObjectsAction*>(action)->destinations.push_back({object->cellCol, object->cellRow});
        }
    }

    object = nullptr;
    return PlaceObjectTool::end();
}

bool MoveObjectsTool::apply(EditorMap& map, int32_t x, int32_t y, [[maybe_unused]] ToolKeys keys)
{
    int32_t col = 0;
    int32_t row = 0;
    map.viewToCell(x, y, &col, &row);
    map.moveObject(*object, col, row);
    return true;
}

bool MoveObjectsTool::canApply(EditorMap& map, int32_t x, int32_t y, [[maybe_unused]] ToolKeys keys)
{
    int32_t col = 0;
    int32_t row = 0;

    if (!dragging || object == nullptr)
    {
        if (!map.viewToCell(x, y, &col, &row))
        {
            return false;
        }

        object = map.objectAt(col, row);

        if (object != nullptr)
        {
            id = object->id;
            action->recordObject(*object);
        }

        return object != nullptr;
    }

    if (!map.viewToCell(x, y, &col, &row))
    {
        return false;
    }

    const int32_t tileCol = col / MAP_CELLS_PER_TILE;
    const int32_t tileRow = row / MAP_CELLS_PER_TILE;
    // Original behaviour: the cell is on the grid, so the tile exists.
    const EditorTile& tile = *map.getTile(tileCol, tileRow);
    return terrainAllows(tile, objectFrame(id)) && footprintFree(map, id, col, row, object) &&
           objectsOnTile(map, tileCol, tileRow, object) <= MAX_TILE_OBJECTS;
}

bool MoveObjectsTool::canApplyAgain([[maybe_unused]] EditorMap& map, [[maybe_unused]] int32_t x,
                                    [[maybe_unused]] int32_t y, [[maybe_unused]] ToolKeys keys)
{
    return false;
}

bool MoveObjectsTool::hasTarget([[maybe_unused]] EditorMap& map)
{
    return false;
}

const uint8_t* MoveObjectsTool::cursorImage(EditorMap& map, const POINT& position, POINT* topLeft, SIZE* size,
                                            int32_t zoom)
{
    if (erase || id == 0xffffffff)
    {
        return nullptr;
    }

    return drawCursor(map, position, topLeft, size, zoom, editorPalette->greenTint);
}
