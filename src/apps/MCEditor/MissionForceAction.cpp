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
        _units.push_back({.of = ObjectPlace(*unit),
                          .equipment = unit->equipment,
                          .unitFile = unit->unitFile,
                          .body = unit->body,
                          .variant = variant.has_value() ? std::optional(variant->get()) : std::nullopt});
    }
}

bool EquipmentAction::redo()
{
    for (Unit& kept : _units)
    {
        if (const MCOptionalRef<EditorObject> unit = kept.of.findOn(_map); unit.has_value())
        {
            auto& mover = static_cast<MoverObject&>(unit->get());
            std::swap(mover.equipment, kept.equipment);
            std::swap(mover.unitFile, kept.unitFile);
            std::swap(mover.body, kept.body);

            if (const MCOptionalRef<int32_t> variant = variantOf(unit->get());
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
    std::ranges::for_each(units,
                          [&equipment](MoverObject* one)
                          {
                              if (one->equipment != equipment)
                              {
                                  one->unitFile.clear();
                                  one->body = 0;
                              }

                              one->equipment = equipment;
                          });

    if (isOtherVariant)
    {
        before->get() = *variant;
        unit.unitFile.clear();
        unit.body = 0;
    }

    return action;
}
