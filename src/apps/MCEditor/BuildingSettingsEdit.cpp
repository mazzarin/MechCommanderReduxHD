#include "stdafx.h"
#include "BuildingSettingsEdit.h"
#include "BuildingLooks.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorText.h"
#include "ObjectLibrary.h"
#include "ObjectSettingsAction.h"
#include "UndoList.h"
#include "mission/MCMissionSource.h"
#include "resource.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <string>

namespace
{
    /// <summary>The first choice of the animations.</summary>
    constexpr const char* NO_ANIMATION = "None";
    /// <summary>What the animations of a plant that stands still are, in their order.</summary>
    constexpr const char* PLANT_ANIMATIONS[] = {"Starts", "Operates", "Stops"};

    /// <summary>The names of the animations of the buildings of type <paramref name="id"/>, after none.</summary>
    std::vector<CString> animationNamesOf(uint32_t id)
    {
        std::vector<CString> names = {NO_ANIMATION};
        const int32_t count = objectLibrary->animationsOf(id);
        const bool hasWords =
            objectLibrary->isIdlePlant(id) && count == static_cast<int32_t>(std::size(PLANT_ANIMATIONS));

        for (int32_t i = 0; i < count; i++)
        {
            names.push_back(hasWords ? CString(PLANT_ANIMATIONS[i]) : numberFieldText(i + 1));
        }

        return names;
    }

    /// <summary>Whether <paramref name="object"/>, a building of <paramref name="map"/>, can have salvage.</summary>
    bool canHaveSalvage(const EditorMap& map, const EditorObject& object)
    {
        return !map.isMatchMap() && objectLibrary->isCapturable(object.id);
    }

    /// <summary>
    /// Whether the mission's text can have <paramref name="label"/>, by the text's own check: it reads one building with
    /// it. All that a label is refused for is there, and none of it here.
    /// </summary>
    bool canBeLabel(const std::string& label)
    {
        constexpr const char* NAME = "building";
        MCMissionSource mission;
        mission.Buildings.push_back({.Name = NAME, .Type = NAME, .Label = label});
        const MCMissionReading reading = MCReadMission(MCMissionText(mission));
        // The text has other mistakes, for it's no whole mission.
        return std::ranges::none_of(reading.Mistakes, [at = reading.PlaceOf(std::format("buildings/{}/label", NAME))](
                                                          const MCTextMistake& mistake) { return mistake.At == at; });
    }
}

const int32_t BuildingSettingsEdit::LONGEST_NAME = static_cast<int32_t>(MCMissionLimit::Name);

bool BuildingSettingsEdit::isFor(const EditorMap& map, const EditorObject& object)
{
    // The flag that marks an area's centre is of a type that the game names, but it's no building of the mission.
    // A drop zone's id isn't one of the buildings' types, and a unit has settings of its own.
    return !isAreaFlag(object.id) && objectIdClass(object.id) != OBJECT_CLASS_DROPZONE &&
           !isMoverClass(objectIdClass(object.id)) &&
           (objectLibrary->hasLabel(object.id) || objectLibrary->animationsOf(object.id) > 0 ||
            canHaveSalvage(map, object));
}

BuildingSettingsEdit::BuildingSettingsEdit(EditorMap& map, EditorObject& building)
    : name(shownText(building.label))
    , animation(building.animation)
    , salvage(building.salvage)
    , _map(map)
    , _building(building)
    , _hasName(objectLibrary->hasLabel(building.id))
    , _hasSalvage(canHaveSalvage(map, building))
    , _nameBefore(name)
    , _animations(animationNamesOf(building.id))
{
    if (canHaveGameName(building.id))
    {
        std::ranges::transform(gameBuildingLabels(), std::back_inserter(_gameNames),
                               [](const std::string& label) { return CString(label.c_str()); });
    }
}

std::string BuildingSettingsEdit::typeName() const
{
    return objectTypeName(_building.id);
}

CString BuildingSettingsEdit::title() const
{
    CString title;
    title.Format(IDS_BUILDING_SETTINGS_OF_S, typeName().c_str());
    return title;
}

int32_t BuildingSettingsEdit::gameName() const
{
    CString typed = name;
    typed.Trim();
    const std::optional<int32_t> text = gameTextOf(typed.GetString());
    const auto known = std::ranges::find_if(_gameNames, [&text](const CString& label)
                                            { return text.has_value() && gameTextOf(label.GetString()) == text; });
    return known != _gameNames.end() ? static_cast<int32_t>(known - _gameNames.begin()) : -1;
}

void BuildingSettingsEdit::chooseGameName(int32_t place)
{
    if (place >= 0 && place < static_cast<int32_t>(_gameNames.size()))
    {
        name = _gameNames[static_cast<size_t>(place)];
    }
}

CString BuildingSettingsEdit::accept()
{
    // As it was, its text stays too: the mission's may have a letter that the windows can't show.
    std::string label = _building.label;

    if (name != _nameBefore)
    {
        CString typed = name;
        typed.Trim();
        label = MCWindows1252::Utf8Of(typed.GetString());

        if (!label.empty() && !canBeLabel(label))
        {
            return resourceText(IDS_BUILDING_NAME_WRONG);
        }
    }

    if (std::unique_ptr<LooksAction> action = giveLooks(_map, _building, label, animation, salvage); action != nullptr)
    {
        undoList->push(action.release());
    }

    return {};
}
