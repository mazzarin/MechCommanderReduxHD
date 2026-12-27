#pragma once

#include <cstdint>
#include <vector>

class EditorMap;
class EditorObject;

/// <summary>
/// Port-only (Redux HD): how the units of the drop zones chosen on a map stand (DropZoneEdit.h), as their settings box has
/// it. The boxes on Windows (DropZoneSettingsDialog.h) and in the window of the other systems (window/DropZoneBoxes.h) are
/// each this edit's.
/// </summary>
class DropZoneSettingsEdit
{
public:
    /// <summary>The settings of the drop zones selected on <paramref name="map"/>.</summary>
    explicit DropZoneSettingsEdit(EditorMap& map);

    CString title() const;
    /// <summary>What the square is, for the map maker.</summary>
    static CString help();
    /// <summary>The eight directions to choose from, for both.</summary>
    static std::vector<CString> directions();

    /// <summary>
    /// The place among them of the way the units face, and of the way their square goes from the first; -1 where the drop
    /// zones differ, which leaves each as it is.
    /// </summary>
    int32_t facing;
    int32_t square;

    /// <summary>Gives the drop zones their settings: one step to undo, or none when they are as they were.</summary>
    void accept();

private:
    EditorMap& _map;
    std::vector<EditorObject*> _zones;
};
