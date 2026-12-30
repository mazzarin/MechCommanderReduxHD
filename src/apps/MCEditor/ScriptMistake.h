#pragma once

#include "MissionReadBack.h"

#include <optional>
#include <set>
#include <string>

class EditorMap;

// Port-only (Redux HD): the mistakes in the map maker's own scripts (OwnScript.h) that would end the game as it loads the
// mission: what the game's own check of a mission finds (mission/MCMissionScripts.h), which compiles all its scripts as the
// load does.

/// <summary>A look through a mission's scripts.</summary>
struct ScriptLook
{
    /// <summary>What stops the game, a sentence; none when the mission can start.</summary>
    std::optional<std::string> mistake;
    /// <summary>
    /// Why the scripts couldn't be looked through, a sentence that names the file that isn't there; none when they were.
    /// </summary>
    std::optional<std::string> unchecked;
    /// <summary>The game's files it read or missed, by their paths in the game's folder, in small letters.</summary>
    std::set<std::string> files;
};

/// <summary>
/// The scripts of mission <paramref name="name"/> looked through, its files read by <paramref name="read"/> and those it
/// doesn't have by the game's folder. <paramref name="isMatch"/>: a match map's, which loads them in another order.
/// </summary>
ScriptLook scriptMistakeOf(const CString& name, bool isMatch, const GameFileReader& read);

/// <summary>
/// The same of the files that a save of <paramref name="map"/>'s mission as <paramref name="name"/> would write now; of one
/// that wouldn't write them, they are unchecked.
/// </summary>
ScriptLook scriptMistakeIn(EditorMap& map, const CString& name);

/// <summary>
/// The same with <paramref name="ownPart"/> as the map maker's own part of the script, for one that no file has yet:
/// <paramref name="called"/> is the mission's name in what's said of it.
/// </summary>
ScriptLook scriptMistakeWith(EditorMap& map, const std::string& ownPart, const CString& called);
