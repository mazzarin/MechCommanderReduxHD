#include "stdafx.h"
#include "HdTacticalMap.h"
#include "EditorHdPictures.h"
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
    const auto fail = [this](const std::string& why)
    {
        TRACE("The HD tactical map: %s\n", why.c_str());
        _picture = {};
        return false;
    };

    std::expected<MCMapPictures::MCTileTable, std::string> tiles = readTileTable(document.tileTablePath());

    if (!tiles.has_value())
    {
        return fail(tiles.error());
    }

    std::expected<MCMapPictures::MCMapData, std::string> map = document.mapNow();

    if (!map.has_value())
    {
        return fail(map.error());
    }

    _drawer.start(std::move(*map), std::move(*tiles),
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
