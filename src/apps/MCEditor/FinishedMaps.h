#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "MissionReadBack.h"

class GameFiles;

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the finished maps there are to open with the mission in
// their files (MissionReadBack.h), by the names the game shows: a file is often called something else ("mp0506" is
// Starbase's ground), and one ground may have several missions.

/// <summary>A finished map there is.</summary>
struct FinishedListing
{
    FinishedMap Files;
    /// <summary>Its room file's name, "starbase"; a single-player mission's own, "mis0103".</summary>
    std::string Room;
    /// <summary>
    /// What the game calls it: its tables' name for it, or else the map's own. A campaign's is as the game's own screens call
    /// the mission, "Campaign 1-1: Liberate work camps"; empty for one that has none.
    /// </summary>
    std::string Title;
};

/// <summary>
/// Has the names of the game's maps and missions read from <paramref name="file"/> where the game's folder hasn't its table
/// of them (ui\missions.json): it is beside the program on Windows, and in the app on a Mac and on Linux.
/// </summary>
void setNamesTable(std::filesystem::path file);

/// <summary>
/// The finished match maps in <paramref name="files"/>, in the order of their room files' names. One CHOOSE MAP leaves
/// out, as a copy of another or because it can't load, is left out here too.
/// </summary>
std::vector<FinishedListing> finishedMaps(const GameFiles& files);

/// <summary>
/// The finished single-player missions in <paramref name="files"/>, in the order of their names: those of the game's
/// campaigns, and the solo ones, each with a save of its name.
/// </summary>
std::vector<FinishedListing> finishedSoloMissions(const GameFiles& files);

/// <summary>
/// The finished map called <paramref name="name"/>: the match map with that room file, or else the single-player mission.
/// </summary>
std::optional<FinishedMap> finishedMapCalled(const GameFiles& files, const std::string& name);
/// <summary>
/// The match map with the room file <paramref name="name"/>, or the single-player mission called that: one may have the
/// name of the other, as those of two map makers.
/// </summary>
std::optional<FinishedMap> finishedMapOfKind(const GameFiles& files, const std::string& name, bool isMatch);

/// <summary>
/// The mission that the room file, or the save, called <paramref name="name"/> starts, there or not: it may be another
/// one's. <paramref name="name"/> where nothing says which; none for a save that starts nothing.
/// </summary>
std::optional<std::string> missionStartedBy(const GameFiles& files, const std::string& name, bool isMatch);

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
/// <summary>The same of a solo mission's save.</summary>
std::string saveFileOf(const std::string& name);

/// <summary><paramref name="files"/> as the reader of a finished map takes them.</summary>
GameFileReader readerOf(const GameFiles& files);
