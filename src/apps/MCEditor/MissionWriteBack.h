#pragma once

#include <cstdint>
#include <expected>
#include <map>
#include <string>
#include <vector>

#include "MissionReadBack.h"

// Port-only (Redux HD): the files a save writes of the mission on a map, made apart from any save, to compare a finished
// map's with (MissionReadBack.cpp).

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
