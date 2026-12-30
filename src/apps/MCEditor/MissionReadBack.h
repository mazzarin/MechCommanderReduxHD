#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mission/MCMissionSource.h"

class DaoDatabase;
class EditorMap;

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a finished map's mission, read back from the files the
// game plays. A map the game ships, or one whose maker's database is gone, has no mission in the map editor and no
// text; its mission is only in its .fit, its script (.abl) with the files that includes, its room file (.mpk) and its
// two briefings.

/// <summary>
/// Reads one of the game's files, by its path in the game folder ("data\missions\starbase.fit", any case), from the
/// folder or its archives: none when there is no such file.
/// </summary>
using GameFileReader = std::function<std::optional<std::vector<uint8_t>>(std::string_view gamePath)>;

/// <summary>The files a finished map is in.</summary>
struct FinishedMap
{
    /// <summary>
    /// Its room file's path in the game folder, "data\savegame\winter.mpk", or a solo mission's save's, "...\hunt.sol"; empty
    /// without one, as a campaign's missions are.
    /// </summary>
    std::string RoomFile;
    /// <summary>Its mission's name: "data\missions\NAME.fit".</summary>
    std::string Mission;
    /// <summary>Its ground's name, which may be another: "data\terrain\NAME.fit".</summary>
    std::string Terrain;
    /// <summary>What it calls itself in a room, "Many Bases"; empty for one that doesn't.</summary>
    std::string Title;
    /// <summary>Its script's name, which may be another too: "data\missions\NAME.abl".</summary>
    std::string Script;
    /// <summary>Whether it's a match map's; else a single-player mission's.</summary>
    bool IsMatch = true;
};

/// <summary>
/// The files of the match map whose room file is <paramref name="roomFile"/> ("data\savegame\winter.mpk"); none when it
/// doesn't read, its mission isn't there, or one of the names in them isn't a file's (isFileName): the caller can put each
/// after a folder's path.
/// </summary>
std::optional<FinishedMap> finishedMapOf(std::string_view roomFile, const GameFileReader& read);
/// <summary>
/// The files of the single-player mission <paramref name="mission"/>, a campaign's or, with its save
/// <paramref name="saveFile"/>, a solo one; none as for a match map's.
/// </summary>
std::optional<FinishedMap> finishedSoloOf(const std::string& mission, std::string_view saveFile,
                                          const GameFileReader& read);

/// <summary>A mission read back, and what of it a mission's text can't say.</summary>
struct MissionReadBack
{
    MCMissionSource Mission;
    /// <summary>
    /// What the files do that <see cref="Mission"/> doesn't say, a sentence each: a save of it would lose it. None: a save
    /// writes the same mission.
    /// </summary>
    std::vector<std::string> Notes;
    /// <summary>
    /// Whether a save's script may do something else than the map's, or that can't be told, and it isn't only where a unit
    /// stands or how a briefing is laid out.
    /// </summary>
    bool IsScriptLost = false;
    /// <summary>
    /// What a solo mission's script does that <see cref="Mission"/> has no words for, as it stands there: the text of the map
    /// maker's own part (OwnScript.h) that a copy needs. None where the mission says it all.
    /// </summary>
    std::optional<std::string> OwnPart;
};

/// <summary>
/// The mission of <paramref name="finished"/>, read through <paramref name="read"/>. <paramref name="map"/> is its
/// ground, open as a map of its kind: the mission is put on it in place of the one it has. <paramref name="database"/>, the
/// map editor's, open, has the pilots.
/// </summary>
/// <returns>None when the map is of the other kind or the mission's .fit doesn't read.</returns>
std::optional<MissionReadBack> readMissionBack(EditorMap& map, DaoDatabase& database, const FinishedMap& finished,
                                               const GameFileReader& read);
