#pragma once

// Port-only (Redux HD): a campaign as the map maker writes it, NAME.campaign.json beside their missions: its name, its
// missions in the order they're played, and their operations. Read as a mission's text is (mission/MCMissionSource.h),
// every mistake with its line. Only the standard library and other files as plain: the map editor builds it
// (MCEditor.vcxproj), and the game's packages have the same operations (logistics/MCMapPackage.h).

#include "lib/MCJsonText.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

/// <summary>The format of a campaign's text this build writes and reads.</summary>
inline constexpr int32_t MCCampaignFormat = 1;

namespace MCCampaignLimit
{
    /// <summary>The most missions of a campaign: the longest made so far, Darkest Hours', has 89.</summary>
    inline constexpr size_t Missions = 100;
    /// <summary>The most letters of its name and of an operation's, which the menus show on a line.</summary>
    inline constexpr size_t Name = 40;
    /// <summary>And of what it's about, a few lines of its page in CAMPAIGNS.</summary>
    inline constexpr size_t Summary = 300;
}

/// <summary>An operation of a campaign: missions one after another.</summary>
struct MCCampaignOperation
{
    /// <summary>In UTF-8; empty for one that has only its number.</summary>
    std::string Name;
    /// <summary>Its missions' files' names, in small letters.</summary>
    std::vector<std::string> Missions;

    bool operator==(const MCCampaignOperation&) const = default;
};

/// <summary>A campaign, as its text says.</summary>
struct MCCampaignSource
{
    /// <summary>What CAMPAIGNS calls it, and a sentence or two on what it's about; both in UTF-8.</summary>
    std::string Name;
    std::string Summary;
    std::vector<MCCampaignOperation> Operations;

    bool operator==(const MCCampaignSource&) const = default;
};

/// <summary>Every mission of <paramref name="operations"/>, in order.</summary>
std::vector<std::string> MCCampaignMissions(const std::vector<MCCampaignOperation>& operations);

/// <summary>
/// What's wrong with <paramref name="text"/> as a line the menus show, to follow its name in a sentence ("has 70
/// characters, and may have 40"); empty for a right one.
/// </summary>
std::string MCCampaignLineMistake(std::string_view text, size_t most);

/// <summary>A campaign's text, read.</summary>
struct MCCampaignReading
{
    /// <summary>What it says; with a mistake, only what was read before and around it.</summary>
    MCCampaignSource Campaign;
    /// <summary>Every mistake, from the top down; none when the text is right.</summary>
    std::vector<MCTextMistake> Mistakes;
    /// <summary>
    /// Whether the campaign has all the text says: a text with a mistake that isn't so, as a mission named twice or a word
    /// that means nothing here, would lose something if it were written again from the campaign.
    /// </summary>
    bool IsWhole = false;
    /// <summary>Where its name stands.</summary>
    MCTextPlace NamePlace;
    /// <summary>Where each mission's name stands, in <see cref="MCCampaignMissions"/>' order.</summary>
    std::vector<MCTextPlace> MissionPlaces;
};

/// <summary>Reads a campaign's <paramref name="text"/>.</summary>
MCCampaignReading MCReadCampaign(std::string_view text);

/// <summary>
/// <paramref name="campaign"/>'s text: <paramref name="old"/>, when all of it was read (<see cref="MCCampaignReading::IsWhole"/>),
/// with only what is another now changed, its comments and its layout as they were; otherwise a new one.
/// </summary>
std::string MCCampaignText(const MCCampaignSource& campaign, std::string_view old = {});
