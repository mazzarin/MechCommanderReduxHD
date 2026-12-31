#pragma once

#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "MissionReadBack.h"
#include "OwnScript.h"

class FitAbl;

// Port-only (Redux HD): the files a save writes of the mission on a map, made apart from any save: to compare a finished
// map's with (MissionReadBack.cpp), and to look through its scripts for mistakes before one (ScriptMistake.cpp).

/// <summary>A mission's files as the map editor writes them, under a name of their own.</summary>
struct WrittenMission
{
    static constexpr const char* NAME = "readback";

    /// <summary>Each by its path in the game folder, in small letters: "data\missions\readback_init.abi".</summary>
    std::map<std::string, std::vector<uint8_t>> files;

    /// <summary>Reads them as the game's files are read; for while they are there.</summary>
    GameFileReader reader() const;
};

/// <summary>
/// The files a full save of <paramref name="map"/>'s mission writes, or why it can't. The save's own writers write them,
/// into a game folder of its own in the editor's (Teditor\ReadBack and a number) with a copy of the mission database, and
/// it is gone again after: nothing of the game's, the map's or the database's is changed.
/// </summary>
std::expected<WrittenMission, std::string> writeMissionBack(EditorMap& map);

/// <summary>
/// Tells <paramref name="writer"/> what a full save's FIT and script say of <paramref name="map"/>'s mission beyond its
/// rows, once those are written, but for its units' own profiles. <paramref name="own"/>: the map maker's own script;
/// <paramref name="known"/>: the names that its units' scripts have (namesUnitsKnow).
/// </summary>
void tellWriter(FitAbl& writer, EditorMap& map, const OwnScript& own, const std::set<std::string>& known);

/// <summary>
/// The FIT and the script that a full save of <paramref name="map"/>'s mission as <paramref name="name"/> writes, with its
/// units' orders, or why it can't: made as <see cref="writeMissionBack"/> makes a match map's files.
/// </summary>
std::expected<WrittenMission, std::string> writeScripts(EditorMap& map, const CString& name);
/// <summary>
/// The same under <see cref="WrittenMission::NAME"/>, with <paramref name="ownPart"/> as the text of the map maker's own part
/// of the script; none for a mission without one.
/// </summary>
std::expected<WrittenMission, std::string> writeScripts(EditorMap& map, const std::optional<std::string>& ownPart);
