#include "stdafx.h"
#include "MarkedMatch.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

void MarkedMatch::moveRow(bool isDown, size_t count, const Places& placeOf)
{
    if (!_index.has_value())
    {
        if (isDown && count > 0)
        {
            _index = 0;
        }

        return;
    }

    // The nearest row that way, then the nearest picture in it.
    const Place from = placeOf(*_index);
    std::optional<size_t> best;
    std::pair<int32_t, int32_t> bestDistance;

    for (size_t match = 0; match < count; match++)
    {
        const Place place = placeOf(match);
        const int32_t rows = isDown ? place.top - from.top : from.top - place.top;
        const std::pair<int32_t, int32_t> distance(rows, std::abs(place.left - from.left));

        if (rows > 0 && (!best.has_value() || distance < bestDistance))
        {
            best = match;
            bestDistance = distance;
        }
    }

    if (best.has_value() || !isDown)
    {
        _index = best;
    }
}

void MarkedMatch::moveNext(bool isForward, size_t count)
{
    if (_index.has_value())
    {
        _index = isForward ? (std::min)(*_index + 1, count - 1) : *_index - (*_index > 0 ? 1 : 0);
    }
}
