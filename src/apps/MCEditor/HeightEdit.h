#pragma once

#include "VertexTool.h"

#include <cstdint>
#include <expected>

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
    /// <summary>Sets the selected vertices to the height typed, from 0 to 128.</summary>
    /// <returns>
    /// false after a No to losing what refers to an object: the ground is as it was when the box opened. What to say of a
    /// height that can't be, which changes nothing.
    /// </returns>
    std::expected<bool, CString> apply(const CString& typed);
    /// <summary>Puts what was done on the undo list: for OK.</summary>
    void keep();
    /// <summary>Takes back what was done: for Cancel.</summary>
    void takeBack();

private:
    EditorMap& _map;
    VertexTool _tool;
    int32_t _height = 0;
};
