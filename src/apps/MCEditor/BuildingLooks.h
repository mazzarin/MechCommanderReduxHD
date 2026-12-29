#pragma once

#include "mission/MCBuildingLabels.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class EditorMap;

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): what a building shows from the start of the battle, beside
// its type's own: a name for the player who points at it (EditorObject::label), and which of its type's animations it
// plays (EditorObject::animation). In the mission's text alone: a save writes them into the mission's files from it.

/// <summary>
/// The number of the game's text that is <paramref name="label"/>, whatever its capitals: one of the names 1998's scripts
/// give buildings (their misconst.abi). None for another.
/// </summary>
std::optional<int32_t> gameTextOf(std::string_view label);

/// <summary>All of those texts, in the alphabet's order: the names for buildings that the game has itself.</summary>
std::vector<std::string> gameBuildingLabels();

/// <summary>
/// Whether the game can show one of those texts for a building of type <paramref name="id"/>: 1998's routine names no gate,
/// whose name is always its own.
/// </summary>
bool canHaveGameName(uint32_t id);

/// <summary>
/// The name that <paramref name="text"/> gives a building in a script: the number of one of those texts, or its constant's
/// name in small letters ("local_turret_power"). None for another.
/// </summary>
std::optional<std::string> buildingLabelOf(std::string_view text);

/// <summary>What a mission's files have for its buildings' names and animations.</summary>
struct BuildingLooks
{
    /// <summary>The script's calls at the start, without their ";".</summary>
    std::vector<std::string> calls;
    /// <summary>The names that aren't a text of the game's.</summary>
    std::vector<MCBuildingLabel> labels;
};

BuildingLooks buildingLooksOf(const EditorMap& map);
