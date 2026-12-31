#include "stdafx.h"
#include "ScriptConditions.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <limits>
#include <optional>

namespace
{
    constexpr std::string_view OBJECTIVE = "objective ";

    bool isOf(const MCEventCondition& ask, MCEventAsk kind)
    {
        return ask.Ask == kind;
    }

    /// <summary>Adds <paramref name="ask"/> to <paramref name="asks"/>, or what is in it when it is of <paramref name="kind"/>.</summary>
    void addFlat(const MCEventCondition& ask, MCEventAsk kind, Conditions& asks)
    {
        if (isOf(ask, kind))
        {
            std::ranges::for_each(ask.Among, [&](const MCEventCondition& one) { addFlat(one, kind, asks); });
        }
        else if (!ScriptConditions::has(asks, ask))
        {
            asks.push_back(ask);
        }
    }

    /// <summary>
    /// The asks put together as <paramref name="kind"/>, "all of" or "any of", which one that is as
    /// <paramref name="ends"/> settles.
    /// </summary>
    MCEventCondition together(const Conditions& asks, MCEventAsk kind, const MCEventCondition& ends)
    {
        Conditions flat;
        std::ranges::for_each(asks, [&](const MCEventCondition& ask) { addFlat(ask, kind, flat); });

        for (const MCEventCondition& ask : flat)
        {
            if (ScriptConditions::isSame(ask, ends) || ScriptConditions::has(flat, ScriptConditions::notOf(ask)))
            {
                return ends;
            }
        }

        return flat.size() == 1 ? flat.front() : MCEventCondition{.Ask = kind, .Among = std::move(flat)};
    }

    /// <summary>Whether a counter's having <paramref name="has"/> settles <paramref name="ask"/>, of the same counter.</summary>
    std::optional<bool> settledBy(const MCEventCondition& ask, const MCEventCondition& has)
    {
        const auto isAtLeast = [](const MCEventCondition& one) { return one.Compare == MCEventCompare::AtLeast; };
        const auto isAtMost = [](const MCEventCondition& one) { return one.Compare == MCEventCompare::AtMost; };

        if (has.Compare == MCEventCompare::Exactly)
        {
            return isAtLeast(ask)  ? has.Number >= ask.Number
                   : isAtMost(ask) ? has.Number <= ask.Number
                                   : has.Number == ask.Number;
        }

        if (isAtLeast(has))
        {
            return isAtLeast(ask) && ask.Number <= has.Number   ? std::optional(true)
                   : !isAtLeast(ask) && ask.Number < has.Number ? std::optional(false)
                                                                : std::nullopt;
        }

        return isAtMost(ask) && ask.Number >= has.Number   ? std::optional(true)
               : !isAtMost(ask) && ask.Number > has.Number ? std::optional(false)
                                                           : std::nullopt;
    }

    /// <summary>
    /// Whether <paramref name="ask"/> grows with its seconds or number: of two that are else the same, the one that asks for
    /// more is so only where the other is.
    /// </summary>
    std::optional<int32_t> sizeOf(const MCEventCondition& ask)
    {
        switch (ask.Ask)
        {
            case MCEventAsk::Time:
                return ask.Seconds;
            case MCEventAsk::Alarm:
                return ask.IsDone ? std::optional(ask.Seconds) : std::nullopt;
            case MCEventAsk::TimeLeft:
            case MCEventAsk::Timer:
                return -ask.Seconds;
            case MCEventAsk::Damaged:
                return ask.Number;
            default:
                return std::nullopt;
        }
    }

    MCEventCondition withoutSize(MCEventCondition ask)
    {
        ask.Seconds = 0;
        ask.Number = ask.Ask == MCEventAsk::Damaged ? 0 : ask.Number;
        return ask;
    }

    /// <summary>What <paramref name="one"/>, which is so, says of <paramref name="ask"/>.</summary>
    std::optional<bool> saysOf(const MCEventCondition& one, const MCEventCondition& ask)
    {
        if (one == ask)
        {
            return true;
        }

        if (one == ScriptConditions::notOf(ask))
        {
            return false;
        }

        if (isOf(one, MCEventAsk::Counter) && isOf(ask, MCEventAsk::Counter) && one.Event == ask.Event)
        {
            return settledBy(ask, one);
        }

        // An objective is done, or failed, or neither.
        if (isOf(one, MCEventAsk::Objective) && isOf(ask, MCEventAsk::Objective) && one.Number == ask.Number)
        {
            return false;
        }

        const bool isNot = isOf(one, MCEventAsk::Not) && one.Among.size() == 1;
        const MCEventCondition& known = isNot ? one.Among.front() : one;
        const std::optional<int32_t> knownSize = sizeOf(known);
        const std::optional<int32_t> askedSize = sizeOf(ask);

        if (knownSize.has_value() && askedSize.has_value() && withoutSize(known) == withoutSize(ask))
        {
            return !isNot && *askedSize <= *knownSize  ? std::optional(true)
                   : isNot && *askedSize >= *knownSize ? std::optional(false)
                                                       : std::nullopt;
        }

        // "The alarm was raised 5 seconds ago" and "the alarm was not raised".
        if (isOf(one, MCEventAsk::Alarm) && isOf(ask, MCEventAsk::Alarm) && one.IsDone != ask.IsDone)
        {
            return false;
        }

        return std::nullopt;
    }
}

bool ScriptConditions::isSame(const MCEventCondition& one, const MCEventCondition& other)
{
    if (one.Among.empty() || one.Ask != other.Ask || (one.Ask != MCEventAsk::AllOf && one.Ask != MCEventAsk::AnyOf))
    {
        return one == other;
    }

    return isSame(one.Among, other.Among);
}

bool ScriptConditions::isSame(const Conditions& some, const Conditions& others)
{
    return some.size() == others.size() &&
           std::ranges::all_of(some, [&others](const MCEventCondition& ask) { return has(others, ask); });
}

bool ScriptConditions::has(const Conditions& asks, const MCEventCondition& ask)
{
    return std::ranges::any_of(asks, [&ask](const MCEventCondition& one) { return isSame(one, ask); });
}

MCEventCondition ScriptConditions::always()
{
    return {.Ask = MCEventAsk::AllOf};
}

MCEventCondition ScriptConditions::never()
{
    return {.Ask = MCEventAsk::AnyOf};
}

bool ScriptConditions::isAlways(const MCEventCondition& ask)
{
    return ask.Ask == MCEventAsk::AllOf && ask.Among.empty();
}

bool ScriptConditions::hasChance(const MCEventCondition& ask)
{
    return ask.Ask == MCEventAsk::Chance || std::ranges::any_of(ask.Among, hasChance);
}

bool ScriptConditions::isNever(const MCEventCondition& ask)
{
    return ask.Ask == MCEventAsk::AnyOf && ask.Among.empty();
}

MCEventCondition ScriptConditions::allOf(const Conditions& asks)
{
    return together(asks, MCEventAsk::AllOf, never());
}

MCEventCondition ScriptConditions::anyOf(const Conditions& asks)
{
    return together(asks, MCEventAsk::AnyOf, always());
}

MCEventCondition ScriptConditions::notOf(const MCEventCondition& ask)
{
    const auto turned = [&ask]
    {
        Conditions asks;
        std::ranges::transform(ask.Among, std::back_inserter(asks), notOf);
        return asks;
    };

    MCEventCondition other = ask;

    switch (ask.Ask)
    {
        case MCEventAsk::Not:
            return ask.Among.empty() ? always() : ask.Among.front();
        // These two keep what they have as it is: put together again, "all of" what was "any of" would look at each.
        case MCEventAsk::AllOf:
        {
            Conditions flat;
            std::ranges::for_each(turned(),
                                  [&](const MCEventCondition& one) { addFlat(one, MCEventAsk::AnyOf, flat); });
            return flat.size() == 1 ? flat.front()
                                    : MCEventCondition{.Ask = MCEventAsk::AnyOf, .Among = std::move(flat)};
        }
        case MCEventAsk::AnyOf:
        {
            Conditions flat;
            std::ranges::for_each(turned(),
                                  [&](const MCEventCondition& one) { addFlat(one, MCEventAsk::AllOf, flat); });
            return flat.size() == 1 ? flat.front()
                                    : MCEventCondition{.Ask = MCEventAsk::AllOf, .Among = std::move(flat)};
        }
        case MCEventAsk::Switch:
        {
            other.IsDone = !ask.IsDone;
            return other;
        }
        case MCEventAsk::Alarm:
        {
            if (ask.Seconds == 0 || !ask.IsDone)
            {
                other.IsDone = !ask.IsDone;
                return other;
            }

            break;
        }
        case MCEventAsk::Counter:
        {
            if (ask.Compare != MCEventCompare::Exactly)
            {
                const bool isAtLeast = ask.Compare == MCEventCompare::AtLeast;
                other.Compare = isAtLeast ? MCEventCompare::AtMost : MCEventCompare::AtLeast;
                other.Number += isAtLeast ? -1 : 1;
                return other;
            }

            break;
        }
        default:
            break;
    }

    return {.Ask = MCEventAsk::Not, .Among = {ask}};
}

size_t ScriptConditions::sizeOf(const MCEventCondition& ask)
{
    size_t size = 1;
    std::ranges::for_each(ask.Among, [&size](const MCEventCondition& one) { size += sizeOf(one); });
    return size;
}

Conditions ScriptConditions::partsOfAll(const MCEventCondition& ask)
{
    return isOf(ask, MCEventAsk::AllOf) ? ask.Among : Conditions{ask};
}

MCEventCondition ScriptConditions::withKnown(const MCEventCondition& ask, const Conditions& known)
{
    if (!ask.Among.empty())
    {
        if (has(known, ask))
        {
            return always();
        }

        if (has(known, notOf(ask)))
        {
            return never();
        }
    }

    switch (ask.Ask)
    {
        case MCEventAsk::AllOf:
        case MCEventAsk::AnyOf:
        {
            Conditions left;
            std::ranges::transform(ask.Among, std::back_inserter(left),
                                   [&known](const MCEventCondition& one) { return withKnown(one, known); });
            return isOf(ask, MCEventAsk::AllOf) ? allOf(left) : anyOf(left);
        }
        case MCEventAsk::Not:
        {
            return notOf(withKnown(ask.Among.front(), known));
        }
        default:
            break;
    }

    for (const MCEventCondition& one : known)
    {
        if (const std::optional<bool> says = saysOf(one, ask); says.has_value())
        {
            return *says ? always() : never();
        }
    }

    return ask;
}

bool ScriptConditions::follows(const MCEventCondition& ask, const Conditions& known)
{
    return isAlways(withKnown(ask, known));
}

MCEventCondition ScriptConditions::after(const MCEventAction& act, const MCEventCondition& ask)
{
    const std::string name = nameSetBy(act);
    const bool isAlarm = act.Act == MCEventAct::Alarm && act.IsFirst && act.IsSilent;
    const bool isAsked =
        isAlarm ? statesIn(ask).contains(std::string(ALARM_STATE)) : !name.empty() && namesIn(ask).contains(name);

    if (!isAsked)
    {
        return ask;
    }

    if (!ask.Among.empty())
    {
        Conditions left;
        std::ranges::transform(ask.Among, std::back_inserter(left),
                               [&act](const MCEventCondition& one) { return after(act, one); });
        return isOf(ask, MCEventAsk::Not)     ? notOf(left.front())
               : isOf(ask, MCEventAsk::AllOf) ? allOf(left)
                                              : anyOf(left);
    }

    const auto answer = [](bool isSo) { return isSo ? always() : never(); };

    switch (ask.Ask)
    {
        case MCEventAsk::Switch:
            return answer(ask.IsDone == act.IsFirst);
        case MCEventAsk::Objective:
            return answer(ask.IsDone == act.IsFirst);
        case MCEventAsk::Counter:
        {
            // What chance gives nobody knows.
            if (act.Change == MCCounterChange::ByChance)
            {
                return ask;
            }

            // It has 7 after one more when it has 6 before.
            if (act.Change == MCCounterChange::Add)
            {
                constexpr int64_t Most = (std::numeric_limits<int32_t>::max)() / 2;
                MCEventCondition before = ask;
                before.Number = static_cast<int32_t>(
                    std::clamp(static_cast<int64_t>(ask.Number) - static_cast<int64_t>(act.Number), -Most, Most));
                return before;
            }

            return ask.Event != act.Named ? ask
                                          : withKnown(ask, {{.Ask = MCEventAsk::Counter,
                                                             .Number = act.Number,
                                                             .Compare = MCEventCompare::Exactly,
                                                             .Event = ask.Event}});
        }
        case MCEventAsk::Timer:
            return answer(act.Seconds <= ask.Seconds);
        // Its seconds are counted from then on.
        case MCEventAsk::Alarm:
            return ask.Seconds == 0 ? answer(ask.IsDone) : ask;
        default:
            return ask;
    }
}

std::set<std::string> ScriptConditions::namesIn(const MCEventCondition& ask)
{
    std::set<std::string> names;

    switch (ask.Ask)
    {
        case MCEventAsk::Switch:
        case MCEventAsk::Counter:
        case MCEventAsk::Timer:
            names.insert(ask.Event);
            break;
        case MCEventAsk::Objective:
            names.insert(objectiveName(ask.Number));
            break;
        default:
            break;
    }

    std::ranges::for_each(ask.Among, [&names](const MCEventCondition& one) { names.merge(namesIn(one)); });
    return names;
}

std::set<std::string> ScriptConditions::namesIn(const Conditions& asks)
{
    std::set<std::string> names;
    std::ranges::for_each(asks, [&names](const MCEventCondition& one) { names.merge(namesIn(one)); });
    return names;
}

std::string ScriptConditions::nameSetBy(const MCEventAction& act)
{
    switch (act.Act)
    {
        case MCEventAct::Switch:
        case MCEventAct::Counter:
        case MCEventAct::Timer:
            return act.Named;
        case MCEventAct::Objective:
            return objectiveName(act.Number);
        default:
            return {};
    }
}

std::string ScriptConditions::nameReadBy(const MCEventAction& act)
{
    return act.Act == MCEventAct::Animation ? act.Named : std::string();
}

namespace
{
    std::string stateOf(std::string_view what, const MCEventThing& thing)
    {
        return thing.Cell.has_value() ? std::format("{} {},{}", what, thing.Cell->Col, thing.Cell->Row)
                                      : std::format("{} {}", what, thing.Name);
    }
}

std::string ScriptConditions::standingOf(const MCEventThing& thing)
{
    return stateOf("standing", thing);
}

std::string ScriptConditions::holderOf(const MCEventThing& thing)
{
    return stateOf("holder", thing);
}

std::string ScriptConditions::gateOf(const MCEventThing& thing)
{
    return stateOf("gate", thing);
}

std::set<std::string> ScriptConditions::statesSetBy(const MCEventAction& act)
{
    std::set<std::string> states;

    switch (act.Act)
    {
        case MCEventAct::Alarm:
            states.emplace(ALARM_STATE);
            break;
        case MCEventAct::BringIn:
        case MCEventAct::Wake:
            states.emplace(AWAKE_STATE);
            break;
        case MCEventAct::Destroy:
        case MCEventAct::Damage:
            std::ranges::transform(act.Things, std::inserter(states, states.end()), standingOf);
            break;
        case MCEventAct::Side:
            std::ranges::transform(act.Things, std::inserter(states, states.end()), holderOf);
            break;
        case MCEventAct::Gate:
            std::ranges::transform(act.Things, std::inserter(states, states.end()), gateOf);
            break;
        default:
        {
            if (std::string name = nameSetBy(act); !name.empty())
            {
                states.insert(std::move(name));
            }

            break;
        }
    }

    return states;
}

std::set<std::string> ScriptConditions::statesIn(const MCEventCondition& ask)
{
    std::set<std::string> states;

    switch (ask.Ask)
    {
        case MCEventAsk::Switch:
        case MCEventAsk::Counter:
        case MCEventAsk::Timer:
            states.insert(ask.Event);
            break;
        case MCEventAsk::Objective:
            states.insert(objectiveName(ask.Number));
            break;
        case MCEventAsk::Alarm:
            states.emplace(ALARM_STATE);
            break;
        case MCEventAsk::Near:
        {
            // Where a unit is, is known asleep too; of a side, that of those that are awake.
            if (!ask.IsAnyState || ask.Force.has_value())
            {
                states.emplace(AWAKE_STATE);
            }

            break;
        }
        case MCEventAsk::UnitsLeft:
        {
            if (ask.IsAwake)
            {
                states.emplace(AWAKE_STATE);
            }

            break;
        }
        case MCEventAsk::Destroyed:
        case MCEventAsk::Damaged:
            std::ranges::transform(ask.Things, std::inserter(states, states.end()), standingOf);
            break;
        case MCEventAsk::Captured:
        {
            std::ranges::transform(ask.Things, std::inserter(states, states.end()), standingOf);
            std::ranges::transform(ask.Things, std::inserter(states, states.end()), holderOf);
            break;
        }
        case MCEventAsk::Gate:
        {
            std::ranges::transform(ask.Things, std::inserter(states, states.end()), standingOf);
            std::ranges::transform(ask.Things, std::inserter(states, states.end()), gateOf);
            break;
        }
        default:
            break;
    }

    std::ranges::for_each(ask.Among, [&states](const MCEventCondition& one) { states.merge(statesIn(one)); });
    return states;
}

std::set<std::string> ScriptConditions::statesIn(const Conditions& asks)
{
    std::set<std::string> states;
    std::ranges::for_each(asks, [&states](const MCEventCondition& one) { states.merge(statesIn(one)); });
    return states;
}

std::string ScriptConditions::objectiveName(int32_t number)
{
    return std::format("{}{}", OBJECTIVE, number);
}

bool ScriptConditions::isObjectiveName(const std::string& name)
{
    return name.starts_with(OBJECTIVE);
}
