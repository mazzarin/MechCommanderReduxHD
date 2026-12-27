#pragma once

// What a map may be called: the Save box's rules, which the map command (MapCommand.h) goes by too.

/// <summary>
/// The most characters a map's name may have: as many as the longest of the maps Redux HD brings, which every game plays.
/// The original's is 8.
/// </summary>
inline constexpr int MAP_NAME_LIMIT = 16;

/// <summary>Whether <paramref name="name"/>, in any case, is one of the game's own maps' and missions', kept from a save.</summary>
bool isGameMapName(const char* name);

/// <summary>What follows a campaign's name in its text's file, in Data\Missions (mission/MCCampaignSource.h).</summary>
inline constexpr const char* CAMPAIGN_TEXT_SUFFIX = ".campaign.json";
/// <summary>
/// Port-only (Redux HD): whether <paramref name="name"/> is a campaign's of the map maker's. A map called the same would
/// share what its packages are known by (MapPack.h).
/// </summary>
bool isCampaignName(const char* name);
