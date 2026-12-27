#include "stdafx.h"
#include "BuildingLooks.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "ObjectLibrary.h"
#include "platform/MCWindows1252.h"
#include <algorithm>
#include <charconv>
#include <format>
#include <iterator>

namespace
{
    /// <summary>A text of the game's that names a building, and its constant in misconst.abi, in small letters.</summary>
    struct GameLabel
    {
        int32_t text;
        std::string_view constant;
        std::string_view label;
    };

    constexpr GameLabel GAME_LABELS[] = {
        {629, "garrison_building", "Garrison Building"},
        {630, "prison_barn", "Prison Barn"},
        {631, "primary_turret_power", "Primary Turret Power"},
        {632, "secondary_turret_power", "Secondary Turret Power"},
        {633, "base_hq", "Base Headquarters"},
        {634, "camp_hq", "Camp Headquarters"},
        {635, "base_main_power", "Base Main Power"},
        {636, "orbital_gun_control", "Orbital Gun Control"},
        {637, "southern_turret_generator", "Southern Turret Power"},
        {638, "northern_turret_generator", "Northern Turret Power"},
        {648, "command_building", "Command Building"},
        {857, "local_turret_power", "Local Turret Power"},
        {858, "sensor_power", "Sensor Power"},
        {859, "eastern_turret_power", "Eastern Turret Power"},
        {860, "western_turret_power", "Western Turret Power"},
        {872, "perimeter_turret_power", "Perimeter Turret Power"},
        {874, "west_turret_control", "West Turret Control"},
        {875, "east_turret_control", "East Turret Control"},
        {876, "gate_turret_control", "Gate Turret Control"},
    };

    bool isSameLetter(char one, char other)
    {
        constexpr auto Small = [](char letter)
        { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter; };
        return Small(one) == Small(other);
    }
}

std::optional<int32_t> gameTextOf(std::string_view label)
{
    const auto found = std::ranges::find_if(GAME_LABELS, [label](const GameLabel& known)
                                            { return std::ranges::equal(known.label, label, isSameLetter); });
    return found != std::ranges::end(GAME_LABELS) ? std::optional(found->text) : std::nullopt;
}

std::vector<std::string> gameBuildingLabels()
{
    std::vector<std::string> labels;
    std::ranges::transform(GAME_LABELS, std::back_inserter(labels),
                           [](const GameLabel& known) { return std::string(known.label); });
    std::ranges::sort(labels);
    return labels;
}

bool canHaveGameName(uint32_t id)
{
    return objectIdClass(id) != OBJECT_CLASS_GATE;
}

std::optional<std::string> buildingLabelOf(std::string_view text)
{
    int32_t number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    const bool isNumber = error == std::errc() && end == text.data() + text.size();
    const auto found = std::ranges::find_if(GAME_LABELS, [&](const GameLabel& known)
                                            { return isNumber ? known.text == number : known.constant == text; });
    return found != std::ranges::end(GAME_LABELS) ? std::optional(std::string(found->label)) : std::nullopt;
}

BuildingLooks buildingLooksOf(const EditorMap& map)
{
    BuildingLooks looks;

    for (const EditorObject* object : map.objects)
    {
        // The number is found by counting the map's objects, too long to do for each of them.
        if (object->label.empty() && object->animation == 0)
        {
            continue;
        }

        const int32_t part = map.objectPartId(*object);
        const std::optional<int32_t> text = canHaveGameName(object->id) ? gameTextOf(object->label) : std::nullopt;

        // The name first, as 1998's scripts have them.
        if (text.has_value())
        {
            looks.calls.push_back(std::format("setBuildingName({}, {})", part, *text));
        }
        else if (!object->label.empty())
        {
            looks.labels.push_back(
                {.PartId = part, .Text = MCWindows1252::BytesOf(object->label).value_or(object->label)});
        }

        if (object->animation > 0)
        {
            // Its type's state in play is number 0, and 1998 counts its animations from 0.
            looks.calls.push_back(std::format("setAnimation({}, 0, {})", part, object->animation - 1));
        }
    }

    return looks;
}
