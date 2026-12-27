#include "stdafx.h"
#include "ControlLink.h"
#include "EditorObject.h"
#include "ObjectLibrary.h"

#include <algorithm>
#include <array>

ControlLink::ControlLink(const EditorObject& controller)
    : id(controller.id), cellCol(controller.cellCol), cellRow(controller.cellRow)
{
}

bool ControlLink::addLinked(const EditorObject& structure)
{
    // Port: the original compares the whole id, whose frame and damage change when the structure is turned or damaged, so
    // linking it again listed it twice, which the mission's database refuses.
    if (isLinked(structure))
    {
        return false;
    }

    linked.push_back({structure.id, structure.cellCol, structure.cellRow});
    return true;
}

int32_t ControlLink::linkedCount() const
{
    return static_cast<int32_t>(linked.size());
}

void ControlLink::getLinkedCells(POINT* cells, int32_t count) const
{
    int32_t i = 0;

    for (const LinkedStructure& entry : linked)
    {
        i++;

        if (i > count)
        {
            return;
        }

        cells[i - 1] = {entry.cellCol, entry.cellRow};
    }
}

void ControlLink::getCell(POINT* cell) const
{
    *cell = {cellCol, cellRow};
}

bool ControlLink::isLinked(const EditorObject& structure) const
{
    for (const LinkedStructure& entry : linked)
    {
        if (entry.cellCol == structure.cellCol && entry.cellRow == structure.cellRow &&
            isSameObjectType(entry.id, structure.id))
        {
            return true;
        }
    }

    return false;
}

bool ControlLink::isFor(const EditorObject& controller) const
{
    return cellCol == controller.cellCol && cellRow == controller.cellRow && isSameObjectType(controller.id, id);
}

bool ControlLink::removeLinked(const EditorObject& structure)
{
    if (isFor(structure))
    {
        return false;
    }

    for (auto entry = linked.begin(); entry != linked.end(); ++entry)
    {
        if (isSameObjectType(entry->id, structure.id) && entry->cellCol == structure.cellCol &&
            entry->cellRow == structure.cellRow)
        {
            linked.erase(entry);
            return true;
        }
    }

    return false;
}

bool ControlLink::equals(const ControlLink& other) const
{
    if (other.id != id || other.cellCol != cellCol || other.cellRow != cellRow || other.linked.size() != linked.size())
    {
        return false;
    }

    for (const LinkedStructure& entry : linked)
    {
        bool found = false;

        for (const LinkedStructure& theirs : other.linked)
        {
            if (theirs.id == entry.id && theirs.cellCol == entry.cellCol && theirs.cellRow == entry.cellRow)
            {
                found = true;
                break;
            }
        }

        if (!found)
        {
            return false;
        }
    }

    return true;
}

bool ControlLink::hasSameController(const ControlLink& other) const
{
    return id == other.id && cellCol == other.cellCol && cellRow == other.cellRow;
}

bool ControlLink::isControllerClass(int32_t objectClass)
{
    return objectClass > OBJECT_CLASS_DROPZONE && objectClass < OBJECT_CLASS_PERIMETER_ALARM;
}

bool ControlLink::canBeControlled(int32_t targetClass)
{
    constexpr std::array<int32_t, 4> CONTROLLERS = {OBJECT_CLASS_TURRET_CONTROL, OBJECT_CLASS_GATE_CONTROL,
                                                    OBJECT_CLASS_POWER_STATION, OBJECT_CLASS_SENSOR_CONTROL};
    return std::ranges::any_of(CONTROLLERS,
                               [targetClass](int32_t controller) { return controls(controller, targetClass); });
}

bool ControlLink::givesSide(int32_t controllerClass)
{
    return isControllerClass(controllerClass) && controllerClass != OBJECT_CLASS_POWER_STATION;
}

bool ControlLink::isPower() const
{
    return objectLibrary->linkClass(id) == OBJECT_CLASS_POWER_STATION;
}

bool ControlLink::controls(int32_t controllerClass, int32_t targetClass)
{
    switch (controllerClass)
    {
        case OBJECT_CLASS_TURRET_CONTROL:
        {
            return targetClass == OBJECT_CLASS_TURRET;
        }
        case OBJECT_CLASS_GATE_CONTROL:
        {
            return targetClass == OBJECT_CLASS_GATE;
        }
        case OBJECT_CLASS_POWER_STATION:
        {
            return targetClass == OBJECT_CLASS_TURRET_CONTROL || targetClass == OBJECT_CLASS_SENSOR_CONTROL ||
                   targetClass == OBJECT_CLASS_TURRET || targetClass == OBJECT_CLASS_SENSOR_TOWER;
        }
        case OBJECT_CLASS_SENSOR_CONTROL:
        {
            return targetClass == OBJECT_CLASS_SENSOR_TOWER;
        }
        default:
        {
            return false;
        }
    }
}
