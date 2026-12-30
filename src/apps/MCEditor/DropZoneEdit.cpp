#include "stdafx.h"
#include "DropZoneEdit.h"

#include "EditorMap.h"
#include "EditorObject.h"

#include <algorithm>
#include <iterator>
#include <utility>

DropZoneAction::DropZoneAction(const std::string& name, EditorMap& map, const std::vector<EditorObject*>& zones)
    : EditorAction(name), _map(map)
{
    std::ranges::transform(
        zones, std::back_inserter(_zones), [](const EditorObject* zone)
        { return Zone{.side = zone->side, .col = zone->cellCol, .row = zone->cellRow, .formation = zone->formation}; });
}

bool DropZoneAction::redo()
{
    for (Zone& kept : _zones)
    {
        const auto zone = std::ranges::find_if(
            _map.dropZones, [&kept](const EditorObject* other)
            { return other->side == kept.side && other->cellCol == kept.col && other->cellRow == kept.row; });

        if (zone != _map.dropZones.end())
        {
            std::swap((*zone)->formation, kept.formation);
        }
    }

    return true;
}

bool DropZoneAction::undo()
{
    return redo();
}

std::vector<EditorObject*> selectedDropZones(const EditorMap& map)
{
    std::vector<EditorObject*> zones;
    std::ranges::copy_if(map.dropZones, std::back_inserter(zones), &EditorObject::selected);
    return zones;
}

DropZoneChoice sharedFormation(const std::vector<EditorObject*>& zones)
{
    const auto shared = [&zones](int32_t MCDropZoneFormation::* part) -> std::optional<int32_t>
    {
        const auto of = [part](const EditorObject* zone) { return zone->formation.*part; };
        const bool isOne =
            !zones.empty() &&
            std::ranges::all_of(zones, [value = of(zones.front())](int32_t other) { return other == value; }, of);
        return isOne ? std::optional(of(zones.front())) : std::nullopt;
    };

    return {.facing = shared(&MCDropZoneFormation::Facing), .square = shared(&MCDropZoneFormation::Square)};
}

std::unique_ptr<DropZoneAction> formDropZones(const std::string& name, EditorMap& map,
                                              const std::vector<EditorObject*>& zones, const DropZoneChoice& choice)
{
    const auto formed = [&choice](const EditorObject* zone)
    {
        MCDropZoneFormation formation = zone->formation;
        formation.Facing = choice.facing.value_or(formation.Facing);

        // Another square in place of the places they had.
        if (choice.square.value_or(formation.Square) != formation.Square)
        {
            formation.Square = *choice.square;
            formation.Rest.reset();
        }

        return formation;
    };

    if (!MCDropZone::IsWay(choice.facing.value_or(0)) || !MCDropZone::IsWay(choice.square.value_or(0)) ||
        std::ranges::all_of(zones, [&formed](const EditorObject* zone) { return zone->formation == formed(zone); }))
    {
        return nullptr;
    }

    auto action = std::make_unique<DropZoneAction>(name, map, zones);
    std::ranges::for_each(zones, [&formed](EditorObject* zone) { zone->formation = formed(zone); });
    return action;
}
