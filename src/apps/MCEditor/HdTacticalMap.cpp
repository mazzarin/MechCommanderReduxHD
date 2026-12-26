#include "stdafx.h"
#include "HdTacticalMap.h"
#include "MapDocument.h"

#include <utility>

namespace
{
    /// <summary>The HD map is drawn over a tactical picture of a pixel a cell, twice this one's.</summary>
    constexpr int32_t HD_PIXELS = 2;
}

void HdTacticalMap::drop()
{
    _picture = {};
    _isDropped = _drawer.isBusy();
    _isStale = true;
}

bool HdTacticalMap::start(MapDocument& document, const SIZE& size, std::function<void()> whenDone)
{
    _isStale = false;
    std::expected<MCMapPictures::MCMapData, std::string> map = document.mapNow();

    if (!map.has_value())
    {
        TRACE("The HD tactical map: %s\n", map.error().c_str());
        _picture = {};
        return false;
    }

    _drawer.start(std::move(*map), static_cast<LPCTSTR>(document.tileTablePath()),
                  {static_cast<int32_t>(size.cx) * HD_PIXELS, static_cast<int32_t>(size.cy) * HD_PIXELS},
                  std::move(whenDone));
    return true;
}

bool HdTacticalMap::take()
{
    HdMap drawn = _drawer.take();

    if (std::exchange(_isDropped, false))
    {
        return false;
    }

    _picture = std::move(drawn);
    return true;
}
