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
        std::string small(name);
        std::ranges::transform(
            small, small.begin(), [](char letter)
            { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter + ('a' - 'A')) : letter; });
        return small;
    }

    /// <summary>The number of the script's own flag that <paramref name="small"/> names; 0 for none.</summary>
    int32_t FlagNumber(std::string_view small)
    {
        for (int32_t number = 1; number <= ScriptFlags; number++)
        {
            if (small == std::format("flag{}", number))
            {
                return number;
            }
        }

        return 0;
    }

    /// <summary>Whether <paramref name="small"/>, in small letters, is made as a script's name is.</summary>
    bool IsMadeAsName(std::string_view small)
    {
        const auto isLetter = [](char letter) { return (letter >= 'a' && letter <= 'z') || letter == '_'; };
        const auto isAny = [&isLetter](char letter) { return isLetter(letter) || (letter >= '0' && letter <= '9'); };
        return !small.empty() && small.size() <= LongestName && isLetter(small.front()) && small.front() != '_' &&
               std::ranges::all_of(small, isAny);
    }

    /// <summary>
    /// Whether <paramref name="small"/> has a meaning in every mission's script, or begins as a name the map editor numbers:
    /// "Event3Times", "Objective_0_Decided", "Unit3Told". So has that of a script file of the mission's.
    /// </summary>
    bool IsScripts(std::string_view small)
    {
        constexpr std::array<std::string_view, 14> Numbered = {"event",    "held",  "any",  "objective", "obj_",
                                                               "refused_", "order", "told", "switch",    "counter",
                                                               "timer",    "own",   "unit", "lop"};
        return MCScriptWords.contains(std::format(" {} ", small)) || small == "missionorders" ||
               small.starts_with("missionbrain_") ||
               std::ranges::any_of(
                   Numbered, [small](std::string_view start)
                   { return small.starts_with(start) && small.find_first_of("0123456789_") != small.npos; });
    }
}

bool MCIsScriptFlag(std::string_view name)
{
    return FlagNumber(Small(name)) != 0;
}

bool MCIsNameForScripts(std::string_view name)
{
    const std::string small = Small(name);
    return IsMadeAsName(small) && !IsScripts(small);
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
            const std::string small = Small(name);
            const int32_t flag = kind == MCEventAct::Switch ? FlagNumber(small) : 0;
            // Nothing outside reads a timer: what it is in the script is no time that anybody knows.
            const bool isOwn = flag == 0 && (kind == MCEventAct::Timer || !IsMadeAsName(small) || IsScripts(small) ||
                                             used.contains(small));

            while (isOwn && used.contains(Small(std::vformat(numbered, std::make_format_args(number)))))
            {
                number++;
            }

            _names.emplace(std::pair(kind, name), flag != 0 ? std::format("Flag{}", flag)
                                                  : isOwn   ? std::vformat(numbered, std::make_format_args(number))
                                                            : name);
            used.insert(small);
        }
    }
}

std::string MCKeptNames::Of(MCEventAct kind, const std::string& name) const
{
    const auto found = _names.find({kind, name});
    return found != _names.end() ? found->second : std::string();
}
