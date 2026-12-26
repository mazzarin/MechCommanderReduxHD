#include "stdafx.h"
#include "PasteTool.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorPalette.h"
#include "EditorTile.h"
#include "EditorUtil.h"
#include "GroupAction.h"
#include "ObjectLibrary.h"
#include "TileLibrary.h"
#include "VertexTool.h"
#include "network/MCMapNeeds.h"
#include "network/MCMapUnits.h"
#include "resource.h"

#include <ranges>
#include <set>
#include <utility>

namespace
{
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

    /// <summary>The name the messages give what is painted on <paramref name="tile"/>; empty for bare ground.</summary>
    CString nameOf(const CopiedTile& tile)
    {
        CString name;
        const auto kind =
            std::ranges::find_if(tile.overlayKinds, [](int32_t corner) { return corner != OVERLAY_NONE; });

        if (tile.hasOverlay() && kind != tile.overlayKinds.end())
        {
            name.LoadString(static_cast<UINT>(IDS_FOREST + *kind));
        }

        return name;
    }

    /// <summary><paramref name="offset"/> in tiles, from whole tiles of cells.</summary>
    POINT inTiles(const POINT& offset)
    {
        return {offset.x / MAP_CELLS_PER_TILE, offset.y / MAP_CELLS_PER_TILE};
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

PasteTool::PasteTool(EditorMap& map, std::shared_ptr<const ObjectCopy> copy, const CString& name, bool withGround)
    : PlaceObjectTool(0, 0, false)
    , _copy(std::move(copy))
    , _tiles(_copy, withGround)
    , _name(name)
    , _pieces(_copy->groupFor(map, {0, 0}, {}))
{
    id = NO_OBJECT_ID;

    if (!_tiles.isEmpty())
    {
        const POINT middle = _tiles.middle();
        _anchor = {middle.x * MAP_CELLS_PER_TILE, middle.y * MAP_CELLS_PER_TILE};
        _byTile = true;
    }
    else if (_pieces && !_pieces->objects.empty())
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
    const POINT tilesOffset = inTiles(offset);
    ObjectCopy::Changes changes;

    if (!_tiles.isEmpty())
    {
        changes.tiles = _tiles.changesAt(map, tilesOffset);
        changes.stranded = strandedBy(map, changes.tiles);
    }

    const std::optional<CopiedGroup> group = _copy->groupFor(map, offset, changes);

    if (!group)
    {
        return false;
    }

    auto& paste = *static_cast<GroupAction*>(action);

    if (!_tiles.isEmpty())
    {
        std::vector<POINT> pasted;

        for (const CopiedTile& tile : _copy->tiles())
        {
            // Bare ground pasted without itself can be off the map.
            if (const POINT at = {tile.at.x + tilesOffset.x, tile.at.y + tilesOffset.y};
                map.getTile(at.x, at.y) != nullptr)
            {
                pasted.push_back(at);
            }
        }

        paste.setStranded(changes.stranded);
        paste.setTiles(changes.tiles, std::move(pasted));
    }

    // Not after a No to losing what refers to something that can't stay there.
    if (!paste.putDown(*group))
    {
        return false;
    }

    _done = true;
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

EditorAction* PasteTool::end()
{
    // One that put nothing down has nothing to undo.
    std::unique_ptr<ObjectsAction> ended(std::exchange(action, nullptr));
    active = false;
    return _done ? ended.release() : nullptr;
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

    const auto isRefused = [](Refusal refusal) { return refusal != Refusal::None; };
    const std::vector<Refusal> tiles = tileRefusalsAt(map, offset);

    if (const auto refused = std::ranges::find_if(tiles, isRefused); refused != tiles.end())
    {
        if (active)
        {
            const CopiedTile& tile = _copy->tiles()[static_cast<size_t>(std::distance(tiles.begin(), refused))];
            showError(refusalText(map, nameOf(tile), *refused));
        }

        return false;
    }

    const std::vector<Refusal> pieces = refusalsAt(map, offset);

    if (const auto refused = std::ranges::find_if(pieces, isRefused); refused != pieces.end())
    {
        if (active)
        {
            const auto piece = static_cast<size_t>(std::distance(pieces.begin(), refused));
            showError(refusalText(map, nameOf(*_pieces->objects[piece]), *refused));
        }

        return false;
    }

    return true;
}

std::optional<bool> PasteTool::drawOnMap(EditorMap& map, const POINT& position, const ToolCanvas& canvas)
{
    POINT offset = {};

    if (_done || !_pieces || !offsetAt(map, position.x, position.y, offset))
    {
        return false;
    }

    bool isShown = false;

    if (!_tiles.isEmpty())
    {
        std::vector<bool> refused;
        std::ranges::transform(tileRefusalsAt(map, offset), std::back_inserter(refused),
                               [](Refusal refusal) { return refusal != Refusal::None; });
        isShown = _tiles.draw(map, inTiles(offset), canvas, refused, editorPalette->greenTint, editorPalette->redTint);
    }

    const std::vector<Refusal> refusals = refusalsAt(map, offset);

    for (size_t i = 0; i < refusals.size(); i++)
    {
        const EditorObject& piece = *_pieces->objects[i];
        const int32_t col = piece.cellCol + offset.x;
        const int32_t row = piece.cellRow + offset.y;
        const POINT centre = cellCentreView(map, col, row, pastedHeight(map, col, row, offset));
        const int32_t x = centre.x - canvas.origin.x;
        const int32_t y = centre.y - canvas.origin.y;

        if (piece.shapeSlot == nullptr || x <= 0 || x >= canvas.width || y <= 0 || y >= canvas.height)
        {
            continue;
        }

        drawSlot(canvas, *piece.shapeSlot, x, y,
                 refusals[i] == Refusal::None ? editorPalette->greenTint : editorPalette->redTint);
        isShown = true;
    }

    return isShown;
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

    // The ground around the copied tiles changes too, for a piece that isn't on one of them.
    const std::vector<TileAction::TileRecord> changes =
        _tiles.hasGround() && anyBesideTiles(offset) && _tiles.isOnMap(map, inTiles(offset))
            ? _tiles.changesAt(map, inTiles(offset))
            : std::vector<TileAction::TileRecord>();
    const auto placeRefusal = [&](const EditorObject& piece, int32_t col, int32_t row)
    {
        if (!map.isClearOfEdge(col, row))
        {
            return Refusal::Edge;
        }

        const POINT tile = tileOf(col, row);

        if (!groundTakesPiece(map, piece, offset, changes))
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

std::vector<PasteTool::Refusal> PasteTool::tileRefusalsAt(EditorMap& map, const POINT& offset) const
{
    const POINT tilesOffset = inTiles(offset);
    // The tiles of the map something stands on.
    std::set<std::pair<int32_t, int32_t>> taken;

    for (const std::list<EditorObject*>* list : {&map.objects, &map.dropZones, &map.movers})
    {
        for (const EditorObject* object : *list)
        {
            const POINT tile = tileOf(object->cellCol, object->cellRow);
            taken.emplace(tile.x, tile.y);
        }
    }

    const auto refusalOf = [&](const CopiedTile& tile)
    {
        // Without its ground, bare ground changes nothing: it may be off the map.
        if (!_tiles.hasGround() && !tile.hasOverlay())
        {
            return Refusal::None;
        }

        const POINT at = {tile.at.x + tilesOffset.x, tile.at.y + tilesOffset.y};

        if (map.getTile(at.x, at.y) == nullptr)
        {
            return Refusal::Edge;
        }

        if (!_tiles.fitsGround(map, tile, tilesOffset))
        {
            return Refusal::Ground;
        }

        const bool blocks = tile.hasOverlay() && std::ranges::any_of(tile.overlayKinds, overlayBlocks);
        return blocks && taken.contains({at.x, at.y}) ? Refusal::Taken : Refusal::None;
    };

    std::vector<Refusal> refusals;
    std::ranges::transform(_copy->tiles(), std::back_inserter(refusals), refusalOf);
    return refusals;
}

bool PasteTool::groundTakesPiece(EditorMap& map, const EditorObject& piece, const POINT& offset,
                                 const std::vector<TileAction::TileRecord>& changes) const
{
    const POINT at = tileOf(piece.cellCol + offset.x, piece.cellRow + offset.y);
    const CopiedTile* copied = _tiles.goingTo(at, inTiles(offset));
    const EditorTile& there = *map.getTile(at.x, at.y);

    // The other terrain set's dirt roads are cracks in the ground, which take nothing.
    if (copied != nullptr && copied->hasOverlay() && !_copy->isOfSetLoaded() &&
        !overlayTakes(copied->overlayKinds, piece.id))
    {
        return false;
    }

    if (copied != nullptr && _tiles.hasGround())
    {
        // Its own, on which it stood.
        return true;
    }

    if (copied != nullptr && copied->hasOverlay())
    {
        return terrainTakes(there, piece.id);
    }

    const auto change = std::ranges::find_if(changes, [&at](const TileAction::TileRecord& record)
                                             { return record.col == at.x && record.row == at.y; });
    return groundTakes(change != changes.end() ? change->tile : there, piece.id);
}

bool PasteTool::anyBesideTiles(const POINT& offset) const
{
    return countPieces(
               [this, &offset](const EditorObject& piece)
               {
                   const POINT at = tileOf(piece.cellCol + offset.x, piece.cellRow + offset.y);
                   return _tiles.goingTo(at, inTiles(offset)) == nullptr;
               }) > 0;
}

std::vector<EditorObject*> PasteTool::strandedBy(EditorMap& map, const std::vector<TileAction::TileRecord>& changes)
{
    std::map<std::pair<int32_t, int32_t>, const EditorTile*> changed;

    for (const TileAction::TileRecord& change : changes)
    {
        changed[{change.col, change.row}] = &change.tile;
    }

    const auto isStrandedThere = [&](const EditorObject* object)
    {
        const POINT at = tileOf(object->cellCol, object->cellRow);
        const auto tile = changed.find({at.x, at.y});
        // An area's flag only marks it. What couldn't stand there already is left alone.
        return tile != changed.end() && !isAreaFlag(object->id) && VertexTool::isStranded(object->id, *tile->second) &&
               !VertexTool::isStranded(object->id, *map.getTile(at.x, at.y));
    };

    std::vector<EditorObject*> stranded;

    for (const std::list<EditorObject*>* list : {&map.objects, &map.dropZones, &map.movers})
    {
        std::ranges::copy_if(*list, std::back_inserter(stranded), isStrandedThere);
    }

    return stranded;
}

std::optional<int32_t> PasteTool::pastedHeight(EditorMap& map, int32_t col, int32_t row, const POINT& offset) const
{
    const CopiedTile* tile = _tiles.hasGround() ? _tiles.goingTo(tileOf(col, row), inTiles(offset)) : nullptr;

    if (tile == nullptr)
    {
        return std::nullopt;
    }

    // Between the corners' heights, in halves of a cell across the tile.
    constexpr int32_t Across = MAP_CELLS_PER_TILE * 2;
    const int32_t right = col % MAP_CELLS_PER_TILE * 2 + 1;
    const int32_t down = row % MAP_CELLS_PER_TILE * 2 + 1;
    const std::array<int32_t, MCGroundTile::Corners>& corners = tile->ground.Elevations;
    const int32_t top = corners[0] * (Across - right) + corners[1] * right;
    const int32_t bottom = corners[2] * (Across - right) + corners[3] * right;
    const int32_t lifted = _tiles.liftAt(map, inTiles(offset)) * elevationScale;
    return (top * (Across - down) + bottom * down) * elevationScale / (Across * Across) + lifted;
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
        return dropZonesOf(map, piece.side) + countPieces(onSide) > DROP_ZONES_PER_SIDE ? Refusal::DropZones
                                                                                        : Refusal::None;
    }

    return Refusal::None;
}

CString PasteTool::refusalText(EditorMap& map, const CString& name, Refusal refusal)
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
            text.Format(IDS_PASTE_GROUND, static_cast<LPCTSTR>(name));
            break;
        }

        case Refusal::Taken:
        {
            text.Format(IDS_PASTE_TAKEN, static_cast<LPCTSTR>(name));
            break;
        }

        case Refusal::FullTile:
        {
            text.Format(IDS_PASTE_FULL_TILE, static_cast<LPCTSTR>(name));
            break;
        }

        case Refusal::None:
        {
            break;
        }
    }

    return text;
}
