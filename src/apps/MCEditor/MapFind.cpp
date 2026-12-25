#include "stdafx.h"
#include "MapFind.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorTile.h"
#include "MapOverlay.h"
#include "MapProblems.h"
#include "ObjectLibrary.h"
#include "Parameter.h"
#include "TileLibrary.h"
#include "network/MCMapUnits.h"
#include "network/MCNameSearch.h"
#include "network/MCTileRuns.h"

namespace
{
    /// <summary>
    /// The marks' colours, which the map's palette has all but exactly, their arms' lengths and how far out they lie, in
    /// the map's pixels at full zoom, and their lines' width.
    /// </summary>
    constexpr COLORREF SHOWN_COLOR = RGB(0xff, 0xa1, 0x33);
    constexpr COLORREF FOUND_COLOR = RGB(0x7f, 0xd0, 0xff);
    constexpr int32_t SHOWN_ARM = 22;
    constexpr int32_t FOUND_ARM = 16;
    constexpr int32_t MARK_MARGIN = 12;
    constexpr int32_t MARK_WIDTH = 2;
    /// <summary>The same for each tile of a wall or bridge, beside its next.</summary>
    constexpr int32_t TILE_ARM = 10;
    constexpr int32_t TILE_MARGIN = 0;

    /// <summary>The pieces of a map that Find looks through, and the names each is found by.</summary>
    struct MapNames
    {
        std::vector<FoundPiece> pieces;
        std::vector<MCSearchName> names;
    };

    /// <summary>The name of object id <paramref name="id"/>'s kind, as the palette's list has it.</summary>
    const std::string& groupName(uint32_t id)
    {
        const std::vector<ObjectGroup>& groups =
            isMoverClass(objectIdClass(id)) ? objectLibrary->moverGroups : objectLibrary->objectGroups;
        return groups[objectIdGroup(id)].name;
    }

    /// <summary>A string resource's text.</summary>
    std::string loadText(UINT id)
    {
        CString text;
        text.LoadString(id);
        return static_cast<LPCTSTR>(text);
    }

    void addObjects(MapNames& map, const std::list<EditorObject*>& objects)
    {
        for (const EditorObject* object : objects)
        {
            std::string name = isMoverClass(objectIdClass(object->id)) ? objectLibrary->moverName(object->id)
                                                                       : objectTypeName(object->id);
            map.pieces.push_back(
                {.piece = {.Name = name, .Col = object->cellCol, .Row = object->cellRow, .Id = object->id}});
            map.names.push_back({.Name = std::move(name), .Kind = groupName(object->id)});
        }
    }

    void addDropZones(MapNames& map, const EditorMap& editorMap)
    {
        const bool match = editorMap.isMatchMap();
        const std::string name = loadText(IDS_FIND_DROP_ZONE);
        const std::string team1 = loadText(match ? IDS_SIDE_TEAM_1 : IDS_SIDE_ALLIED);
        const std::string team2 = loadText(match ? IDS_SIDE_TEAM_2 : IDS_SIDE_ENEMY);

        for (const EditorObject* zone : editorMap.dropZones)
        {
            map.pieces.push_back({.piece = {.Name = name, .Col = zone->cellCol, .Row = zone->cellRow, .Id = zone->id}});
            map.names.push_back({.Name = name, .Kind = zone->side == MCMapSide::Team1 ? team1 : team2});
        }
    }

    void addWalls(MapNames& map, EditorMap& editorMap)
    {
        const int32_t columns = editorMap.maxRow;
        std::vector<int32_t> kinds;
        kinds.reserve(static_cast<size_t>(columns) * static_cast<size_t>(editorMap.maxCol));

        for (int32_t row = 0; row < editorMap.maxCol; row++)
        {
            for (int32_t col = 0; col < columns; col++)
            {
                const MapOverlay* overlay = editorMap.getTile(col, row)->overlay;
                kinds.push_back(overlay != nullptr ? EditorMap::wallKind(*overlay) : OVERLAY_NONE);
            }
        }

        const auto tileAt = [columns](size_t index)
        {
            const auto tile = static_cast<int32_t>(index);
            return POINT{tile % columns, tile / columns};
        };

        for (const MCTileRun& run : MCTileRunsOf(kinds, columns, OVERLAY_NONE))
        {
            const uint32_t id = WALL_TARGET_ID | static_cast<uint32_t>(run.Kind);
            const POINT middle = tileAt(run.Middle);
            FoundPiece wall{.piece = {.Name = targetName(id),
                                      .Col = middle.x * MAP_CELLS_PER_TILE + MAP_CELLS_PER_TILE / 2,
                                      .Row = middle.y * MAP_CELLS_PER_TILE + MAP_CELLS_PER_TILE / 2,
                                      .Id = id}};
            std::ranges::transform(run.Tiles, std::back_inserter(wall.tiles), tileAt);
            map.names.push_back({.Name = wall.piece.Name});
            map.pieces.push_back(std::move(wall));
        }
    }

    /// <summary>Everything Find looks through on <paramref name="editorMap"/>.</summary>
    MapNames namesOf(EditorMap& editorMap)
    {
        MapNames map;
        addObjects(map, editorMap.objects);
        addObjects(map, editorMap.movers);
        addDropZones(map, editorMap);
        addWalls(map, editorMap);
        return map;
    }

    /// <summary>Draws one piece's mark round <paramref name="box"/> (view positions) if it shows.</summary>
    void drawMark(HDC dc, RECT box, const POINT& origin, const RECT& area, int32_t arm, COLORREF color)
    {
        OffsetRect(&box, -origin.x, -origin.y);
        RECT visible;

        if (IntersectRect(&visible, &box, &area) != FALSE)
        {
            drawBoxCorners(dc, box, arm, color, MARK_WIDTH);
        }
    }
}

void MapFind::setText(const CString& text)
{
    if (text != _text)
    {
        _text = text;
        _state.reset();
    }
}

bool MapFind::update(EditorMap& map, const MapState& state, const ViewPlace& view)
{
    if (_state == state)
    {
        return false;
    }

    const std::optional<FoundPiece> before = shown() != nullptr ? std::optional(*shown()) : std::nullopt;
    MapNames all = namesOf(map);
    std::vector<size_t> matches = MCSearchNames(all.names, static_cast<LPCTSTR>(_text));
    _state = state;
    _found.clear();
    std::ranges::transform(matches, std::back_inserter(_found),
                           [&all](size_t index) { return std::move(all.pieces[index]); });
    std::ranges::stable_sort(_found, {},
                             [](const FoundPiece& found) { return std::pair(found.piece.Row, found.piece.Col); });

    if (before.has_value())
    {
        const auto same = std::ranges::find_if(_found, [&](const FoundPiece& found) { return found.isSame(*before); });

        if (same != _found.end())
        {
            _shown = static_cast<size_t>(same - _found.begin());
            return true;
        }
    }

    const auto distance = [&](const FoundPiece& found)
    {
        const POINT middle = middleOf(map, found, view.zoom).value_or(view.middle);
        return std::hypot(static_cast<double>(middle.x - view.middle.x), static_cast<double>(middle.y - view.middle.y));
    };

    _shown = _found.empty() ? 0 : static_cast<size_t>(std::ranges::min_element(_found, {}, distance) - _found.begin());
    return true;
}

void MapFind::step(int32_t delta)
{
    if (!_found.empty())
    {
        const auto count = static_cast<int32_t>(_found.size());
        _shown = static_cast<size_t>(((static_cast<int32_t>(_shown) + delta) % count + count) % count);
    }
}

const FoundPiece* MapFind::shown() const
{
    return _shown < _found.size() ? &_found[_shown] : nullptr;
}

std::optional<POINT> MapFind::middleOf(EditorMap& map, const FoundPiece& found, int32_t zoom)
{
    RECT box;

    if (!found.tiles.empty())
    {
        box = map.tileBox(found.piece.Col, found.piece.Row, zoom, TILE_MARGIN);
    }
    else if (const EditorObject* object = pieceAt(map, found.piece); object != nullptr)
    {
        box = map.objectBox(*object, zoom, MARK_MARGIN);
    }
    else
    {
        return std::nullopt;
    }

    return POINT{(box.left + box.right) / 2, (box.top + box.bottom) / 2};
}

CString MapFind::countText() const
{
    CString text;

    if (_text.IsEmpty() || !_state.has_value())
    {
        return text;
    }

    if (_found.empty())
    {
        text.LoadString(IDS_NO_MATCHES);
    }
    else
    {
        text.Format(IDS_FOUND_COUNT, static_cast<int>(_shown) + 1, static_cast<int>(_found.size()));
    }

    return text;
}

void MapFind::drawMarks(EditorMap& map, const POINT& origin, HDC dc, const SIZE& size, int32_t zoom) const
{
    const RECT area = {0, 0, size.cx, size.cy};

    // The one shown goes over the others.
    for (const bool drawShown : {false, true})
    {
        const COLORREF color = drawShown ? SHOWN_COLOR : FOUND_COLOR;

        for (size_t i = 0; i < _found.size(); i++)
        {
            const FoundPiece& found = _found[i];

            if ((i == _shown) != drawShown)
            {
                continue;
            }

            for (const POINT& tile : found.tiles)
            {
                drawMark(dc, map.tileBox(tile.x * MAP_CELLS_PER_TILE, tile.y * MAP_CELLS_PER_TILE, zoom, TILE_MARGIN),
                         origin, area, TILE_ARM >> zoom, color);
            }

            const EditorObject* object = found.tiles.empty() ? pieceAt(map, found.piece) : nullptr;

            if (object != nullptr)
            {
                drawMark(dc, map.objectBox(*object, zoom, MARK_MARGIN), origin, area,
                         (drawShown ? SHOWN_ARM : FOUND_ARM) >> zoom, color);
            }
        }
    }
}
