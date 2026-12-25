#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Objective;

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): what an objective says besides its kind and its targets, as
// its row of the Objectives box shows it and the box behind the row's More takes it. mc_tests builds it on every platform.

/// <summary>A word of the text's (MCMissionWords) as the boxes show it: "all units" is "All Units".</summary>
std::string boxWord(std::string_view word);

/// <summary>The types of unit an objective may be about, in the order of their names; a mech's variants are one.</summary>
std::vector<std::string> unitTypeNames();

/// <summary>
/// The settings of <paramref name="objective"/> that its row has no box for, in one line: "Number: 3, Time Limit: 10 min".
/// Those that are as they start are left out, but for who an area waits for and which force is guarded.
/// </summary>
std::string objectiveSettingsText(const Objective& objective);

/// <summary>A time limit as it is typed: "10" for whole minutes, else "10:30"; empty for none.</summary>
std::string objectiveTimeText(int32_t seconds);
/// <summary>
/// The seconds of a time limit typed as <see cref="objectiveTimeText"/> has it: 0 when it's empty or 0; none for what isn't
/// a time, or is past the limits the text has.
/// </summary>
std::optional<int32_t> objectiveTimeOf(std::string_view typed);

/// <summary>
/// How many <paramref name="objective"/> is about, as the boxes show it: 0 for all; one that has none given and is lost
/// with the last of a force, or as the first enemy leaves, is about 1.
/// </summary>
int32_t objectiveNumber(const Objective& objective);

/// <summary>
/// Takes from <paramref name="objective"/> what doesn't go with the rest of it: more of its targets than it has, a type
/// of unit with those that withdrew, and being lost with the primaries' winning when it is one. A new one that guards
/// several units guards them all (<see cref="Objective::guardsFirstOnly"/>).
/// </summary>
void settleObjective(Objective& objective, bool isNew);
