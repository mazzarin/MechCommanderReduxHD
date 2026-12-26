#include "stdafx.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "Objective.h"
#include "Parameter.h"

// What the objectives and their values mark on the map through a device context (EditorMap::drawMarks): the boxes round
// the targets. Apart from them so that they build without Windows' drawing (mc_editor).

bool TargetParameter::drawMarks(EditorMap& map, const POINT& origin, HDC dc, [[maybe_unused]] int32_t width,
                                [[maybe_unused]] int32_t height, int32_t zoom)
{
    if (isWall())
    {
        if (wallStands(map))
        {
            map.drawTileBox(origin, dc, cellCol, cellRow, zoom, TARGET_BOX_COLOR, TARGET_BOX_SIZE, TARGET_BOX_MARGIN);
        }
    }
    else if (const EditorObject* target = map.objectAt(cellCol, cellRow); target != nullptr)
    {
        map.drawObjectBox(origin, dc, *target, zoom, TARGET_BOX_COLOR, TARGET_BOX_SIZE, TARGET_BOX_MARGIN);
    }

    return true;
}

bool Objective::drawMarks(EditorMap& map, const POINT& origin, HDC dc, int32_t width, int32_t height,
                          [[maybe_unused]] bool unused, int32_t zoom)
{
    bool drawn = true;

    for (Parameter* parameter : parameters)
    {
        if (parameter != nullptr && !parameter->drawMarks(map, origin, dc, width, height, zoom))
        {
            drawn = false;
        }
    }

    return drawn;
}
