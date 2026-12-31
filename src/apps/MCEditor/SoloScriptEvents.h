#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "ScriptOutline.h"
#include "mission/MCMissionEvents.h"

class EditorMap;
class EditorObject;
class MoverObject;

// Port-only (Redux HD): what a single-player mission's script does by hand that the map editor has a setting or an event
// for: units that come in or wake up at a time or when somebody is near, look-outs, which show a place on the map, and a
// train that starts to run. A copy has those for the script's lines (SoloReadBack.cpp).

/// <summary>A unit of the mission's, as a script means it.</summary>
struct ScriptedUnit
{
    MoverObject* unit = nullptr;
    /// <summary>Where it stands as the mission starts, in map units.</summary>
    int32_t x = 0;
    int32_t y = 0;
    /// <summary>Whether it is awake once a script brings it in.</summary>
    bool isAwake = true;
};

/// <summary>What a script's words stand for.</summary>
struct ScriptedThings
{
    /// <summary>The unit of a number; none for one that isn't on the map.</summary>
    std::function<std::optional<ScriptedUnit>(int32_t)> unit;
    /// <summary>The building of a script's name, or of its number as a text; null for none.</summary>
    std::function<EditorObject*(const std::string&)> building;
    /// <summary>The words of the units' own scripts, in small letters.</summary>
    std::set<std::string> unitsWords;
    /// <summary>The trains' numbers, from 1: their cars are of the enemy's force, and the map doesn't show them.</summary>
    std::set<int32_t> trains;
};

/// <summary>
/// The number of a unit as 1998's scripts have it, "VehicleID(CLAN_STAR7 + 1,4,0)", "getVehicleID(CLAN_FORCE,7,2)" or the
/// number itself; none for another, as one that the script looks for among those still alive.
/// </summary>
std::optional<int32_t> unitNumberOf(std::string_view text);

/// <summary>A place in map units as an event of <paramref name="map"/> has it; none off the map.</summary>
std::optional<MCEventThing> eventPlaceAt(const EditorMap& map, double x, double y);

/// <summary>Whether all of <paramref name="map"/> is less than <paramref name="radius"/> meters from a place.</summary>
bool isPastEveryCorner(const EditorMap& map, double radius, double x, double y);

/// <summary>What of a script is events of the map's.</summary>
struct ScriptAsEvents
{
    /// <summary>Its lines that those are for: a copy doesn't need them.</summary>
    std::set<size_t> lines;
    /// <summary>The first lines of the first and the last statement that each event, by its name, is for.</summary>
    std::map<std::string, std::pair<size_t, size_t>> placeOf;
};

/// <summary>
/// Gives <paramref name="map"/> an event, or a unit the time it comes in at, for each statement of a pass that does no more
/// than that, among those that have <paramref name="lines"/>, what a save's script doesn't do.
/// </summary>
ScriptAsEvents readScriptEvents(EditorMap& map, const ScriptOutline& script, const std::set<size_t>& lines,
                                const ScriptedThings& things);
