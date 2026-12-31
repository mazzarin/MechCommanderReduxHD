#include "stdafx.h"
#include "mission/MCKeptNames.h"

#include "mission/MCScriptWords.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <iterator>
#include <set>

namespace
{
    constexpr int32_t ScriptFlags = 10;
    /// <summary>What a script's own names may have, and more than the game's have.</summary>
    constexpr size_t LongestName = 30;

    std::string Small(std::string_view name)
    {
        std::string lower(name);
        std::ranges::transform(
            lower, lower.begin(), [](char letter)
            { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter + ('a' - 'A')) : letter; });
        return lower;
    }

    /// <summary>The number of the script's own flag that <paramref name="lower"/> names; 0 for none.</summary>
    int32_t FlagNumber(std::string_view lower)
    {
        for (int32_t number = 1; number <= ScriptFlags; number++)
        {
            if (lower == std::format("flag{}", number))
            {
                return number;
            }
        }

        return 0;
    }

    /// <summary>Whether <paramref name="lower"/>, in small letters, is made as a script's name is.</summary>
    bool IsMadeAsName(std::string_view lower)
    {
        const auto isLetter = [](char letter) { return (letter >= 'a' && letter <= 'z') || letter == '_'; };
        const auto isAny = [&isLetter](char letter) { return isLetter(letter) || (letter >= '0' && letter <= '9'); };
        return !lower.empty() && lower.size() <= LongestName && isLetter(lower.front()) && lower.front() != '_' &&
               std::ranges::all_of(lower, isAny);
    }

    /// <summary>
    /// Whether <paramref name="lower"/> has a meaning in every mission's script, or begins as a name the map editor numbers:
    /// "Event3Times", "Objective_0_Decided", "Unit3Told". So has that of a script file of the mission's.
    /// </summary>
    bool IsScripts(std::string_view lower)
    {
        constexpr std::array<std::string_view, 14> Numbered = {"event",    "held",  "any",  "objective", "obj_",
                                                               "refused_", "order", "told", "switch",    "counter",
                                                               "timer",    "own",   "unit", "lop"};
        return MCScriptWords.contains(std::format(" {} ", lower)) || lower == "missionorders" ||
               lower.starts_with("missionbrain_") ||
               std::ranges::any_of(
                   Numbered, [lower](std::string_view start)
                   { return lower.starts_with(start) && lower.find_first_of("0123456789_") != lower.npos; });
    }
}

bool MCIsScriptFlag(std::string_view name)
{
    return FlagNumber(Small(name)) != 0;
}

bool MCIsNameForScripts(std::string_view name)
{
    const std::string lower = Small(name);
    return IsMadeAsName(lower) && !IsScripts(lower);
}

MCKeptNames::MCKeptNames(const std::vector<MCMissionEvent>& events, const std::vector<std::string>& taken)
{
    std::set<std::string> used;
    std::ranges::transform(taken, std::inserter(used, used.end()), Small);

    constexpr std::array<std::pair<MCEventAct, std::string_view>, 3> Kinds = {{{MCEventAct::Switch, "Switch{}Is"},
                                                                               {MCEventAct::Counter, "Counter{}Has"},
                                                                               {MCEventAct::Timer, "Timer{}Ends"}}};

    for (const auto& [kind, numbered] : Kinds)
    {
        int32_t number = 0;

        for (const std::string& name : MCKeptInEvents(events, kind))
        {
            number++;
            const std::string lower = Small(name);
            const int32_t flag = kind == MCEventAct::Switch ? FlagNumber(lower) : 0;
            // Nothing outside reads a timer: what it is in the script is no time that anybody knows.
            const bool isOwn = flag == 0 && (kind == MCEventAct::Timer || !IsMadeAsName(lower) || IsScripts(lower) ||
                                             used.contains(lower));

            while (isOwn && used.contains(Small(std::vformat(numbered, std::make_format_args(number)))))
            {
                number++;
            }

            _names.emplace(std::pair(kind, name), flag != 0 ? std::format("Flag{}", flag)
                                                  : isOwn   ? std::vformat(numbered, std::make_format_args(number))
                                                            : name);
            used.insert(lower);
        }
    }
}

std::string MCKeptNames::Of(MCEventAct kind, const std::string& name) const
{
    const auto found = _names.find({kind, name});
    return found != _names.end() ? found->second : std::string();
}
