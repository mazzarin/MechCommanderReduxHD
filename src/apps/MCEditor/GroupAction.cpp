#include "stdafx.h"
#include "GroupAction.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "MoverObject.h"
#include "ObjectCopy.h"
#include "ObjectLibrary.h"
#include "Objective.h"
#include "UnitBrain.h"

namespace
{
    /// <summary>Whether <paramref name="orders"/> are the attack orders a unit gets when its own are taken.</summary>
    bool areDefault(UnitBrain& orders)
    {
        AttackBrain attack(BRAIN_ATTACK, DEFAULT_ENGAGE_RADIUS);

        if (orders.type != attack.type || orders.parameterCount() != attack.parameterCount())
        {
            return false;
        }

        for (int32_t i = 0; i < orders.parameterCount(); i++)
        {
            if (!orders.parameter(i)->equals(*attack.parameter(i)))
            {
                return false;
            }
        }

        return true;
    }

    /// <summary>The object of <paramref name="id"/>'s type in <paramref name="list"/> on <paramref name="cell"/>, or null.</summary>
    EditorObject* findIn(const std::list<EditorObject*>& list, uint32_t id, const POINT& cell)
    {
        const auto found = std::ranges::find_if(
            list, [id, &cell](const EditorObject* object)
            { return object->cellCol == cell.x && object->cellRow == cell.y && isSameObjectType(object->id, id); });
        return found != list.end() ? *found : nullptr;
    }
}

GroupAction::GroupAction(const std::string& name, EditorMap* map, bool erase)
    : ObjectsAction(name, map, erase), _onMap(erase)
{
}

GroupAction::~GroupAction() = default;

bool GroupAction::redo()
{
    return erase ? takeOff() : putBack();
}

bool GroupAction::undo()
{
    return erase ? putBack() : takeOff();
}

bool GroupAction::takeOff()
{
    if (!_onMap)
    {
        return true;
    }

    const std::vector<EditorObject*> group = findOnMap();
    const bool allFound = group.size() == objects.size();
    std::vector<Objective*> objectives;
    std::vector<MoverObject*> units;

    for (EditorObject* object : group)
    {
        for (Objective* objective : objectMap->objectives)
        {
            if (std::ranges::contains(objectives, objective) || !objective->referencesObject(*object, *objectMap))
            {
                continue;
            }

            if (!objectMap->askToDeleteObjective(*object, *objective))
            {
                return false;
            }

            objectives.push_back(objective);
        }

        for (EditorObject* other : objectMap->movers)
        {
            auto* unit = static_cast<MoverObject*>(other);

            if (std::ranges::contains(units, unit) || std::ranges::contains(group, other) ||
                !unit->brain->referencesObject(*object, *objectMap))
            {
                continue;
            }

            if (!objectMap->askToResetOrders(*object, *unit))
            {
                return false;
            }

            units.push_back(unit);
        }
    }

    // The objects, as they are now: their sides, settings and orders may have changed since they were recorded.
    for (EditorObject* recorded : objects)
    {
        delete recorded;
    }

    objects.clear();

    for (EditorObject* object : group)
    {
        objects.push_back(object->clone());
    }

    takeLinks(group);
    _orders.clear();

    for (MoverObject* unit : units)
    {
        _orders.push_back({unit->id, {unit->cellCol, unit->cellRow}, std::unique_ptr<UnitBrain>(unit->brain->clone())});
        unit->resetBrain();
    }

    // An objective that refers to an object has no area, whose flag it would have to let go of.
    _objectives.clear();
    size_t place = 0;

    for (auto objective = objectMap->objectives.begin(); objective != objectMap->objectives.end(); place++)
    {
        if (!std::ranges::contains(objectives, *objective))
        {
            ++objective;
            continue;
        }

        _objectives.push_back({place, std::unique_ptr<Objective>(*objective)});
        objective = objectMap->objectives.erase(objective);
    }

    for (const EditorObject* recorded : objects)
    {
        objectMap->removeAnyObject(*recorded, false);
    }

    TileAction::undo();
    _onMap = false;
    return allFound;
}

bool GroupAction::putDown(const CopiedGroup& group)
{
    for (const std::unique_ptr<EditorObject>& object : group.objects)
    {
        recordObject(*object);
    }

    _links = group.links;
    return putBack();
}

bool GroupAction::putBack()
{
    if (_onMap)
    {
        return true;
    }

    // Something else stands there when an undo between was refused (a No to a question). Nothing is put back then.
    if (!std::ranges::all_of(objects, [this](const EditorObject* object) { return objectMap->canPlace(*object); }))
    {
        return false;
    }

    TileAction::redo();
    objectMap->deselectAll();

    for (EditorObject* recorded : objects)
    {
        std::unique_ptr<EditorObject> object(recorded->clone());
        object->selected = true;

        if (objectMap->placeAnyObject(object.get()))
        {
            object.release();
        }
    }

    restoreLinks();
    restoreOrders();

    for (TakenObjective& taken : _objectives)
    {
        std::list<Objective*>& objectives = objectMap->objectives;
        const size_t place = (std::min)(taken.place, objectives.size());
        objectives.insert(std::next(objectives.begin(), static_cast<ptrdiff_t>(place)), taken.objective.release());
    }

    _objectives.clear();
    _onMap = true;
    return true;
}

std::vector<EditorObject*> GroupAction::findOnMap() const
{
    std::vector<EditorObject*> found;

    for (const EditorObject* recorded : objects)
    {
        for (const std::list<EditorObject*>* list : {&objectMap->objects, &objectMap->dropZones, &objectMap->movers})
        {
            if (EditorObject* object = findIn(*list, recorded->id, {recorded->cellCol, recorded->cellRow});
                object != nullptr)
            {
                found.push_back(object);
                break;
            }
        }
    }

    return found;
}

void GroupAction::takeLinks(const std::vector<EditorObject*>& group)
{
    _links.clear();
    _linksFromOthers.clear();
    std::list<ControlLink*>& links = objectMap->controlLinks;

    for (auto it = links.begin(); it != links.end();)
    {
        ControlLink& link = **it;

        if (std::ranges::any_of(group, [&link](const EditorObject* object) { return link.isFor(*object); }))
        {
            _links.push_back(link);
            delete *it;
            it = links.erase(it);
            continue;
        }

        ControlLink taken = link;
        taken.linked.clear();

        for (const EditorObject* object : group)
        {
            if (link.removeLinked(*object))
            {
                taken.addLinked(*object);
            }
        }

        if (!taken.linked.empty())
        {
            _linksFromOthers.push_back(std::move(taken));
        }

        ++it;
    }
}

void GroupAction::restoreLinks()
{
    for (const ControlLink& link : _links)
    {
        auto restored = std::make_unique<ControlLink>(link);

        if (objectMap->addControlLink(restored.get()))
        {
            restored.release();
        }
    }

    for (const ControlLink& taken : _linksFromOthers)
    {
        const auto link = std::ranges::find_if(objectMap->controlLinks, [&taken](const ControlLink* other)
                                               { return other->hasSameController(taken); });

        if (link != objectMap->controlLinks.end())
        {
            (*link)->linked.insert((*link)->linked.end(), taken.linked.begin(), taken.linked.end());
        }
    }
}

void GroupAction::restoreOrders()
{
    for (TakenOrders& taken : _orders)
    {
        EditorObject* unit = findIn(objectMap->movers, taken.id, taken.cell);

        if (unit == nullptr)
        {
            continue;
        }

        UnitBrain*& orders = static_cast<MoverObject*>(unit)->brain;

        if (areDefault(*orders))
        {
            delete orders;
            orders = taken.orders.release();
        }
    }

    _orders.clear();
}
