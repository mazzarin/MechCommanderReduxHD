#pragma once

#include <string>
#include <vector>

#include "MissionTextFile.h"

class EditorMap;

/// <summary>Port-only (Redux HD): a script of the map maker's own, by its path in the game's folder, as it was written last.</summary>
struct OwnScriptFile
{
    std::string path;
    FileStamp stamp;

    bool operator==(const OwnScriptFile&) const = default;
};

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
/// Port-only (Redux HD): tells what a map's problems are worked out from: the map as it is, and the map maker's own scripts
/// (OwnScript.h's ownScriptFiles), which another program adds, writes and takes away.
/// </summary>
struct ProblemsState
{
    MapState map;
    /// <summary>The mission's name, which names its part of the scripts; empty for a map not saved yet.</summary>
    std::string mission;
    std::vector<OwnScriptFile> scripts;

    bool operator==(const ProblemsState&) const = default;
};
