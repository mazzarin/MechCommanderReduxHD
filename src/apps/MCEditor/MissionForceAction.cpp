#include "stdafx.h"
#include "MissionForceAction.h"

#include "EditorMap.h"
#include "MoverObject.h"

#include <utility>

SoloStartAction::SoloStartAction(const std::string& name, SingleMap& map)
    : EditorAction(name), _map(map), _force(map.force), _shop(map.shop)
{
}

bool SoloStartAction::redo()
{
    std::swap(_map.force, _force);
    std::swap(_map.shop, _shop);
    return true;
}

bool SoloStartAction::undo()
{
    return redo();
}

EquipmentAction::EquipmentAction(const std::string& name, EditorMap& map, const std::vector<MoverObject*>& units)
    : EditorAction(name), _map(map)
{
    for (const MoverObject* unit : units)
    {
        _units.push_back({.id = unit->id, .col = unit->cellCol, .row = unit->cellRow, .equipment = unit->equipment});
    }
}

bool EquipmentAction::redo()
{
    for (Unit& kept : _units)
    {
        const auto unit = std::ranges::find_if(
            _map.movers, [&kept](const EditorObject* other)
            { return other->id == kept.id && other->cellCol == kept.col && other->cellRow == kept.row; });

        if (unit != _map.movers.end())
        {
            std::swap(static_cast<MoverObject&>(**unit).equipment, kept.equipment);
        }
    }

    return true;
}

bool EquipmentAction::undo()
{
    return redo();
}
