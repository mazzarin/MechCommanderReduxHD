#include "stdafx.h"
#include "DropZoneSettingsEdit.h"
#include "DropZoneEdit.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorText.h"
#include "UndoList.h"
#include "mission/MCEventSentence.h"
#include "resource.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <string>

namespace
{
    /// <summary>The step's name in the Edit menu.</summary>
    constexpr const char* STEP_NAME = "Drop Zone Settings";
    /// <summary>The place in a list that is none of its lines.</summary>
    constexpr int32_t NOT_CHOSEN = -1;

    std::optional<int32_t> choiceAt(int32_t place)
    {
        return place != NOT_CHOSEN ? std::optional(place) : std::nullopt;
    }
}

DropZoneSettingsEdit::DropZoneSettingsEdit(EditorMap& map) : _map(map), _zones(selectedDropZones(map))
{
    const DropZoneChoice shared = sharedFormation(_zones);
    facing = shared.facing.value_or(NOT_CHOSEN);
    square = shared.square.value_or(NOT_CHOSEN);
}

CString DropZoneSettingsEdit::title() const
{
    if (_zones.size() <= 1)
    {
        return resourceText(IDS_DROP_ZONE_SETTINGS);
    }

    CString title;
    title.Format(IDS_DROP_ZONE_SETTINGS_OF_D, static_cast<int>(_zones.size()));
    return title;
}

CString DropZoneSettingsEdit::help()
{
    return resourceText(IDS_DROP_ZONE_SQUARE_HELP);
}

std::vector<CString> DropZoneSettingsEdit::directions()
{
    std::vector<CString> names;
    std::ranges::transform(MCMissionWords::Ways, std::back_inserter(names),
                           [](std::string_view way) { return CString(MCCapital(std::string(way)).c_str()); });
    return names;
}

void DropZoneSettingsEdit::accept()
{
    if (std::unique_ptr<DropZoneAction> action =
            formDropZones(STEP_NAME, _map, _zones, {.facing = choiceAt(facing), .square = choiceAt(square)});
        action != nullptr)
    {
        undoList->push(action.release());
    }
}
