#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "mission/MCMissionSource.h"

class EditorMap;
class EditorObject;
class MoverObject;

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the mission of an open map as its text says it
// (mission/MCMissionSource.h), and a mission's text put onto a map.

/// <summary>
/// <paramref name="map"/>'s mission. Each building with a part in it and each unit is given a name, if it has none yet or
/// another has the same (<see cref="EditorObject::name"/>).
/// </summary>
MCMissionSource missionOf(EditorMap& map);

/// <summary>
/// What <paramref name="reading"/>'s mission says that isn't so on <paramref name="map"/>: a type that doesn't exist, a
/// building that isn't there, a place off the map or taken, a wall that isn't one. None: <see cref="putMission"/> puts
/// all of it on the map.
/// </summary>
/// <remarks>The mission <paramref name="map"/> has now doesn't matter: its units and drop zones would go.</remarks>
std::vector<MCTextMistake> mistakesOnMap(EditorMap& map, const MCMissionReading& reading);

/// <summary>The profiles of a type of unit, by their files' names in the game.</summary>
struct UnitProfiles
{
    /// <summary>Its own: "PM207100" for a "Mad Cat A".</summary>
    std::string own;
    /// <summary>A 'Mech's three variants', A, W and J; none for a vehicle.</summary>
    std::vector<std::string> variants;
};

/// <summary>
/// The profiles of the type of unit <paramref name="type"/> names, in any case; else what's wrong with the name, a
/// sentence without its start.
/// </summary>
std::expected<UnitProfiles, std::string> unitProfilesNamed(std::string_view type);
/// <summary>The profile of <paramref name="unit"/>'s variant, whatever its own equipment.</summary>
std::string unitProfileOf(const MoverObject& unit);

/// <summary>
/// Puts <paramref name="mission"/>, a match's on a match map and a solo mission's on another, onto <paramref name="map"/>
/// in place of the one it has: its settings, sides, links, drop zones, units and objectives. The ground and the
/// buildings stay.
/// </summary>
void putMission(EditorMap& map, const MCMissionSource& mission);

/// <summary>
/// Gives <paramref name="control"/> of <paramref name="map"/> the buildings <paramref name="controlled"/>, which take its
/// side, but for a power station's.
/// </summary>
void linkBuildings(EditorMap& map, const EditorObject& control, const std::vector<EditorObject*>& controlled);
