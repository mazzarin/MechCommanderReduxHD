#pragma once

#include "mission/MCEventsScript.h"
#include "mission/MCMissionSource.h"
#include "mission/MCOrdersScript.h"

#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

class EditorMap;
class MoverObject;

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): a mission's events on its map (EditorMap::events): what
// they name there, and the script that plays them.

/// <summary>
/// What stops <paramref name="map"/>'s events from being played as they are, a sentence each with its event's name: a
/// building that is there no more, a wall that is gone.
/// </summary>
std::vector<std::string> eventMistakes(EditorMap& map);

/// <summary>What of <paramref name="map"/>'s events will never come to anything (MCEventWarnings), in sentences.</summary>
std::vector<std::string> eventWarnings(EditorMap& map);

/// <summary>What <paramref name="reading"/>'s events say that isn't so on <paramref name="map"/> (mistakesOnMap).</summary>
std::vector<MCTextMistake> eventMistakesOnMap(EditorMap& map, const MCMissionReading& reading);

/// <summary>
/// The pieces of <paramref name="map"/>'s script that play its events, and tell a match's games what was captured for its
/// units' orders that wait for it; none without either.
/// </summary>
/// <param name="taken">Names that the script has already: a switch or a counter gets another.</param>
/// <remarks>Once its units have their force groups: the numbers are those the mission's files give them.</remarks>
std::optional<MCEventsScript> eventsScriptOf(EditorMap& map, const std::vector<std::string>& taken = {});

/// <summary>The orders <paramref name="map"/>'s events give its unit <paramref name="unit"/>.</summary>
/// <remarks>As <see cref="eventsScriptOf"/>.</remarks>
std::vector<MCScriptGivenOrders> ordersGivenTo(EditorMap& map, const MoverObject& unit);

/// <summary>
/// The part numbers of what <paramref name="map"/>'s events and its units' orders wait to see captured, each once, but
/// for what an event allows to be captured later: nothing can be in the game that the mission's script doesn't allow.
/// </summary>
/// <remarks>As <see cref="eventsScriptOf"/>.</remarks>
std::vector<int32_t> partsToCapture(EditorMap& map);

/// <summary>
/// The names of buildings and units of <paramref name="map"/> by which its units' own scripts know them, in small letters:
/// those that a script can have (MCIsNameForScripts), and that one of those scripts uses.
/// </summary>
/// <remarks>It reads those scripts in the game's folder: before the editor works in another.</remarks>
std::set<std::string> namesUnitsKnow(const EditorMap& map);

/// <summary>
/// The buildings and units of <paramref name="map"/> that have one of <paramref name="known"/> (namesUnitsKnow), and their
/// part numbers.
/// </summary>
/// <remarks>As <see cref="eventsScriptOf"/>.</remarks>
std::vector<std::pair<std::string, int32_t>> namesForUnits(EditorMap& map, const std::set<std::string>& known);

/// <summary>
/// The part numbers of what <paramref name="map"/>'s events allow to be captured, each once: none can be till then, not
/// even one an objective is about.
/// </summary>
/// <remarks>As <see cref="eventsScriptOf"/>.</remarks>
std::vector<int32_t> partsAllowedLater(EditorMap& map);

/// <summary>The part numbers of the repair bays that <paramref name="map"/>'s events close.</summary>
/// <remarks>As <see cref="eventsScriptOf"/>.</remarks>
std::set<int32_t> baysClosedByEvents(EditorMap& map);

/// <summary>
/// The part numbers and the scripts' numbers of the sides of the buildings that <paramref name="map"/>'s mission puts on
/// one only for its events or its units' orders to take: a control's, a bay's and that of an objective to capture are in
/// the mission's rows.
/// </summary>
/// <remarks>As <see cref="eventsScriptOf"/>.</remarks>
std::vector<std::pair<int32_t, int32_t>> sidesOfTaken(EditorMap& map);
