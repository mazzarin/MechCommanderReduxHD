#pragma once

class EditorMap;

/// <summary>
/// Port-only (Redux HD): tells the map as it is from the map before or after a change, an undo or a redo, for what is
/// worked out from it.
/// </summary>
struct MapState
{
    const EditorMap* map = nullptr;
    int32_t changes = 0;
    int32_t action = -1;

    bool operator==(const MapState&) const = default;
};
