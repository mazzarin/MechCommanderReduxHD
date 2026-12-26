#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mission/MCMissionSource.h"
#include "mission/MCOrdersScript.h"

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
/// The objectives of each team that a map's mission has, in order, by their own numbers (<see cref="Objective::identity"/>):
/// an event calls a team's first one 1.
/// </summary>
using NumberedObjectives = std::array<std::vector<int32_t>, MCMissionWords::Teams.size()>;

/// <summary><paramref name="map"/>'s objectives as its events number them.</summary>
NumberedObjectives numberedObjectives(EditorMap& map);

/// <summary>
/// Gives <paramref name="map"/>'s events the numbers that the objectives they are about have now. To call after any change of
/// its list of them, or an event would be about another. One that is gone leaves its events about none, which stops a save
/// (<see cref="eventMistakes"/>); when it comes back, as an undo brings it, they are about it again.
/// </summary>
/// <param name="before">The objectives as the events number them until now.</param>
void renumberObjectives(EditorMap& map, const NumberedObjectives& before);

/// <summary>
/// What <paramref name="reading"/>'s mission says that isn't so on <paramref name="map"/>: a type that doesn't exist, a
/// building that isn't there, a place off the map or taken, a wall that isn't one. None: <see cref="putMission"/> puts
/// all of it on the map.
/// </summary>
/// <remarks>The mission <paramref name="map"/> has now doesn't matter: its units and drop zones would go.</remarks>
std::vector<MCTextMistake> mistakesOnMap(EditorMap& map, const MCMissionReading& reading);

/// <summary>
/// What the orders that events of <paramref name="reading"/>'s mission give units say that isn't so on
/// <paramref name="map"/>: a part of <see cref="mistakesOnMap"/>.
/// </summary>
std::vector<MCTextMistake> givenOrdersMistakesOnMap(EditorMap& map, const MCMissionReading& reading);

/// <summary>
/// <paramref name="orders"/> as the script of <paramref name="map"/>'s mission has them, with what they name found among
/// the map's buildings and units.
/// </summary>
/// <remarks>Once the units have their force groups, as UnitBrain::scriptOrders.</remarks>
std::vector<MCScriptOrder> scriptOrdersOf(EditorMap& map, const std::vector<MCMissionOrders>& orders);

/// <summary>
/// The building, turret, gate or other structure on <paramref name="cell"/> that an order, a link, an objective or an event
/// may be about; null for none.
/// </summary>
EditorObject* buildingOn(EditorMap& map, const MCMapCell& cell);

/// <summary>
/// The name of <paramref name="building"/> in the mission's text; one without a name is given its type and a number, as
/// <see cref="missionOf"/> gives those with a part in the mission, and none of <paramref name="others"/>: the names that
/// events a box is changing have.
/// </summary>
std::string nameBuilding(EditorMap& map, EditorObject& building, const std::vector<std::string>& others);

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
/// <summary>A type of unit by the name a mission's text gives it, "Mad Cat A".</summary>
struct NamedUnitType
{
    std::string name;
    UnitProfiles profiles;
};

/// <summary>Every type of unit there is, a 'Mech's three variants each, in the order of the editor's Units page.</summary>
std::vector<NamedUnitType> namedUnitTypes();
/// <summary>The name of <paramref name="unit"/>'s type, or of its variant <paramref name="variant"/> when it's a 'Mech.</summary>
std::string unitTypeNameOf(const MoverObject& unit, std::optional<int32_t> variant = std::nullopt);
/// <summary>The profile of <paramref name="unit"/>'s variant, whatever its own equipment.</summary>
std::string unitProfileOf(const MoverObject& unit);

/// <summary>
/// Puts <paramref name="mission"/>, a match's on a match map and a solo mission's on another, onto <paramref name="map"/>
/// in place of the one it has: its settings, sides, links, drop zones, units and objectives. The ground and the
/// buildings stay.
/// </summary>
void putMission(EditorMap& map, const MCMissionSource& mission);

/// <summary>
/// Puts the mission of <paramref name="text"/>, one the editor kept for itself (a recovery copy's), onto
/// <paramref name="map"/>, unless it has a word or a number that nothing can have, its events aside. The mission may be
/// half made when the editor closes, with orders that never end or an objective without its target, and is put as it was.
/// </summary>
/// <returns>Whether it was put.</returns>
bool putKeptMission(EditorMap& map, const std::string& text);

/// <summary>
/// Gives <paramref name="control"/> of <paramref name="map"/> the buildings <paramref name="controlled"/>, which take its
/// side, but for a power station's.
/// </summary>
void linkBuildings(EditorMap& map, const EditorObject& control, const std::vector<EditorObject*>& controlled);
