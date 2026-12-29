#pragma once

#include "MapState.h"

#include <cstdint>
#include <functional>
#include <utility>

/// <summary>
/// Port-only (Redux HD): tells the editor's window on the systems without MFC when to work a map's problems out again.
/// </summary>
class ProblemsWatch
{
public:
    /// <summary>
    /// How long the problems wait for the edits to stop, and how often the disk is looked at, in milliseconds.
    /// </summary>
    static constexpr uint64_t INTERVAL = 600;

    /// <summary>
    /// Whether the problems are to be worked out at the time <paramref name="now"/>: a while after the map, now as
    /// <paramref name="map"/> says, or its units' own scripts on the disk changed. <paramref name="look"/> tells both, and
    /// searches the disk. The window asks with every movement of the mouse, so an unchanged map's scripts are only looked
    /// for now and then.
    /// </summary>
    bool isDue(uint64_t now, const MapState& map, const std::function<ProblemsState()>& look)
    {
        if (map != _seen.map || now >= _lookAt)
        {
            _lookAt = now + INTERVAL;

            if (ProblemsState state = look(); state != _seen)
            {
                _seen = std::move(state);
                _dueAt = now + INTERVAL;
            }
        }

        if (_dueAt == 0 || now < _dueAt)
        {
            return false;
        }

        _dueAt = 0;
        return true;
    }

private:
    ProblemsState _seen;
    uint64_t _lookAt = 0;
    /// <summary>When the problems are worked out next; 0 when they are as they must be.</summary>
    uint64_t _dueAt = 0;
};
