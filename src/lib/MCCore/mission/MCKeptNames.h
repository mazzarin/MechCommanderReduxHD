#pragma once

#include "mission/MCMissionEvents.h"

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): the script's names for the switches, counters and timers of
// a mission's events. A name that a script can have is the script's too, so that a unit's own script can read a switch or a
// counter by it ("eternal boolean GateIsOpen"); any other gets one of its own. Only the standard library, as for the events.

/// <summary>
/// Whether <paramref name="name"/> is one of the ten switches that every mission's script has, Flag1 to Flag10, and that the
/// units' scripts of the game know.
/// </summary>
bool MCIsScriptFlag(std::string_view name);

/// <summary>
/// Whether a script can have <paramref name="name"/> as a name of its own: letters, digits and "_", and no word of the
/// game's. No name that the map editor gives a building is one, as "Barn 1".
/// </summary>
bool MCIsNameForScripts(std::string_view name);

class MCKeptNames
{
public:
    /// <summary>
    /// The names in <paramref name="events"/>. <paramref name="taken"/> are what else the mission's script has a name for: its
    /// buildings.
    /// </summary>
    MCKeptNames(const std::vector<MCMissionEvent>& events, const std::vector<std::string>& taken);

    /// <summary>
    /// The script's name for the switch, counter or timer (<paramref name="kind"/>) that is called <paramref name="name"/>;
    /// empty for one that no event has.
    /// </summary>
    std::string Of(MCEventAct kind, const std::string& name) const;

private:
    std::map<std::pair<MCEventAct, std::string>, std::string> _names;
};
