#pragma once

#include <expected>
#include <set>
#include <string>
#include <vector>

#include "ScriptRules.h"

// Port-only (Redux HD): the events that do what a script's rules do (ScriptRules.h), as a map maker would make them: one
// that happens once has no switch to say so, and what a switch only passes on is asked where it is needed.

struct ScriptEvents
{
    std::vector<MCMissionEvent> events;
    /// <summary>Whether a timer that the script has for two things is two now: in the game one kept the other waiting.</summary>
    bool hasPartedTimers = false;
};

/// <summary>
/// The events for <paramref name="rules"/>, in their order, or why there are none. Their buildings are named by their
/// numbers, "#44680", and the names of those are in the events' own names too.
/// </summary>
/// <param name="taken">The names of the events that the mission has.</param>
std::expected<ScriptEvents, std::string> eventsOfRules(const ScriptRules& rules, const ScriptWorld& world,
                                                       const std::set<std::string>& taken);
