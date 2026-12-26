#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): a mission's events in words, for a map maker who has never
// written a script: the map editor's Events box lists them so, and a test play says so what an event still waits for. Only
// the standard library: the map editor builds it (MCEditor.vcxproj), and mc_tests tests it on every platform.

#include "mission/MCMissionEvents.h"

#include <array>
#include <string>
#include <string_view>

struct MCMissionSource;

/// <summary>
/// What <paramref name="condition"/> of an event of <paramref name="mission"/> says, in a plain sentence without its full
/// stop: "The depot is captured by team 1", "Units of team 2 left: 1 or fewer".
/// </summary>
std::string MCEventSentence(const MCEventCondition& condition, const MCMissionSource& mission);

/// <summary>
/// What <paramref name="action"/> of an event of <paramref name="mission"/> does, as the condition's: "Say to team 1: Hold the
/// tower.", which ends as its line does.
/// </summary>
std::string MCEventSentence(const MCEventAction& action, const MCMissionSource& mission);

/// <summary>
/// What an objective is called: its number, its team in a match, and its words, "objective 2 of team 1 (Hold the tower)".
/// </summary>
/// <param name="mission">The mission whose objective it is, or may be: one that isn't there has its number alone.</param>
/// <param name="number">Its number in its team's list, from 1, or less for one that is gone.</param>
/// <param name="team">The team it is of, from 0; 0 in a solo mission.</param>
std::string MCObjectiveName(const MCMissionSource& mission, int32_t number, int32_t team);

/// <summary><paramref name="text"/> with a capital.</summary>
std::string MCCapital(std::string text);
