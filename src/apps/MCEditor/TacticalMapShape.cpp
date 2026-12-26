#include "stdafx.h"
#include "TacticalMapShape.h"
#include "EditorMap.h"

namespace
{
    /// <summary>A tile is 3 pixels; the map turned 45 degrees takes half as many each way.</summary>
    constexpr int32_t PIXELS_PER_TILE = 3;
    /// <summary>The bitmap's rows are a multiple of this many pixels.</summary>
    constexpr int32_t ROW_MULTIPLE = 4;
    /// <summary>A click centres the outline, a little off (the original's adjustment).</summary>
    constexpr int32_t CLICK_OFFSET_X = 6;
    constexpr int32_t CLICK_OFFSET_Y = 8;
    /// <summary>The outline's room at the left and top.</summary>
    constexpr int32_t OUTLINE_MARGIN = 2;

    /// <summary>The bitmap's size along <paramref name="tiles"/> tiles.</summary>
    int32_t bitmapSize(int32_t tiles)
    {
        const int32_t size = tiles * PIXELS_PER_TILE >> 1;
        return (size + ROW_MULTIPLE - 1) / ROW_MULTIPLE * ROW_MULTIPLE;
    }

    /// <summary>Windows' MulDiv, which other systems lack: <c>value * times / by</c>, rounded.</summary>
    int32_t mulDiv(int32_t value, int32_t times, int32_t by)
    {
        const int64_t product = static_cast<int64_t>(value) * times;
        const int64_t half = by / 2;
        return static_cast<int32_t>((product < 0 ? product - half : product + half) / by);
    }

    int32_t widthOf(const RECT& rect)
    {
        return static_cast<int32_t>(rect.right - rect.left);
    }

    int32_t heightOf(const RECT& rect)
    {
        return static_cast<int32_t>(rect.bottom - rect.top);
    }
}

SIZE tacticalMapSize(const EditorMap& map)
{
    return {bitmapSize(map.maxRow + 1), bitmapSize(map.maxCol + 1)};
}

RECT tacticalMapPlace(const SIZE& size, const RECT& area)
{
    const int32_t width = widthOf(area);
    const int32_t height = heightOf(area);

    if (width <= 0 || height <= 0 || size.cx <= 0 || size.cy <= 0)
    {
        return {};
    }

    // The side that runs out first sets the size.
    const bool isWide = mulDiv(width, size.cy, size.cx) > height;
    const int32_t shownWidth = isWide ? mulDiv(height, size.cx, size.cy) : width;
    const int32_t shownHeight = isWide ? height : mulDiv(width, size.cy, size.cx);
    const auto left = static_cast<int32_t>(area.left) + (width - shownWidth) / 2;
    return {left, area.top, left + shownWidth, area.top + shownHeight};
}

RECT tacticalViewRect(const RECT& rect)
{
    return {rect.left - OUTLINE_MARGIN, rect.top - OUTLINE_MARGIN, rect.right, rect.bottom};
}

RECT tacticalOutline(const RECT& view, const SIZE& size, const RECT& place)
{
    const int32_t width = widthOf(place);
    const int32_t height = heightOf(place);
    return {place.left + mulDiv(view.left, width, size.cx), place.top + mulDiv(view.top, height, size.cy),
            place.left + mulDiv(view.right, width, size.cx), place.top + mulDiv(view.bottom, height, size.cy)};
}

POINT tacticalTarget(const POINT& point, const RECT& view, const SIZE& size, const RECT& place)
{
    return {mulDiv(point.x - place.left, size.cx, widthOf(place)) + CLICK_OFFSET_X - widthOf(view) / 2,
            mulDiv(point.y - place.top, size.cy, heightOf(place)) + CLICK_OFFSET_Y - heightOf(view) / 2};
}
