#include "stdafx.h"
#include "GroupAction.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "ObjectCopy.h"
#include "ObjectLibrary.h"

#include <unordered_map>

namespace
{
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

    // The objects, as they are now: their sides, settings and orders may have changed since they were recorded.
    forgetObjects();

    for (EditorObject* object : group)
    {
        addRecord(object->clone());
    }

    _places = std::move(places);
    takeLinks(group);
    _references.take(*objectMap, *lost);

    objectMap->removeObjects(group);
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

    // The map sorts a new object in; one that was there goes back where it was.
    std::vector<EditorObject*> placed;
    std::vector<size_t> places;
    auto place = _places.begin();

    for (EditorObject* recorded : objects)
    {
        std::unique_ptr<EditorObject> object(recorded->clone());
        object->selected = select || object->selected;

        if (objectMap->takeCells(*object))
        {
            placed.push_back(object.release());

            if (place != _places.end())
            {
                places.push_back(*place);
            }
        }

        if (place != _places.end())
        {
            ++place;
        }
    }

    objectMap->addToLists(placed, places);
    restoreLinks();
    _references.putBack(*objectMap);
    return true;
}

bool GroupAction::canPutBack(EditorMap& map, const std::vector<const GroupAction*>& groups, CString& refusal)
{
    refusal.Empty();
    std::vector<const TakenReferences*> references;

    for (const GroupAction* group : groups)
    {
        if (!std::ranges::all_of(group->objects, [&map](const EditorObject* object) { return map.canPlace(*object); }))
        {
            return false;
        }

        references.push_back(&group->_references);
    }

    return TakenReferences::haveRoom(map, references, {}, refusal);
}

std::vector<EditorObject*> GroupAction::findOnMap(std::vector<size_t>& places) const
{
    std::vector<EditorObject*> found;
    std::unordered_multimap<int64_t, const EditorObject*> wanted;

    for (const EditorObject* recorded : objects)
    {
        wanted.emplace(cellKey(recorded->cellCol, recorded->cellRow), recorded);
    }

    for (const std::list<EditorObject*>* list : {&objectMap->objects, &objectMap->dropZones, &objectMap->movers})
    {
        size_t place = 0;

        for (EditorObject* object : *list)
        {
            const auto [first, last] = wanted.equal_range(cellKey(object->cellCol, object->cellRow));
            const auto recorded =
                std::find_if(first, last, [object](const auto& other) { return other.second->isLike(*object); });

            if (recorded != last)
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
