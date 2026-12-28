#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD; the workspace's SPEC-map-package.md, "A campaign"): the files of the map maker's campaigns,
// Data\Missions\NAME.campaign.json (mission/MCCampaignSource.h): which there are, what one may be called, and its text. The
// map command (MapCommandCampaign.cpp) and the Campaign box (CampaignDocument.h) go by them.

/// <summary>The file of campaign <paramref name="name"/>'s text, in the folder the editor works in.</summary>
CString campaignPath(const std::string& name);

/// <summary>The names of the map maker's campaigns, by their texts' files.</summary>
std::vector<std::string> campaignNames();

/// <summary>What CAMPAIGNS calls the campaigns the game has.</summary>
std::vector<std::string> gamesCampaigns();
/// <summary>Whether <paramref name="title"/>, in any case, is one of <paramref name="titles"/>.</summary>
bool isOneOfTitles(const std::vector<std::string>& titles, const std::string& title);

/// <summary>
/// Why a campaign's files, or those of a mission in one, can't be called <paramref name="name"/>, a sentence; none when they
/// can.
/// </summary>
std::optional<std::string> whyNotCampaignFileName(const std::string& name);

/// <summary>Whether the game or the map maker has a map called <paramref name="name"/>, which a campaign's files can't be.</summary>
bool isMapsName(const std::string& name);

/// <summary>What the file of campaign <paramref name="name"/>'s text holds; none when it can't be read.</summary>
std::optional<std::string> readCampaignText(const std::string& name);

/// <summary>
/// Writes <paramref name="text"/> as campaign <paramref name="name"/>'s, beside the old file and then in its place: not over
/// one that's read-only.
/// </summary>
/// <returns>Whether it was written.</returns>
bool writeCampaignText(const std::string& name, std::string_view text);

/// <summary>
/// A name for the files of a new campaign called <paramref name="title"/>, that neither a map nor a campaign has: its
/// letters and numbers in small letters, "frontier_war" for "Frontier War!", with a number after them when that's taken.
/// </summary>
std::string newCampaignName(std::string_view title);
