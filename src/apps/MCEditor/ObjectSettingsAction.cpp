#include "stdafx.h"
#include "ObjectSettingsAction.h"
#include "ControlLink.h"
#include "EditorMap.h"
#include "EditorObject.h"

#include <algorithm>
#include <utility>

namespace
{
    /// <summary>The steps' names in the Edit menu.</summary>
    constexpr const char* SIDE_NAME = "Side";
    constexpr const char* LOOKS_NAME = "Building Settings";
}

ObjectPlace::ObjectPlace(const EditorObject& object) : id(object.id), col(object.cellCol), row(object.cellRow)
{
}

MCOptionalRef<EditorObject> ObjectPlace::findOn(const EditorMap& map) const
{
    for (const std::list<EditorObject*>* const objects : {&map.objects, &map.movers, &map.dropZones})
    {
        const auto found =
            std::ranges::find_if(*objects, [this](const EditorObject* object)
                                 { return object->id == id && object->cellCol == col && object->cellRow == row; });

        if (found != objects->end())
        {
            return **found;
        }
    }

    return std::nullopt;
}

SideAction::SideAction(EditorMap& map, const std::vector<EditorObject*>& objects) : EditorAction(SIDE_NAME), _map(map)
{
    std::ranges::transform(objects, std::back_inserter(_sides), [](const EditorObject* object)
                           { return Side{ObjectPlace(*object), object->side, object->isLeftAlone}; });
}

bool SideAction::redo()
{
    for (Side& kept : _sides)
    {
        if (const MCOptionalRef<EditorObject> object = kept.of.findOn(_map); object.has_value())
        {
            std::swap(object->get().side, kept.side);
            std::swap(object->get().isLeftAlone, kept.isLeftAlone);
        }
    }

    return true;
}

bool SideAction::undo()
{
    return redo();
}

LooksAction::LooksAction(EditorMap& map, const EditorObject& building)
    : EditorAction(LOOKS_NAME)
    , _map(map)
    , _of(building)
    , _label(building.label)
    , _animation(building.animation)
    , _salvage(building.salvage)
    , _isLeftAlone(building.isLeftAlone)
{
}

bool LooksAction::redo()
{
    if (const MCOptionalRef<EditorObject> building = _of.findOn(_map); building.has_value())
    {
        std::swap(building->get().label, _label);
        std::swap(building->get().animation, _animation);
        std::swap(building->get().salvage, _salvage);
        std::swap(building->get().isLeftAlone, _isLeftAlone);
    }

    return true;
}

bool LooksAction::undo()
{
    return redo();
}

std::unique_ptr<LooksAction> giveLooks(EditorMap& map, EditorObject& building, const std::string& label,
                                       int32_t animation, const std::vector<MCNamedCount>& salvage)
{
    const bool hasNewSalvage = building.salvage != salvage;

    if (building.label == label && building.animation == animation && !hasNewSalvage)
    {
        return nullptr;
    }

    auto action = std::make_unique<LooksAction>(map, building);
    building.label = label;
    building.animation = animation;
    building.salvage = salvage;
    building.isLeftAlone = building.isLeftAlone && (!hasNewSalvage || salvage.empty());
    return action;
}

std::unique_ptr<SideAction> giveSide(EditorMap& map, EditorObject& object, int32_t side)
{
    std::vector<EditorObject*> changed = {&object};

    if (const ControlLink* const link = map.controlLinkFor(object); link != nullptr && !link->isPower())
    {
        for (const LinkedStructure& linked : link->linked)
        {
            // EB-090: the original writes the side through a null object when no object is on the cell.
            if (EditorObject* const controlled = map.objectAt(linked.cellCol, linked.cellRow); controlled != nullptr)
            {
                changed.push_back(controlled);
            }
        }
    }

    std::erase_if(changed, [side](const EditorObject* one) { return one->side == side && !one->isLeftAlone; });

    if (changed.empty())
    {
        return nullptr;
    }

    auto action = std::make_unique<SideAction>(map, changed);
    std::ranges::for_each(changed,
                          [side](EditorObject* one)
                          {
                              one->side = side;
                              one->isLeftAlone = false;
                          });
    return action;
}
