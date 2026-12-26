#pragma once

#include <string>
#include <vector>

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

/// <summary>
/// Port-only (Redux HD): tells what a map's problems are worked out from: the map as it is, and which of its units' own
/// scripts are there (OwnScript.h's looseUnitScripts), which another program adds and takes away.
/// </summary>
struct ProblemsState
{
    MapState map;
    std::vector<std::string> scripts;

    bool operator==(const ProblemsState&) const = default;
};
