#include "stdafx.h"
#include "ObjectCopy.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorTile.h"
#include "MapPickTool.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "UnitBrain.h"
#include "UnitOrdersDialog.h"

namespace
{
    /// <summary>Whether Cut, Copy and Duplicate take <paramref name="object"/>.</summary>
    bool isTaken(const EditorObject* object)
    {
        return object->selected && !isAreaFlag(object->id);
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
    /// Whether <paramref name="unit"/>'s orders could be given <paramref name="object"/> for <paramref name="target"/>: it
    /// stands on the target's very cell, and the orders' picker takes it.
    /// </summary>
    bool couldBePicked(const EditorObject& object, const TargetParameter& target, const MoverObject& unit)
    {
        return object.cellCol == target.cellCol && object.cellRow == target.cellRow &&
               MapPickTool::accepts(&object, target.structure ? PICK_STRUCTURE : PICK_UNIT,
                                    UnitOrdersDialog::targetFilter(unit.brain->type, unit.side));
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
    return std::ranges::any_of(map.objects, isTaken) || std::ranges::any_of(map.dropZones, isTaken) ||
           std::ranges::any_of(map.movers, isTaken);
}

ObjectCopy::ObjectCopy(EditorMap& map, const std::vector<EditorObject*>& chosen)
    : _mapSerial(map.serial), _gTiles(objectLibrary->gTiles)
{
    for (EditorObject* object : chosen)
    {
        CopiedObject copied{std::unique_ptr<EditorObject>(object->clone()), objectFrame(object->id).fitId, {}};

        if (isMoverClass(objectIdClass(object->id)))
        {
            UnitBrain& orders = *static_cast<MoverObject*>(object)->brain;

            for (int32_t i = 0; i < orders.parameterCount(); i++)
            {
                const TargetParameter* target = targetOf(*orders.parameter(i));

                if (target == nullptr)
                {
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

uint32_t ObjectCopy::idNow(const CopiedObject& copied) const
{
    const uint32_t id = copied.object->id;
    const int32_t objectClass = objectIdClass(id);

    // The units and drop zones are both terrain sets', so their ids are the same in each.
    if (_gTiles == objectLibrary->gTiles || isMoverClass(objectClass) || objectClass == OBJECT_CLASS_DROPZONE)
    {
        return id;
    }

    const uint32_t now = objectIdOfFitId(copied.fitId);
    return now != NO_OBJECT_ID ? now | objectIdSlot(id) : NO_OBJECT_ID;
}

std::optional<CopiedGroup> ObjectCopy::groupFor(EditorMap& map, const POINT& offset) const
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
        object->id = id;
        // The shapes of the library the object was copied with are gone once another terrain set's was loaded.
        object->shapeSlot = objectLibrary->getShapeSlot(id);
        object->cellCol += offset.x;
        object->cellRow += offset.y;
        group.objects.push_back(std::move(object));
    }

    for (size_t i = 0; i < _objects.size(); i++)
    {
        EditorObject& object = *group.objects[i];

        if (isMoverClass(objectIdClass(object.id)) && !aimOrders(_objects[i], object, group, map))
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

bool ObjectCopy::aimOrders(const CopiedObject& copied, EditorObject& unit, const CopiedGroup& group,
                           EditorMap& map) const
{
    const auto& mover = static_cast<const MoverObject&>(unit);
    UnitBrain& orders = *mover.brain;

    for (int32_t i = 0; i < orders.parameterCount(); i++)
    {
        Parameter& value = *orders.parameter(i);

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

        if (target->isWall())
        {
            if (!target->wallStands(map) || isClearedByGate(*target, group))
            {
                return false;
            }

            continue;
        }

        // Another terrain set's ids say nothing of this map's objects: the target was another map's.
        const EditorObject* there = _gTiles == objectLibrary->gTiles ? objectAimedAt(map, *target) : nullptr;

        if (there == nullptr || !isSameObjectType(there->id, static_cast<uint32_t>(target->objectId)))
        {
            return false;
        }

        if (_mapSerial != map.serial && !couldBePicked(*there, *target, mover))
        {
            return false;
        }
    }

    return true;
}
