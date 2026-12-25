#include "stdafx.h"
#include "PasteTool.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorPalette.h"
#include "EditorTile.h"
#include "EditorUtil.h"
#include "GroupAction.h"
#include "ObjectLibrary.h"
#include "network/MCMapNeeds.h"
#include "network/MCMapUnits.h"
#include "resource.h"

#include <ranges>

namespace
{
    /// <summary>The zoom level of the palette icons, which have no second shape.</summary>
    inline constexpr int32_t ICON_ZOOM = 2;

    bool isDropZone(const EditorObject& object)
    {
        return objectIdClass(object.id) == OBJECT_CLASS_DROPZONE;
    }

    bool isTurret(const EditorObject& object)
    {
        return objectIdClass(object.id) == OBJECT_CLASS_TURRET;
    }

    bool isUnit(const EditorObject& object)
    {
        return isMoverClass(objectIdClass(object.id));
    }

    /// <summary>The tile cell (<paramref name="col"/>, <paramref name="row"/>) is on.</summary>
    POINT tileOf(int32_t col, int32_t row)
    {
        return {col / MAP_CELLS_PER_TILE, row / MAP_CELLS_PER_TILE};
    }

    /// <summary>The name the messages give <paramref name="object"/>.</summary>
    CString nameOf(const EditorObject& object)
    {
        CString name = objectTypeName(object.id);

        if (isDropZone(object))
        {
            name.LoadString(IDS_DROP_ZONE);
        }

        return name;
    }

    /// <summary>
    /// The cell of the object nearest the middle of <paramref name="objects"/>.
    /// </summary>
    POINT middleCell(const std::vector<std::unique_ptr<EditorObject>>& objects)
    {
        const auto [west, east] =
            std::ranges::minmax(objects | std::views::transform([](const auto& object) { return object->cellCol; }));
        const auto [north, south] =
            std::ranges::minmax(objects | std::views::transform([](const auto& object) { return object->cellRow; }));
        // From the middle, doubled to stay whole.
        const auto distance = [west, east, north, south](const std::unique_ptr<EditorObject>& object)
        {
            const int32_t across = object->cellCol * 2 - west - east;
            const int32_t down = object->cellRow * 2 - north - south;
            return across * across + down * down;
        };

        const EditorObject& nearest = **std::ranges::min_element(objects, {}, distance);
        return {nearest.cellCol, nearest.cellRow};
    }
}

PasteTool::PasteTool(EditorMap& map, std::shared_ptr<const ObjectCopy> copy, const CString& name)
    : PlaceObjectTool(0, 0, false), _copy(std::move(copy)), _name(name), _pieces(_copy->groupFor(map, {0, 0}))
{
    id = NO_OBJECT_ID;

    if (_pieces)
    {
        _anchor = middleCell(_pieces->objects);
        _byTile =
            countPieces([](const EditorObject& piece) { return objectIdClass(piece.id) == OBJECT_CLASS_GATE; }) > 0;
    }
}

template <typename Test> int32_t PasteTool::countPieces(Test test) const
{
    return static_cast<int32_t>(
        std::ranges::count_if(_pieces->objects, [&test](const auto& piece) { return test(*piece); }));
}

bool PasteTool::begin(EditorMap& map)
{
    action = new GroupAction(static_cast<LPCTSTR>(_name), &map, false);
    active = true;
    return true;
}

bool PasteTool::apply(EditorMap& map, int32_t x, int32_t y, [[maybe_unused]] ToolKeys keys)
{
    POINT offset = {};

    if (!active || !offsetAt(map, x, y, offset))
    {
        return false;
    }

    active = false;
    const std::optional<CopiedGroup> group = _copy->groupFor(map, offset);

    if (!group)
    {
        return false;
    }

    if (!static_cast<GroupAction*>(action)->putDown(*group))
    {
        return false;
    }

    _unitsWithoutOrders = group->unitsWithoutOrders;

    for (const std::unique_ptr<EditorObject>& object : group->objects)
    {
        if (objectIdClass(object->id) == OBJECT_CLASS_GATE)
        {
            clearWalls(map, *action, object->cellCol, object->cellRow);
        }
    }

    return true;
}

bool PasteTool::canApply(EditorMap& map, int32_t x, int32_t y, [[maybe_unused]] ToolKeys keys)
{
    POINT offset = {};

    if (!offsetAt(map, x, y, offset))
    {
        return false;
    }

    if (!_pieces)
    {
        if (active)
        {
            CString text;
            text.LoadString(IDS_COPY_NOT_IN_LIBRARY);
            showError(text);
        }

        return false;
    }

    const std::vector<Refusal> refusals = refusalsAt(map, offset);
    const auto refused = std::ranges::find_if(refusals, [](Refusal refusal) { return refusal != Refusal::None; });

    if (refused == refusals.end())
    {
        return true;
    }

    if (active)
    {
        const auto piece = static_cast<size_t>(std::distance(refusals.begin(), refused));
        showError(refusalText(map, *_pieces->objects[piece], *refused));
    }

    return false;
}

bool PasteTool::drawOnMap(EditorMap& map, const POINT& position, const ToolCanvas& canvas)
{
    const bool putDown = action != nullptr && !action->objects.empty();
    POINT offset = {};

    if (putDown || !_pieces || !offsetAt(map, position.x, position.y, offset))
    {
        return true;
    }

    const std::vector<Refusal> refusals = refusalsAt(map, offset);

    for (size_t i = 0; i < refusals.size(); i++)
    {
        const EditorObject& piece = *_pieces->objects[i];
        const POINT centre = cellCentreView(map, piece.cellCol + offset.x, piece.cellRow + offset.y);
        const int32_t x = centre.x - canvas.origin.x;
        const int32_t y = centre.y - canvas.origin.y;

        if (piece.shapeSlot == nullptr || x <= 0 || x >= canvas.width || y <= 0 || y >= canvas.height)
        {
            continue;
        }

        const uint8_t* shape = objectLibrary->slotShape(*piece.shapeSlot, canvas.zoom);

        if (shape == nullptr)
        {
            continue;
        }

        const uint8_t* tint = refusals[i] == Refusal::None ? editorPalette->greenTint : editorPalette->redTint;
        drawShapeRemapped(canvas.bits, canvas.width, canvas.height, shape, 0, x, y, tint);

        if (piece.shapeSlot->delta && canvas.zoom != ICON_ZOOM)
        {
            drawShapeRemapped(canvas.bits, canvas.width, canvas.height, shape, 1, x, y, tint);
        }
    }

    return true;
}

CString PasteTool::clearedOrdersText() const
{
    CString text;

    if (_unitsWithoutOrders.size() == 1)
    {
        text.Format(IDS_PASTED_UNIT_ORDERS, objectTypeName(_unitsWithoutOrders.front()));
    }
    else if (!_unitsWithoutOrders.empty())
    {
        text.Format(IDS_PASTED_UNITS_ORDERS, static_cast<long>(_unitsWithoutOrders.size()));
    }

    return text;
}

bool PasteTool::offsetAt(EditorMap& map, int32_t x, int32_t y, POINT& offset) const
{
    int32_t col = 0;
    int32_t row = 0;

    if (!map.viewToCell(x, y, &col, &row))
    {
        return false;
    }

    offset = {col - _anchor.x, row - _anchor.y};

    if (_byTile)
    {
        const POINT to = tileOf(col, row);
        const POINT from = tileOf(_anchor.x, _anchor.y);
        offset = {(to.x - from.x) * MAP_CELLS_PER_TILE, (to.y - from.y) * MAP_CELLS_PER_TILE};
    }

    return true;
}

std::vector<PasteTool::Refusal> PasteTool::refusalsAt(EditorMap& map, const POINT& offset) const
{
    // The pieces that go to each tile.
    std::map<std::pair<int32_t, int32_t>, int32_t> onTile;

    for (const std::unique_ptr<EditorObject>& piece : _pieces->objects)
    {
        const POINT tile = tileOf(piece->cellCol + offset.x, piece->cellRow + offset.y);
        onTile[{tile.x, tile.y}]++;
    }

    const auto placeRefusal = [&map, &onTile](const EditorObject& piece, int32_t col, int32_t row)
    {
        if (!map.isClearOfEdge(col, row))
        {
            return Refusal::Edge;
        }

        const POINT tile = tileOf(col, row);

        if (!groundTakes(*map.getTile(tile.x, tile.y), piece.id))
        {
            return Refusal::Ground;
        }

        if (!footprintFree(map, piece.id, col, row, nullptr))
        {
            return Refusal::Taken;
        }

        // The place tool's room: a tile with as many as MAX_TILE_OBJECTS takes one more.
        const int32_t others = objectsOnTile(map, tile.x, tile.y, nullptr) + onTile.at({tile.x, tile.y}) - 1;
        return others > MAX_TILE_OBJECTS ? Refusal::FullTile : Refusal::None;
    };

    std::vector<Refusal> refusals;

    for (const std::unique_ptr<EditorObject>& piece : _pieces->objects)
    {
        const Refusal refusal = mapRefusal(map, *piece);
        refusals.push_back(refusal != Refusal::None
                               ? refusal
                               : placeRefusal(*piece, piece->cellCol + offset.x, piece->cellRow + offset.y));
    }

    return refusals;
}

PasteTool::Refusal PasteTool::mapRefusal(EditorMap& map, const EditorObject& piece) const
{
    if (!map.isMatchMap() && (piece.side == MCMapSide::Third || (isDropZone(piece) && piece.side == MCMapSide::Team2)))
    {
        return Refusal::Side;
    }

    if (isUnit(piece))
    {
        const int32_t units = static_cast<int32_t>(map.movers.size()) + countPieces(isUnit);
        return units > MCMapLimit::ComputerUnits ? Refusal::Units : Refusal::None;
    }

    if (isTurret(piece))
    {
        return map.turretCount + countPieces(isTurret) > map.maxTurrets() ? Refusal::Turrets : Refusal::None;
    }

    if (isDropZone(piece))
    {
        const auto onSide = [&piece](const EditorObject& zone) { return isDropZone(zone) && zone.side == piece.side; };
        const auto there =
            std::ranges::count_if(map.dropZones, [&onSide](const EditorObject* zone) { return onSide(*zone); });
        return static_cast<int32_t>(there) + countPieces(onSide) > DROP_ZONES_PER_SIDE ? Refusal::DropZones
                                                                                       : Refusal::None;
    }

    return Refusal::None;
}

CString PasteTool::refusalText(EditorMap& map, const EditorObject& piece, Refusal refusal)
{
    CString text;

    switch (refusal)
    {
        case Refusal::Side:
        {
            text.LoadString(IDS_PASTE_WRONG_SIDE);
            break;
        }

        case Refusal::Units:
        {
            text.Format(IDS_A_MAP_MAY_ONLY, MCMapLimit::ComputerUnits);
            break;
        }

        case Refusal::Turrets:
        {
            text.Format(IDS_THE_MAXIMUM_NUMBER_OF, map.maxTurrets());
            break;
        }

        case Refusal::DropZones:
        {
            text.Format(IDS_A_PLAYER_MAY_ONLY, DROP_ZONES_PER_SIDE);
            break;
        }

        case Refusal::Edge:
        {
            text.LoadString(IDS_PASTE_OFF_MAP);
            break;
        }

        case Refusal::Ground:
        {
            text.Format(IDS_PASTE_GROUND, static_cast<LPCTSTR>(nameOf(piece)));
            break;
        }

        case Refusal::Taken:
        {
            text.Format(IDS_PASTE_TAKEN, static_cast<LPCTSTR>(nameOf(piece)));
            break;
        }

        case Refusal::FullTile:
        {
            text.Format(IDS_PASTE_FULL_TILE, static_cast<LPCTSTR>(nameOf(piece)));
            break;
        }

        case Refusal::None:
        {
            break;
        }
    }

    return text;
}
