#include "stdafx.h"
#include "ObjectiveSettings.h"
#include "EditorMap.h"
#include "MissionFile.h"
#include "Objective.h"
#include "ObjectLibrary.h"
#include "Parameter.h"
#include "mission/MCMissionSource.h"
#include "network/MCMapUnits.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <format>

namespace
{
    inline constexpr int32_t SECONDS_A_MINUTE = 60;
    /// <summary>What stands between two settings of a line.</summary>
    inline constexpr std::string_view BETWEEN = ", ";

    /// <summary>The words' own order of <paramref name="value"/>, as a box shows it.</summary>
    template <size_t Count> std::string shownWord(const std::array<std::string_view, Count>& words, int32_t value)
    {
        return value >= 0 && static_cast<size_t>(value) < Count ? boxWord(words[static_cast<size_t>(value)]) : "";
    }
}

std::string boxWord(std::string_view word)
{
    std::string shown(word);
    bool starts = true;

    for (char& letter : shown)
    {
        if (starts)
        {
            letter = static_cast<char>(std::toupper(static_cast<unsigned char>(letter)));
        }

        starts = letter == ' ';
    }

    return shown;
}

std::vector<std::string> unitTypeNames()
{
    std::vector<std::string> names;

    for (const ObjectGroup& group : objectLibrary->moverGroups)
    {
        for (const ObjectType& type : group.types)
        {
            // One without its four facings can't be placed (its shapes weren't found).
            if (type.frames.size() >= MCMissionWords::Facings.size())
            {
                names.push_back(type.name);
            }
        }
    }

    std::ranges::sort(names);
    return names;
}

std::string objectiveSettingsText(const Objective& objective)
{
    const auto kind = static_cast<MCObjectiveKind>(objective.type);
    std::string line;
    const auto say = [&line](const std::string& setting)
    {
        if (!line.empty())
        {
            line += BETWEEN;
        }

        line += setting;
    };

    if (objective.type == OBJECTIVE_NONE)
    {
        return line;
    }

    if (kind == MCObjectiveKind::GuardForce)
    {
        say("Force: " + shownWord(MCMissionWords::Forces, objective.force));
    }

    if (const int32_t number = objectiveNumber(objective); number > 0)
    {
        say(std::format("Number: {}", number));
    }

    if (MCObjectiveHasType(kind) && !objective.unitType.IsEmpty())
    {
        say("Unit Type: " + std::string(objective.unitType));
    }

    if (kind == MCObjectiveKind::ByEvents && objective.isByScript)
    {
        say("Own Script");
    }

    if (MCObjectiveMayCountWithdrawn(kind) && objective.withdrawnCount)
    {
        say("Withdrawn Count");
    }

    if (kind == MCObjectiveKind::MoveToArea)
    {
        const auto& area = static_cast<const AreaParameter&>(*objective.parameters[0]);
        say("Who: " + shownWord(MCMissionWords::Movers, area.who));

        if (area.clearOfEnemies)
        {
            say("Clear of Enemies");
        }
    }

    if (objective.timeLimit > 0)
    {
        say(std::format("Time Limit: {} min", objectiveTimeText(objective.timeLimit)));
    }

    if (objective.reward > 0)
    {
        say(std::format("Reward: {} RP", objective.reward));
    }

    if (objective.endsWithPrimaries && !objective.primary)
    {
        say("Lost Once Primaries Are Won");
    }

    return line;
}

std::string objectiveTimeText(int32_t seconds)
{
    if (seconds <= 0)
    {
        return "";
    }

    return seconds % SECONDS_A_MINUTE == 0 ? std::to_string(seconds / SECONDS_A_MINUTE) : MCUnitEntryTimeText(seconds);
}

std::optional<int32_t> objectiveTimeOf(std::string_view typed)
{
    const size_t first = typed.find_first_not_of(' ');

    if (first == std::string_view::npos)
    {
        return 0;
    }

    typed = typed.substr(first, typed.find_last_not_of(' ') - first + 1);
    int32_t minutes = 0;
    const char* const end = typed.data() + typed.size();

    if (const auto [stop, error] = std::from_chars(typed.data(), end, minutes); error == std::errc() && stop == end)
    {
        const bool isLimit =
            minutes >= MCMissionLimit::ObjectiveMinutesLeast && minutes <= MCMissionLimit::TimeLimitMinutes;
        return minutes == 0 || isLimit ? std::optional(minutes * SECONDS_A_MINUTE) : std::nullopt;
    }

    const std::optional<int32_t> seconds = MCMinutesOf(typed, MCMissionLimit::TimeLimitMinutes * SECONDS_A_MINUTE);
    return seconds.has_value() && *seconds >= MCMissionLimit::ObjectiveMinutesLeast * SECONDS_A_MINUTE ? seconds
                                                                                                       : std::nullopt;
}

int32_t objectiveNumber(const Objective& objective)
{
    const auto kind = static_cast<MCObjectiveKind>(objective.type);

    if (kind == MCObjectiveKind::KeepEnemies)
    {
        return (std::max)(objective.count, 1);
    }

    return MCObjectiveHasNumber(kind) ? objective.count : 0;
}

void settleObjective(Objective& objective, bool isNew)
{
    if (MCObjectiveHasTargets(static_cast<MCObjectiveKind>(objective.type)))
    {
        const int32_t set = objective.targetsSet();
        const bool guardsAll = isNew && objective.type == OBJECTIVE_GUARD_UNITS && objective.count == 0 && set > 1;
        objective.count = guardsAll ? set : (std::min)(objective.count, set);
    }

    objective.withdrawnCount = objective.withdrawnCount && objective.unitType.IsEmpty();
    objective.endsWithPrimaries = objective.endsWithPrimaries && !objective.primary;
}

bool putObjectives(EditorMap& map, std::vector<ObjectiveRow> rows)
{
    const NumberedObjectives numbered = numberedObjectives(map);
    std::vector<std::unique_ptr<Objective>> gone;
    std::vector<const Objective*> placed;
    bool isChanged = false;

    for (ObjectiveRow& row : rows)
    {
        if (row.was == nullptr)
        {
            if (row.now != nullptr)
            {
                placed.push_back(row.now.get());
                map.addObjective(row.now.release());
                isChanged = true;
            }

            continue;
        }

        const auto place = std::ranges::find(map.objectives, row.was);

        if (place == map.objectives.end() || (row.now != nullptr && row.now->equals(*row.was)))
        {
            continue;
        }

        isChanged = true;
        gone.emplace_back(row.was);

        if (row.now == nullptr)
        {
            map.objectives.erase(place);
            continue;
        }

        // Of another kind now, it's a new one: the row's to the events all the same.
        row.now->identity = row.was->identity;
        placed.push_back(row.now.get());
        *place = row.now.release();
    }

    // Once all of them are there: the flag of an area that another has now stays.
    for (const std::unique_ptr<Objective>& objective : gone)
    {
        objective->release(map);
    }

    for (const Objective* objective : placed)
    {
        if (objective->type == OBJECTIVE_MOVE_TO_AREA)
        {
            const auto& area = static_cast<const AreaParameter&>(*objective->parameters[0]);
            int32_t col = 0;
            int32_t row = 0;
            map.worldToCell(area.x, area.y, &col, &row);
            map.addAreaFlag(col, row);
        }
    }

    renumberObjectives(map, numbered);
    return isChanged;
}
