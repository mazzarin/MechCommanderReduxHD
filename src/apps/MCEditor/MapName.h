#pragma once

// What a map may be called: the Save box's rules, which the map command (MapCommand.h) goes by too.

/// <summary>The most characters a map's name may have.</summary>
inline constexpr int MAP_NAME_LIMIT = 8;

/// <summary>Whether <paramref name="name"/>, in any case, is one of the game's own maps' and missions', kept from a save.</summary>
bool isGameMapName(const char* name);
