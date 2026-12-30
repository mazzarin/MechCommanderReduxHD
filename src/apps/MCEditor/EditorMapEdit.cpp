#include "stdafx.h"
#include "EditorMap.h"
#include "ControlLink.h"
#include "EditorObject.h"
#include "MissionFile.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "Objective.h"
#include "UnitBrain.h"
#include "X87Extended.h"
#include "ai/move.h"
#include "resource.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <unordered_set>

// The map's editing operations: selection, the tile under the cursor, and removing and moving objects with what refers
// to them.

namespace
{
    /// <summary>The view directions of the map's projection (0x005025b8, 0x005025c0).</summary>
    inline constexpr double VIEW_ANGLE_ACROSS = -0.7853981633973;
    inline constexpr double VIEW_ANGLE_DOWN = -0.9599310885967;
    /// <summary>What <see cref="EditorMap::vertexElevation"/> gives off the map.</summary>
    inline constexpr int32_t NO_ELEVATION = 0x7fffffff;
    /// <summary>The string of the question asked before an objective's target is removed (IDS_IF_YOU_ERASE_THIS).</summary>
    inline constexpr UINT OBJECTIVE_QUESTION = 0xe011;
    /// <summary>The string of the question asked before a unit's orders' target is removed.</summary>
    inline constexpr UINT ORDERS_QUESTION = 0xe032;
    /// <summary>How many cells in from the grid's edges an object must stand.</summary>
    inline constexpr int32_t PLACE_MARGIN = 4;
    /// <summary>The drop zones of a multiplayer mission, and how many of them a side may have.</summary>
    inline constexpr int32_t MULTIPLAYER_DROP_ZONES = 6;
    inline constexpr int32_t MULTIPLAYER_DROP_ZONES_PER_SIDE = 2;
}

bool EditorMap::viewToCell(int32_t viewX, int32_t viewY, int32_t* col, int32_t* row)
{
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;
    viewToMap(viewX, viewY, &x, &y, &z);
    const X87Extended cellSize = X87Extended(tileWorldWidth) / X87Extended(MAP_CELLS_PER_TILE);
    *col = static_cast<int32_t>((X87Extended(x) / cellSize).truncate());
    *row = static_cast<int32_t>((X87Extended(y) / cellSize).truncate());
    return *col >= 0 && *col < maxRow * MAP_CELLS_PER_TILE && *row >= 0 && *row < maxCol * MAP_CELLS_PER_TILE;
}

int32_t EditorMap::areaAt(int32_t col, int32_t row) const
{
    if (globalMap == nullptr)
    {
        return 0;
    }

    return globalMap->calcArea(row / MAP_CELLS_PER_TILE, col / MAP_CELLS_PER_TILE);
}

bool EditorMap::isClearOfEdge(int32_t col, int32_t row) const
{
    const int32_t limit = maxRow * MAP_CELLS_PER_TILE - PLACE_MARGIN;
    return col >= PLACE_MARGIN && col < limit && row >= PLACE_MARGIN && row < limit;
}

bool EditorMap::isPlaceable(const EditorObject& object)
{
    const int32_t col = object.cellCol;
    const int32_t row = object.cellRow;

    if (!isClearOfEdge(col, row) || cellGrid[static_cast<size_t>(maxRow * MAP_CELLS_PER_TILE * row + col)] != nullptr)
    {
        return false;
    }

    const int32_t objectClass = objectIdClass(object.id);

    if (objectClass == OBJECT_CLASS_DROPZONE)
    {
        const int32_t allowed = maxDropZones();

        if (allowed <= static_cast<int32_t>(dropZones.size()))
        {
            return false;
        }

        if (allowed == MULTIPLAYER_DROP_ZONES)
        {
            int32_t onSide = 0;

            for (const EditorObject* zone : dropZones)
            {
                if (zone->side == object.side)
                {
                    onSide++;
                }

                if (onSide > MULTIPLAYER_DROP_ZONES_PER_SIDE)
                {
                    return false;
                }
            }
        }
    }
    else if (objectClass == OBJECT_CLASS_TURRET && maxTurrets() <= turretCount)
    {
        return false;
    }

    return true;
}

bool EditorMap::viewToTile(int32_t viewX, int32_t viewY, int32_t* col, int32_t* row)
{
    int32_t vertexCol = 0;
    int32_t vertexRow = 0;
    int32_t offsetX = 0;
    int32_t offsetY = 0;
    findNearestVertex(viewX, viewY, &vertexCol, &vertexRow, &offsetX, &offsetY);
    // The ratio of the tile's sides in the view, against the slope of the offset: steep offsets pick the tile above or
    // below the vertex, shallow ones the tile beside it.
    const double across = std::cos(VIEW_ANGLE_ACROSS) * tileWorldWidth;
    const double down = std::cos(VIEW_ANGLE_DOWN) * across;
    const double length = std::sqrt(across * across + down * down);
    const double ratio = (across / length) / (down / length);
    const double slope = std::fabs(static_cast<double>(offsetX) / static_cast<double>(offsetY));

    // An offset of (0, 0) divides zero by zero; the unordered comparison takes the second branch.
    if (ratio >= slope)
    {
        if (offsetY > 0)
        {
            *col = vertexCol;
            *row = vertexRow;
        }
        else
        {
            *col = vertexCol - 1;
            *row = vertexRow - 1;
        }
    }
    else if (offsetX > 0)
    {
        *col = vertexCol;
        *row = vertexRow - 1;
    }
    else
    {
        *col = vertexCol - 1;
        *row = vertexRow;
    }

    return *col >= 0 && *col < maxRow && *row >= 0 && *row < maxCol;
}

int32_t EditorMap::vertexElevation(int32_t col, int32_t row) const
{
    const EditorTile* tile = getTile(col - 1, row - 1);
    int32_t corner = 3;

    if (tile == nullptr)
    {
        if (col == 0)
        {
            if (row == 0)
            {
                tile = getTile(0, 0);
                corner = 0;
            }
            else
            {
                tile = getTile(0, row - 1);
                corner = 2;
            }
        }
        else
        {
            if (row != 0)
            {
                return NO_ELEVATION;
            }

            tile = getTile(col - 1, 0);
            corner = 1;
        }

        if (tile == nullptr)
        {
            return NO_ELEVATION;
        }
    }

    return tile->elevations[corner];
}

void EditorMap::setVertexSelected(int32_t col, int32_t row, bool keep)
{
    for (auto vertex = selectedVertices.begin(); vertex != selectedVertices.end(); ++vertex)
    {
        if (vertex->x == col && vertex->y == row)
        {
            if (!keep)
            {
                selectedVertices.erase(vertex);
            }

            return;
        }
    }

    selectedVertices.push_back({col, row});
}

void EditorMap::deselectAll()
{
    selectedVertices.clear();

    for (EditorObject* object : objects)
    {
        object->selected = false;
    }

    for (EditorObject* mover : movers)
    {
        mover->selected = false;
    }

    for (EditorObject* zone : dropZones)
    {
        zone->selected = false;
    }

    for (EditorTile& tile : tiles)
    {
        tile.selected = false;
    }

    tilesSelected = false;
}

MapSelection EditorMap::selection()
{
    MapSelection chosen{.objects = {}, .tiles = {}, .vertices = selectedVertices};

    for (const std::list<EditorObject*>* list : {&objects, &movers, &dropZones})
    {
        std::ranges::copy_if(*list, std::back_inserter(chosen.objects), &EditorObject::selected);
    }

    for (EditorTile& tile : tiles)
    {
        if (tile.selected)
        {
            chosen.tiles.push_back(&tile);
        }
    }

    return chosen;
}

void EditorMap::select(const MapSelection& chosen)
{
    deselectAll();
    selectedVertices = chosen.vertices;
    tilesSelected = !chosen.tiles.empty();
    std::ranges::for_each(chosen.objects, [](EditorObject* object) { object->selected = true; });
    std::ranges::for_each(chosen.tiles, [](EditorTile* tile) { tile->selected = true; });
}

void EditorMap::selectTiles(const std::vector<POINT>& chosen)
{
    std::set<std::pair<int32_t, int32_t>> vertices;

    for (const POINT& at : chosen)
    {
        getTile(at.x, at.y)->selected = true;
        tilesSelected = true;

        for (int32_t corner = 0; corner < 4; corner++)
        {
            vertices.emplace(at.x + (corner & 1), at.y + (corner >> 1));
        }
    }

    for (const auto& [col, row] : vertices)
    {
        selectedVertices.push_back({col, row});
    }
}

void EditorMap::clearHighlight()
{
    for (EditorTile& tile : tiles)
    {
        tile.highlighted = false;
    }
}

EditorObject* EditorMap::objectCoveringCell(int32_t col, int32_t row)
{
    if (objectAtCell(col, row) == nullptr)
    {
        return nullptr;
    }

    // Port: the original takes the first that covers it, so an order on a building another's edge covers went to that one.
    if (EditorObject* object = objectStandingAt(col, row); object != nullptr)
    {
        return object;
    }

    for (EditorObject* object : objects)
    {
        if (object->coversCell(col, row))
        {
            return object;
        }
    }

    for (EditorObject* zone : dropZones)
    {
        if (zone->coversCell(col, row))
        {
            return zone;
        }
    }

    return nullptr;
}

int64_t EditorMap::cellIndex(int32_t col, int32_t row) const
{
    return static_cast<int64_t>(maxRow) * MAP_CELLS_PER_TILE * row + col;
}

bool EditorMap::isOwnCell(const EditorObject& object, size_t cell) const
{
    return cellIndex(object.cellCol, object.cellRow) == static_cast<int64_t>(cell);
}

std::vector<size_t> EditorMap::footprintCells(uint32_t id, int32_t col, int32_t row) const
{
    constexpr int32_t SIDE = 8;
    constexpr int32_t CENTRE = 4;
    const uint64_t footprint = frameFootprint(objectFrame(id));
    std::vector<size_t> cells;

    for (int32_t r = 0; r < SIDE; r++)
    {
        for (int32_t c = 0; c < SIDE; c++)
        {
            if ((footprint >> (r * SIDE + c) & 1) == 0 && (c != CENTRE || r != CENTRE))
            {
                continue;
            }

            // Original behaviour (EB-037): an object off the grid is not refused, and neither its cell nor its footprint
            // is clipped, so it writes outside the grid; the port leaves out what isn't in it.
            const int64_t index = cellIndex(col - CENTRE + c, row - CENTRE + r);

            if (index >= 0 && index < static_cast<int64_t>(cellGrid.size()))
            {
                cells.push_back(static_cast<size_t>(index));
            }
        }
    }

    return cells;
}

void EditorMap::setFootprintCells(uint32_t id, int32_t col, int32_t row, EditorObject* value)
{
    const int64_t own = cellIndex(col, row);

    for (const size_t cell : footprintCells(id, col, row))
    {
        // EB-146: the original's last outline takes every cell, so a click on an object under it, and an undo of one,
        // got the other object. An area's flag leaves its own cell too to what stands there.
        if (const EditorObject* there = cellGrid[cell];
            there != nullptr && isOwnCell(*there, cell) &&
            (static_cast<int64_t>(cell) != own || (isAreaFlag(id) && !isAreaFlag(there->id))))
        {
            continue;
        }

        cellGrid[cell] = value;
    }
}

void EditorMap::refillCells(const RECT& cells)
{
    // Two footprints meet only this near.
    constexpr int32_t REACH = 8;

    for (const std::list<EditorObject*>* list : {&objects, &movers, &dropZones})
    {
        for (EditorObject* object : *list)
        {
            if (object->cellCol <= cells.left - REACH || object->cellCol >= cells.right + REACH ||
                object->cellRow <= cells.top - REACH || object->cellRow >= cells.bottom + REACH)
            {
                continue;
            }

            for (const size_t cell : footprintCells(object->id, object->cellCol, object->cellRow))
            {
                EditorObject*& there = cellGrid[cell];

                if (there == nullptr || (isOwnCell(*object, cell) && !isOwnCell(*there, cell)))
                {
                    there = object;
                }
            }
        }
    }
}

bool EditorMap::askToDeleteObjective(const EditorObject& object, const Objective& objective)
{
    CString format;
    format.LoadString(OBJECTIVE_QUESTION);
    CString question;
    question.Format(format, objectTypeName(object.id), static_cast<const char*>(objective.name));
    return ask(question);
}

bool EditorMap::askToResetOrders(const EditorObject& object, const EditorObject& unit)
{
    CString format;
    format.LoadString(ORDERS_QUESTION);
    const char* unitName = objectTypeName(unit.id);
    CString question;
    question.Format(format, objectTypeName(object.id), unitName, unitName);
    return ask(question);
}

std::optional<LostReferences> EditorMap::askToTakeOff(const std::vector<EditorObject*>& group)
{
    LostReferences lost;
    // A whole map's objects are tens of thousands, too many to look through for each unit about each.
    const std::unordered_set<const EditorObject*> going(group.begin(), group.end());
    std::vector<MoverObject*> staying;

    for (EditorObject* mover : movers)
    {
        if (!going.contains(mover))
        {
            staying.push_back(static_cast<MoverObject*>(mover));
        }
    }

    for (const EditorObject* object : group)
    {
        for (Objective* objective : objectives)
        {
            if (std::ranges::contains(lost.objectives, objective) || !objective->referencesObject(*object, *this))
            {
                continue;
            }

            if (!askToDeleteObjective(*object, *objective))
            {
                return std::nullopt;
            }

            lost.objectives.push_back(objective);
        }

        for (MoverObject* unit : staying)
        {
            if (std::ranges::contains(lost.units, unit) || !unit->brain->referencesObject(*object, *this))
            {
                continue;
            }

            if (!askToResetOrders(*object, *unit))
            {
                return std::nullopt;
            }

            lost.units.push_back(unit);
        }
    }

    return lost;
}

LostReferences EditorMap::referencesTo(const EditorObject& object)
{
    LostReferences found;
    std::ranges::copy_if(objectives, std::back_inserter(found.objectives),
                         [this, &object](Objective* objective) { return objective->referencesObject(object, *this); });

    for (EditorObject* mover : movers)
    {
        if (auto* const unit = static_cast<MoverObject*>(mover);
            unit != &object && unit->brain->referencesObject(object, *this))
        {
            found.units.push_back(unit);
        }
    }

    return found;
}

bool EditorMap::askToChangeSide(const EditorObject& unit, const LostReferences& lost,
                                const std::function<bool(const CString&)>& ask)
{
    const CString name = objectLibrary->moverName(unit.id);

    for (const Objective* objective : lost.objectives)
    {
        CString question;
        question.Format(IDS_THIS_S_IS_THE, static_cast<LPCTSTR>(name), static_cast<LPCTSTR>(objective->name));

        if (!ask(question))
        {
            return false;
        }
    }

    for (const MoverObject* other : lost.units)
    {
        const CString otherName = objectLibrary->moverName(other->id);
        CString question;
        question.Format(IDS_THIS_S_IS_TARGETED, static_cast<LPCTSTR>(name), static_cast<LPCTSTR>(otherName),
                        static_cast<LPCTSTR>(otherName));

        if (!ask(question))
        {
            return false;
        }
    }

    return true;
}

std::optional<LostReferences> EditorMap::askToChangeSide(const EditorObject& unit)
{
    LostReferences lost = referencesTo(unit);
    return askToChangeSide(unit, lost, &EditorMap::ask) ? std::optional(std::move(lost)) : std::nullopt;
}

bool EditorMap::removeObject(const EditorObject& object, bool checkReferences)
{
    const int32_t col = object.cellCol;
    const int32_t row = object.cellRow;

    if (checkReferences)
    {
        // Every objective that refers to it goes, if the user agrees to each.
        const auto findObjective = [&](const EditorObject& target) -> Objective*
        {
            for (Objective* objective : objectives)
            {
                if (objective->referencesObject(target, *this))
                {
                    return objective;
                }
            }

            return nullptr;
        };

        const EditorObject* current = &object;
        Objective* objective = findObjective(*current);

        while (objective != nullptr)
        {
            if (!askToDeleteObjective(*current, *objective))
            {
                return false;
            }

            loseObjective(*objective);

            // The object is looked for again on its cell (the objective may have taken it with it).
            current = objectCoveringCell(col, row);

            if (current == nullptr)
            {
                // Original behaviour: the object is gone (or was a mover), so nothing more is done and it counts as
                // removed.
                return true;
            }

            objective = findObjective(*current);
        }

        // Units whose orders target it get new orders, if the user agrees to each.
        for (EditorObject* moverObject : movers)
        {
            auto* mover = static_cast<MoverObject*>(moverObject);

            if (!mover->brain->referencesObject(object, *this))
            {
                continue;
            }

            if (!askToResetOrders(object, *mover))
            {
                return false;
            }

            mover->resetBrain();
        }
    }

    if (objectIdClass(object.id) == OBJECT_CLASS_TURRET)
    {
        turretCount--;
    }

    if (checkReferences)
    {
        // A control structure's links go; a linked structure leaves its controller's links.
        ControlLink* own = nullptr;

        for (ControlLink* link : controlLinks)
        {
            if (link->isFor(object))
            {
                own = link;
                break;
            }
        }

        if (own != nullptr)
        {
            for (auto link = controlLinks.begin(); link != controlLinks.end(); ++link)
            {
                if ((*link)->equals(*own))
                {
                    delete *link;
                    controlLinks.erase(link);
                    break;
                }
            }
        }
        else
        {
            for (ControlLink* link : controlLinks)
            {
                // A control's and a power station's.
                if (link->isLinked(object))
                {
                    link->removeLinked(object);
                }
            }
        }
    }

    setFootprintCells(object.id, col, row, nullptr);

    for (auto it = objects.begin(); it != objects.end(); ++it)
    {
        if ((*it)->isSameAs(object))
        {
            delete *it;
            objects.erase(it);
            refillCells({col, row, col, row});
            return true;
        }
    }

    for (auto it = dropZones.begin(); it != dropZones.end(); ++it)
    {
        if ((*it)->isSameAs(object))
        {
            delete *it;
            dropZones.erase(it);
            refillCells({col, row, col, row});
            return true;
        }
    }

    return false;
}

bool EditorMap::removeMover(const EditorObject& mover, bool checkReferences)
{
    const int32_t col = mover.cellCol;
    const int32_t row = mover.cellRow;

    if (checkReferences)
    {
        const auto findObjective = [&]() -> Objective*
        {
            for (Objective* objective : objectives)
            {
                if (objective->referencesObject(mover, *this))
                {
                    return objective;
                }
            }

            return nullptr;
        };

        Objective* objective = findObjective();

        while (objective != nullptr)
        {
            if (!askToDeleteObjective(mover, *objective))
            {
                return false;
            }

            loseObjective(*objective);
            objective = findObjective();
        }

        for (EditorObject* otherObject : movers)
        {
            auto* other = static_cast<MoverObject*>(otherObject);

            if (!other->brain->referencesObject(mover, *this))
            {
                continue;
            }

            if (!askToResetOrders(mover, *other))
            {
                return false;
            }

            other->resetBrain();
        }
    }

    setFootprintCells(mover.id, col, row, nullptr);

    for (auto it = movers.begin(); it != movers.end(); ++it)
    {
        if ((*it)->isSameAs(mover))
        {
            delete *it;
            movers.erase(it);
            refillCells({col, row, col, row});
            return true;
        }
    }

    return false;
}

bool EditorMap::removeAnyObject(const EditorObject& object, bool checkReferences)
{
    if (isMoverClass(objectIdClass(object.id)))
    {
        return removeMover(object, checkReferences);
    }

    return removeObject(object, checkReferences);
}

void EditorMap::removeObjects(const std::vector<EditorObject*>& group)
{
    if (group.empty())
    {
        return;
    }

    RECT cells{group.front()->cellCol, group.front()->cellRow, group.front()->cellCol, group.front()->cellRow};

    for (const EditorObject* object : group)
    {
        if (objectIdClass(object->id) == OBJECT_CLASS_TURRET)
        {
            turretCount--;
        }

        setFootprintCells(object->id, object->cellCol, object->cellRow, nullptr);
        cells.left = (std::min)(cells.left, static_cast<LONG>(object->cellCol));
        cells.top = (std::min)(cells.top, static_cast<LONG>(object->cellRow));
        cells.right = (std::max)(cells.right, static_cast<LONG>(object->cellCol));
        cells.bottom = (std::max)(cells.bottom, static_cast<LONG>(object->cellRow));
    }

    const std::unordered_set<const EditorObject*> going(group.begin(), group.end());

    for (std::list<EditorObject*>* list : {&objects, &movers, &dropZones})
    {
        list->remove_if([&going](const EditorObject* object) { return going.contains(object); });
    }

    for (const EditorObject* object : going)
    {
        delete object;
    }

    refillCells(cells);
}

ControlLink* EditorMap::controlLinkFor(const EditorObject& controller)
{
    for (ControlLink* link : controlLinks)
    {
        if (link->isFor(controller))
        {
            return link;
        }
    }

    return nullptr;
}

bool EditorMap::isPlantInUse(const EditorObject& object)
{
    const ControlLink* const link = objectLibrary->isIdlePlant(object.id) ? controlLinkFor(object) : nullptr;
    return link != nullptr && !link->linked.empty();
}

ControlLink* EditorMap::controlLinkWith(const EditorObject& object)
{
    for (ControlLink* link : controlLinks)
    {
        if (link->isFor(object) || link->isLinked(object))
        {
            return link;
        }
    }

    return nullptr;
}

bool EditorMap::addObjective(Objective* objective)
{
    if (std::find(objectives.begin(), objectives.end(), objective) != objectives.end())
    {
        return false;
    }

    objectives.push_back(objective);
    return true;
}

bool EditorMap::removeObjective(Objective* objective)
{
    const auto found = std::find(objectives.begin(), objectives.end(), objective);

    if (found == objectives.end())
    {
        return false;
    }

    objectives.erase(found);
    objective->release(*this);
    delete objective;
    return true;
}

void EditorMap::loseObjective(Objective& objective)
{
    const NumberedObjectives numbered = numberedObjectives(*this);
    removeObjective(&objective);
    renumberObjectives(*this, numbered);
}

Objective* EditorMap::objectiveFor(const EditorObject& object)
{
    for (Objective* objective : objectives)
    {
        if (objective->referencesObject(object, *this))
        {
            return objective;
        }
    }

    return nullptr;
}

bool EditorMap::addControlLink(ControlLink* link)
{
    for (const ControlLink* existing : controlLinks)
    {
        if (existing->equals(*link))
        {
            return false;
        }
    }

    controlLinks.push_back(link);
    return true;
}

bool EditorMap::removeControlLink(const ControlLink& link)
{
    for (auto it = controlLinks.begin(); it != controlLinks.end(); ++it)
    {
        if ((*it)->equals(link))
        {
            delete *it;
            controlLinks.erase(it);
            return true;
        }
    }

    return false;
}

std::list<EditorObject*>& EditorMap::listOf(const EditorObject& object)
{
    const int32_t objectClass = objectIdClass(object.id);

    if (isMoverClass(objectClass))
    {
        return movers;
    }

    return objectClass == OBJECT_CLASS_DROPZONE ? dropZones : objects;
}

EditorObject* EditorMap::findLike(const EditorObject& object)
{
    // The one that stands on the cell, but for one that shares it with an area's flag.
    if (EditorObject* const there = objectAtCell(object.cellCol, object.cellRow);
        there != nullptr && there->isLike(object))
    {
        return there;
    }

    const std::list<EditorObject*>& list = listOf(object);
    const auto found =
        std::ranges::find_if(list, [&object](const EditorObject* other) { return other->isLike(object); });
    return found != list.end() ? *found : nullptr;
}

bool EditorMap::placeAnyObject(EditorObject* object)
{
    if (isMoverClass(objectIdClass(object->id)))
    {
        return addMover(static_cast<MoverObject*>(object));
    }

    return addObject(object);
}

bool EditorMap::moveObject(EditorObject& object, int32_t col, int32_t row)
{
    const int32_t oldCol = object.cellCol;
    const int32_t oldRow = object.cellRow;

    if (col == oldCol && row == oldRow)
    {
        return true;
    }

    // The objectives' and the orders' references follow it.
    for (bool moved = true; moved;)
    {
        moved = false;

        for (Objective* objective : objectives)
        {
            if (objective->referencesObject(object, *this))
            {
                objective->moveReferences(object, *this, col, row);
                moved = true;
                break;
            }
        }
    }

    for (EditorObject* moverObject : movers)
    {
        auto* mover = static_cast<MoverObject*>(moverObject);

        if (mover->brain->referencesObject(object, *this))
        {
            mover->brain->moveReferences(object, *this, col, row);
        }
    }

    // A control structure's links follow it; a linked structure is linked again on its new cell.
    std::vector<ControlLink*> relink;
    const int32_t objectClass = objectIdClass(object.id);
    // Port: not what covers its old cell, as in the original: a building's links went with a unit beside it.
    EditorObject* structure = isMoverClass(objectClass) || objectClass == OBJECT_CLASS_DROPZONE ? nullptr : &object;

    if (structure != nullptr)
    {
        ControlLink* own = nullptr;

        for (ControlLink* link : controlLinks)
        {
            if (link->isFor(*structure))
            {
                own = link;
                break;
            }
        }

        // EB-148 fixed: the original looks for a controller only when it has no links of its own, so a turret control
        // moved left its power station's links.
        for (ControlLink* link : controlLinks)
        {
            if (link != own && link->isLinked(*structure))
            {
                relink.push_back(link);
                link->removeLinked(*structure);
            }
        }

        if (own != nullptr)
        {
            own->cellCol = col;
            own->cellRow = row;
        }
    }

    setFootprintCells(object.id, oldCol, oldRow, nullptr);
    setFootprintCells(object.id, col, row, &object);
    object.cellCol = col;
    object.cellRow = row;
    refillCells({oldCol, oldRow, oldCol, oldRow});

    for (ControlLink* const link : relink)
    {
        link->addLinked(*structure);
    }

    return true;
}
