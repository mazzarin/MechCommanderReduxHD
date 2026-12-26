#include "stdafx.h"
#include "MissionForceAction.h"

#include "EditorMap.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "lib/MCOptionalRef.h"

#include <algorithm>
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

std::unique_ptr<SoloStartAction> startSolo(const std::string& name, SingleMap& map, const MCMissionForce& force,
                                           const MCMissionShop& shop)
{
    if (force == map.force && shop == map.shop)
    {
        return nullptr;
    }

    auto action = std::make_unique<SoloStartAction>(name, map);
    map.force = force;
    map.shop = shop;
    return action;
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

std::unique_ptr<EquipmentAction> equipUnits(const std::string& name, EditorMap& map,
                                            const std::vector<MoverObject*>& units,
                                            const std::optional<std::vector<MCNamedCount>>& equipment,
                                            MoverObject& unit, std::optional<int32_t> variant)
{
    const MCOptionalRef<int32_t> before = variantOf(unit);
    const bool isOtherVariant = before.has_value() && variant.has_value() && before->get() != *variant;

    if (!isOtherVariant &&
        std::ranges::all_of(units, [&equipment](const MoverObject* one) { return one->equipment == equipment; }))
    {
        return nullptr;
    }

    std::vector<MoverObject*> changed = units;

    if (!std::ranges::contains(changed, &unit))
    {
        changed.push_back(&unit);
    }

    auto action = std::make_unique<EquipmentAction>(name, map, changed);
    std::ranges::for_each(units, [&equipment](MoverObject* one) { one->equipment = equipment; });

    if (isOtherVariant)
    {
        before->get() = *variant;
    }

    return action;
}
