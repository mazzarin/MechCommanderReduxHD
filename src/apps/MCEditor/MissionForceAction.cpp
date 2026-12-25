#include "stdafx.h"
#include "MissionForceAction.h"

#include "EditorMap.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "lib/MCOptionalRef.h"

#include <utility>

namespace
{
    MCOptionalRef<int32_t> variantOf(EditorObject& unit)
    {
        return objectIdClass(unit.id) == OBJECT_CLASS_MECH
                   ? MCOptionalRef<int32_t>(static_cast<MechObject&>(unit).variant)
                   : std::nullopt;
    }
}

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
    for (MoverObject* unit : units)
    {
        const MCOptionalRef<int32_t> variant = variantOf(*unit);
        _units.push_back({.id = unit->id,
                          .col = unit->cellCol,
                          .row = unit->cellRow,
                          .equipment = unit->equipment,
                          .variant = variant.has_value() ? std::optional(variant->get()) : std::nullopt});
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

            if (const MCOptionalRef<int32_t> variant = variantOf(**unit);
                variant.has_value() && kept.variant.has_value())
            {
                std::swap(variant->get(), *kept.variant);
            }
        }
    }

    return true;
}

bool EquipmentAction::undo()
{
    return redo();
}
