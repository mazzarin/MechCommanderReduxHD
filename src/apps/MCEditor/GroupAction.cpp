#include "stdafx.h"
#include "GroupAction.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "MissionFile.h"
#include "MoverObject.h"
#include "ObjectCopy.h"
#include "ObjectLibrary.h"
#include "Objective.h"
#include "UnitBrain.h"
#include "resource.h"

namespace
{
    /// <summary>Whether <paramref name="orders"/> are the attack orders a unit gets when its own are taken.</summary>
    bool areDefault(UnitBrain& orders)
    {
        AttackBrain attack(BRAIN_ATTACK, DEFAULT_ENGAGE_RADIUS);

        if (orders.type != attack.type || orders.parameterCount() != attack.parameterCount() || orders.isScripted())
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

    /// <summary>How many of <paramref name="map"/>'s objectives are <paramref name="side"/>'s.</summary>
    size_t objectivesOf(const EditorMap& map, int32_t side)
    {
        return static_cast<size_t>(
            std::ranges::count_if(map.objectives, [side](const Objective* other) { return other->side == side; }));
    }

    /// <summary>Position <paramref name="place"/> of <paramref name="list"/>, its end when it is shorter.</summary>
    template <typename Item> typename std::list<Item>::iterator positionOf(std::list<Item>& list, size_t place)
    {
        return std::next(list.begin(), static_cast<ptrdiff_t>((std::min)(place, list.size())));
    }

    /// <summary>Moves <paramref name="item"/> to position <paramref name="place"/> of <paramref name="list"/>.</summary>
    template <typename Item> void moveTo(std::list<Item*>& list, Item* item, size_t place)
    {
        list.remove(item);
        list.insert(positionOf(list, place), item);
    }
}

GroupAction::GroupAction(const std::string& name, EditorMap* map, bool erase) : ObjectsAction(name, map, erase)
{
}

GroupAction::~GroupAction() = default;

bool GroupAction::redo()
{
    return erase ? takeOff() : paste();
}

bool GroupAction::undo()
{
    return erase ? putBack(true) : takeBack();
}

void GroupAction::setTiles(const std::vector<TileRecord>& tiles, std::vector<POINT> chosen)
{
    for (const TileRecord& tile : tiles)
    {
        recordTile(tile.col, tile.row, tile.tile);
    }

    _chosenTiles = std::move(chosen);
}

void GroupAction::setStranded(const std::vector<EditorObject*>& stranded)
{
    if (stranded.empty())
    {
        return;
    }

    _stranded = std::make_unique<GroupAction>(name, objectMap, true);

    for (EditorObject* object : stranded)
    {
        _stranded->recordObject(*object);
    }
}

bool GroupAction::paste()
{
    refusal.Empty();

    if (_stranded != nullptr && !_stranded->takeOff())
    {
        return false;
    }

    if (putBack(true))
    {
        return true;
    }

    if (_stranded != nullptr)
    {
        _stranded->putBack(false);
    }

    return false;
}

bool GroupAction::takeBack()
{
    if (!takeOff())
    {
        return false;
    }

    if (_stranded == nullptr || _stranded->putBack(false))
    {
        if (!_chosenTiles.empty())
        {
            objectMap->deselectAll();
        }

        return true;
    }

    putBack(true);
    refusal = _stranded->refusal;
    return false;
}

bool GroupAction::takeOff()
{
    refusal.Empty();
    std::vector<size_t> places;
    const std::vector<EditorObject*> group = findOnMap(places);

    if (group.size() != objects.size())
    {
        return false;
    }

    const std::optional<LostReferences> lost = objectMap->askToTakeOff(group);

    if (!lost)
    {
        return false;
    }

    const NumberedObjectives numbered = numberedObjectives(*objectMap);
    // The objects, as they are now: their sides, settings and orders may have changed since they were recorded.
    forgetObjects();

    for (EditorObject* object : group)
    {
        objects.push_back(object->clone());
    }

    _places = std::move(places);
    takeLinks(group);
    _orders.clear();

    for (MoverObject* unit : lost->units)
    {
        _orders.push_back({unit->id, {unit->cellCol, unit->cellRow}, std::unique_ptr<UnitBrain>(unit->brain->clone())});
        unit->resetBrain();
    }

    // An objective that refers to an object has no area, whose flag it would have to let go of.
    _objectives.clear();
    std::map<int32_t, size_t> ofSide;

    for (const Objective* objective : lost->objectives)
    {
        ofSide[objective->side] = objectivesOf(*objectMap, objective->side);
    }

    size_t place = 0;

    for (auto objective = objectMap->objectives.begin(); objective != objectMap->objectives.end(); place++)
    {
        if (!std::ranges::contains(lost->objectives, *objective))
        {
            ++objective;
            continue;
        }

        _objectives.push_back({place, std::unique_ptr<Objective>(*objective), ofSide[(*objective)->side]});
        objective = objectMap->objectives.erase(objective);
    }

    renumberObjectives(*objectMap, numbered);

    for (const EditorObject* recorded : objects)
    {
        objectMap->removeAnyObject(*recorded, false);
    }

    return TileAction::undo();
}

bool GroupAction::putDown(const CopiedGroup& group)
{
    for (const std::unique_ptr<EditorObject>& object : group.objects)
    {
        recordObject(*object);
    }

    // After the map's own.
    for (const ControlLink& links : group.links)
    {
        _links.push_back({objectMap->controlLinks.size() + _links.size(), links});
    }

    if (!paste())
    {
        // Nothing to undo then.
        forgetObjects();
        return false;
    }

    return true;
}

void GroupAction::forgetObjects()
{
    for (EditorObject* recorded : objects)
    {
        delete recorded;
    }

    objects.clear();
}

bool GroupAction::putBack(bool select)
{
    // All of it or nothing.
    if (!canPutBack(*objectMap, {this}, refusal))
    {
        return false;
    }

    TileAction::redo();

    if (select)
    {
        objectMap->deselectAll();
        objectMap->selectTiles(_chosenTiles);
    }

    size_t i = 0;

    for (EditorObject* recorded : objects)
    {
        std::unique_ptr<EditorObject> object(recorded->clone());
        object->selected = select || object->selected;

        if (objectMap->placeAnyObject(object.get()))
        {
            // The map sorts a new object in; one that was there goes back where it was.
            if (i < _places.size())
            {
                moveTo(objectMap->listOf(*object), object.get(), _places[i]);
            }

            object.release();
        }

        i++;
    }

    restoreLinks();
    restoreOrders();
    const NumberedObjectives numbered = numberedObjectives(*objectMap);

    for (TakenObjective& taken : _objectives)
    {
        std::list<Objective*>& objectives = objectMap->objectives;
        objectives.insert(positionOf(objectives, taken.place), taken.objective.release());
    }

    _objectives.clear();
    renumberObjectives(*objectMap, numbered);
    return true;
}

bool GroupAction::canPutBack(EditorMap& map, const std::vector<const GroupAction*>& groups, CString& refusal)
{
    refusal.Empty();
    std::map<int32_t, size_t> objectives;
    // A map can be opened with more than a side may have.
    std::map<int32_t, size_t> most;

    for (const GroupAction* group : groups)
    {
        if (!std::ranges::all_of(group->objects, [&map](const EditorObject* object) { return map.canPlace(*object); }))
        {
            return false;
        }

        for (const TakenObjective& taken : group->_objectives)
        {
            const int32_t side = taken.objective->side;
            objectives.try_emplace(side, objectivesOf(map, side)).first->second++;
            size_t& limit = most.try_emplace(side, MAX_SIDE_OBJECTIVES).first->second;
            limit = (std::max)(limit, taken.ofSide);
        }
    }

    for (const GroupAction* group : groups)
    {
        for (const TakenObjective& taken : group->_objectives)
        {
            if (const int32_t side = taken.objective->side; objectives.at(side) > most.at(side))
            {
                refusal.Format(IDS_OBJECTIVE_NO_ROOM, static_cast<LPCTSTR>(taken.objective->name),
                               static_cast<int>(MAX_SIDE_OBJECTIVES));
                return false;
            }
        }
    }

    return true;
}

std::vector<EditorObject*> GroupAction::findOnMap(std::vector<size_t>& places) const
{
    std::vector<EditorObject*> found;
    std::list<const EditorObject*> wanted(objects.begin(), objects.end());

    for (const std::list<EditorObject*>* list : {&objectMap->objects, &objectMap->dropZones, &objectMap->movers})
    {
        size_t place = 0;

        for (EditorObject* object : *list)
        {
            const auto recorded =
                std::ranges::find_if(wanted, [object](const EditorObject* other) { return other->isLike(*object); });

            if (recorded != wanted.end())
            {
                wanted.erase(recorded);
                found.push_back(object);
                places.push_back(place);
            }

            place++;
        }
    }

    return found;
}

void GroupAction::takeLinks(const std::vector<EditorObject*>& group)
{
    _links.clear();
    _linksFromOthers.clear();
    std::list<ControlLink*>& links = objectMap->controlLinks;
    size_t place = 0;

    for (auto it = links.begin(); it != links.end(); place++)
    {
        ControlLink& link = **it;

        if (std::ranges::any_of(group, [&link](const EditorObject* object) { return link.isFor(*object); }))
        {
            _links.push_back({place, link});
            delete *it;
            it = links.erase(it);
            continue;
        }

        ControlLink controller = link;
        controller.linked.clear();
        size_t linkedPlace = 0;

        for (auto linked = link.linked.begin(); linked != link.linked.end(); linkedPlace++)
        {
            const auto isIt = [&linked](const EditorObject* object)
            {
                return object->cellCol == linked->cellCol && object->cellRow == linked->cellRow &&
                       isSameObjectType(object->id, linked->id);
            };

            if (std::ranges::none_of(group, isIt))
            {
                ++linked;
                continue;
            }

            _linksFromOthers.push_back({controller, linkedPlace, *linked});
            linked = link.linked.erase(linked);
        }

        ++it;
    }
}

void GroupAction::restoreLinks()
{
    for (const TakenLinks& taken : _links)
    {
        auto restored = std::make_unique<ControlLink>(taken.links);

        if (objectMap->addControlLink(restored.get()))
        {
            moveTo(objectMap->controlLinks, restored.release(), taken.place);
        }
    }

    for (const TakenLinked& taken : _linksFromOthers)
    {
        const auto link = std::ranges::find_if(objectMap->controlLinks, [&taken](const ControlLink* other)
                                               { return other->hasSameController(taken.controller); });

        if (link != objectMap->controlLinks.end())
        {
            std::list<LinkedStructure>& linked = (*link)->linked;
            linked.insert(positionOf(linked, taken.place), taken.linked);
        }
    }
}

void GroupAction::restoreOrders()
{
    for (TakenOrders& taken : _orders)
    {
        const auto unit = std::ranges::find_if(objectMap->movers,
                                               [&taken](const EditorObject* other)
                                               {
                                                   return other->cellCol == taken.cell.x &&
                                                          other->cellRow == taken.cell.y &&
                                                          isSameObjectType(other->id, taken.id);
                                               });

        if (unit == objectMap->movers.end())
        {
            continue;
        }

        UnitBrain*& orders = static_cast<MoverObject*>(*unit)->brain;

        if (areDefault(*orders))
        {
            delete orders;
            orders = taken.orders.release();
        }
    }

    _orders.clear();
}
