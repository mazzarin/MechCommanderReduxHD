#pragma once

#include <map>
#include <string>
#include <vector>

#include "MissionReadBack.h"

class GameFiles;

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the finished match maps there are to open with the
// mission in their files (MissionReadBack.h), by the names the game's CHOOSE MAP shows: a file is often called
// something else ("mp0506" is Starbase's ground), and one ground may have several missions.

/// <summary>A finished match map there is.</summary>
struct FinishedListing
{
    FinishedMap Files;
    /// <summary>Its room file's name, "starbase".</summary>
    std::string Room;
    /// <summary>What the game calls it: its tables' name for it, or else the map's own.</summary>
    std::string Title;
};

/// <summary>
/// The finished match maps in <paramref name="files"/>, in the order of their room files' names. One CHOOSE MAP leaves
/// out, as a copy of another or because it can't load, is left out here too.
/// </summary>
std::vector<FinishedListing> finishedMaps(const GameFiles& files);

/// <summary>
/// What to call the grounds of the game's campaigns, by their files' names in lower case: "Campaign 1-1: Liberate work
/// camps", as the game's own screens call the mission. To the editor they are grounds without a mission.
/// </summary>
std::map<std::string, std::string> campaignGrounds(const GameFiles& files);

/// <summary>
/// Whether the files a map saved as <paramref name="name"/> has would take the place of the game's: one of 1998's names,
/// or one that a map in the game's archives, or in its Maps folder (<see cref="isAddedMap"/>), has as its ground's, its
/// mission's or its room file's. A map maker's own map of that name stays theirs.
/// </summary>
bool isGamesMap(const GameFiles& files, const std::string& name);

/// <summary>Whether a map in the game's Maps folder has files or a room file called <paramref name="name"/>.</summary>
bool isAddedMap(const GameFiles& files, const std::string& name);

/// <summary>The path in the game folder of the room file called <paramref name="name"/>.</summary>
std::string roomFileOf(const std::string& name);

/// <summary><paramref name="files"/> as the reader of a finished map takes them.</summary>
GameFileReader readerOf(const GameFiles& files);
