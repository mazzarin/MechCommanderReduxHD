#pragma once

#include "VertexTool.h"

#include <cstdint>
#include <optional>

class EditorMap;

/// <summary>
/// Port-only (Redux HD): what the Set Height box does (IDD_SET_HEIGHT_DIALOG), without its window: sets the selected
/// vertices to the height typed, at first their average. Apply tries it, OK keeps it as one undoable action, Cancel takes
/// it back.
/// </summary>
class HeightEdit
{
public:
    /// <summary>The box for <paramref name="map"/>'s selected vertices, at least one.</summary>
    explicit HeightEdit(EditorMap& map);

    int32_t height() const { return _height; }
    /// <summary>Takes the height typed, from 0 to 128.</summary>
    /// <returns>What to say when it can't be: the last good one stays. Nothing when it's taken.</returns>
    std::optional<CString> take(const CString& typed);
    /// <summary>Sets the selected vertices to the height.</summary>
    /// <returns>false after a No to losing what refers to an object: the ground is as it was when the box opened.</returns>
    bool apply();
    /// <summary>Puts what was done on the undo list: for OK.</summary>
    void keep();
    /// <summary>Takes back what was done: for Cancel.</summary>
    void takeBack();

private:
    EditorMap& _map;
    VertexTool _tool;
    int32_t _height = 0;
};
