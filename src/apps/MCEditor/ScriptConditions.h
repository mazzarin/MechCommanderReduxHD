#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "mission/MCMissionEvents.h"

// Port-only (Redux HD): events' conditions put together, turned round and worked out from each other, while a script is
// made into events (ScriptTranslator.h). What is always so is "all of" nothing, and what never is "any of" nothing.

using Conditions = std::vector<MCEventCondition>;

namespace ScriptConditions
{
    MCEventCondition always();
    MCEventCondition never();
    bool isAlways(const MCEventCondition& ask);
    /// <summary>Whether chance has a say in <paramref name="ask"/>: asked twice, it may be so and then not.</summary>
    bool hasChance(const MCEventCondition& ask);
    bool isNever(const MCEventCondition& ask);

    /// <summary>Whether two ask the same, whatever the order of what they have.</summary>
    bool isSame(const MCEventCondition& one, const MCEventCondition& other);
    bool isSame(const Conditions& some, const Conditions& others);
    bool has(const Conditions& asks, const MCEventCondition& ask);

    /// <summary>All of <paramref name="asks"/>, each once; never, when one is the other way round of another.</summary>
    MCEventCondition allOf(const Conditions& asks);
    MCEventCondition anyOf(const Conditions& asks);
    MCEventCondition notOf(const MCEventCondition& ask);
    /// <summary>How many conditions <paramref name="ask"/> is, with those in it.</summary>
    size_t sizeOf(const MCEventCondition& ask);
    /// <summary>What <paramref name="ask"/> comes to, one by one: those of an "all of", none of what is always so.</summary>
    Conditions partsOfAll(const MCEventCondition& ask);

    /// <summary>What is left to ask of <paramref name="ask"/> where all of <paramref name="known"/> is so.</summary>
    MCEventCondition withKnown(const MCEventCondition& ask, const Conditions& known);
    /// <summary>Whether <paramref name="known"/> being so makes <paramref name="ask"/> so.</summary>
    bool follows(const MCEventCondition& ask, const Conditions& known);

    /// <summary>What is left to ask of <paramref name="ask"/> right after <paramref name="act"/> is done.</summary>
    MCEventCondition after(const MCEventAction& act, const MCEventCondition& ask);

    /// <summary>
    /// The names of what events keep, switches, counters and timers, that <paramref name="ask"/> is about, and
    /// "objective 1" of an objective.
    /// </summary>
    std::set<std::string> namesIn(const MCEventCondition& ask);
    std::set<std::string> namesIn(const Conditions& asks);
    /// <summary>The name of that kind which <paramref name="act"/> changes; empty for none.</summary>
    std::string nameSetBy(const MCEventAction& act);
    /// <summary>The name of the counter whose number <paramref name="act"/> takes; empty for none.</summary>
    std::string nameReadBy(const MCEventAction& act);

    /// <summary>
    /// What of the mission <paramref name="act"/> changes that something can ask for in the same pass: the names above, the
    /// alarm, who is awake, and how a building is.
    /// </summary>
    std::set<std::string> statesSetBy(const MCEventAction& act);
    /// <summary>What of the mission <paramref name="ask"/> asks for, in the words of <see cref="statesSetBy"/>.</summary>
    std::set<std::string> statesIn(const MCEventCondition& ask);
    std::set<std::string> statesIn(const Conditions& asks);

    inline constexpr std::string_view ALARM_STATE = "the alarm";
    inline constexpr std::string_view AWAKE_STATE = "who is awake";
    /// <summary>What a building's states are called: whether it stands, whose it is, and how a gate is.</summary>
    std::string standingOf(const MCEventThing& thing);
    std::string holderOf(const MCEventThing& thing);
    std::string gateOf(const MCEventThing& thing);
    /// <summary>What an objective is called among those names, by its number from 1.</summary>
    std::string objectiveName(int32_t number);
    bool isObjectiveName(const std::string& name);
}
