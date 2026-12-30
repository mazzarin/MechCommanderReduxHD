// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "network/MCMapProblems.h"
#include "mission/MCMissionSource.h"

#include <algorithm>
#include <format>
#include <string_view>

namespace
{
    /// <summary>The shortest time limit the editor takes, in seconds: its dialogs refuse 2 minutes and less.</summary>
    constexpr int32_t ShortestTimeLimit = 3 * 60;

    /// <summary>Whether <paramref name="name"/> starts with letters said one by one, as "LRM Carrier" does.</summary>
    bool StartsWithInitials(std::string_view name)
    {
        const auto isCapital = [](char letter) { return letter >= 'A' && letter <= 'Z'; };
        const std::string_view word = name.substr(0, name.find(' '));
        return word.size() > 1 && std::ranges::all_of(word, isCapital);
    }

    /// <summary>"A" or "An", then <paramref name="name"/>.</summary>
    std::string WithArticle(std::string_view name)
    {
        // The letters whose own names start with a vowel sound.
        constexpr std::string_view VowelInitials = "AEFHILMNORSX";
        constexpr std::string_view Vowels = "AEIOUaeiou";
        const std::string_view an = StartsWithInitials(name) ? VowelInitials : Vowels;
        return std::format("{} {}", !name.empty() && an.contains(name.front()) ? "An" : "A", name);
    }

    /// <summary>What an order does to its target.</summary>
    std::string_view VerbOf(MCMapOrderKind kind)
    {
        switch (kind)
        {
            case MCMapOrderKind::Guard:
                return "guard";
            case MCMapOrderKind::Escort:
                return "escort";
            case MCMapOrderKind::WaitFor:
                return "wait for";
            case MCMapOrderKind::Destroy:
            case MCMapOrderKind::Kill:
                break;
        }

        return "destroy";
    }

    /// <summary>The name with "a" or "an" inside a sentence.</summary>
    std::string InSentence(std::string_view name)
    {
        std::string named = WithArticle(name);
        named.front() = 'a';
        return named;
    }

    MCMapProblem ProblemOf(const MCBrokenOrder& order)
    {
        const std::string ordered =
            std::format("{} is ordered to {}", WithArticle(order.Unit.Name), VerbOf(order.Kind));

        if (order.Target.empty() && !order.IsWall)
        {
            return {MCMapProblemKind::NoTarget, ordered + ", but has no target.", order.Unit};
        }

        return {order.IsWall ? MCMapProblemKind::WallGone : MCMapProblemKind::TargetGone,
                std::format("{} {} that is no longer on the map.", ordered,
                            InSentence(order.Target.empty() ? "wall" : order.Target)),
                order.Unit};
    }

    /// <summary>One for all of <paramref name="zones"/>, of which there is one at least, about the first.</summary>
    MCMapProblem ProblemOfZones(const std::vector<MCBlockedDropZone>& zones)
    {
        const auto teamOf = [](const MCBlockedDropZone& zone)
        { return zone.Team == 0 ? std::string() : std::format("Team {} ", zone.Team); };
        const auto placeOf = [](const MCBlockedDropZone& zone)
        { return std::format("[{}, {}]", zone.Zone.Col, zone.Zone.Row); };

        const MCBlockedDropZone& first = zones.front();

        if (zones.size() == 1)
        {
            return {MCMapProblemKind::BlockedDropZone,
                    std::format("Move the {}drop zone at {}, or change the direction of its square. Some of its units "
                                "start where units cannot go.",
                                teamOf(first), placeOf(first)),
                    first.Zone};
        }

        std::string all;

        for (size_t i = 0; i < zones.size(); i++)
        {
            all += i == 0 ? "" : i + 1 == zones.size() ? " and " : ", ";
            all += teamOf(zones[i]) + placeOf(zones[i]);
        }

        return {MCMapProblemKind::BlockedDropZone,
                std::format("Move these drop zones, or change the direction of their squares: {}. Some of their units "
                            "start where units cannot go.",
                            all),
                first.Zone};
    }

    /// <summary>What a match map's teams and the match's limits find.</summary>
    void AddMatchProblems(std::vector<MCMapProblem>& problems, const MCMapFacts& map)
    {
        const auto [team1, team2] = map.Objectives;

        if (team1 == 0 || team2 == 0)
        {
            problems.push_back({MCMapProblemKind::TeamObjectives,
                                team1 == team2 ? std::string("Neither team has an objective.")
                                               : std::format("Team {} has no objective.", team1 == 0 ? 1 : 2),
                                {}});
        }

        if (std::ranges::any_of(map.DropZones, [](int32_t zones) { return zones < MCMapLimit::TeamDropZones; }))
        {
            problems.push_back({MCMapProblemKind::TeamDropZones,
                                std::format("Each team needs {} drop zones: Team 1 has {} and Team 2 has {}.",
                                            MCMapLimit::TeamDropZones, map.DropZones[0], map.DropZones[1]),
                                {}});
        }

        // Port-only (Redux HD): the game's list holds the teams' together.
        if (team1 + team2 > static_cast<int32_t>(MCMissionLimit::Objectives))
        {
            problems.push_back({MCMapProblemKind::PastLimit,
                                std::format("This map has {} objectives; a match holds {}.", team1 + team2,
                                            MCMissionLimit::Objectives),
                                {}});
        }

        for (std::string& line : MCMapPastLimits(map.Contents))
        {
            problems.push_back({MCMapProblemKind::PastLimit, std::move(line), {}});
        }
    }

    /// <summary>Whether a problem of <paramref name="kind"/> is something a mission lacks, not the map under it.</summary>
    bool IsOfMission(MCMapProblemKind kind)
    {
        switch (kind)
        {
            case MCMapProblemKind::NoObjectives:
            case MCMapProblemKind::NoDropZones:
            case MCMapProblemKind::NoUnits:
            case MCMapProblemKind::TeamObjectives:
            case MCMapProblemKind::TeamDropZones:
            case MCMapProblemKind::UnlinkedControl:
                return true;
            default:
                return false;
        }
    }

    /// <summary>What a single-player mission can't be saved without.</summary>
    void AddMissionProblems(std::vector<MCMapProblem>& problems, const MCMapFacts& map)
    {
        if (map.Objectives[0] + map.Objectives[1] == 0)
        {
            problems.push_back({MCMapProblemKind::NoObjectives, "This mission needs at least one objective.", {}});
        }

        if (map.DropZones[0] + map.DropZones[1] == 0)
        {
            problems.push_back({MCMapProblemKind::NoDropZones, "This mission needs at least one drop zone.", {}});
        }

        if (map.Units == 0)
        {
            problems.push_back({MCMapProblemKind::NoUnits, "This mission needs at least one unit.", {}});
        }

        // The editor places no more, but a mission's text may name them.
        if (map.Units > MCMapLimit::ComputerUnits)
        {
            problems.push_back({MCMapProblemKind::PastLimit,
                                std::format("This map has {} computer units; a solo mission holds {}.", map.Units,
                                            MCMapLimit::ComputerUnits),
                                {}});
        }
    }
}

bool MCMayNeverEnd(bool hasGuardObjective, int32_t timeLimit)
{
    return hasGuardObjective && timeLimit == 0;
}

bool MCStopsSave(MCMapProblemKind kind)
{
    switch (kind)
    {
        case MCMapProblemKind::TextMistake:
        case MCMapProblemKind::NoObjectives:
        case MCMapProblemKind::NoDropZones:
        case MCMapProblemKind::NoUnits:
        case MCMapProblemKind::TeamObjectives:
        case MCMapProblemKind::TeamDropZones:
        case MCMapProblemKind::PastLimit:
        case MCMapProblemKind::SoloUnit:
        case MCMapProblemKind::TooManyObjects:
        case MCMapProblemKind::TooManyPlayObjects:
        case MCMapProblemKind::EventMistake:
        case MCMapProblemKind::UnscriptedUnit:
        case MCMapProblemKind::ScriptMistake:
        case MCMapProblemKind::MissionRefused:
            return true;
        default:
            return false;
    }
}

std::vector<MCMapProblem> MCMapProblemsOf(const MCMapFacts& map)
{
    std::vector<MCMapProblem> problems;

    if (map.IsMatch)
    {
        AddMatchProblems(problems, map);
    }
    else
    {
        AddMissionProblems(problems, map);
    }

    std::ranges::transform(map.BrokenOrders, std::back_inserter(problems), ProblemOf);

    const auto addSentences = [&problems](const std::vector<std::string>& sentences, MCMapProblemKind kind)
    {
        std::ranges::transform(sentences, std::back_inserter(problems),
                               [kind](const std::string& sentence) { return MCMapProblem{kind, sentence, {}}; });
    };

    addSentences(map.EventMistakes, MCMapProblemKind::EventMistake);
    addSentences(map.EventWarnings, MCMapProblemKind::EventWarning);

    // Only a match map that needs nothing of Redux HD is held to 1998's budgets.
    const MCMapFit fit = map.IsMatch && MCMapNeedsOf(map.Contents) == 0 ? MCMapFitOf(map.Weight) : MCMapFit::Fits;

    if (fit == MCMapFit::TooManyObjects)
    {
        problems.push_back(
            {MCMapProblemKind::TooManyObjects,
             "This map has too many objects for the original game. Remove some buildings, forest, bridges or walls.",
             {}});
    }
    else if (fit == MCMapFit::TooManyPlayObjects)
    {
        problems.push_back(
            {MCMapProblemKind::TooManyPlayObjects,
             "This map has too many objects in play for the original game. Remove some control buildings, "
             "'Mech bays, perimeter alarms, artillery crates or units.",
             {}});
    }

    for (size_t team = 0; team < map.LacksPrimary.size(); team++)
    {
        if (map.LacksPrimary[team])
        {
            problems.push_back(
                {MCMapProblemKind::NoPrimary,
                 map.IsMatch
                     ? std::format("Team {} has no primary objective, so it wins whatever happens.", team + 1)
                     : std::string("This mission has no primary objective, so the player wins whatever happens."),
                 {}});
        }
    }

    if (MCMayNeverEnd(map.HasGuardObjective, map.TimeLimit))
    {
        problems.push_back({MCMapProblemKind::NeverEnds,
                            "This mission has a guard objective but no time limit. It may never end.",
                            {}});
    }

    if (map.TimeLimit > 0 && map.TimeLimit < ShortestTimeLimit)
    {
        problems.push_back({MCMapProblemKind::ShortTimeLimit, "The time limit must be more than 2 minutes.", {}});
    }

    for (const std::string& objective : map.LateObjectives)
    {
        problems.push_back({MCMapProblemKind::LateObjective,
                            std::format("The time limit of \"{}\" is longer than the mission's.", objective),
                            {}});
    }

    for (const MCShortObjective& objective : map.ShortObjectives)
    {
        problems.push_back({MCMapProblemKind::ShortObjective,
                            std::format("\"{}\" is about {} {}, and the map has {}.", objective.Name, objective.Wanted,
                                        objective.Wanted == 1 ? "unit" : "units", objective.There),
                            {}});
    }

    for (const std::string& objective : map.FirstUnitObjectives)
    {
        problems.push_back({MCMapProblemKind::FirstUnitObjective,
                            std::format("\"{}\" guards only the first of its units. Give it a number.", objective),
                            {}});
    }

    for (const MCMapPiece& unit : map.StuckUnits)
    {
        problems.push_back({MCMapProblemKind::StuckUnit, WithArticle(unit.Name) + " is where it can't move.", unit});
    }

    for (const MCMapPiece& unit : map.SoloUnits)
    {
        problems.push_back({MCMapProblemKind::SoloUnit,
                            std::format("{} can be only in a solo mission.", WithArticle(unit.Name)), unit});
    }

    for (const MCUnscriptedUnit& unit : map.UnscriptedUnits)
    {
        problems.push_back(
            {MCMapProblemKind::UnscriptedUnit,
             std::format("{} runs the script \"{}\"{}", WithArticle(unit.Unit.Name), unit.Script,
                         unit.IsMisnamed ? ". A script's name can have only the letters A to Z, numbers, "
                                           "spaces, \"-\", \".\" and \"_\"."
                                         : ", which isn't in Data\\Missions\\Warriors."),
             unit.Unit});
    }

    for (const MCUnmendedUnit& unit : map.UnmendedUnits)
    {
        problems.push_back(
            {MCMapProblemKind::UnmendedUnit,
             std::format("{} goes for repairs, but its side has no {}.", WithArticle(unit.Unit.Name), unit.Bay),
             unit.Unit});
    }

    for (const MCIdleUnit& unit : map.IdleUnits)
    {
        problems.push_back({MCMapProblemKind::IdleUnit,
                            std::format("{} joins the player, so it does not {}.", WithArticle(unit.Unit.Name),
                                        unit.Script.empty() ? std::string("follow the orders that you gave it")
                                                            : std::format("run the script \"{}\"", unit.Script)),
                            unit.Unit});
    }

    if (!map.BlockedDropZones.empty())
    {
        problems.push_back(ProblemOfZones(map.BlockedDropZones));
    }

    for (const MCBlockedPoint& point : map.BlockedPoints)
    {
        const std::string where =
            point.Event.empty() ? std::string("The") : std::format("In the event \"{}\", the", point.Event);
        problems.push_back({MCMapProblemKind::BlockedPoint,
                            std::format("{} path of {} has a point at [{}, {}], where units can't go.", where,
                                        InSentence(point.Unit.Name), point.Col, point.Row),
                            point.Unit});
    }

    if (map.MovementMissing)
    {
        problems.push_back({MCMapProblemKind::MovementNotChecked, "Where units can move couldn't be checked.", {}});
    }

    for (const MCUnlinkedControl& control : map.UnlinkedControls)
    {
        problems.push_back(
            {MCMapProblemKind::UnlinkedControl,
             std::format("{} isn't linked to {}.", WithArticle(control.Control.Name), InSentence(control.Controls)),
             control.Control});
    }

    return problems;
}

bool MCHasMission(const MCMapFacts& map)
{
    return map.IsBegun || map.Units > 0 || map.HasLinks || map.DropZones[0] + map.DropZones[1] > 0;
}

std::vector<MCMapProblem> MCProblemsToShow(std::vector<MCMapProblem> problems, bool hasMission)
{
    if (!hasMission)
    {
        std::erase_if(problems, [](const MCMapProblem& problem) { return IsOfMission(problem.Kind); });
    }

    std::ranges::stable_partition(problems, MCStopsSave, &MCMapProblem::Kind);
    return problems;
}

std::string MCProblemCount(size_t problems)
{
    if (problems == 0)
    {
        return {};
    }

    return std::format("{} {}", problems, problems == 1 ? "problem" : "problems");
}
