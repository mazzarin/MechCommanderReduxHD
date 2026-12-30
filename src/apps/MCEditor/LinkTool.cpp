#include "stdafx.h"
#include "LinkTool.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorTile.h"
#include "MapDocument.h"
#include "ObjectLibrary.h"
#include "X87Extended.h"
#include "resource.h"

#include <algorithm>

namespace
{
    /// <summary>The Link and Unlink cursors' hot spots.</summary>
    inline constexpr int32_t LINK_HOT_X = 9;
    inline constexpr int32_t LINK_HOT_Y = 0x10;
    inline constexpr int32_t UNLINK_HOT_X = 8;
    inline constexpr int32_t UNLINK_HOT_Y = 0x17;
    /// <summary>The longest action name the tool loads (a 256-byte buffer).</summary>
    inline constexpr int ACTION_NAME_SIZE = 0x100;
    /// <summary>The side a remade set's structures take when its control structure is gone.</summary>
    inline constexpr int32_t DEFAULT_SIDE = 1;

    /// <summary>The object's class where links are made (<see cref="ObjectLibrary::linkClass"/>).</summary>
    int32_t classOf(const EditorObject& object)
    {
        return objectLibrary->linkClass(object.id);
    }
}

LinkAction::LinkAction(const std::string& name, EditorMap* map) : EditorAction(name), map(map)
{
}

bool LinkAction::redo()
{
    return undo();
}

void LinkAction::record(const ControlLink& link, Change change)
{
    POINT cell;
    link.getCell(&cell);

    for (Record& existing : records)
    {
        POINT recorded;
        existing.link.getCell(&recorded);

        if (recorded.x == cell.x && recorded.y == cell.y)
        {
            // Port: a set changed and then removed in one use is made again as it was before both. In the original the undo
            // looks for it to swap, and finds none.
            if (existing.change == Change::Changed && change == Change::Removed)
            {
                existing.change = change;
            }

            return;
        }
    }

    records.push_back({link, change});
}

void LinkAction::recordSide(const EditorObject& structure)
{
    const auto isKept = [&structure](const SideRecord& entry)
    { return entry.cell.x == structure.cellCol && entry.cell.y == structure.cellRow; };

    if (std::ranges::none_of(sides, isKept))
    {
        sides.push_back({{structure.cellCol, structure.cellRow}, structure.side, structure.isLeftAlone});
    }
}

bool LinkAction::undo()
{
    // Before the links: a set made again gives its structures its control's side.
    for (SideRecord& entry : sides)
    {
        if (EditorObject* structure = map->objectCoveringCell(entry.cell.x, entry.cell.y); structure != nullptr)
        {
            std::swap(structure->side, entry.side);
            std::swap(structure->isLeftAlone, entry.isLeftAlone);
        }
    }

    for (auto it = records.rbegin(); it != records.rend(); ++it)
    {
        Record& entry = *it;
        POINT cell;
        entry.link.getCell(&cell);

        switch (entry.change)
        {
            case Change::Created:
            {
                entry.change = Change::Removed;

                if (const EditorObject* controller = map->objectCoveringCell(cell.x, cell.y); controller != nullptr)
                {
                    // EB-160 (fixed): the original takes the first set the structure is in, so a turret control's could be
                    // its power station's.
                    if (ControlLink* current = map->controlLinkFor(*controller); current != nullptr)
                    {
                        entry.link = *current;
                        map->removeControlLink(*current);
                    }
                }

                break;
            }

            case Change::Removed:
            {
                entry.change = Change::Created;
                auto* remade = new ControlLink(entry.link);
                const int32_t count = remade->linkedCount();
                std::vector<POINT> cells(static_cast<size_t>(count));
                remade->getLinkedCells(cells.data(), count);

                // EB-087: the original keeps a set it couldn't add allocated, and the cells too.
                if (!map->addControlLink(remade))
                {
                    delete remade;
                }

                const EditorObject* controller = map->objectCoveringCell(cell.x, cell.y);
                const int32_t side = controller != nullptr ? controller->side : DEFAULT_SIDE;

                for (const POINT& linked : cells)
                {
                    // EB-160 (fixed): what a power station feeds keeps its own side, as linking leaves it.
                    if (EditorObject* structure = map->objectCoveringCell(linked.x, linked.y);
                        structure != nullptr && controller != nullptr && ControlLink::givesSide(classOf(*controller)))
                    {
                        structure->side = side;
                    }
                }

                break;
            }

            case Change::Changed:
            {
                const EditorObject* controller = map->objectCoveringCell(cell.x, cell.y);

                if (controller == nullptr)
                {
                    return false;
                }

                if (ControlLink* current = map->controlLinkFor(*controller); current != nullptr)
                {
                    std::swap(*current, entry.link);
                }

                break;
            }
        }
    }

    return true;
}

LinkTool::LinkTool(MapDocument& document, bool link)
    : CursorTool(link ? IDB_LINK_CURSOR : IDB_UNLINK_CURSOR, link ? LINK_HOT_X : UNLINK_HOT_X,
                 link ? LINK_HOT_Y : UNLINK_HOT_Y)
    , document(document)
    , link(link)
{
}

LinkTool::~LinkTool()
{
    if (EditorMap* map = document.map; map != nullptr)
    {
        // Original behaviour: the line's mark goes by its position, then the marks at (0, 0) go.
        map->removeMark(nullptr, markX, markY);
        map->removeMark(marker, 0, 0);
        delete marker;
    }
}

POINT LinkTool::cellView(EditorMap& map, int32_t col, int32_t row)
{
    using X = X87Extended;
    const X cellSize = X(tileWorldWidth) / X(MAP_CELLS_PER_TILE);
    const auto x = static_cast<int32_t>((X(col) * cellSize).truncate());
    const auto y = static_cast<int32_t>((X(row) * cellSize).truncate());
    int32_t viewX = 0;
    int32_t viewY = 0;
    map.mapToView(x, y, map.terrainHeight(x, y), &viewX, &viewY);
    return {viewX, viewY};
}

EditorObject* LinkTool::structureAt(EditorMap& map, int32_t x, int32_t y)
{
    int32_t col = 0;
    int32_t row = 0;
    EditorObject* const structure = map.viewToCell(x, y, &col, &row) ? map.objectCoveringCell(col, row) : nullptr;
    const POINT cell = structure != nullptr ? POINT{structure->cellCol, structure->cellRow} : POINT{-1, -1};

    if (cell.x != pointedCell.x || cell.y != pointedCell.y)
    {
        pointedCell = cell;
        isWorkedOn = false;
    }

    return structure;
}

EditorObject* LinkTool::taken(EditorMap& map) const
{
    EditorObject* const structure =
        controllerClass != -1 ? map.objectCoveringCell(controllerCol, controllerRow) : nullptr;
    return structure != nullptr && isSameObjectType(structure->id, controllerId) ? structure : nullptr;
}

void LinkTool::release(EditorMap& map)
{
    controllerClass = -1;
    isControlAwaited = false;

    if (marker != nullptr)
    {
        map.removeMark(marker, markX, markY);
        delete marker;
        marker = nullptr;
        controllerCol = -1;
        controllerRow = -1;
    }
}

bool LinkTool::begin(EditorMap& map)
{
    char name[ACTION_NAME_SIZE];

    if (LoadStringA(GetModuleHandleA(nullptr), IDS_LINK, name, ACTION_NAME_SIZE) == 0)
    {
        name[0] = '\0';
    }

    linkAction = new LinkAction(name, &map);
    isWorkedOn = false;
    return true;
}

EditorAction* LinkTool::end()
{
    if (linkAction == nullptr)
    {
        return nullptr;
    }

    if (!linkAction->records.empty() || !linkAction->sides.empty())
    {
        return linkAction;
    }

    delete linkAction;
    linkAction = nullptr;
    return nullptr;
}

bool LinkTool::apply(EditorMap& map, int32_t x, int32_t y, ToolKeys keys)
{
    if (!link)
    {
        return applyAgain(map, x, y, keys);
    }

    EditorObject* target = structureAt(map, x, y);

    // The original reads the object without testing for one; canApply refuses an empty cell first.
    if (target == nullptr)
    {
        return false;
    }

    if (isWorkedOn)
    {
        return true;
    }

    isWorkedOn = true;

    if (taken(map) == nullptr)
    {
        release(map);
    }

    if (isControlAwaited)
    {
        return applyToControl(map, *target);
    }

    if (controllerClass == -1 && !ControlLink::isControllerClass(classOf(*target)))
    {
        take(map, *target, false);
        return true;
    }

    if (ControlLink::isControllerClass(classOf(*target)))
    {
        if (taken(map) == target)
        {
            release(map);
            return true;
        }

        // A power station goes on taking the controls it feeds; any other control structure is taken instead.
        if (!ControlLink::controls(controllerClass, classOf(*target)))
        {
            release(map);
        }
    }

    if (controllerClass == -1)
    {
        takeControl(map, *target);
        return true;
    }

    return linkToTaken(map, *target);
}

void LinkTool::take(EditorMap& map, const EditorObject& structure, bool asControl)
{
    release(map);
    controllerClass = classOf(structure);
    controllerId = structure.id;
    isControlAwaited = !asControl;
    const POINT view = cellView(map, structure.cellCol, structure.cellRow);
    markX = view.x;
    markY = view.y;
    marker = new LinkMarker();
    map.addMark(marker, markX, markY);
    controllerCol = structure.cellCol;
    controllerRow = structure.cellRow;
}

bool LinkTool::applyToControl(EditorMap& map, EditorObject& target)
{
    EditorObject* const structure = taken(map);

    if (structure == &target)
    {
        release(map);
        return true;
    }

    if (structure == nullptr || !ControlLink::controls(classOf(target), controllerClass))
    {
        return false;
    }

    // Not takeControl: a set that it would make is a step to undo, and linkToTaken makes one.
    take(map, target, true);
    return linkToTaken(map, *structure);
}

void LinkTool::takeControl(EditorMap& map, const EditorObject& target)
{
    take(map, target, true);

    // Port: the original records the set it has, unchanged: a step to undo that does nothing, and the end of Redo.
    if (map.controlLinkFor(target) != nullptr)
    {
        return;
    }

    auto* const links = new ControlLink(target);
    const bool added = map.addControlLink(links);
    linkAction->record(*links, LinkAction::Change::Created);

    // EB-087: the original keeps a set it couldn't add allocated.
    if (!added)
    {
        delete links;
    }
}

void LinkTool::takeOver(EditorObject& structure)
{
    if (structure.isLeftAlone)
    {
        linkAction->recordSide(structure);
        structure.isLeftAlone = false;
    }
}

bool LinkTool::linkToTaken(EditorMap& map, EditorObject& target)
{
    EditorObject* const controller = taken(map);

    if (controller == nullptr)
    {
        return false;
    }

    takeOver(*controller);
    takeOver(target);
    ControlLink* links = map.controlLinkFor(*controller);
    // EB-087: the original keeps a set it couldn't add allocated; the port frees it at the end.
    std::unique_ptr<ControlLink> unadded;

    if (links == nullptr)
    {
        // Port: an undo between the two clicks took the control structure's set away. The original makes one of the clicked
        // structure's.
        links = new ControlLink(*controller);

        if (!map.addControlLink(links))
        {
            unadded.reset(links);
        }

        linkAction->record(*links, LinkAction::Change::Created);
    }

    // Port: the control structure that has it, or the power station for one. The original takes the first set that names it,
    // which for a turret control may be its own, so two power stations had it. A finished map can have it in more.
    for (ControlLink* const other : map.controlLinks)
    {
        if (other != links && other->isPower() == links->isPower() && other->isLinked(target))
        {
            linkAction->record(*other, LinkAction::Change::Changed);
            other->removeLinked(target);
        }
    }

    // EB-086 (fixed): the original recorded this only for a structure another control had, so linking any other one
    // couldn't be undone, and nothing knew that the map had changed.
    if (!links->isLinked(target))
    {
        linkAction->record(*links, LinkAction::Change::Changed);
        links->addLinked(target);
    }

    if (ControlLink::givesSide(controllerClass) && target.side != controller->side)
    {
        linkAction->recordSide(target);
        target.side = controller->side;
    }

    return true;
}

void LinkTool::removeLinks(EditorMap& map, const EditorObject& structure)
{
    if (ControlLink* const links = map.controlLinkFor(structure); links != nullptr)
    {
        linkAction->record(*links, LinkAction::Change::Removed);
        map.removeControlLink(*links);
    }

    for (ControlLink* const owner : map.controlLinks)
    {
        if (owner->isLinked(structure))
        {
            linkAction->record(*owner, LinkAction::Change::Changed);
            owner->removeLinked(structure);
        }
    }
}

bool LinkTool::applyAgain(EditorMap& map, int32_t x, int32_t y, [[maybe_unused]] ToolKeys keys)
{
    EditorObject* const target = structureAt(map, x, y);

    if (target == nullptr)
    {
        return false;
    }

    if (isWorkedOn)
    {
        return true;
    }

    isWorkedOn = true;
    takeOver(*target);

    if (ControlLink* links = map.controlLinkFor(*target); links != nullptr)
    {
        linkAction->record(*links, LinkAction::Change::Removed);
        map.removeControlLink(*links);
        // Original behaviour: the line is forgotten, not taken off the map (an Unlink tool never has one).
        marker = nullptr;
        controllerClass = -1;
        markY = -1;
        markX = -1;
        return true;
    }

    ControlLink* owner = map.controlLinkWith(*target);

    if (owner == nullptr)
    {
        return true;
    }

    linkAction->record(*owner, LinkAction::Change::Changed);
    owner->removeLinked(*target);
    return true;
}

bool LinkTool::canApply(EditorMap& map, int32_t x, int32_t y, ToolKeys keys)
{
    track(map, x, y, keys);

    if (!link)
    {
        return canApplyAgain(map, x, y, keys);
    }

    const EditorObject* target = structureAt(map, x, y);

    if (target == nullptr)
    {
        return false;
    }

    if (isControlAwaited)
    {
        return ControlLink::controls(classOf(*target), controllerClass) || taken(map) == target;
    }

    if (ControlLink::isControllerClass(classOf(*target)))
    {
        return true;
    }

    return controllerClass != -1 ? ControlLink::controls(controllerClass, classOf(*target))
                                 : ControlLink::canBeControlled(classOf(*target));
}

bool LinkTool::canApplyAgain(EditorMap& map, int32_t x, int32_t y, [[maybe_unused]] ToolKeys keys)
{
    const EditorObject* target = structureAt(map, x, y);

    if (target == nullptr)
    {
        return false;
    }

    return map.controlLinkFor(*target) != nullptr || map.controlLinkWith(*target) != nullptr;
}

bool LinkTool::hasTarget([[maybe_unused]] EditorMap& map)
{
    return false;
}

void LinkTool::track(EditorMap& map, int32_t x, int32_t y, [[maybe_unused]] ToolKeys keys)
{
    if (marker == nullptr)
    {
        return;
    }

    if (taken(map) == nullptr)
    {
        release(map);
        return;
    }

    // Port: the line starts at the structure after a zoom too. The original leaves it where it was in the view.
    if (const POINT view = cellView(map, controllerCol, controllerRow); view.x != markX || view.y != markY)
    {
        map.removeMark(marker, markX, markY);
        markX = view.x;
        markY = view.y;
        map.addMark(marker, markX, markY);
    }

    marker->dx = x - markX;
    marker->dy = y - markY;
}
