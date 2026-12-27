#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "EditorAction.h"
#include "mission/MCDropZone.h"

class EditorObject;

// Port-only (Redux HD): changing how the units of a map's drop zones stand (EditorObject::formation), for the boxes of both
// windows. A box shows sharedFormation of selectedDropZones, a list of MCMissionWords::Ways for each of the two, and gives
// what is picked to formDropZones.

/// <summary>A formation as a box has it: none where its zones differ, or to leave each as it is.</summary>
struct DropZoneChoice
{
    std::optional<int32_t> facing;
    std::optional<int32_t> square;

    bool operator==(const DropZoneChoice&) const = default;
};

/// <summary>New formations of some of a map's drop zones: what each had, swapped in and out.</summary>
class DropZoneAction : public EditorAction
{
public:
    /// <summary>An action that keeps the formations <paramref name="zones"/> have before the change.</summary>
    DropZoneAction(const std::string& name, EditorMap& map, const std::vector<EditorObject*>& zones);

    bool redo() override;
    bool undo() override;

private:
    /// <summary>A zone by its team and its cell: another step may have made it again.</summary>
    struct Zone
    {
        int32_t side = 0;
        int32_t col = 0;
        int32_t row = 0;
        MCDropZoneFormation formation;
    };

    EditorMap& _map;
    std::vector<Zone> _zones;
};

/// <summary>The drop zones selected on <paramref name="map"/>.</summary>
std::vector<EditorObject*> selectedDropZones(const EditorMap& map);
/// <summary>What <paramref name="zones"/> have in common.</summary>
DropZoneChoice sharedFormation(const std::vector<EditorObject*>& zones);
/// <summary>
/// Gives <paramref name="zones"/> of <paramref name="map"/> the formation <paramref name="choice"/>: one step to undo, named
/// <paramref name="name"/>, for the caller to put on the undo list. None, and nothing changes, when all of them have it, or
/// when it isn't one of MCMissionWords::Ways.
/// </summary>
std::unique_ptr<DropZoneAction> formDropZones(const std::string& name, EditorMap& map,
                                              const std::vector<EditorObject*>& zones, const DropZoneChoice& choice);
