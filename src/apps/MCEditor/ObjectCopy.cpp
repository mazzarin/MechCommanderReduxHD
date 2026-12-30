#include "stdafx.h"
#include "ObjectCopy.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorTile.h"
#include "MapOverlay.h"
#include "MapPickTool.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "UnitBrain.h"

namespace
{
    /// <summary>Whether Cut, Copy and Duplicate take <paramref name="object"/>.</summary>
    bool isTaken(const EditorObject* object)
    {
        return object->selected && !isAreaFlag(object->id);
    }

    /// <summary>Whether a building, unit or drop zone of <paramref name="map"/> is taken.</summary>
    bool anyObjectTaken(const EditorMap& map)
    {
        return std::ranges::any_of(map.objects, isTaken) || std::ranges::any_of(map.dropZones, isTaken) ||
               std::ranges::any_of(map.movers, isTaken);
    }

    /// <summary>The target <paramref name="parameter"/> is; null when it is another kind of value or isn't set.</summary>
    TargetParameter* targetOf(Parameter& parameter)
    {
        const bool aims = parameter.type == PARAMETER_STRUCTURE || parameter.type == PARAMETER_UNIT;
        return aims && parameter.isSet() ? static_cast<TargetParameter*>(&parameter) : nullptr;
    }

    /// <summary>What stands where <paramref name="target"/> aims, as a save finds it; null for nothing, or a wall.</summary>
    const EditorObject* objectAimedAt(EditorMap& map, const TargetParameter& target)
    {
        if (target.isWall())
        {
            return nullptr;
        }

        return target.structure ? map.objectCoveringCell(target.cellCol, target.cellRow)
                                : map.moverAt(target.cellCol, target.cellRow);
    }

    /// <summary>
    /// Whether the orders of a unit of <paramref name="side"/> could be given <paramref name="object"/> for
    /// <paramref name="target"/>, a target of <paramref name="value"/>'s: it stands on the target's very cell, and the
    /// orders' picker takes it. What an order waits for is of any side.
    /// </summary>
    bool couldBePicked(const EditorObject& object, const TargetParameter& target, const OrderValue& value, int32_t side)
    {
        return object.cellCol == target.cellCol && object.cellRow == target.cellRow &&
               MapPickTool::accepts(&object, target.structure ? PICK_STRUCTURE : PICK_UNIT,
                                    value.ends ? 0 : ordersTargetFilter(value.order.type, side));
    }

    /// <summary>Whether a gate of <paramref name="group"/> goes on <paramref name="target"/>'s tile, whose walls it takes off.</summary>
    bool isClearedByGate(const TargetParameter& target, const CopiedGroup& group)
    {
        return std::ranges::any_of(
            group.objects,
            [&target](const std::unique_ptr<EditorObject>& object)
            {
                return objectIdClass(object->id) == OBJECT_CLASS_GATE &&
                       object->cellCol / MAP_CELLS_PER_TILE == target.cellCol / MAP_CELLS_PER_TILE &&
                       object->cellRow / MAP_CELLS_PER_TILE == target.cellRow / MAP_CELLS_PER_TILE;
            });
    }

    /// <summary>The tile <paramref name="target"/>'s cell is on.</summary>
    POINT tileOf(const TargetParameter& target)
    {
        return {target.cellCol / MAP_CELLS_PER_TILE, target.cellRow / MAP_CELLS_PER_TILE};
    }

    /// <summary>A copy of tile (<paramref name="col"/>, <paramref name="row"/>), <paramref name="tile"/>.</summary>
    CopiedTile copyOf(const EditorTile& tile, int32_t col, int32_t row)
    {
        CopiedTile copied;
        copied.at = {col, row};
        std::ranges::copy(tile.textures, copied.ground.Textures.begin());
        std::ranges::copy(tile.elevations, copied.ground.Elevations.begin());
        copied.ground.Whole = tile.concIndex != -1 || tile.cropIndex != -1;
        copied.tileId = tile.tileId;
        copied.concIndex = tile.concIndex;
        copied.cropIndex = tile.cropIndex;

        if (tile.overlay != nullptr)
        {
            std::ranges::copy(tile.overlay->kinds, copied.overlayKinds.begin());
            copied.overlayTileId = tile.overlay->tileId;
            copied.overlayDamaged = tile.overlay->damaged;
        }

        return copied;
    }

    /// <summary>The place of a tile in a map's, by row and then column.</summary>
    std::pair<int32_t, int32_t> placeOf(const POINT& at)
    {
        return {at.y, at.x};
    }

    /// <summary>Whether every point of <paramref name="path"/> is on <paramref name="map"/>.</summary>
    bool isOnMap(const PathParameter& path, const EditorMap& map)
    {
        return std::ranges::all_of(path.points,
                                   [&map](const LocationParameter& point)
                                   {
                                       int32_t col = 0;
                                       int32_t row = 0;
                                       map.worldToCell(point.x, point.y, &col, &row);
                                       return map.isCellInGrid(col, row);
                                   });
    }
}

std::vector<EditorObject*> ObjectCopy::selectedOn(const EditorMap& map)
{
    std::vector<EditorObject*> selected;

    for (const std::list<EditorObject*>* list : {&map.objects, &map.dropZones, &map.movers})
    {
        std::ranges::copy_if(*list, std::back_inserter(selected), isTaken);
    }

    return selected;
}

bool ObjectCopy::anySelectedOn(const EditorMap& map)
{
    return anyObjectTaken(map) || std::ranges::any_of(map.tiles, &EditorTile::selected);
}

bool ObjectCopy::anyToCutOn(const EditorMap& map)
{
    return anyObjectTaken(map) || std::ranges::any_of(map.tiles, [](const EditorTile& tile)
                                                      { return tile.selected && tile.overlay != nullptr; });
}

bool ObjectCopy::hasMoreThanGround() const
{
    return !_objects.empty() || std::ranges::any_of(_tiles, &CopiedTile::hasOverlay);
}

const CopiedTile* ObjectCopy::tileAt(const POINT& at) const
{
    const auto placed = [](const CopiedTile& tile) { return placeOf(tile.at); };
    const auto tile = std::ranges::lower_bound(_tiles, placeOf(at), {}, placed);
    return tile != _tiles.end() && placed(*tile) == placeOf(at) ? &*tile : nullptr;
}

ObjectCopy::ObjectCopy(EditorMap& map, const std::vector<EditorObject*>& chosen)
    : _mapSerial(map.serial), _gTiles(objectLibrary->gTiles)
{
    for (int32_t row = 0; row < map.maxCol; row++)
    {
        for (int32_t col = 0; col < map.maxRow; col++)
        {
            if (const EditorTile& tile = *map.getTile(col, row); tile.selected)
            {
                _tiles.push_back(copyOf(tile, col, row));
            }
        }
    }

    for (EditorObject* object : chosen)
    {
        CopiedObject copied{std::unique_ptr<EditorObject>(object->clone()), objectFrame(object->id).fitId, {}, {}};

        if (isMoverClass(objectIdClass(object->id)))
        {
            const std::vector<OrderValue> values = static_cast<MoverObject*>(object)->brain->values();

            for (size_t i = 0; i < values.size(); i++)
            {
                const TargetParameter* target = targetOf(values[i].value);

                if (target == nullptr)
                {
                    continue;
                }

                if (target->isWall())
                {
                    if (tileAt(tileOf(*target)) != nullptr && target->wallStands(map))
                    {
                        copied.wallAims.push_back(i);
                    }

                    continue;
                }

                const auto aimedAt = std::ranges::find(chosen, objectAimedAt(map, *target));

                if (aimedAt != chosen.end())
                {
                    copied.aims.push_back({i, static_cast<size_t>(std::distance(chosen.begin(), aimedAt))});
                }
            }
        }

        _objects.push_back(std::move(copied));
    }

    for (const ControlLink* link : map.controlLinks)
    {
        const auto controller =
            std::ranges::find_if(chosen, [link](const EditorObject* object) { return link->isFor(*object); });

        if (controller == chosen.end())
        {
            continue;
        }

        CopiedLink copied{static_cast<size_t>(std::distance(chosen.begin(), controller)), {}};

        for (size_t i = 0; i < chosen.size(); i++)
        {
            if (link->isLinked(*chosen[i]))
            {
                copied.linked.push_back(i);
            }
        }

        if (!copied.linked.empty())
        {
            _links.push_back(std::move(copied));
        }
    }
}

ObjectCopy::~ObjectCopy() = default;

bool ObjectCopy::isOfSetLoaded() const
{
    return _gTiles == objectLibrary->gTiles;
}

uint32_t ObjectCopy::idNow(const CopiedObject& copied) const
{
    const uint32_t id = copied.object->id;
    const int32_t objectClass = objectIdClass(id);

    // The units and drop zones are both terrain sets', so their ids are the same in each.
    if (isOfSetLoaded() || isMoverClass(objectClass) || objectClass == OBJECT_CLASS_DROPZONE)
    {
        return id;
    }

    const uint32_t now = objectIdOfFitId(copied.fitId);
    return now != NO_OBJECT_ID ? now | objectIdSlot(id) : NO_OBJECT_ID;
}

std::optional<CopiedGroup> ObjectCopy::groupFor(EditorMap& map, const POINT& offset, const Changes& changes) const
{
    CopiedGroup group;

    for (const CopiedObject& copied : _objects)
    {
        const uint32_t id = idNow(copied);

        if (id == NO_OBJECT_ID)
        {
            return std::nullopt;
        }

        std::unique_ptr<EditorObject> object(copied.object->clone());
        // Its name in the mission's text is the copied one's.
        object->name.clear();
        object->id = id;
        // The shapes of the library the object was copied with are gone once another terrain set's was loaded.
        object->shapeSlot = objectLibrary->getShapeSlot(id);
        object->cellCol += offset.x;
        object->cellRow += offset.y;

        // What only a mission that was read back has: a script knows the one that was copied, not this one.
        object->isLeftAlone = false;

        // A match map's drop zones take four units, in a square.
        if (map.isMatchMap())
        {
            object->formation = {.Facing = object->formation.Facing, .Square = object->formation.Square};
        }

        if (isMoverClass(objectIdClass(id)))
        {
            auto& unit = static_cast<MoverObject&>(*object);
            unit.keptPlace.reset();
            unit.setShift({});
            unit.joinsPlayer = unit.joinsPlayer && !map.isMatchMap();
        }

        group.objects.push_back(std::move(object));
    }

    for (size_t i = 0; i < _objects.size(); i++)
    {
        EditorObject& object = *group.objects[i];

        if (isMoverClass(objectIdClass(object.id)) && !aimOrders(_objects[i], object, group, map, offset, changes))
        {
            static_cast<MoverObject&>(object).resetBrain();
            group.unitsWithoutOrders.push_back(object.id);
        }
    }

    for (const CopiedLink& copied : _links)
    {
        ControlLink link(*group.objects[copied.controller]);

        for (const size_t linked : copied.linked)
        {
            link.addLinked(*group.objects[linked]);
        }

        group.links.push_back(std::move(link));
    }

    return group;
}

bool ObjectCopy::wallWillStand(const TargetParameter& target, EditorMap& map, const Changes& changes)
{
    const POINT at = tileOf(target);
    const auto change = std::ranges::find_if(changes.tiles, [&at](const TileAction::TileRecord& record)
                                             { return record.col == at.x && record.row == at.y; });

    if (change == changes.tiles.end())
    {
        return target.wallStands(map);
    }

    const MapOverlay* overlay = change->tile.overlay;
    return overlay != nullptr && target.isWallOf(EditorMap::standingWallKind(*overlay));
}

bool ObjectCopy::aimOrders(const CopiedObject& copied, EditorObject& unit, const CopiedGroup& group, EditorMap& map,
                           const POINT& offset, const Changes& changes) const
{
    const auto& mover = static_cast<const MoverObject&>(unit);
    const std::vector<OrderValue> values = mover.brain->values();

    for (size_t i = 0; i < values.size(); i++)
    {
        Parameter& value = values[i].value;

        if (value.type == PARAMETER_PATH && !isOnMap(static_cast<const PathParameter&>(value), map))
        {
            return false;
        }

        TargetParameter* target = targetOf(value);

        if (target == nullptr)
        {
            continue;
        }

        if (const auto aim = std::ranges::find(copied.aims, i, &Aim::parameter); aim != copied.aims.end())
        {
            const EditorObject& aimedAt = *group.objects[aim->object];
            target->cellCol = aimedAt.cellCol;
            target->cellRow = aimedAt.cellRow;
            target->objectId = static_cast<int32_t>(aimedAt.id);
            continue;
        }

        if (std::ranges::contains(copied.wallAims, i))
        {
            target->cellCol += offset.x;
            target->cellRow += offset.y;
        }

        if (target->isWall())
        {
            if (!wallWillStand(*target, map, changes) || isClearedByGate(*target, group))
            {
                return false;
            }

            continue;
        }

        // Another terrain set's ids say nothing of this map's objects: the target was another map's.
        const EditorObject* there = isOfSetLoaded() ? objectAimedAt(map, *target) : nullptr;

        if (there == nullptr || std::ranges::contains(changes.stranded, there) ||
            !isSameObjectType(there->id, static_cast<uint32_t>(target->objectId)))
        {
            return false;
        }

        if (_mapSerial != map.serial && !couldBePicked(*there, *target, values[i], mover.side))
        {
            return false;
        }
    }

    return true;
}
