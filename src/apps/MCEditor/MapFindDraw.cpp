#include "stdafx.h"
#include "MapFind.h"
#include "DrawnState.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "MapProblems.h"

// Find's marks on the map, drawn through a device context: apart from the search itself (MapFind.cpp), which builds
// without Windows' drawing (mc_editor).

namespace
{
    /// <summary>
    /// The marks' colours, which the map's palette has all but exactly, their arms' lengths, in the map's pixels
    /// at full zoom, and their lines' width.
    /// </summary>
    constexpr COLORREF SHOWN_COLOR = RGB(0xff, 0xa1, 0x33);
    constexpr COLORREF FOUND_COLOR = RGB(0x7f, 0xd0, 0xff);
    constexpr int32_t SHOWN_ARM = 22;
    constexpr int32_t FOUND_ARM = 16;
    constexpr int32_t MARK_WIDTH = 2;
    /// <summary>The same for each tile of a wall or bridge, beside its next.</summary>
    constexpr int32_t TILE_ARM = 10;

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

void MapFind::addMarks(EditorMap& map, DrawnState& state) const
{
    state.add(_found.size(), _shown);

    for (const FoundPiece& found : _found)
    {
        state.add(found.tiles.size());

        for (const POINT& tile : found.tiles)
        {
            state.add(tile.x, tile.y);
        }

        if (const EditorObject* object = found.tiles.empty() ? pieceAt(map, found.piece) : nullptr; object != nullptr)
        {
            state.add(object->id, object->cellCol, object->cellRow);
        }
    }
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
