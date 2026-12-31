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
    bool isNever(const MCEventCondition& ask);

    /// <summary>Whether two ask the same, whatever the order of what they have.</summary>
    bool isSame(const MCEventCondition& one, const MCEventCondition& other);
    bool isSame(const Conditions& some, const Conditions& others);
    bool has(const Conditions& asks, const MCEventCondition& ask);

    /// <summary>All of <paramref name="asks"/>, each once; never, when one is the other way round of another.</summary>
    MCEventCondition allOf(const Conditions& asks);
    MCEventCondition anyOf(const Conditions& asks);
    MCEventCondition notOf(const MCEventCondition& ask);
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
    /// <summary>What an objective is called among those names, by its number from 1.</summary>
    std::string objectiveName(int32_t number);
    bool isObjectiveName(const std::string& name);
}
